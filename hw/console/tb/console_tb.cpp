// Test bench for the whole console (hw/console/rtl/pf8_console.sv): loads a
// program through the loader port, the way the PS will, runs it, checks the
// GPU against the C reference model as it goes, and checks how it ends.
//
//   console_tb <cart.pf8 | program.bin> [options]
//
//   cart.pf8      a game's cart: checked the way the board's loader will
//                 (sdk/include/pf8cart.h), then its code goes into program
//                 RAM and the whole cart into the cart buffer. A cart the
//                 loader refuses ends the run with exit status 3.
//   program.bin   or a flat RV32 image, loaded at address 0 (test programs)
//   -c cycles     fail after this many cycles (default 50 000 000)
//   -s seed       the SEED register (default: the input log's, else 1)
//   -b n          the number of bad accesses the program makes on purpose
//   -x code       the exit code the program should end with (default 0)
//   -i log        buttons from an input log (M1's format), one byte a frame
//   -n frames     stop, successfully, after the GPU has shown this many frames
//   -f file       write every frame the GPU shows (tools/pf8frame format)
//   -w file       write every word the GPU takes (a trace, as gpu_tb reads)
//   -o prefix     on a mismatch, write <prefix>.hw.frames and .ref.frames
//   --timed n     timed frame ticks, one every n cycles (default: fast mode)
//   --cart-first  load the cart buffer before program RAM (a loader test:
//                 a RAM load that leaks into the cart buffer then shows)
//   -v            print each frame's cycles (see below)
//   --stats file  write each frame's cycles to a CSV file
//   --budget n    fail if a frame takes more than n cycles, tick to tick
//                 (fast mode; 1 666 667 is 60 frames a second at 100 MHz)
//   -t vcd a b    write a waveform of cycles [a, b) (needs a --trace build)
//
// Checks, against the reference model fed the same command words:
//   - each frame the GPU shows (display buffer and palette), as it shows it;
//   - each read-back word, as the CPU takes it;
//   - in fast mode, at every frame tick (the GPU is idle then): everything,
//     VRAM included (gpu_check.h);
//
// Measures, for each frame (from one tick to the next; in fast mode that is
// as long as the frame needs, since the tick comes as soon as the CPU and
// the GPU have both finished): the cycles the CPU runs, the cycles it waits
// for the GPU's registers (FIFO full, read-back word not there yet), and
// the cycles the GPU is busy. The CPU's run and wait cycles and its wait
// for the tick add up to the whole frame.
//   - at the end, once the GPU is idle: everything.
// The run passes if those all match, the program writes the expected exit
// code (or -n frames are shown) and the number of bad accesses is as
// expected. An exception in the program shows as exit code
// 0xE000_0000 + mcause (sdk/console/crt0.S).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "pf8cart.h"
}

#include "Vpf8_console.h"
#include "Vpf8_console___024root.h"
#include "gpu_check.h"
#if VM_TRACE
#include "verilated_vcd_c.h"
#endif

using gpu_check::GpuView;
using gpu_check::RefFeeder;

static constexpr uint32_t kRamWords = 32768;      // 128 KB
static constexpr long kIdleTimeout = 20'000'000;  // cycles to wait for the GPU at the end

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s <cart.pf8 | program.bin> [-c cycles] [-s seed] [-b bad] [-x code] [-i input.log] [-n frames]\n"
            "       [-f frames-out] [-w words-out] [-o out-prefix] [--timed period] [--cart-first] [-t vcd from to]\n"
            "       [-v] [--stats file.csv] [--budget cycles]\n",
            argv0);
}

int main(int argc, char **argv)
{
    const char *prog = nullptr, *trace = nullptr, *log_path = nullptr, *frames_path = nullptr;
    const char *words_path = nullptr, *out_prefix = nullptr;
    long max_cycles = 50'000'000, trace_from = 0, trace_to = 0, max_frames = -1, timed = 0;
    bool cart_first = false, verbose = false;
    const char *stats_path = nullptr;
    long budget = 0;
    uint32_t want_bad = 0, want_code = 0;
    long seed = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool more = i + 1 < argc;
        if (!strcmp(a, "-c") && more) max_cycles = atol(argv[++i]);
        else if (!strcmp(a, "-s") && more) seed = (long)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(a, "-b") && more) want_bad = (uint32_t)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(a, "-x") && more) want_code = (uint32_t)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(a, "-i") && more) log_path = argv[++i];
        else if (!strcmp(a, "-n") && more) max_frames = atol(argv[++i]);
        else if (!strcmp(a, "-f") && more) frames_path = argv[++i];
        else if (!strcmp(a, "-w") && more) words_path = argv[++i];
        else if (!strcmp(a, "-o") && more) out_prefix = argv[++i];
        else if (!strcmp(a, "--timed") && more) timed = atol(argv[++i]);
        else if (!strcmp(a, "--cart-first")) cart_first = true;
        else if (!strcmp(a, "-v")) verbose = true;
        else if (!strcmp(a, "--stats") && more) stats_path = argv[++i];
        else if (!strcmp(a, "--budget") && more) budget = atol(argv[++i]);
        else if (!strcmp(a, "-t") && i + 3 < argc) {
            trace = argv[++i];
            trace_from = atol(argv[++i]);
            trace_to = atol(argv[++i]);
        } else if (a[0] != '-' && !prog) prog = a;
        else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!prog) {
        usage(argv[0]);
        return 2;
    }

    // ---- inputs -------------------------------------------------------------------------
    // What the loader puts in program RAM (image) and the cart buffer (cart),
    // and where the core starts.
    std::vector<uint8_t> file;
    {
        FILE *f = fopen(prog, "rb");
        if (!f) { perror(prog); return 2; }
        int c;
        while ((c = fgetc(f)) != EOF && file.size() <= 4 * kRamWords) file.push_back((uint8_t)c);
        fclose(f);
    }
    std::vector<uint8_t> image(4 * kRamWords, 0), cart;
    uint32_t entry = 0;
    size_t bytes = file.size();
    if (file.size() >= 4 && !memcmp(file.data(), "PF8", 4)) {
        if (const char *err = pf8cart_check_loadable(file.data(), file.size())) {
            printf("%s: cart refused: %s\n", prog, err);
            return 3;
        }
        cart = file;
        entry = pf8cart_entry(cart.data());
        for (uint32_t i = 0; i < pf8cart_section_count(cart.data()); i++) {
            pf8cart_section s = pf8cart_section_at(cart.data(), i);
            if (s.type == PF8CART_CODE) {
                memcpy(&image[s.load_addr], &cart[s.offset], s.size);
                bytes = s.size;
            }
        }
    } else if (file.size() > image.size()) {
        fprintf(stderr, "%s: bigger than program RAM (128 KB)\n", prog);
        return 2;
    } else {
        memcpy(image.data(), file.data(), file.size());
    }

    // Input log: "PF8I", u32 version, u32 seed, then one byte of buttons a frame.
    std::vector<uint8_t> input;
    if (log_path) {
        FILE *lf = fopen(log_path, "rb");
        if (!lf) { perror(log_path); return 2; }
        uint8_t h[12];
        if (fread(h, 1, 12, lf) != 12 || memcmp(h, "PF8I", 4)) {
            fprintf(stderr, "%s: not an input log\n", log_path);
            return 2;
        }
        if (seed < 0) seed = h[8] | h[9] << 8 | h[10] << 16 | (long)h[11] << 24;
        int c;
        while ((c = fgetc(lf)) != EOF) input.push_back((uint8_t)c);
        fclose(lf);
    }
    if (seed < 0) seed = 1;

    FILE *frames_out = nullptr, *words_out = nullptr;
    if (frames_path && !(frames_out = fopen(frames_path, "wb"))) { perror(frames_path); return 2; }
    if (words_path && !(words_out = fopen(words_path, "wb"))) { perror(words_path); return 2; }

    // ---- the console and the reference model -------------------------------------------------
    static Vpf8_console t;
    static pf8ref ref;
    pf8ref_init(&ref);
    RefFeeder feeder;
    feeder.ref = &ref;
    feeder.keep_shown = true;
    auto view = [&] {
        GpuView v;
        v.vram = [](int a) { return (uint8_t)t.rootp->pf8_console__DOT__gpu__DOT__gpu__DOT__vram__DOT__mem[a]; };
        v.display = [](int a) { return (uint8_t)t.rootp->pf8_console__DOT__gpu__DOT__display__DOT__mem[a]; };
        v.pal = t.disp_pal;
        v.flips = t.gpu_flips;
        v.errors = t.gpu_errors;
        return v;
    };

    long cyc = 0;
#if VM_TRACE
    VerilatedVcdC *vcd = nullptr;
    if (trace) {
        Verilated::traceEverOn(true);
        vcd = new VerilatedVcdC;
        t.trace(vcd, 99);
        vcd->open(trace);
    }
#else
    if (trace) fprintf(stderr, "not built with --trace; ignoring -t\n");
#endif
    auto edge = [&](int clk) {
        t.clk = clk;
        t.eval();
#if VM_TRACE
        if (vcd && cyc >= trace_from && cyc < trace_to) vcd->dump((uint64_t)(2 * cyc + (clk ? 1 : 0)));
#endif
    };

    // One clock cycle. Before the rising edge, note what crosses between the
    // CPU and the GPU at that edge, and give it to the reference model too.
    bool ok = true;
    long gpu_words = 0;
    // Fast mode ticks when the GPU says it is idle. That is only safe if idle
    // never drops again without a new command word; check it on every cycle.
    bool was_idle = false, pushed = false;
    long idle_glitches = 0;
    // This frame's cycles so far (counted once the core runs).
    bool measuring = false;
    long f_run = 0, f_wait_gpu = 0, f_gpu_busy = 0;
    auto cycle = [&] {
        // Buttons for the frame that starts at the next tick.
        uint32_t fr = t.frame;
        t.buttons = fr < input.size() ? input[fr] : 0;
        edge(0);
        if (t.gpu_cmd_push) {
            uint32_t w = t.gpu_cmd_data;
            feeder.push(w);
            gpu_words++;
            if (words_out) {
                uint8_t b[4] = {(uint8_t)w, (uint8_t)(w >> 8), (uint8_t)(w >> 16), (uint8_t)(w >> 24)};
                fwrite(b, 1, 4, words_out);
            }
        }
        if (t.gpu_rb_pop) feeder.check_read(t.gpu_rb_data);
        pushed = t.gpu_cmd_push;
        edge(1);
        cyc++;
        if (t.rst_n && was_idle && !t.gpu_idle && !pushed) idle_glitches++;
        was_idle = t.gpu_idle;
        if (measuring) {
            f_run += !t.cpu_wait_gpu && !t.cpu_wait_frame;
            f_wait_gpu += t.cpu_wait_gpu;
            f_gpu_busy += !t.gpu_idle;
        }
    };

    // ---- reset and load ------------------------------------------------------------------------
    // rst_n (and run) start high, rst_n falls, then the loader holds the core
    // in reset with run low while it loads (pf8_console.sv).
    t.rst_n = 1; t.run = 1; t.load_en = 0; t.load_cart = 0;
    t.seed = 0; t.boot_addr = 0;
    t.frame_fast = timed == 0;
    t.frame_period = timed > 0 ? (uint32_t)timed : 1666667;
    edge(0);
    t.rst_n = 0;
    for (int i = 0; i < 4; i++) cycle();
    t.run = 0;
    cycle();
    t.rst_n = 1;
    cycle();

    // Every word of program RAM: the code, and zeros everywhere else, so BSS
    // starts at zero. Then the cart, word by word, into the cart buffer (or
    // the other way round with --cart-first).
    auto word = [](const std::vector<uint8_t> &v, size_t i) {
        uint32_t w = 0;
        for (int b = 0; b < 4; b++)
            if (i + b < v.size()) w |= (uint32_t)v[i + b] << (8 * b);
        return w;
    };
    auto load_ram = [&] {
        t.load_cart = 0;
        for (uint32_t a = 0; a < kRamWords; a++) {
            t.load_addr = a;
            t.load_data = word(image, 4 * a);
            cycle();
        }
    };
    auto load_cart = [&] {
        t.load_cart = 1;
        for (uint32_t a = 0; 4 * a < cart.size(); a++) {
            t.load_addr = a;
            t.load_data = word(cart, 4 * a);
            cycle();
        }
    };
    t.load_en = 1;
    if (cart_first) {
        load_cart();
        load_ram();
    } else {
        load_ram();
        load_cart();
    }
    t.load_en = 0;
    t.load_cart = 0;
    t.seed = (uint32_t)seed;
    t.boot_addr = entry;
    t.run = 1;
    measuring = true;
    const long load_cycles = cyc;

    // The GPU's power-on state: it sets its draw state and palette after reset.
    if (!gpu_check::compare_all(view(), feeder, "power-on", out_prefix)) ok = false;

    // ---- run ------------------------------------------------------------------------------------
    auto start = std::chrono::steady_clock::now();
    bool exited = false, frames_done = false;
    uint32_t code = 0, flips = 0, frame = t.frame;
    long ticks = 0, tick_last = 0;   // ticks seen while the program runs
    // Per frame, from one tick to the next: tick to tick, CPU running, CPU
    // waiting for the GPU, GPU busy. Start-up is load to the first tick.
    struct Stat { long sum = 0, max = 0; void add(long v) { sum += v; if (v > max) max = v; } };
    Stat st_total, st_run, st_wait_gpu, st_gpu_busy;
    long startup = 0, over_budget = 0;
    FILE *stats_out = nullptr;
    if (stats_path) {
        stats_out = fopen(stats_path, "w");
        if (!stats_out) {
            perror(stats_path);
            return 2;
        }
        fprintf(stats_out, "frame,cycles,cpu_run,cpu_wait_gpu,gpu_busy\n");
    }
    // The GPU has just shown a frame: check it, save it.
    auto shown = [&] {
        flips = t.gpu_flips;
        char when[48];
        snprintf(when, sizeof when, "frame %u", flips - 1);
        if (!gpu_check::compare_shown(view(), feeder, when)) ok = false;
        if (frames_out) {
            static uint8_t px[gpu_check::kFramePixels];
            gpu_check::hw_frame(view(), px);
            fwrite(px, 1, sizeof px, frames_out);
        }
    };
    while (ok && cyc - load_cycles < max_cycles) {
        cycle();
        if (t.debug_valid) putchar(t.debug_char);
        if (t.gpu_flips != flips) {
            shown();
            if (max_frames >= 0 && (long)flips >= max_frames) { frames_done = true; break; }
        }
        if (t.frame != frame) {       // a frame tick
            frame = t.frame;
            long c = cyc - tick_last;
            if (ticks == 0) {
                startup = cyc - load_cycles;
            } else {                  // frame ticks-1 ran from the previous tick to this one
                long n = ticks - 1;
                st_total.add(c);
                st_run.add(f_run);
                st_wait_gpu.add(f_wait_gpu);
                st_gpu_busy.add(f_gpu_busy);
                if (verbose)
                    printf("frame %ld: %ld cycles; CPU runs %ld, waits for the GPU %ld; GPU busy %ld\n", n, c,
                           f_run, f_wait_gpu, f_gpu_busy);
                if (stats_out) fprintf(stats_out, "%ld,%ld,%ld,%ld,%ld\n", n, c, f_run, f_wait_gpu, f_gpu_busy);
                if (budget && t.frame_fast && c > budget) {
                    if (!over_budget) printf("FAIL: frame %ld took %ld cycles, over the budget of %ld\n", n, c, budget);
                    over_budget++;
                }
            }
            ticks++;
            tick_last = cyc;
            f_run = f_wait_gpu = f_gpu_busy = 0;
            char when[48];
            snprintf(when, sizeof when, "tick %u", frame);
            if (t.frame_fast && !gpu_check::compare_all(view(), feeder, when, out_prefix)) ok = false;
        }
        if (t.exit_valid) { exited = true; code = t.exit_code; break; }
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    long ran = cyc - load_cycles;

    // Let the GPU finish what it was given, then compare everything.
    if (ok && exited) {
        long n = 0;
        while (!t.gpu_idle && n++ < kIdleTimeout) {
            cycle();
            if (t.gpu_flips != flips) shown();
        }
        if (!t.gpu_idle) {
            printf("FAIL: the GPU never became idle after the program ended\n");
            ok = false;
        } else if (!gpu_check::compare_all(view(), feeder, "end", out_prefix)) {
            ok = false;
        }
    }
#if VM_TRACE
    if (vcd) vcd->close();
#endif
    if (frames_out) fclose(frames_out);
    if (words_out) fclose(words_out);
    fflush(stdout);

    uint32_t bad = t.bad_access;
    printf("program %zu bytes, %ld cycles, %u frames shown, %ld GPU words, %ld read-back words, "
           "%u bad accesses; %.0f cycles/s\n",
           bytes, ran, flips, gpu_words, feeder.rb_words, bad, ran / (secs > 0 ? secs : 1));
    if (stats_out) fclose(stats_out);
    if (ticks > 0) printf("start-up (load to the first tick): %ld cycles\n", startup);
    if (ticks > 1) {
        long n = ticks - 1;
        auto line = [&](const char *what, const Stat &x) {
            printf("  %-22s avg %8ld   max %8ld\n", what, x.sum / n, x.max);
        };
        printf("%ld frames, cycles per frame:\n", n);
        line("tick to tick", st_total);
        line("CPU running", st_run);
        line("CPU waiting for GPU", st_wait_gpu);
        line("GPU busy", st_gpu_busy);
    }
    if (over_budget) printf("FAIL: %ld frames over the budget\n", over_budget);
    if (idle_glitches) {
        printf("FAIL: the GPU's idle flag dropped %ld times with no new command word\n", idle_glitches);
        ok = false;
    }
    bool pass = ok && bad == want_bad && !over_budget;
    if (!ok) printf("FAIL: the GPU and the reference model differ (above)\n");
    if (frames_done) {
        printf("%ld frames shown\n", max_frames);
    } else if (!exited) {
        if (ok) printf("FAIL: no exit within %ld cycles\n", max_cycles);
        pass = false;
    } else if (code != want_code) {
        if (code >= 0xE0000000u) printf("FAIL: exception, mcause %u\n", code & 0xFFFF);
        else printf("FAIL: exit code 0x%x, expected 0x%x\n", code, want_code);
        pass = false;
    }
    if (bad != want_bad) printf("FAIL: %u bad accesses, expected %u\n", bad, want_bad);
    return pass ? 0 : 1;
}
