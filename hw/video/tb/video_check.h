// Checking scanout's 720p output: shared by the video path's bench
// (video_tb.cpp) and the board's (hw/board/tb/board_tb.cpp).
#ifndef VIDEO_CHECK_H
#define VIDEO_CHECK_H

#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

extern "C" {
#include "pf8_palette.h"
}

namespace video_check {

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
inline bool picture_to_frame(const std::vector<uint32_t> &pic, uint8_t out[kFramePixels])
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

}  // namespace video_check

#endif
