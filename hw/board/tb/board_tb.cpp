// Test bench for the board design's core (milestone 4, P2): the registers,
// the GPU, the display buffer and scanout (pf8_board_core.sv), driven over
// AXI4-Lite the way the ARM side's programs drive it, with both clocks
// running.
//
//   board_tb <game-trace> <vram-read-trace> [-n frames] [-c every]
//
// It checks, in order:
//   1. the registers: ID, CONTROL's byte writes, CYCLES counting, STATUS's
//      locked bit, 0xDEADBEEF elsewhere;
//   2. a full FIFO: two 4 096-byte VRAM_READs the bench does not collect
//      stop the GPU, so of 600 words written only 512 are taken and 88 are
//      dropped and counted; then every read-back word, taken through GPU_RB,
//      must match the reference model's;
//   3. holding the GPU in reset (CONTROL bit 1): GPU_FREE reads 0 and words
//      written are dropped; on release everything starts from zero;
//   4. the vram-read trace, as pf8-play sends a game: never more words
//      than GPU_FREE says, read-back words collected through GPU_RB and
//      checked;
//   5. the game trace the same way, frame by frame, with video on: every
//      `every` frames (and the last), once GPU_SHOWN reaches the frame, one
//      whole picture is captured and must match the reference model. Just
//      after each frame is finished, GPU_SHOWN must mostly still name an
//      earlier frame: the swap waits for the end of the picture.
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Vpf8_board_core.h"
#include "gpu_check.h"
#include "video_check.h"

using gpu_check::RefFeeder;
using namespace video_check;

namespace {

enum Reg : uint32_t {
    ID = 0x00, CYCLES = 0x04, CONTROL = 0x08, STATUS = 0x0C, VIDEO_FRAMES = 0x10, GPU_FLIPS = 0x14,
    GPU_SHOWN = 0x18, GPU_ERRORS = 0x1C, GPU_FREE = 0x20, GPU_CMD = 0x24, GPU_DROPPED = 0x28, GPU_RB = 0x2C,
};

long g_failures = 0;

void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    g_failures++;
}

struct Bench {
    Vpf8_board_core top;
    VideoChecker video;
    uint64_t next_clk = 297, next_pclk = 400;
    long cycles = 0;

    // Run until the 100 MHz clock has risen once; the pixel clock runs
    // alongside (74.25 MHz: periods 594 and 800).
    void tick()
    {
        for (;;) {
            uint64_t t = std::min(next_clk, next_pclk);
            bool clk_rose = false, pclk_rose = false;
            if (next_clk == t) {
                top.clk = !top.clk;
                next_clk += 297;
                clk_rose = top.clk;
            }
            if (next_pclk == t) {
                top.pclk = !top.pclk;
                next_pclk += 400;
                pclk_rose = top.pclk;
            }
            top.eval();
            if (pclk_rose && !top.preset) video.sample(top.hsync, top.vsync, top.de, top.pixel);
            if (clk_rose) {
                cycles++;
                return;
            }
        }
    }

    void reset()
    {
        top.rst_n = 0;
        top.preset = 1;
        top.locked = 0;
        for (int i = 0; i < 8; i++) tick();
        top.rst_n = 1;
        top.locked = 1;
        for (int i = 0; i < 4; i++) tick();
        top.preset = 0;
    }

    // One AXI4-Lite write, as the SmartConnect gives it: address and data
    // together, then the response taken at once.
    void write(uint32_t addr, uint32_t data, uint8_t strb = 0xF)
    {
        top.awaddr = addr;
        top.awvalid = 1;
        top.wdata = data;
        top.wstrb = strb;
        top.wvalid = 1;
        top.bready = 1;
        for (int n = 0;; n++) {
            top.eval();
            bool taken = top.awready && top.wready;
            tick();
            if (taken) break;
            if (n == 100) fail("write 0x%02x: never taken", addr), std::exit(1);
        }
        top.awvalid = 0;
        top.wvalid = 0;
        for (int n = 0;; n++) {
            top.eval();
            bool done = top.bvalid;
            tick();
            if (done) break;
            if (n == 100) fail("write 0x%02x: no response", addr), std::exit(1);
        }
        top.bready = 0;
    }

    uint32_t read(uint32_t addr)
    {
        top.araddr = addr;
        top.arvalid = 1;
        top.rready = 1;
        for (int n = 0;; n++) {
            top.eval();
            bool taken = top.arready;
            tick();
            if (taken) break;
            if (n == 100) fail("read 0x%02x: never taken", addr), std::exit(1);
        }
        top.arvalid = 0;
        for (int n = 0;; n++) {
            top.eval();
            if (top.rvalid) {
                uint32_t v = top.rdata;
                tick();
                top.rready = 0;
                return v;
            }
            tick();
            if (n == 100) fail("read 0x%02x: no data", addr), std::exit(1);
        }
    }

    void expect(uint32_t addr, uint32_t want, const char *what)
    {
        uint32_t got = read(addr);
        if (got != want) fail("%s: read 0x%08x, want 0x%08x", what, got, want);
    }

    void run(long n)
    {
        for (long i = 0; i < n; i++) tick();
    }
};

// Sends words as pf8-play does: GPU_FREE says how many may go now; any
// read-back words waiting are taken through GPU_RB and checked.
struct Player {
    Bench &b;
    RefFeeder &feeder;
    long rb_taken = 0;

    void collect()
    {
        while (b.read(STATUS) & 4) {
            feeder.check_read(b.read(GPU_RB));
            rb_taken++;
        }
    }

    void send(const std::vector<uint32_t> &w, size_t from, size_t to)
    {
        while (from < to) {
            uint32_t free = b.read(GPU_FREE);
            if (free > 512) fail("GPU_FREE %u", free), std::exit(1);
            for (; free && from < to; free--, from++) {
                b.write(GPU_CMD, w[from]);
                feeder.push(w[from]);
            }
            collect();
        }
    }

    bool wait_idle()
    {
        for (long n = 0; n < 200'000; n++) {
            collect();
            if ((b.read(STATUS) & 6) == 2) {
                feeder.feed();
                return true;
            }
        }
        return false;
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
    while (std::fread(b, 1, 4, f) == 4) words.push_back(b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24);
    std::fclose(f);
    return words;
}

// The index just past each FLIP.
std::vector<size_t> frame_ends(const std::vector<uint32_t> &w)
{
    std::vector<size_t> ends;
    size_t i = 0;
    while (i < w.size()) {
        size_t len = 1 + PF8G_CMD_COUNT(w[i]);
        if (i + len > w.size()) break;
        bool flip = PF8G_CMD_OP(w[i]) == PF8G_OP_FLIP && PF8G_CMD_COUNT(w[i]) == 0;
        i += len;
        if (flip) ends.push_back(i);
    }
    return ends;
}

void ref_frame(const RefFeeder::Shown &s, uint8_t out[kFramePixels])
{
    for (int i = 0; i < kFramePixels / 2; i++) {
        out[2 * i] = s.pal[s.display[i] & 0x0F];
        out[2 * i + 1] = s.pal[s.display[i] >> 4];
    }
}

// Hold the GPU in reset, then let it go, as pf8-play does at its start.
void gpu_restart(Bench &b, uint32_t video_on)
{
    b.write(CONTROL, 2 | video_on);
    b.run(4);
    b.write(CONTROL, video_on);
    b.run(4);
}

}  // namespace

int main(int argc, char **argv)
{
    const char *game = nullptr, *reads = nullptr;
    long max_frames = -1, every = 1;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "-n") && i + 1 < argc) max_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-c") && i + 1 < argc) every = std::atol(argv[++i]);
        else if (!game) game = argv[i];
        else if (!reads) reads = argv[i];
        else game = nullptr, i = argc;
    }
    if (!game || !reads || every < 1) {
        std::fprintf(stderr, "usage: %s <game-trace> <vram-read-trace> [-n frames] [-c every]\n", argv[0]);
        return 2;
    }

    static Bench b;
    b.reset();

    // ---- 1. registers ---------------------------------------------------------
    b.expect(ID, 0x50463842, "ID");
    b.expect(0x30, 0xDEADBEEF, "offset 0x30");
    b.expect(0xFC, 0xDEADBEEF, "offset 0xFC");
    b.expect(CONTROL, 0, "CONTROL after reset");
    b.write(CONTROL, 0xA5A5A5A5, 0x5);
    b.expect(CONTROL, 0x00A500A5, "CONTROL after a write of bytes 0 and 2");
    b.write(CONTROL, 0);
    uint32_t c0 = b.read(CYCLES), c1 = b.read(CYCLES);
    if (c1 - c0 < 2 || c1 - c0 > 20) fail("CYCLES went from %u to %u in one read", c0, c1);
    b.expect(STATUS, 3, "STATUS: locked and idle");
    b.top.locked = 0;
    b.run(4);
    b.expect(STATUS, 2, "STATUS with the pixel clock unlocked");
    b.top.locked = 1;
    b.expect(GPU_FREE, 512, "GPU_FREE, empty");
    b.write(0x40, 0x12345678);   // ignored
    b.expect(CONTROL, 0, "CONTROL after a write elsewhere");
    b.expect(GPU_DROPPED, 0, "GPU_DROPPED after a write elsewhere");

    // VIDEO_FRAMES counts pictures: one every 1650 x 750 pixel clocks, which
    // is 1 666 667 cycles of the 100 MHz clock.
    uint32_t f0 = b.read(VIDEO_FRAMES);
    b.run(2 * 1666667);
    uint32_t f1 = b.read(VIDEO_FRAMES);
    if (f1 - f0 < 1 || f1 - f0 > 3) fail("VIDEO_FRAMES went from %u to %u in two frame times", f0, f1);
    std::printf("1. registers: %s\n", g_failures ? "FAILED" : "ok");

    // ---- 2. a full FIFO ---------------------------------------------------------
    {
        long before = g_failures;
        static pf8ref ref;
        pf8ref_init(&ref);
        RefFeeder feeder;
        feeder.ref = &ref;
        Player p{b, feeder};
        // Two reads of 1 024 words each; the read-back FIFO holds 1 024, so
        // the GPU stops in the second until words are taken.
        const uint32_t cmds[] = {
            PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0), 0x0000, PF8G_VRAM_READ_MAX,
            PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0), 0x8000, PF8G_VRAM_READ_MAX,
        };
        for (uint32_t w : cmds) {
            b.write(GPU_CMD, w);
            feeder.queue.push_back(w);
        }
        // The GPU sends the first read and starts the second, then stops
        // with the read-back FIFO full and its own FIFO empty.
        b.run(200000);
        uint32_t free = b.read(GPU_FREE);
        if (free != 512) fail("GPU_FREE with the GPU stopped: %u, want 512", free);
        if (!(b.read(STATUS) & 4)) fail("STATUS: no read-back word waiting");
        b.run(1000);
        b.expect(GPU_FREE, free, "GPU_FREE a while later");
        for (int i = 0; i < 600; i++) b.write(GPU_CMD, PF8G_CMD_HEADER(PF8G_OP_RESET, 0, 0));
        for (uint32_t i = 0; i < free; i++) feeder.queue.push_back(PF8G_CMD_HEADER(PF8G_OP_RESET, 0, 0));
        b.expect(GPU_FREE, 0, "GPU_FREE after 600 words");
        b.expect(GPU_DROPPED, 600 - free, "GPU_DROPPED after 600 words");
        if (!p.wait_idle()) fail("GPU never idle after the reads were taken");
        if (p.rb_taken != 2048) fail("%ld read-back words taken, want 2048", p.rb_taken);
        if (!feeder.rb_error.empty()) fail("%s", feeder.rb_error.c_str());
        b.expect(GPU_RB, 0, "GPU_RB with no word waiting");
        b.expect(GPU_FREE, 512, "GPU_FREE at the end");
        std::printf("2. a full FIFO: %ld read-back words: %s\n", p.rb_taken, g_failures > before ? "FAILED" : "ok");
    }

    // ---- 3. holding the GPU in reset -------------------------------------------
    {
        long before = g_failures;
        b.write(CONTROL, 2);
        b.run(4);
        b.expect(GPU_FREE, 0, "GPU_FREE while held");
        b.write(GPU_CMD, PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0));
        b.expect(GPU_DROPPED, 89, "GPU_DROPPED after a write while held");
        b.write(CONTROL, 0);
        b.run(4);
        b.expect(GPU_FREE, 512, "GPU_FREE after release");
        b.expect(GPU_FLIPS, 0, "GPU_FLIPS after release");
        b.expect(GPU_SHOWN, 0, "GPU_SHOWN after release");
        b.expect(STATUS, 3, "STATUS after release");
        std::printf("3. holding the GPU in reset: %s\n", g_failures > before ? "FAILED" : "ok");
    }

    // ---- 4. the vram-read trace -----------------------------------------------
    {
        long before = g_failures;
        std::vector<uint32_t> w = load_trace(reads);
        static pf8ref ref;
        pf8ref_init(&ref);
        RefFeeder feeder;
        feeder.ref = &ref;
        Player p{b, feeder};
        gpu_restart(b, 0);
        uint32_t dropped = b.read(GPU_DROPPED);
        p.send(w, 0, w.size());
        if (!p.wait_idle()) fail("vram-read trace: GPU never idle");
        if (!feeder.rb_error.empty()) fail("vram-read trace: %s", feeder.rb_error.c_str());
        if (ref.rb_count) fail("vram-read trace: %u read-back words never came", ref.rb_count);
        b.expect(GPU_ERRORS, ref.errors, "GPU_ERRORS after the vram-read trace");
        b.expect(GPU_RB, 0, "GPU_RB after the vram-read trace, none waiting");
        b.expect(GPU_DROPPED, dropped, "GPU_DROPPED after the vram-read trace");
        std::printf("4. vram-read trace: %zu words, %ld read-back words: %s\n", w.size(), p.rb_taken,
                    g_failures > before ? "FAILED" : "ok");
    }

    // ---- 5. the game, on screen -------------------------------------------------
    {
        long before = g_failures;
        std::vector<uint32_t> w = load_trace(game);
        std::vector<size_t> ends = frame_ends(w);
        if (max_frames >= 0 && (long)ends.size() > max_frames) ends.resize(max_frames);
        static pf8ref ref;
        pf8ref_init(&ref);
        RefFeeder feeder;
        feeder.ref = &ref;
        feeder.keep_shown = true;
        Player p{b, feeder};
        gpu_restart(b, 1);
        uint32_t dropped = b.read(GPU_DROPPED);
        static uint8_t got[kFramePixels], want[kFramePixels];
        long checked = 0, lagged = 0;
        size_t from = 0;
        for (size_t k = 0; k < ends.size() && g_failures == before; k++) {
            p.send(w, from, ends[k]);
            from = ends[k];
            // Once the GPU has finished the frame, the screen still shows the
            // one before until the picture ends: GPU_SHOWN lags GPU_FLIPS.
            long n = 0;
            while (b.read(GPU_FLIPS) != k + 1)
                if (++n == 10'000) fail("frame %zu: never finished", k), std::exit(1);
                else b.run(100);
            if (b.read(GPU_SHOWN) != k + 1) lagged++;
            bool last = k + 1 == ends.size();
            if (k % every && !last) continue;
            // Wait for the frame to be on screen, then capture the next whole
            // picture.
            n = 0;
            while (b.read(GPU_SHOWN) != k + 1)
                if (++n == 10'000) fail("frame %zu: never shown", k), std::exit(1);
                else b.run(1000);
            b.video.armed = true;
            long want_pics = b.video.frames_captured + 1;
            for (n = 0; b.video.frames_captured < want_pics; n++)
                if (n == 100'000) fail("frame %zu: no picture captured", k), std::exit(1);
                else b.run(100);
            std::vector<uint32_t> pic = std::move(b.video.done.back());
            b.video.done.clear();
            ref_frame(feeder.shown[k], want);
            bool ok = picture_to_frame(pic, got);
            int diff = 0;
            for (int i = 0; i < kFramePixels; i++)
                if (got[i] != want[i] && diff++ < 8)
                    std::fprintf(stderr, "frame %zu: pixel (%d, %d) shows %d, reference %d\n", k, i % 128,
                                 i / 128, got[i], want[i]);
            if (!ok || diff) fail("frame %zu: picture does not match (%d pixels differ)", k, diff);
            checked++;
        }
        b.expect(GPU_DROPPED, dropped, "GPU_DROPPED after the game");
        if (lagged < (long)ends.size() / 2)
            fail("GPU_SHOWN lagged GPU_FLIPS for only %ld of %zu frames", lagged, ends.size());
        if (b.video.timing_errors) fail("%ld video timing errors", b.video.timing_errors);
        std::printf("5. the game: %zu frames sent, %ld pictures checked: %s\n", ends.size(), checked,
                    g_failures > before ? "FAILED" : "ok");
    }

    std::printf("%ld cycles simulated; %s\n", b.cycles, g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
