// pf8cart: builds and inspects .pf8 carts (sdk/include/pf8cart.h).
//
//   pf8cart build <out.pf8> [--elf game.elf] [--gfx f] [--map f] [--flags f]
//                 [--title text] [--section type f]...
//       A cart from the game's RISC-V ELF (its CODE and BSS sections) and
//       raw asset files (tools/pf8asset assets). Without --elf the cart has
//       assets only: the desktop build's cart. --section adds any file as a
//       section of the given type number.
//
//   pf8cart info <cart.pf8> [--console]
//       Prints the header and sections, and checks the cart; with --console,
//       also what the console's loader needs (code that fits in RAM). Exits
//       1 if the cart would be refused.
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pf8cart.h"

#define MAX_SECTIONS 32

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "pf8cart: cannot open %s\n", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(len > 0 ? (size_t)len : 1);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        fprintf(stderr, "pf8cart: cannot read %s\n", path);
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *n = (size_t)len;
    return buf;
}

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

// The loadable parts of a 32-bit little-endian RISC-V ELF file: one flat
// image from the lowest address to the end of the file data (CODE), and the
// zeroed memory after it (BSS). The same bytes objcopy -O binary gives.
typedef struct elf_image {
    uint32_t entry, load_addr, bss_addr, bss_size;
    uint8_t *code;
    uint32_t code_size;
} elf_image;

static bool read_elf(const char *path, elf_image *img)
{
    size_t n;
    uint8_t *f = read_file(path, &n);
    if (!f) return false;
    bool ok = n >= 52 && !memcmp(f, "\x7f" "ELF", 4) && f[4] == 1 && f[5] == 1 && u16(f + 18) == 243;
    if (!ok) {
        fprintf(stderr, "pf8cart: %s is not a 32-bit little-endian RISC-V ELF file\n", path);
        free(f);
        return false;
    }
    uint32_t phoff = pf8cart_u32(f + 28), phsize = u16(f + 42), phnum = u16(f + 44);
    uint32_t lo = UINT32_MAX, file_end = 0, mem_end = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i < phnum; i++) {
            const uint8_t *ph = f + phoff + i * phsize;
            if ((size_t)(ph - f) + 32 > n) { ok = false; break; }
            uint32_t type = pf8cart_u32(ph), off = pf8cart_u32(ph + 4), addr = pf8cart_u32(ph + 8);
            uint32_t filesz = pf8cart_u32(ph + 16), memsz = pf8cart_u32(ph + 20);
            if (type != 1 || memsz == 0) continue;   // PT_LOAD only
            if (pass == 0) {
                if (addr < lo) lo = addr;
                if (filesz && addr + filesz > file_end) file_end = addr + filesz;
                if (addr + memsz > mem_end) mem_end = addr + memsz;
            } else if (filesz) {
                if ((size_t)off + filesz > n) { ok = false; break; }
                memcpy(img->code + (addr - lo), f + off, filesz);
            }
        }
        if (!ok || lo == UINT32_MAX) {
            fprintf(stderr, "pf8cart: %s has no loadable segments, or broken ones\n", path);
            free(f);
            return false;
        }
        if (pass == 0) {
            img->code_size = file_end - lo;
            img->code = calloc(img->code_size ? img->code_size : 1, 1);
        }
    }
    img->entry = pf8cart_u32(f + 24);
    img->load_addr = lo;
    img->bss_addr = (file_end + 3) & ~3u;
    img->bss_size = mem_end > img->bss_addr ? ((mem_end - img->bss_addr + 3) & ~3u) : 0;
    free(f);
    return true;
}

static int build(int argc, char **argv)
{
    const char *out = argv[0];
    pf8cart_input secs[MAX_SECTIONS];
    uint32_t count = 0, entry = 0;
    elf_image img = {0};
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 >= argc || count + 2 > MAX_SECTIONS) {
            fprintf(stderr, "pf8cart: %s needs a value, or too many sections\n", a);
            return 2;
        }
        const char *v = argv[++i];
        uint32_t type = 0;
        if (!strcmp(a, "--title")) {
            secs[count++] = (pf8cart_input){PF8CART_META, 0, (uint32_t)strlen(v), (const uint8_t *)v};
            continue;
        }
        if (!strcmp(a, "--elf")) {
            if (!read_elf(v, &img)) return 1;
            entry = img.entry;
            secs[count++] = (pf8cart_input){PF8CART_CODE, img.load_addr, img.code_size, img.code};
            if (img.bss_size) secs[count++] = (pf8cart_input){PF8CART_BSS, img.bss_addr, img.bss_size, NULL};
            continue;
        }
        if (!strcmp(a, "--gfx")) type = PF8CART_GFX;
        else if (!strcmp(a, "--map")) type = PF8CART_MAP;
        else if (!strcmp(a, "--flags")) type = PF8CART_FLAGS;
        else if (!strcmp(a, "--section") && i + 1 < argc) {
            type = (uint32_t)strtoul(v, NULL, 0);
            v = argv[++i];
        } else {
            fprintf(stderr, "pf8cart: unknown option %s\n", a);
            return 2;
        }
        size_t n;
        uint8_t *data = read_file(v, &n);
        if (!data) return 1;
        secs[count++] = (pf8cart_input){type, 0, (uint32_t)n, data};
    }
    static uint8_t cart[PF8CART_MAX_SIZE];
    size_t n = pf8cart_write(cart, sizeof cart, entry, secs, count);
    if (!n) {
        fprintf(stderr, "pf8cart: the cart would be bigger than 128 KB\n");
        return 1;
    }
    FILE *f = fopen(out, "wb");
    if (!f || fwrite(cart, 1, n, f) != n || fclose(f)) {
        fprintf(stderr, "pf8cart: cannot write %s\n", out);
        return 1;
    }
    return 0;
}

static const char *type_name(uint32_t t)
{
    static const char *names[] = {"?", "CODE", "BSS", "GFX", "MAP", "FLAGS", "FONT", "MUSIC", "SFX", "EXTRA"};
    if (t < sizeof names / sizeof names[0]) return names[t];
    return t == PF8CART_META ? "META" : "?";
}

static int info(const char *path, bool console)
{
    size_t n;
    uint8_t *cart = read_file(path, &n);
    if (!cart) return 1;
    const char *err = console ? pf8cart_check_loadable(cart, n) : pf8cart_check(cart, n);
    if (err) {
        printf("%s: refused: %s\n", path, err);
        free(cart);
        return 1;
    }
    printf("%s: %zu bytes, entry 0x%08x, %u sections\n", path, n, pf8cart_entry(cart), pf8cart_section_count(cart));
    for (uint32_t i = 0; i < pf8cart_section_count(cart); i++) {
        pf8cart_section s = pf8cart_section_at(cart, i);
        printf("  %-6s load 0x%08x  size %6u  offset %6u", type_name(s.type), s.load_addr, s.size, s.offset);
        if (s.type == PF8CART_META) printf("  \"%.*s\"", (int)s.size, (const char *)cart + s.offset);
        printf("\n");
    }
    free(cart);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "build")) return build(argc - 2, argv + 2);
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "info"))
        return info(argv[2], argc == 4 && !strcmp(argv[3], "--console"));
    fprintf(stderr,
            "usage: pf8cart build <out.pf8> [--elf game.elf] [--gfx f] [--map f] [--flags f]\n"
            "                     [--title text] [--section type f]...\n"
            "       pf8cart info <cart.pf8> [--console]\n");
    return 2;
}
