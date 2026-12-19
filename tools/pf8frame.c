// pf8frame: works with frame files.
//
// A frame file is a sequence of frames, each 128 x 128 bytes: one colour
// index (0-15) per pixel, row by row. The desktop runtime writes them, and
// later the simulators will too, so frames from any source compare directly.
//
//   pf8frame png <frames> <n> <out.png> [scale]   frame n as a PNG
//   pf8frame hashes <frames> <out.txt>             one hash per frame
//   pf8frame check <frames> <hashes.txt> [png]     compare with stored hashes;
//                                                  writes the first bad frame
//   pf8frame compare <a> <b> [png]                 compare two frame files
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "png_util.h"

#define FRAME_BYTES (128 * 128)

static uint8_t *load(const char *path, long *frames)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size % FRAME_BYTES) {
        fprintf(stderr, "%s: size %ld is not a whole number of frames\n", path, size);
        fclose(f);
        return NULL;
    }
    uint8_t *data = malloc(size ? (size_t)size : 1);
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "%s: read error\n", path);
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *frames = size / FRAME_BYTES;
    return data;
}

// 64-bit FNV-1a.
static uint64_t hash(const uint8_t *p)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < FRAME_BYTES; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

static int cmd_png(const char *path, long n, const char *out, int scale)
{
    long frames;
    uint8_t *data = load(path, &frames);
    if (!data) return 1;
    if (n < 0 || n >= frames) {
        fprintf(stderr, "%s has %ld frames\n", path, frames);
        free(data);
        return 1;
    }
    int ok = png_write_indexed(out, data + n * FRAME_BYTES, 128, 128, scale);
    free(data);
    return ok ? 0 : 1;
}

static int cmd_hashes(const char *path, const char *out)
{
    long frames;
    uint8_t *data = load(path, &frames);
    if (!data) return 1;
    FILE *f = fopen(out, "w");
    if (!f) {
        free(data);
        return 1;
    }
    for (long i = 0; i < frames; i++) fprintf(f, "%ld %016" PRIx64 "\n", i, hash(data + i * FRAME_BYTES));
    fclose(f);
    free(data);
    printf("%ld frames\n", frames);
    return 0;
}

static int cmd_check(const char *path, const char *hashes, const char *png)
{
    long frames;
    uint8_t *data = load(path, &frames);
    if (!data) return 1;
    FILE *f = fopen(hashes, "r");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", hashes);
        free(data);
        return 1;
    }
    long n, expected_frames = 0;
    uint64_t want;
    int bad = 0;
    while (fscanf(f, "%ld %" SCNx64, &n, &want) == 2) {
        expected_frames++;
        if (n >= frames) {
            fprintf(stderr, "frame %ld missing (only %ld frames)\n", n, frames);
            bad = 1;
            break;
        }
        uint64_t got = hash(data + n * FRAME_BYTES);
        if (got != want) {
            fprintf(stderr, "frame %ld differs: hash %016" PRIx64 ", expected %016" PRIx64 "\n", n, got, want);
            if (png && png_write_indexed(png, data + n * FRAME_BYTES, 128, 128, 4))
                fprintf(stderr, "wrote it to %s\n", png);
            bad = 1;
            break;
        }
    }
    fclose(f);
    if (!bad && expected_frames != frames) {
        fprintf(stderr, "%ld frames, expected %ld\n", frames, expected_frames);
        bad = 1;
    }
    if (!bad) printf("%ld frames match\n", frames);
    free(data);
    return bad;
}

static int cmd_compare(const char *a_path, const char *b_path, const char *png)
{
    long na, nb;
    uint8_t *a = load(a_path, &na), *b = load(b_path, &nb);
    int bad = 0;
    if (!a || !b) {
        bad = 1;
    } else if (na != nb) {
        fprintf(stderr, "%s has %ld frames, %s has %ld\n", a_path, na, b_path, nb);
        bad = 1;
    } else {
        for (long i = 0; i < na && !bad; i++) {
            const uint8_t *fa = a + i * FRAME_BYTES, *fb = b + i * FRAME_BYTES;
            for (int p = 0; p < FRAME_BYTES; p++) {
                if (fa[p] != fb[p]) {
                    fprintf(stderr, "frame %ld differs first at (%d, %d): %d vs %d\n",
                            i, p % 128, p / 128, fa[p], fb[p]);
                    if (png) png_write_indexed(png, fb, 128, 128, 4);
                    bad = 1;
                    break;
                }
            }
        }
        if (!bad) printf("%ld frames match\n", na);
    }
    free(a);
    free(b);
    return bad;
}

int main(int argc, char **argv)
{
    if ((argc == 5 || argc == 6) && !strcmp(argv[1], "png"))
        return cmd_png(argv[2], atol(argv[3]), argv[4], argc == 6 ? atoi(argv[5]) : 4);
    if (argc == 4 && !strcmp(argv[1], "hashes")) return cmd_hashes(argv[2], argv[3]);
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "check"))
        return cmd_check(argv[2], argv[3], argc == 5 ? argv[4] : NULL);
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "compare"))
        return cmd_compare(argv[2], argv[3], argc == 5 ? argv[4] : NULL);
    fprintf(stderr,
            "usage: pf8frame png <frames> <n> <out.png> [scale]\n"
            "       pf8frame hashes <frames> <out.txt>\n"
            "       pf8frame check <frames> <hashes.txt> [bad.png]\n"
            "       pf8frame compare <a> <b> [bad.png]\n");
    return 2;
}
