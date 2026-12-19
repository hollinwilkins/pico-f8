// Lockstep test bench for the GPU: sends a trace of command words to the
// simulated hardware (pf8_gpu.sv, built by Verilator) and to the C reference
// model at the same time, and checks after every FLIP that both agree.
//
//   gpu_tb <trace> [-n frames] [-o out-prefix]
//
//   trace       32-bit little-endian command words (hw/gpu/tests/traces.c,
//               or the desktop runtime's --record-trace)
//   -n frames   stop after this many FLIPs (default: the whole trace)
//   -o prefix   on a mismatch, write <prefix>.hw.frames and <prefix>.ref.frames
//               (tools/pf8frame format) with the two displayed frames
//   -f file     write every frame the GPU displays to this frame file
//
// What is compared, once the GPU reports idle (every word sent is finished):
// all of VRAM, the display buffer, the display palette, the error count and
// the flip count. That happens after each FLIP and at the end of the trace.
//
// It also reports how many clock cycles the GPU was busy per frame, the
// number the frame budget in docs/planning/milestone2.md is checked against.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Vpf8_gpu.h"
#include "Vpf8_gpu___024root.h"

extern "C" {
#include "pf8ref.h"
}

static constexpr long kIdleTimeout = 20'000'000;  // cycles; ~0.2 s of GPU time at 100 MHz

namespace {

struct Bench {
    Vpf8_gpu top;
    long cycles = 0;
    long busy = 0;  // cycles with idle low

    void tick()
    {
        top.clk = 0;
        top.eval();
        top.clk = 1;
        top.eval();
        cycles++;
        if (!top.idle) busy++;
    }

    void reset()
    {
        top.reset = 1;
        top.cmd_push = 0;
        for (int i = 0; i < 4; i++) tick();
        top.reset = 0;
        tick();
    }

    // Push one word, waiting while the command FIFO is full.
    void push(uint32_t w)
    {
        while (top.cmd_full) tick();
        top.cmd_push = 1;
        top.cmd_data = w;
        tick();
        top.cmd_push = 0;
    }

    // Wait until every word pushed so far is finished.
    bool wait_idle()
    {
        // idle can lag a push by a cycle (the FIFO's empty flag), so look
        // only after the last word has had time to reach the core.
        tick();
        tick();
        for (long n = 0; !top.idle; n++) {
            if (n == kIdleTimeout) return false;
            tick();
        }
        return true;
    }

    uint8_t vram(int a) { return top.rootp->pf8_gpu__DOT__vram__DOT__mem[a]; }
    uint8_t disp(int a) { return top.rootp->pf8_gpu__DOT__display__DOT__mem[a]; }
};

// A displayed frame: 128 x 128 colour indices with the palette applied.
void hw_frame(Bench &b, uint8_t out[PF8G_SCREEN_W * PF8G_SCREEN_H])
{
    uint64_t pal = b.top.disp_pal;
    for (int i = 0; i < PF8G_SCREEN_W * PF8G_SCREEN_H / 2; i++) {
        uint8_t v = b.disp(i);
        out[2 * i] = (pal >> (4 * (v & 0x0F))) & 0x0F;
        out[2 * i + 1] = (pal >> (4 * (v >> 4))) & 0x0F;
    }
}

bool write_file(const char *path, const void *data, size_t n)
{
    FILE *f = std::fopen(path, "wb");
    bool ok = f && std::fwrite(data, 1, n, f) == n;
    if (f) std::fclose(f);
    if (!ok) std::fprintf(stderr, "could not write %s\n", path);
    return ok;
}

// Compare everything; print the first few differences.
bool compare(Bench &b, const pf8ref &ref, const char *when, const char *out_prefix)
{
    int bad = 0;
    auto report = [&](const char *what, long addr, unsigned hw, unsigned want) {
        if (bad++ < 8)
            std::fprintf(stderr, "%s: %s[0x%04lx] hw 0x%02x ref 0x%02x\n", when, what, addr, hw, want);
    };
    for (int a = 0; a < PF8G_VRAM_SIZE; a++)
        if (b.vram(a) != ref.vram[a]) report("vram", a, b.vram(a), ref.vram[a]);
    for (int a = 0; a < (int)sizeof ref.display; a++)
        if (b.disp(a) != ref.display[a]) report("display", a, b.disp(a), ref.display[a]);
    for (int i = 0; i < 16; i++) {
        unsigned hw = (b.top.disp_pal >> (4 * i)) & 0x0F;
        if (hw != ref.display_pal[i]) report("display palette", i, hw, ref.display_pal[i]);
    }
    if (b.top.errors != ref.errors) report("errors", 0, b.top.errors, ref.errors);
    if (b.top.flips != ref.flips) report("flips", 0, b.top.flips, ref.flips);
    if (bad > 8) std::fprintf(stderr, "%s: %d differences in all\n", when, bad);

    if (bad && out_prefix) {
        static uint8_t hw[PF8G_SCREEN_W * PF8G_SCREEN_H], want[PF8G_SCREEN_W * PF8G_SCREEN_H];
        hw_frame(b, hw);
        pf8ref_frame(&ref, want);
        std::string p(out_prefix);
        write_file((p + ".hw.frames").c_str(), hw, sizeof hw);
        write_file((p + ".ref.frames").c_str(), want, sizeof want);
    }
    return bad == 0;
}

std::vector<uint32_t> load_trace(const char *path)
{
    std::vector<uint32_t> words;
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        std::perror(path);
        std::exit(2);
    }
    uint8_t b[4];
    while (std::fread(b, 1, 4, f) == 4)
        words.push_back(b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24);
    std::fclose(f);
    return words;
}

}  // namespace

int main(int argc, char **argv)
{
    const char *trace = nullptr, *out_prefix = nullptr, *frames_path = nullptr;
    long max_frames = -1;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "-n") && i + 1 < argc) max_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) out_prefix = argv[++i];
        else if (!std::strcmp(argv[i], "-f") && i + 1 < argc) frames_path = argv[++i];
        else if (!trace) trace = argv[i];
        else trace = nullptr, i = argc;
    }
    if (!trace) {
        std::fprintf(stderr, "usage: %s <trace> [-n frames] [-o out-prefix] [-f frames-out]\n", argv[0]);
        return 2;
    }
    std::vector<uint32_t> words = load_trace(trace);

    FILE *frames_out = nullptr;
    if (frames_path && !(frames_out = std::fopen(frames_path, "wb"))) {
        std::perror(frames_path);
        return 2;
    }

    static pf8ref ref;
    pf8ref_init(&ref);
    static Bench b;
    b.reset();

    // Power-on: the core sets its draw state and display palette.
    if (!b.wait_idle()) {
        std::fprintf(stderr, "GPU never became idle after reset\n");
        return 1;
    }
    std::printf("power-on: %ld cycles\n", b.cycles);
    if (!compare(b, ref, "power-on", out_prefix)) return 1;

    const long start_busy = b.busy;
    long frames = 0, frame_start_busy = b.busy, max_frame = 0, flip_total = 0, flip_max = 0;
    size_t i = 0;
    while (i < words.size() && (max_frames < 0 || frames < max_frames)) {
        uint32_t header = words[i];
        size_t len = 1 + PF8G_CMD_COUNT(header);
        if (i + len > words.size()) {
            std::fprintf(stderr, "trace ends inside a command at word %zu; ignoring it\n", i);
            break;
        }
        bool flip = PF8G_CMD_OP(header) == PF8G_OP_FLIP && PF8G_CMD_COUNT(header) == 0;

        // Before a FLIP, let the frame's drawing finish so the FLIP itself
        // can be timed on its own.
        if (flip && !b.wait_idle()) {
            std::fprintf(stderr, "frame %ld: GPU stuck before FLIP\n", frames);
            return 1;
        }
        long flip_start = b.busy;
        for (size_t k = 0; k < len; k++) {
            b.push(words[i + k]);
            pf8ref_write(&ref, words[i + k]);
        }
        i += len;
        if (!flip) continue;

        if (!b.wait_idle()) {
            std::fprintf(stderr, "frame %ld: GPU stuck in FLIP\n", frames);
            return 1;
        }
        long flip_cycles = b.busy - flip_start, frame_cycles = b.busy - frame_start_busy;
        flip_total += flip_cycles;
        if (flip_cycles > flip_max) flip_max = flip_cycles;
        if (frame_cycles > max_frame) max_frame = frame_cycles;
        frame_start_busy = b.busy;

        char when[64];
        std::snprintf(when, sizeof when, "frame %ld", frames);
        if (!compare(b, ref, when, out_prefix)) return 1;
        if (frames_out) {
            static uint8_t shown[PF8G_SCREEN_W * PF8G_SCREEN_H];
            hw_frame(b, shown);
            std::fwrite(shown, 1, sizeof shown, frames_out);
        }
        frames++;
    }

    // Whatever came after the last FLIP.
    if (!b.wait_idle()) {
        std::fprintf(stderr, "GPU stuck at the end of the trace\n");
        return 1;
    }
    if (!compare(b, ref, "end of trace", out_prefix)) return 1;

    if (frames_out) std::fclose(frames_out);
    std::printf("%ld frames match, %ld errors counted\n", frames, (long)ref.errors);
    if (frames) {
        std::printf("busy cycles per frame: avg %ld, max %ld (FLIP avg %ld, max %ld)\n",
                    (b.busy - start_busy) / frames, max_frame, flip_total / frames, flip_max);
    }
    return 0;
}
