// Test bench for the board design's core (milestones 4 and 5): the
// registers, the console, the GPU, the display buffer and scanout
// (pf8_board_core.sv), driven over AXI4-Lite the way the ARM side's programs
// drive it, with both clocks running.
//
//   board_tb [<game-trace> <vram-read-trace> [-n frames] [-c every]]
//            [--text text.bin]
//            [--cart game.pf8 --log input.log --hashes hashes.txt [-r frames] [-k every]]
//
// With the two traces it checks sections 1 to 5; with --text, section 6;
// with --cart, section 7:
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
//   6. the console, loaded through LOAD_ADDR and LOAD_DATA and run in
//      replay mode with TICK_LIMIT 0: the test program (tests/text.c)
//      writes 621 characters, of which the first 512 must come through TEXT
//      and the rest be counted in TEXT_DROPPED; EXIT must hold its code;
//      FRAME must not move; the PS's GPU_CMD is shut while the CPU feeds the
//      GPU; PRESSED gathers presses until a tick clears it.
//   7. the game's cart, loaded the same way and replayed a frame at a time
//      from M1's input log, as pf8-run --replay does (each even frame's
//      buttons through PRESSED, each odd one's through BUTTONS), started
//      just before a picture ends so that the first tick comes while the
//      game is starting up: every `every` frames (and the last), the
//      picture on screen must hash to the desktop's frame (M1's hashes).
//      FRAME must stop at TICK_LIMIT.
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
extern "C" {
#include "pf8cart.h"
}
#include "video_check.h"

using gpu_check::RefFeeder;
using namespace video_check;

namespace {

enum Reg : uint32_t {
    ID = 0x00, CYCLES = 0x04, CONTROL = 0x08, STATUS = 0x0C, VIDEO_FRAMES = 0x10, GPU_FLIPS = 0x14,
    GPU_SHOWN = 0x18, GPU_ERRORS = 0x1C, GPU_FREE = 0x20, GPU_CMD = 0x24, GPU_DROPPED = 0x28, GPU_RB = 0x2C,
    LOAD_ADDR = 0x30, LOAD_DATA = 0x34, SEED = 0x38, BOOT_ADDR = 0x3C, BUTTONS = 0x40, FRAME = 0x44,
    TICK_LIMIT = 0x48, TEXT = 0x4C, EXIT = 0x50, BAD_ACCESS = 0x54, TEXT_DROPPED = 0x58, PRESSED = 0x5C,
};

// CONTROL bits.
enum : uint32_t { VIDEO_ON = 1, HOLD = 2, FROM_CPU = 4, RUN = 8, REPLAY = 16 };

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

std::vector<uint8_t> load_file(const char *path)
{
    std::vector<uint8_t> data;
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        std::perror(path);
        std::exit(2);
    }
    int c;
    while ((c = std::fgetc(f)) != EOF) data.push_back((uint8_t)c);
    std::fclose(f);
    return data;
}

// What goes into program RAM and the cart buffer, and where the CPU starts:
// from a cart, as pf8-run will do it; or a bare program at address 0.
struct Program {
    std::vector<uint8_t> image, cart;
    uint32_t entry = 0;
};

Program program_from(const char *path)
{
    Program p;
    std::vector<uint8_t> file = load_file(path);
    p.image.assign(128 * 1024, 0);
    if (file.size() >= 4 && !std::memcmp(file.data(), "PF8", 4)) {
        if (const char *err = pf8cart_check_loadable(file.data(), file.size())) {
            std::fprintf(stderr, "%s: cart refused: %s\n", path, err);
            std::exit(2);
        }
        p.cart = file;
        p.entry = pf8cart_entry(file.data());
        for (uint32_t i = 0; i < pf8cart_section_count(file.data()); i++) {
            pf8cart_section s = pf8cart_section_at(file.data(), i);
            if (s.type == PF8CART_CODE) std::memcpy(&p.image[s.load_addr], &file[s.offset], s.size);
        }
    } else if (file.size() <= p.image.size()) {
        std::memcpy(p.image.data(), file.data(), file.size());
    } else {
        std::fprintf(stderr, "%s: bigger than program RAM\n", path);
        std::exit(2);
    }
    return p;
}

uint32_t word_at(const std::vector<uint8_t> &d, size_t i)
{
    uint32_t w = 0;
    for (size_t k = 0; k < 4; k++)
        if (i + k < d.size()) w |= (uint32_t)d[i + k] << (8 * k);
    return w;
}

// Load a program and start it, as pf8-run does: hold everything (the CPU
// held running for one write first, so its reset falls; see
// pf8_board_core.sv), clear TICK_LIMIT and BUTTONS while still held, load
// all of program RAM and the cart, set SEED and BOOT_ADDR, then release the
// console and the CPU. `extra` is ORed into CONTROL from the start (REPLAY,
// with TICK_LIMIT 0, holds the first tick). With `early` > 0, the CPU starts
// that many cycles before a picture ends, so the first tick comes while the
// game is still starting up.
void load_and_start(Bench &b, const Program &p, uint32_t seed, uint32_t extra, long early = 0)
{
    b.write(CONTROL, VIDEO_ON | HOLD | FROM_CPU | RUN);
    b.write(CONTROL, VIDEO_ON | HOLD | FROM_CPU);
    b.run(4);
    b.write(TICK_LIMIT, 0);
    b.write(BUTTONS, 0);
    b.write(CONTROL, VIDEO_ON | FROM_CPU | extra);
    b.write(LOAD_ADDR, 0);
    for (size_t i = 0; i < p.image.size(); i += 4) b.write(LOAD_DATA, word_at(p.image, i));
    if (!p.cart.empty()) {
        b.write(LOAD_ADDR, 0x8000);
        for (size_t i = 0; i < p.cart.size(); i += 4) b.write(LOAD_DATA, word_at(p.cart, i));
    }
    b.write(SEED, seed);
    b.write(BOOT_ADDR, p.entry);
    if (early > 0) {
        uint32_t f = b.read(VIDEO_FRAMES);
        while (b.read(VIDEO_FRAMES) == f) b.run(100);
        b.run(1666667 - early);
    }
    b.write(CONTROL, VIDEO_ON | FROM_CPU | RUN | extra);
}

// FNV-1a over a frame, as tools/pf8frame.c hashes M1's frames.
uint64_t frame_hash(const uint8_t *p)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < kFramePixels; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

}  // namespace

int main(int argc, char **argv)
{
    const char *game = nullptr, *reads = nullptr, *text = nullptr, *cart = nullptr, *log = nullptr,
               *hashes = nullptr;
    long max_frames = -1, every = 1, replay_frames = 30, replay_every = 10;
    bool bad = false;
    for (int i = 1; i < argc; i++) {
        bool more = i + 1 < argc;
        if (!std::strcmp(argv[i], "-n") && more) max_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-c") && more) every = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "--text") && more) text = argv[++i];
        else if (!std::strcmp(argv[i], "--cart") && more) cart = argv[++i];
        else if (!std::strcmp(argv[i], "--log") && more) log = argv[++i];
        else if (!std::strcmp(argv[i], "--hashes") && more) hashes = argv[++i];
        else if (!std::strcmp(argv[i], "-r") && more) replay_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-k") && more) replay_every = std::atol(argv[++i]);
        else if (!game) game = argv[i];
        else if (!reads) reads = argv[i];
        else bad = true;
    }
    if (bad || (game && !reads) || (!game && !text && !cart) || every < 1 || replay_every < 1 ||
        (cart && (!log || !hashes))) {
        std::fprintf(stderr,
                     "usage: %s [<game-trace> <vram-read-trace> [-n frames] [-c every]] [--text text.bin]\n"
                     "       [--cart game.pf8 --log input.log --hashes hashes.txt [-r frames] [-k every]]\n",
                     argv[0]);
        return 2;
    }

    static Bench b;
    b.reset();
    if (game) {

        // ---- 1. registers ---------------------------------------------------------
        b.expect(ID, 0x50463842, "ID");
        b.expect(0x60, 0xDEADBEEF, "offset 0x60");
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
        b.write(0x80, 0x12345678);   // ignored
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
    }

    // ---- 6. the console: text and exit ---------------------------------------
    if (text) {
        long before = g_failures;
        Program p = program_from(text);
        uint32_t dropped = b.read(GPU_DROPPED);
        load_and_start(b, p, 0x5A, REPLAY);
        // The CPU feeds the GPU now: the PS's words are refused.
        b.expect(GPU_FREE, 0, "GPU_FREE while the CPU feeds the GPU");
        b.write(GPU_CMD, PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0));
        b.expect(GPU_DROPPED, dropped + 1, "GPU_DROPPED after a word written while the CPU feeds the GPU");
        long n = 0;
        while (!(b.read(EXIT) & 0x80000000u))
            if (++n == 1000) fail("text program never exited"), std::exit(1);
            else b.run(1000);
        b.expect(EXIT, 0x80000000u | 0x15A, "EXIT: the seed and FRAME 0");
        b.expect(FRAME, 0, "FRAME with TICK_LIMIT 0");
        b.expect(BAD_ACCESS, 0, "BAD_ACCESS");
        b.expect(TEXT_DROPPED, 621 - 512, "TEXT_DROPPED");
        std::string got, want = "hello from the board\n";
        for (int i = 0; (int)want.size() < 512; i++) want += (char)('a' + i % 26);
        for (int i = 0; i < 600; i++) {
            uint32_t t = b.read(TEXT);
            if (!(t & 0x100)) break;
            got += (char)(t & 0xFF);
        }
        if (got != want) fail("TEXT: %zu characters, want %zu, or different", got.size(), want.size());
        b.expect(TEXT, 0, "TEXT once empty");
        // PRESSED gathers presses until a tick clears it. The program has
        // ended and waits for no tick, so leave replay mode, where a tick
        // needs the CPU to wait for it.
        b.write(PRESSED, 0x21);
        b.write(PRESSED, 0x02);
        b.expect(PRESSED, 0x23, "PRESSED after two presses");
        b.write(CONTROL, VIDEO_ON | FROM_CPU | RUN);
        n = 0;
        while (b.read(FRAME) != 1)
            if (++n == 10'000) fail("no tick with TICK_LIMIT 1"), std::exit(1);
            else b.run(1000);
        b.expect(PRESSED, 0, "PRESSED after a tick");
        // Holding the console in reset clears EXIT, the queue and its count.
        b.write(CONTROL, VIDEO_ON | HOLD | FROM_CPU);
        b.run(4);
        b.expect(EXIT, 0, "EXIT while held");
        b.expect(TEXT_DROPPED, 0, "TEXT_DROPPED while held");
        std::printf("6. the console: %zu characters of text: %s\n", got.size(),
                    g_failures > before ? "FAILED" : "ok");
    }

    // ---- 7. the game's cart, replayed -----------------------------------------
    if (cart) {
        long before = g_failures;
        Program p = program_from(cart);
        // M1's input log: "PF8I", u32 version, u32 seed, a byte of buttons a frame.
        std::vector<uint8_t> in = load_file(log);
        if (in.size() < 12 || std::memcmp(in.data(), "PF8I", 4)) {
            std::fprintf(stderr, "%s: not an input log\n", log);
            return 2;
        }
        uint32_t seed = word_at(in, 8);
        std::vector<uint64_t> want_hash;
        {
            FILE *f = std::fopen(hashes, "r");
            if (!f) {
                std::perror(hashes);
                return 2;
            }
            long i;
            unsigned long long h;
            while (std::fscanf(f, "%ld %llx", &i, &h) == 2) want_hash.push_back(h);
            std::fclose(f);
        }
        // Started 50 000 cycles before a picture ends: the game takes about
        // 175 000 to start, so the first tick allowed comes while it is busy.
        // In replay mode that tick must wait for the game, not be lost.
        load_and_start(b, p, seed, REPLAY, 50000);
        static uint8_t got[kFramePixels];
        long checked = 0;
        for (long k = 0; k < replay_frames && g_failures == before; k++) {
            uint32_t flips = b.read(GPU_FLIPS);
            // Even frames' buttons as presses, odd frames' as keys held; a
            // press must reach the console, and last only until the tick.
            uint32_t buttons = 12 + (size_t)k < in.size() ? in[12 + k] : 0;
            b.write(BUTTONS, k % 2 ? buttons : 0);
            if (k % 2 == 0 && buttons) b.write(PRESSED, buttons);
            b.write(TICK_LIMIT, (uint32_t)k + 1);
            long n = 0;
            while (b.read(FRAME) != (uint32_t)k + 1)
                if (++n == 10'000) fail("frame %ld: no tick", k), std::exit(1);
                else b.run(1000);
            // The game draws its frame and flips once, then waits for a tick
            // that is not allowed yet.
            n = 0;
            while (b.read(GPU_FLIPS) == flips)
                if (++n == 10'000) fail("frame %ld: never drawn", k), std::exit(1);
                else b.run(1000);
            bool last = k + 1 == replay_frames;
            if (k % replay_every && !last) continue;
            // Wait for it to be on screen, then capture the next whole picture.
            flips = b.read(GPU_FLIPS);
            n = 0;
            while (b.read(GPU_SHOWN) != flips)
                if (++n == 10'000) fail("frame %ld: never shown", k), std::exit(1);
                else b.run(1000);
            b.video.armed = true;
            long want_pics = b.video.frames_captured + 1;
            for (n = 0; b.video.frames_captured < want_pics; n++)
                if (n == 100'000) fail("frame %ld: no picture captured", k), std::exit(1);
                else b.run(100);
            std::vector<uint32_t> pic = std::move(b.video.done.back());
            b.video.done.clear();
            if (!picture_to_frame(pic, got)) fail("frame %ld: the picture is not a game frame", k);
            if (flips < 1 || flips > want_hash.size())
                fail("frame %ld: GPU_FLIPS %u, no hash for it", k, flips);
            else if (frame_hash(got) != want_hash[flips - 1])
                fail("frame %ld (flip %u): picture hash %016llx, the desktop's %016llx", k, flips,
                     (unsigned long long)frame_hash(got), (unsigned long long)want_hash[flips - 1]);
            if (b.read(FRAME) != (uint32_t)k + 1) fail("frame %ld: FRAME went past TICK_LIMIT", k);
            checked++;
        }
        b.expect(BAD_ACCESS, 0, "BAD_ACCESS after the replay");
        b.expect(EXIT, 0, "EXIT after the replay");
        if (b.video.timing_errors) fail("%ld video timing errors", b.video.timing_errors);
        std::printf("7. the game's cart: %ld frames replayed, %ld pictures checked: %s\n", replay_frames, checked,
                    g_failures > before ? "FAILED" : "ok");
    }

    std::printf("%ld cycles simulated; %s\n", b.cycles, g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
