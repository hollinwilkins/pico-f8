// The desktop runtime: owns main(), runs the game against the C reference
// model of the GPU, shows the frames in a window and records runs.
//
//   <game> [options]
//     --headless             no window; needs --replay or --frames
//     --frames N             stop after N frames
//     --replay FILE          take buttons from an input log, not the keyboard
//     --seed N               random seed (default 1; a replay uses the log's)
//     --record-input FILE    save the buttons pressed (input log)
//     --record-trace FILE    save every GPU command word (command trace)
//     --record-frames FILE   save every frame (frame file, see tools/pf8frame)
//     --scale N              window size in 128-pixel steps (default 5)
//     --cart FILE            the game's .pf8 cart, for its sprites, map and
//                            flags (default: the program's own path with
//                            .pf8 added, e.g. build-debug/game/hedgehog.pf8)
//
// File formats: docs/planning/milestone1.md, section 4.4.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pf8_port.h"
#include "pf8cart.h"
#include "pf8ref.h"
#ifdef PF8_WINDOW
#include "window.h"
#endif

#define INPUT_MAGIC "PF8I"
#define INPUT_VERSION 1

static pf8ref gpu;
static FILE *trace_file;
static int buttons_now;  // player 0's buttons for the frame being run
static uint8_t *cart;     // the game's .pf8 cart, read at start-up
static pf8_assets assets;

// ---- the SDK's port, on the desktop ---------------------------------------

void pf8_port_gpu_write(uint32_t word)
{
    if (trace_file) {
        uint8_t b[4] = {(uint8_t)word, (uint8_t)(word >> 8), (uint8_t)(word >> 16), (uint8_t)(word >> 24)};
        fwrite(b, 1, 4, trace_file);
    }
    pf8ref_write(&gpu, word);
}

uint32_t pf8_port_gpu_read(void)
{
    uint32_t word = 0;
    if (!pf8ref_read(&gpu, &word)) fprintf(stderr, "runtime: read-back port empty\n");
    return word;
}

int pf8_port_buttons(int player) { return player == 0 ? buttons_now : 0; }

void pf8_port_print(const char *s) { printf("%s\n", s); }

const pf8_assets *pf8_port_assets(void) { return cart ? &assets : NULL; }

// Reads and checks the cart; its assets are what pf8_port_assets returns.
// A desktop cart needs no code section: the game's code is this program.
static bool load_cart(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "runtime: cannot open the cart %s (give another with --cart)\n", path);
        return false;
    }
    static uint8_t buf[PF8CART_MAX_SIZE + 1];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    const char *err = n > PF8CART_MAX_SIZE ? "bigger than the cart buffer (128 KB)" : pf8cart_check(buf, n);
    if (err) {
        fprintf(stderr, "runtime: %s: %s\n", path, err);
        return false;
    }
    cart = buf;
    pf8__assets_from_cart(cart, &assets);
    return true;
}

// ---- input logs ----------------------------------------------------------

static void write_u32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}

static bool read_u32(FILE *f, uint32_t *v)
{
    uint8_t b[4];
    if (fread(b, 1, 4, f) != 4) return false;
    *v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    return true;
}

// Header: "PF8I", u32 version, u32 seed. Then one byte per frame.
static FILE *open_input_log(const char *path, unsigned *seed)
{
    FILE *f = fopen(path, "rb");
    char magic[4];
    uint32_t version, s;
    if (!f || fread(magic, 1, 4, f) != 4 || memcmp(magic, INPUT_MAGIC, 4) ||
        !read_u32(f, &version) || version != INPUT_VERSION || !read_u32(f, &s)) {
        fprintf(stderr, "runtime: %s is not an input log\n", path);
        if (f) fclose(f);
        return NULL;
    }
    *seed = s;
    return f;
}

static FILE *create_input_log(const char *path, unsigned seed)
{
    FILE *f = fopen(path, "wb");
    if (!f) return NULL;
    fwrite(INPUT_MAGIC, 1, 4, f);
    write_u32(f, INPUT_VERSION);
    write_u32(f, seed);
    return f;
}

// ---- main loop -------------------------------------------------------------

typedef struct options {
    bool headless;
    long frames;  // -1: no limit
    const char *replay, *record_input, *record_trace, *record_frames, *cart;
    unsigned seed;
    int scale;
} options;

static int usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [--headless] [--frames N] [--replay FILE] [--seed N]\n"
            "       [--record-input FILE] [--record-trace FILE] [--record-frames FILE] [--scale N]\n"
            "       [--cart FILE]\n",
            prog);
    return 2;
}

static bool parse(int argc, char **argv, options *o)
{
    *o = (options){.frames = -1, .seed = 1, .scale = 5};
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--headless")) { o->headless = true; continue; }
        if (!v) return false;
        if (!strcmp(a, "--frames")) o->frames = atol(v);
        else if (!strcmp(a, "--replay")) o->replay = v;
        else if (!strcmp(a, "--seed")) o->seed = (unsigned)strtoul(v, NULL, 0);
        else if (!strcmp(a, "--record-input")) o->record_input = v;
        else if (!strcmp(a, "--record-trace")) o->record_trace = v;
        else if (!strcmp(a, "--record-frames")) o->record_frames = v;
        else if (!strcmp(a, "--scale")) o->scale = atoi(v);
        else if (!strcmp(a, "--cart")) o->cart = v;
        else return false;
        i++;
    }
#ifndef PF8_WINDOW
    o->headless = true;
#endif
    return !(o->headless && !o->replay && o->frames < 0);
}

int main(int argc, char **argv)
{
    options o;
    if (!parse(argc, argv, &o)) return usage(argv[0]);

    static char default_cart[4096];
    if (!o.cart) {
        snprintf(default_cart, sizeof default_cart, "%s.pf8", argv[0]);
        o.cart = default_cart;
    }
    if (!load_cart(o.cart)) return 1;

    FILE *replay = NULL, *input_out = NULL, *frames_out = NULL;
    if (o.replay && !(replay = open_input_log(o.replay, &o.seed))) return 1;
    if (o.record_input && !(input_out = create_input_log(o.record_input, o.seed))) {
        fprintf(stderr, "runtime: cannot write %s\n", o.record_input);
        return 1;
    }
    if (o.record_trace && !(trace_file = fopen(o.record_trace, "wb"))) {
        fprintf(stderr, "runtime: cannot write %s\n", o.record_trace);
        return 1;
    }
    if (o.record_frames && !(frames_out = fopen(o.record_frames, "wb"))) {
        fprintf(stderr, "runtime: cannot write %s\n", o.record_frames);
        return 1;
    }

#ifdef PF8_WINDOW
    if (!o.headless && !pf8w_open("pico-f8", o.scale > 0 ? o.scale : 5)) return 1;
#endif

    pf8ref_init(&gpu);
    pf8__startup(o.seed);

    static uint8_t frame[128 * 128];
    long done = 0;
#ifdef PF8_WINDOW
    double next = o.headless ? 0.0 : pf8w_time();  // when the next game frame is due
#endif
    for (;;) {
        if (o.frames >= 0 && done >= o.frames) break;
#ifdef PF8_WINDOW
        if (!o.headless) {
            if (!pf8w_poll()) break;
            // Run game frames at 60 per second; show the newest one.
            if (pf8w_time() < next) {
                pf8w_show(frame);
                continue;
            }
            next += 1.0 / 60.0;
            if (pf8w_time() - next > 0.25) next = pf8w_time();  // fell far behind
        }
#endif
        if (replay) {
            int c = fgetc(replay);
            if (c == EOF) break;
            buttons_now = c & 0x3F;
        } else {
#ifdef PF8_WINDOW
            buttons_now = o.headless ? 0 : pf8w_buttons();
#else
            buttons_now = 0;
#endif
        }
        if (input_out) fputc(buttons_now, input_out);

        pf8__frame();
        pf8ref_frame(&gpu, frame);
        if (frames_out) fwrite(frame, 1, sizeof frame, frames_out);
        done++;
    }

#ifdef PF8_WINDOW
    if (!o.headless) pf8w_close();
#endif
    if (replay) fclose(replay);
    if (input_out) fclose(input_out);
    if (trace_file) fclose(trace_file);
    if (frames_out) fclose(frames_out);
    if (gpu.errors) {
        fprintf(stderr, "runtime: the GPU saw %u malformed commands\n", gpu.errors);
        return 1;
    }
    return 0;
}
