// Test bench for the video path (milestone 4, P1): the GPU, the two-clock
// display buffer and scanout (pf8_video_sim.sv), with the GPU's clock and the
// pixel clock both running, checked against the C reference model.
//
//   video_tb <trace> [-n frames] [-c every] [-F video-frames] [-L line] [-p period] [-0] [-o out-prefix]
//
//   trace       32-bit little-endian command words, as gpu_tb takes
//   -n frames   use only the trace's first this many frames
//   -c every    stepped mode (the default): show and check every this many
//               frames (default 1); frame 0 and the last are always checked
//   -F n        free-running mode: send the trace as fast as the GPU takes
//               it, with the pixel clock always running, and check n video
//               frames
//   -L line     with -F: hold each FLIP until scanout reaches this line, so
//               FLIP's copy (about 11 lines long) can be made to straddle the
//               end of the picture (line 680); with a line 669-679, fails if
//               none did. Fails if fewer than half the pictures show a new
//               frame
//   -p period   pixel clock period, in units where the GPU's clock period is
//               594 (default 800: exactly 74.25 MHz against 100 MHz)
//   -0          video off: every picture must be black
//   -o prefix   on a mismatch, write <prefix>.hw.frames and <prefix>.ref.frames
//               (tools/pf8frame format)
//
// Every pixel clock, the bench checks hsync, vsync and data-enable against
// its own model of 720p timing, once it has found the start of a frame (the
// first data-enable after vsync). Every picture it checks must be black
// outside the centred 640x640 square, one colour in each 5x5 block, and only
// PICO-8's colours (refmodel/pf8_palette.h); the 128x128 frame read back
// from it must match the reference model's.
//
// Stepped mode: frame by frame, the bench sends a frame's words with the
// pixel clock stopped, waits for the GPU to finish, then (for a checked
// frame) runs the pixel clock until the display buffer shows that frame and
// captures one whole video frame. Free-running mode instead lets FLIPs land
// anywhere in the picture: every captured picture must be one whole frame
// the reference model drew, in order (no tearing).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "Vpf8_video_sim.h"
#include "gpu_check.h"

extern "C" {
#include "pf8_palette.h"
}

using gpu_check::RefFeeder;

namespace {

constexpr int H_ACTIVE = 1280, H_TOTAL = 1650, V_ACTIVE = 720, V_TOTAL = 750;
constexpr int HS_START = 1390, HS_END = 1430, VS_START = 725, VS_END = 730;
constexpr int SCALE = 5, PIC = 128 * SCALE, PIC_X0 = (H_ACTIVE - PIC) / 2, PIC_Y0 = (V_ACTIVE - PIC) / 2;
constexpr int kFramePixels = 128 * 128;
constexpr long kIdleTimeout = 20'000'000;

// Watches scanout's outputs, one sample per pixel clock.
struct VideoChecker {
    bool synced = false;
    int x = 0, y = 0;          // the bench's own position, once synced
    bool prev_vs = false, seen_vs_fall = false, prev_de = false;
    bool recording = false;    // capturing the current frame
    bool armed = false;        // capture the next whole frame
    bool continuous = false;   // capture every frame
    long frames_captured = 0;
    long timing_errors = 0;
    std::vector<uint32_t> picture = std::vector<uint32_t>(H_ACTIVE * V_ACTIVE);
    std::deque<std::vector<uint32_t>> done;   // whole pictures captured, not yet checked

    void error(const char *what)
    {
        if (timing_errors++ < 8) std::fprintf(stderr, "video timing: at x %d y %d: %s\n", x, y, what);
    }

    void sample(bool hs, bool vs, bool de, uint64_t pix)
    {
        if (!synced) {
            if (prev_vs && !vs) seen_vs_fall = true;
            prev_vs = vs;
            if (seen_vs_fall && de && !prev_de) {
                synced = true;
                x = y = 0;
            }
            prev_de = de;
            if (!synced) return;
        }
        if (x == 0 && y == 0 && (armed || continuous)) {
            recording = true;
            armed = false;
        }
        bool want_de = x < H_ACTIVE && y < V_ACTIVE;
        bool want_hs = x >= HS_START && x < HS_END;
        bool want_vs = y >= VS_START && y < VS_END;
        if (de != want_de) error(de ? "data-enable high outside the picture" : "data-enable low in the picture");
        if (hs != want_hs) error(hs ? "hsync high" : "hsync low");
        if (vs != want_vs) error(vs ? "vsync high" : "vsync low");
        if (want_de) {
            if (pix & 0x00F00F00FULL) error("low four bits of a colour not zero");
            uint32_t rgb = (uint32_t)((pix >> 28) & 0xFF) << 16 | (uint32_t)((pix >> 16) & 0xFF) << 8 |
                           (uint32_t)((pix >> 4) & 0xFF);
            picture[y * H_ACTIVE + x] = rgb;
        } else if (pix) {
            error("pixel not black in blanking");
        }
        if (++x == H_TOTAL) {
            x = 0;
            if (++y == V_TOTAL) {
                y = 0;
                if (recording) {
                    frames_captured++;
                    done.push_back(picture);
                }
                recording = false;
            }
        }
    }

    // Is the bench's position inside the 640x640 picture?
    bool in_picture() const { return synced && y >= PIC_Y0 && y < PIC_Y0 + PIC; }
};

// Turns a captured picture back into 128x128 colour indices. Returns false
// (and says why) if it is not a properly scaled PICO-8 picture.
bool picture_to_frame(const std::vector<uint32_t> &pic, uint8_t out[kFramePixels])
{
    int bad = 0;
    auto complain = [&](const char *what, int x, int y, uint32_t rgb) {
        if (bad++ < 8) std::fprintf(stderr, "picture: %s at x %d y %d (0x%06x)\n", what, x, y, (unsigned)rgb);
    };
    for (int y = 0; y < V_ACTIVE; y++)
        for (int x = 0; x < H_ACTIVE; x++) {
            bool inside = x >= PIC_X0 && x < PIC_X0 + PIC && y >= PIC_Y0 && y < PIC_Y0 + PIC;
            uint32_t rgb = pic[y * H_ACTIVE + x];
            if (!inside && rgb) complain("border not black", x, y, rgb);
        }
    for (int r = 0; r < 128; r++)
        for (int c = 0; c < 128; c++) {
            int x0 = PIC_X0 + c * SCALE, y0 = PIC_Y0 + r * SCALE;
            uint32_t rgb = pic[y0 * H_ACTIVE + x0];
            for (int dy = 0; dy < SCALE; dy++)
                for (int dx = 0; dx < SCALE; dx++)
                    if (pic[(y0 + dy) * H_ACTIVE + x0 + dx] != rgb) complain("5x5 block not one colour", x0 + dx, y0 + dy, pic[(y0 + dy) * H_ACTIVE + x0 + dx]);
            int idx = -1;
            for (int i = 0; i < 16; i++)
                if (pf8_palette_rgb[i] == rgb) idx = i;
            if (idx < 0) complain("not a PICO-8 colour", x0, y0, rgb);
            out[r * 128 + c] = idx < 0 ? 0xFF : (uint8_t)idx;
        }
    return bad == 0;
}

// The frame the reference model shows: display buffer through its palette.
void ref_frame(const RefFeeder::Shown &s, uint8_t out[kFramePixels])
{
    for (int i = 0; i < kFramePixels / 2; i++) {
        out[2 * i] = s.pal[s.display[i] & 0x0F];
        out[2 * i + 1] = s.pal[s.display[i] >> 4];
    }
}

struct Bench {
    Vpf8_video_sim top;
    RefFeeder feeder;
    VideoChecker video;
    uint64_t now = 0, clk_half = 297, pclk_half = 400, next_clk = 297, next_pclk = 400;
    bool pclk_run = false;
    long cycles = 0, pclk_cycles = 0;
    long flips_mid_picture = 0;   // FLIPs that finished while the picture was being read
    long ends_mid_copy = 0;       // pictures that ended while FLIP was copying
    bool flip_copying = false;    // a FLIP has been sent and has not finished
    uint32_t last_flips = 0;

    // Run until the GPU's clock has risen once, with the pixel clock ticking
    // alongside if it is running.
    void tick()
    {
        top.rb_pop = 0;
        if (!top.reset && !top.rb_empty) {
            feeder.check_read(top.rb_data);
            top.rb_pop = 1;
        }
        for (;;) {
            uint64_t tp = pclk_run ? next_pclk : UINT64_MAX;
            uint64_t t = std::min(next_clk, tp);
            now = t;
            bool clk_rose = false, pclk_rose = false;
            if (next_clk == t) {
                top.clk = !top.clk;
                next_clk += clk_half;
                clk_rose = top.clk;
            }
            if (tp == t) {
                top.pclk = !top.pclk;
                next_pclk += pclk_half;
                pclk_rose = top.pclk;
            }
            top.eval();
            if (pclk_rose) {
                pclk_cycles++;
                video.sample(top.hsync, top.vsync, top.de, top.pixel);
                // The sample just checked was (0, 680): the end of the picture.
                if (flip_copying && video.synced && video.y == PIC_Y0 + PIC && video.x == 1) ends_mid_copy++;
            }
            if (clk_rose) {
                cycles++;
                if (top.flips != last_flips) {
                    if (video.in_picture()) flips_mid_picture++;
                    last_flips = top.flips;
                    flip_copying = false;
                }
                return;
            }
        }
    }

    void run_pixel_clock(bool on)
    {
        if (on && !pclk_run) next_pclk = std::max(next_pclk, now + 1);
        pclk_run = on;
    }

    void reset()
    {
        top.reset = 1;
        top.preset = 1;
        top.cmd_push = 0;
        top.rb_pop = 0;
        run_pixel_clock(true);
        for (int i = 0; i < 8; i++) tick();
        top.reset = 0;
        top.preset = 0;
        tick();
        run_pixel_clock(false);
    }

    void push(uint32_t w)
    {
        while (top.cmd_full) tick();
        top.cmd_push = 1;
        top.cmd_data = w;
        tick();
        top.cmd_push = 0;
        feeder.queue.push_back(w);
        feeder.feed();
    }

    bool wait_idle()
    {
        tick();
        tick();
        for (long n = 0; !top.idle || !top.rb_empty; n++) {
            if (n == kIdleTimeout) return false;
            tick();
        }
        feeder.feed();
        return true;
    }

    // Capture the next whole video frame; false if it never comes.
    bool capture()
    {
        long want = video.frames_captured + 1;
        video.armed = true;
        for (long n = 0; video.frames_captured < want; n++) {
            if (n == 3 * kIdleTimeout) return false;
            tick();
        }
        return true;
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

// Split a trace into frames: each ends after a FLIP (the last may not).
std::vector<std::pair<size_t, size_t>> split_frames(const std::vector<uint32_t> &w)
{
    std::vector<std::pair<size_t, size_t>> frames;
    size_t start = 0, i = 0;
    while (i < w.size()) {
        size_t len = 1 + PF8G_CMD_COUNT(w[i]);
        if (i + len > w.size()) break;
        bool flip = PF8G_CMD_OP(w[i]) == PF8G_OP_FLIP && PF8G_CMD_COUNT(w[i]) == 0;
        i += len;
        if (flip) {
            frames.push_back({start, i});
            start = i;
        }
    }
    if (start < i) frames.push_back({start, i});
    return frames;
}

const char *g_out_prefix = nullptr;

bool check_picture(const std::vector<uint32_t> &pic, const uint8_t *want, const char *when)
{
    static uint8_t got[kFramePixels];
    bool ok = picture_to_frame(pic, got);
    int diff = 0;
    for (int i = 0; i < kFramePixels; i++)
        if (got[i] != want[i] && diff++ < 8)
            std::fprintf(stderr, "%s: pixel (%d, %d) shows %d, reference %d\n", when, i % 128, i / 128, got[i], want[i]);
    if (ok && !diff) return true;
    std::fprintf(stderr, "%s: picture does not match (%d pixels differ)\n", when, diff);
    if (g_out_prefix) {
        std::string p = g_out_prefix;
        gpu_check::write_file((p + ".hw.frames").c_str(), got, kFramePixels);
        gpu_check::write_file((p + ".ref.frames").c_str(), want, kFramePixels);
    }
    return false;
}

}  // namespace

int main(int argc, char **argv)
{
    const char *trace = nullptr;
    long max_frames = -1, every = 1, free_frames = 0, period = 800, flip_line = -1;
    bool video_on = true;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "-n") && i + 1 < argc) max_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-c") && i + 1 < argc) every = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-F") && i + 1 < argc) free_frames = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-p") && i + 1 < argc) period = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-L") && i + 1 < argc) flip_line = std::atol(argv[++i]);
        else if (!std::strcmp(argv[i], "-0")) video_on = false;
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) g_out_prefix = argv[++i];
        else if (!trace) trace = argv[i];
        else trace = nullptr, i = argc;
    }
    if (!trace || every < 1 || period < 2 || period % 2) {
        std::fprintf(stderr,
                     "usage: %s <trace> [-n frames] [-c every] [-F video-frames] [-L line] [-p period] [-0] [-o out-prefix]\n",
                     argv[0]);
        return 2;
    }
    std::vector<uint32_t> words = load_trace(trace);
    auto frames = split_frames(words);
    if (max_frames >= 0 && (long)frames.size() > max_frames) frames.resize(max_frames);

    static pf8ref ref;
    pf8ref_init(&ref);
    static Bench b;
    b.feeder.ref = &ref;
    b.feeder.keep_shown = true;
    b.pclk_half = period / 2;
    b.next_pclk = b.pclk_half;
    b.top.video_on = video_on;
    b.reset();
    if (!b.wait_idle()) {
        std::fprintf(stderr, "GPU never became idle after reset\n");
        return 1;
    }

    static uint8_t want[kFramePixels];
    static uint8_t black[kFramePixels];
    long checked = 0;

    if (!free_frames) {
        // ---- stepped ------------------------------------------------------------
        for (size_t k = 0; k < frames.size(); k++) {
            for (size_t i = frames[k].first; i < frames[k].second; i++) b.push(words[i]);
            if (!b.wait_idle()) {
                std::fprintf(stderr, "frame %zu: GPU stuck\n", k);
                return 1;
            }
            bool last = k + 1 == frames.size();
            if (b.top.flips != k + 1 || (k % every && !last)) continue;

            // Show it: the display buffer swaps at the end of a picture.
            b.run_pixel_clock(true);
            for (long n = 0; b.top.shown != b.top.flips; n++) {
                if (n == 3 * kIdleTimeout) {
                    std::fprintf(stderr, "frame %zu: never shown (shown %u, flips %u)\n", k, b.top.shown, b.top.flips);
                    return 1;
                }
                b.tick();
            }
            if (!b.capture()) {
                std::fprintf(stderr, "frame %zu: no video frame captured (synced: %d)\n", k, b.video.synced);
                return 1;
            }
            b.run_pixel_clock(false);
            if (b.video.timing_errors) return 1;

            char when[48];
            std::snprintf(when, sizeof when, "frame %zu", k);
            if (video_on) ref_frame(b.feeder.shown[k], want);
            std::vector<uint32_t> pic = std::move(b.video.done.back());
            b.video.done.clear();
            if (!check_picture(pic, video_on ? want : black, when)) return 1;
            checked++;
        }
        std::printf("%zu frames drawn, %ld shown and checked\n", frames.size(), checked);
    } else {
        // ---- free-running ----------------------------------------------------------
        // Every captured picture must be a whole frame the model drew, never
        // an earlier one than the last: -1 is the black screen before any FLIP.
        b.run_pixel_clock(true);
        long last_match = -1, distinct = 0;
        size_t k = 0, i = frames.empty() ? 0 : frames[0].first;
        b.video.continuous = true;
        auto check_captured = [&](const std::vector<uint32_t> &pic) -> bool {
            static uint8_t got[kFramePixels];
            if (!picture_to_frame(pic, got)) return false;
            long match = -2;
            if (last_match == -1 && !std::memcmp(got, black, sizeof got)) match = -1;
            for (long j = std::max(last_match, 0L); match == -2 && j < (long)b.feeder.shown.size(); j++) {
                ref_frame(b.feeder.shown[j], want);
                if (!std::memcmp(got, want, sizeof got)) match = j;
            }
            if (match == -2) {
                std::fprintf(stderr, "video frame %ld: not a whole frame from %ld on (torn?)\n",
                             b.video.frames_captured, last_match);
                if (last_match >= 0) ref_frame(b.feeder.shown[last_match], want);
                check_picture(pic, last_match >= 0 ? want : black, "free-running");
                return false;
            }
            if (match != last_match) distinct++;
            last_match = match;
            checked++;
            return true;
        };
        while (checked < free_frames) {
            if (k < frames.size()) {
                bool flip = PF8G_CMD_OP(words[i]) == PF8G_OP_FLIP && PF8G_CMD_COUNT(words[i]) == 0 &&
                            i + 1 == frames[k].second;
                if (flip && flip_line >= 0) {
                    // Let the frame's drawing finish, then wait for the line.
                    while (!b.top.idle || !b.video.synced || b.video.y != flip_line) b.tick();
                }
                if (flip) b.flip_copying = true;
                b.push(words[i]);
                if (++i == frames[k].second && ++k < frames.size()) i = frames[k].first;
            } else {
                b.tick();
            }
            if (b.video.timing_errors) return 1;
            while (!b.video.done.empty()) {
                if (!check_captured(b.video.done.front())) return 1;
                b.video.done.pop_front();
            }
        }
        std::printf("%ld video frames checked: %ld different frames shown, the last frame %ld; "
                    "%ld FLIPs finished mid-picture\n",
                    checked, distinct, last_match, b.flips_mid_picture);
        if (flip_line >= 0) std::printf("%ld pictures ended while FLIP was copying\n", b.ends_mid_copy);
        // A copy lasts about 11 lines: only a FLIP held to within that of
        // line 680 can cross the end of the picture.
        bool aimed = flip_line >= PIC_Y0 + PIC - 12 && flip_line < PIC_Y0 + PIC;
        if (aimed && b.ends_mid_copy == 0) {
            std::fprintf(stderr, "no picture ended while FLIP was copying: the test proves nothing\n");
            return 1;
        }
        // With -L the bench sends one frame per video frame, so nearly every
        // picture should show a new one: a copy crossing the end of the
        // picture must delay the swap, not skip it.
        if (flip_line >= 0 && distinct < checked / 2) {
            std::fprintf(stderr, "only %ld different frames in %ld pictures: finished frames were not shown\n",
                         distinct, checked);
            return 1;
        }
        if (flip_line < 0 && b.flips_mid_picture == 0) {
            std::fprintf(stderr, "no FLIP finished while the picture was being read: the test proves nothing\n");
            return 1;
        }
    }
    if (b.video.timing_errors) return 1;
    std::printf("%ld GPU cycles, %ld pixel clocks simulated; video frames counted %u\n", b.cycles, b.pclk_cycles,
                b.top.frames);
    return 0;
}
