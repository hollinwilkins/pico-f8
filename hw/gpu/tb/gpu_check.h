// Checking the hardware GPU against the C reference model: shared by the
// GPU's own test bench (gpu_tb.cpp) and the console's (console_tb.cpp).
//
// Both benches give every command word the GPU takes to a RefFeeder too, and
// compare the two at chosen moments through a GpuView: a look at the GPU's
// memories and outputs that does not depend on where the GPU sits in the
// design.
#ifndef GPU_CHECK_H
#define GPU_CHECK_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <string>

extern "C" {
#include "pf8ref.h"
}

namespace gpu_check {

constexpr int kFramePixels = PF8G_SCREEN_W * PF8G_SCREEN_H;

// What the bench can see of the hardware GPU.
struct GpuView {
    std::function<uint8_t(int)> vram;     // byte of VRAM
    std::function<uint8_t(int)> display;  // byte of the display buffer
    uint64_t pal = 0;                     // display palette, 4 bits per colour
    uint32_t flips = 0, errors = 0;
};

// A displayed frame: 128 x 128 colour indices with the palette applied.
inline void hw_frame(const GpuView &v, uint8_t out[kFramePixels])
{
    for (int i = 0; i < kFramePixels / 2; i++) {
        uint8_t b = v.display(i);
        out[2 * i] = (v.pal >> (4 * (b & 0x0F))) & 0x0F;
        out[2 * i + 1] = (v.pal >> (4 * (b >> 4))) & 0x0F;
    }
}

// Gives words to the reference model in the order the GPU took them.
//
// The model runs a command the moment its last word arrives, and its
// read-back queue drops words once full; the GPU instead waits for room. So
// a VRAM_READ (and everything after it) waits here until the model's queue
// is empty, which makes the model wait the way the GPU does. One read is at
// most 1 024 words (PF8G_VRAM_READ_MAX), so it then always fits.
struct RefFeeder {
    pf8ref *ref = nullptr;
    std::deque<uint32_t> queue;
    unsigned args_left = 0;   // argument words of the command being given to the model

    // With keep_shown set, a copy of the model's display buffer and palette
    // is kept at each FLIP, for comparing with the hardware's when it gets
    // there (the CPU may by then have sent the model the next frame).
    struct Shown {
        uint8_t display[kFramePixels / 2];
        uint8_t pal[16];
    };
    bool keep_shown = false;
    std::deque<Shown> shown;

    // Read-back words checked so far, and the first mismatch.
    long rb_words = 0;
    std::string rb_error;

    void push(uint32_t w)
    {
        queue.push_back(w);
        feed();
    }

    void feed()
    {
        while (!queue.empty()) {
            uint32_t w = queue.front();
            if (args_left == 0) {  // w is a header
                if (PF8G_CMD_OP(w) == PF8G_OP_VRAM_READ && ref->rb_count) return;
                args_left = PF8G_CMD_COUNT(w);
            } else {
                args_left--;
            }
            uint32_t flips = ref->flips;
            pf8ref_write(ref, w);
            queue.pop_front();
            if (keep_shown && ref->flips != flips) {
                shown.emplace_back();
                std::memcpy(shown.back().display, ref->display, sizeof ref->display);
                std::memcpy(shown.back().pal, ref->display_pal, sizeof ref->display_pal);
            }
        }
    }

    // A read-back word the CPU (or bench) took from the hardware.
    void check_read(uint32_t hw)
    {
        uint32_t want;
        char msg[96];
        feed();
        if (!pf8ref_read(ref, &want)) {
            std::snprintf(msg, sizeof msg, "read-back word %ld: hw 0x%08x, ref has none", rb_words, (unsigned)hw);
            if (rb_error.empty()) rb_error = msg;
        } else if (hw != want) {
            std::snprintf(msg, sizeof msg, "read-back word %ld: hw 0x%08x ref 0x%08x", rb_words, (unsigned)hw,
                          (unsigned)want);
            if (rb_error.empty()) rb_error = msg;
        }
        rb_words++;
    }
};

inline bool write_file(const char *path, const void *data, size_t n)
{
    FILE *f = std::fopen(path, "wb");
    bool ok = f && std::fwrite(data, 1, n, f) == n;
    if (f) std::fclose(f);
    if (!ok) std::fprintf(stderr, "could not write %s\n", path);
    return ok;
}

// Compare everything, with the GPU idle and every word given to the model.
// Prints the first few differences; on a mismatch, writes the two displayed
// frames to <out_prefix>.hw.frames and .ref.frames if out_prefix is set.
inline bool compare_all(const GpuView &v, RefFeeder &f, const char *when, const char *out_prefix)
{
    const pf8ref &ref = *f.ref;
    int bad = 0;
    auto report = [&](const char *what, long addr, unsigned hw, unsigned want) {
        if (bad++ < 8)
            std::fprintf(stderr, "%s: %s[0x%04lx] hw 0x%02x ref 0x%02x\n", when, what, addr, hw, want);
    };
    for (int a = 0; a < PF8G_VRAM_SIZE; a++)
        if (v.vram(a) != ref.vram[a]) report("vram", a, v.vram(a), ref.vram[a]);
    for (int a = 0; a < (int)sizeof ref.display; a++)
        if (v.display(a) != ref.display[a]) report("display", a, v.display(a), ref.display[a]);
    for (int i = 0; i < 16; i++) {
        unsigned hw = (v.pal >> (4 * i)) & 0x0F;
        if (hw != ref.display_pal[i]) report("display palette", i, hw, ref.display_pal[i]);
    }
    if (v.errors != ref.errors) report("errors", 0, v.errors, ref.errors);
    if (v.flips != ref.flips) report("flips", 0, v.flips, ref.flips);
    if (!f.rb_error.empty()) {
        std::fprintf(stderr, "%s: %s\n", when, f.rb_error.c_str());
        bad++;
    }
    if (!f.queue.empty()) {
        std::fprintf(stderr, "%s: %zu words never reached the reference model: a VRAM_READ is waiting for "
                     "the model's read-back queue to empty\n", when, f.queue.size());
        bad++;
    }
    if (ref.rb_count) {
        std::fprintf(stderr, "%s: the reference model has %u read-back words the GPU never sent\n", when,
                     ref.rb_count);
        bad++;
    }
    if (bad > 8) std::fprintf(stderr, "%s: %d differences in all\n", when, bad);

    if (bad && out_prefix) {
        static uint8_t hw[kFramePixels], want[kFramePixels];
        hw_frame(v, hw);
        pf8ref_frame(&ref, want);
        std::string p(out_prefix);
        write_file((p + ".hw.frames").c_str(), hw, sizeof hw);
        write_file((p + ".ref.frames").c_str(), want, sizeof want);
    }
    return bad == 0;
}

// Compare the frame the hardware has just finished (its flips count just
// went up) with the model's copy from the same FLIP.
inline bool compare_shown(const GpuView &v, RefFeeder &f, const char *when)
{
    if (f.shown.empty()) {
        std::fprintf(stderr, "%s: the GPU finished a frame the reference model has not\n", when);
        return false;
    }
    const RefFeeder::Shown &s = f.shown.front();
    int bad = 0;
    for (int a = 0; a < kFramePixels / 2; a++)
        if (v.display(a) != s.display[a] && bad++ < 8)
            std::fprintf(stderr, "%s: display[0x%04x] hw 0x%02x ref 0x%02x\n", when, a, v.display(a), s.display[a]);
    for (int i = 0; i < 16; i++) {
        unsigned hw = (v.pal >> (4 * i)) & 0x0F;
        if (hw != s.pal[i] && bad++ < 8)
            std::fprintf(stderr, "%s: display palette[%d] hw %u ref %u\n", when, i, hw, s.pal[i]);
    }
    f.shown.pop_front();
    return bad == 0;
}

}  // namespace gpu_check

#endif
