// Lockstep test bench for the GPU: sends a trace of command words to the
// simulated hardware (pf8_gpu_single.sv, built by Verilator) and to the C reference
// model at the same time, and checks after every FLIP that both agree.
//
//   gpu_tb <trace> [-n frames] [-o out-prefix] [-f frames-out] [-r cycles] [-v] [-b cycles]
//
//   trace       32-bit little-endian command words (hw/gpu/tests/traces.c,
//               or the desktop runtime's --record-trace)
//   -n frames   stop after this many FLIPs (default: the whole trace)
//   -o prefix   on a mismatch, write <prefix>.hw.frames and <prefix>.ref.frames
//               (tools/pf8frame format) with the two displayed frames
//   -f file     write every frame the GPU displays to this frame file
//   -r cycles   read a read-back word only every this many cycles (default
//               1), to fill the read-back FIFO and make the GPU wait
//   -v          print each frame's busy cycles, and the FLIP's share of them
//   -b cycles   fail if any frame keeps the GPU busy for more than this many
//               cycles (the frame budget: 1666666 is 60 fps at 100 MHz)
//
// What is compared, once the GPU reports idle (every word sent is finished):
// all of VRAM, the display buffer, the display palette, the error count and
// the flip count. That happens after each FLIP and at the end of the trace.
// Read-back words are compared one by one as the bench reads them, the way
// the CPU will.
//
// It also reports how many clock cycles the GPU was busy per frame, the
// number the frame budget in docs/planning/milestone2.md is checked against.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "Vpf8_gpu_single.h"
#include "Vpf8_gpu_single___024root.h"
#include "gpu_check.h"

using gpu_check::GpuView;
using gpu_check::RefFeeder;

static constexpr long kIdleTimeout = 20'000'000;  // cycles; ~0.2 s of GPU time at 100 MHz

namespace {

struct Bench {
    Vpf8_gpu_single top;
    RefFeeder feeder;   // the reference model, fed the same words (gpu_check.h)
    long cycles = 0;
    long busy = 0;      // cycles with idle low
    long rb_every = 1;  // read a read-back word every this many cycles
    long rb_full_cycles = 0;  // cycles the read-back FIFO was full: a VRAM_READ waits then

    void tick()
    {
        // The CPU's side of the read-back FIFO: take the oldest word if
        // there is one (first-word fall-through: it is already on rb_data)
        // and check it against the reference model's next word.
        top.rb_pop = 0;
        if (!top.reset && !top.rb_empty && cycles % rb_every == 0) {
            feeder.check_read(top.rb_data);
            top.rb_pop = 1;
        }
        top.clk = 0;
        top.eval();
        if (top.rootp->pf8_gpu_single__DOT__gpu__DOT__rb_full) rb_full_cycles++;
        top.clk = 1;
        top.eval();
        cycles++;
        if (!top.idle) busy++;
    }

    void reset()
    {
        top.reset = 1;
        top.cmd_push = 0;
        top.rb_pop = 0;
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

    // Wait until every word pushed so far is finished and every read-back
    // word has been read.
    bool wait_idle()
    {
        // idle can lag a push by a cycle (the FIFO's empty flag), so look
        // only after the last word has had time to reach the core.
        tick();
        tick();
        for (long n = 0; !top.idle || !top.rb_empty; n++) {
            if (n == kIdleTimeout) return false;
            tick();
        }
        feeder.feed();
        return true;
    }

    GpuView view()
    {
        GpuView v;
        v.vram = [this](int a) { return (uint8_t)top.rootp->pf8_gpu_single__DOT__gpu__DOT__vram__DOT__mem[a]; };
        v.display = [this](int a) { return (uint8_t)top.rootp->pf8_gpu_single__DOT__display__DOT__mem[a]; };
        v.pal = top.disp_pal;
        v.flips = top.flips;
        v.errors = top.errors;
        return v;
    }
};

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
    long max_frames = -1, rb_every = 1;
    bool verbose = false;
    long budget = 0;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "-n") && i + 1 < argc) max_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) out_prefix = argv[++i];
        else if (!std::strcmp(argv[i], "-f") && i + 1 < argc) frames_path = argv[++i];
        else if (!std::strcmp(argv[i], "-r") && i + 1 < argc) rb_every = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-v")) verbose = true;
        else if (!std::strcmp(argv[i], "-b") && i + 1 < argc) budget = std::atol(argv[++i]);
        else if (!trace) trace = argv[i];
        else trace = nullptr, i = argc;
    }
    if (!trace) {
        std::fprintf(stderr, "usage: %s <trace> [-n frames] [-o out-prefix] [-f frames-out] [-r cycles] [-v] [-b cycles]\n", argv[0]);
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
    b.feeder.ref = &ref;
    b.rb_every = rb_every < 1 ? 1 : rb_every;
    b.reset();

    // Power-on: the core sets its draw state and display palette.
    if (!b.wait_idle()) {
        std::fprintf(stderr, "GPU never became idle after reset\n");
        return 1;
    }
    std::printf("power-on: %ld cycles\n", b.cycles);
    if (!gpu_check::compare_all(b.view(), b.feeder, "power-on", out_prefix)) return 1;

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
            b.feeder.queue.push_back(words[i + k]);  // see RefFeeder
        }
        b.feeder.feed();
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
        if (budget && frame_cycles > budget) {
            std::fprintf(stderr, "frame %ld: %ld busy cycles, over the budget of %ld\n", frames, frame_cycles,
                         budget);
            return 1;
        }
        if (verbose) std::printf("frame %ld: %ld busy cycles, FLIP %ld\n", frames, frame_cycles, flip_cycles);
        frame_start_busy = b.busy;

        char when[64];
        std::snprintf(when, sizeof when, "frame %ld", frames);
        if (!gpu_check::compare_all(b.view(), b.feeder, when, out_prefix)) return 1;
        if (frames_out) {
            static uint8_t shown[PF8G_SCREEN_W * PF8G_SCREEN_H];
            gpu_check::hw_frame(b.view(), shown);
            std::fwrite(shown, 1, sizeof shown, frames_out);
        }
        frames++;
    }

    // Whatever came after the last FLIP.
    if (!b.wait_idle()) {
        std::fprintf(stderr, "GPU stuck at the end of the trace\n");
        return 1;
    }
    if (!gpu_check::compare_all(b.view(), b.feeder, "end of trace", out_prefix)) return 1;

    if (frames_out) std::fclose(frames_out);
    std::printf("%ld frames match, %ld read-back words match, %ld errors counted\n", frames, b.feeder.rb_words,
                (long)ref.errors);
    if (b.rb_full_cycles) std::printf("read-back FIFO full for %ld cycles\n", b.rb_full_cycles);
    if (frames) {
        std::printf("busy cycles per frame: avg %ld, max %ld (FLIP avg %ld, max %ld)\n",
                    (b.busy - start_busy) / frames, max_frame, flip_total / frames, flip_max);
    }
    std::printf("%ld cycles simulated, %ld of them busy\n", b.cycles, b.busy);
    return 0;
}
