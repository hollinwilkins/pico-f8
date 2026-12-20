// The .pf8 cart format, version 1 (docs/planning/milestone3.md, section 4.7;
// docs/console-hardware.md, "Carts").
//
// A cart is one file holding a game: its RISC-V code and its assets. Every
// program that reads or writes carts uses this header and pf8cart.c: the
// cart tool (tools/pf8cart), the desktop runtime, the console's test bench
// (its loader), the SDK on the console, and later the PS. pf8cart.c needs no
// C library, so it also builds for the console.
//
// Layout, all numbers little-endian:
//
//   header, 32 bytes
//     0   magic        "PF8\0"
//     4   version      u16    1
//     6   flags        u16    0 (reserved)
//     8   entry        u32    the core's start address
//     12  section_cnt  u32
//     16  crc32        u32    CRC-32 (as zlib) of every byte after the header
//     20  total_size   u32    the whole file, header included
//     24  reserved     8 bytes of zero
//   section table: section_cnt entries of 16 bytes
//     type u32, load_addr u32, size u32, offset u32
//   section data, each section starting on a 4-byte boundary
//
// A BSS section has no data: its offset is 0 and its size is the number of
// bytes to clear at load_addr.
#ifndef PF8CART_H
#define PF8CART_H

#include <stddef.h>
#include <stdint.h>

#define PF8CART_VERSION 1u
#define PF8CART_HEADER_SIZE 32u
#define PF8CART_ENTRY_SIZE 16u
#define PF8CART_MAX_SIZE (128u * 1024u)     // the console's cart buffer
#define PF8CART_RAM_SIZE (128u * 1024u)     // the console's program RAM

enum pf8cart_type {
    PF8CART_CODE = 1,    // flat RV32 image (.text, .rodata, .data), loaded at load_addr
    PF8CART_BSS = 2,     // size only: bytes to clear at load_addr
    PF8CART_GFX = 3,     // sprite sheet, 8 KB
    PF8CART_MAP = 4,     // map cells, 128 a row
    PF8CART_FLAGS = 5,   // 256 sprite flags
    PF8CART_FONT = 6,    // custom font (later)
    PF8CART_MUSIC = 7,   // sound (M6)
    PF8CART_SFX = 8,     // sound (M6)
    PF8CART_EXTRA = 9,   // data for a PICO-8-style address (later)
    PF8CART_META = 15,   // title text
};

typedef struct pf8cart_section {
    uint32_t type, load_addr, size, offset;
} pf8cart_section;

// A little-endian u32 at p.
uint32_t pf8cart_u32(const uint8_t *p);

// CRC-32 as zlib computes it (polynomial 0xEDB88320).
uint32_t pf8cart_crc32(const uint8_t *p, size_t n);

// Checks a cart of n bytes: magic, version, total size, checksum, the size
// limit, and that every section lies inside the file and starts on a
// 4-byte boundary. Returns NULL if it is good, otherwise what is wrong.
const char *pf8cart_check(const uint8_t *cart, size_t n);

// pf8cart_check, plus what the console's loader needs: exactly one CODE
// section, at most one BSS, both inside program RAM, and the entry point
// inside CODE. A cart without code (the desktop's) passes pf8cart_check but
// not this.
const char *pf8cart_check_loadable(const uint8_t *cart, size_t n);

// The cart's entry point and section count, and section i. The cart must
// have passed pf8cart_check.
uint32_t pf8cart_entry(const uint8_t *cart);
uint32_t pf8cart_section_count(const uint8_t *cart);
pf8cart_section pf8cart_section_at(const uint8_t *cart, uint32_t i);

// The data of the first section of a type, and its size; NULL if there is
// none. The cart must have passed pf8cart_check.
const uint8_t *pf8cart_find(const uint8_t *cart, uint32_t type, uint32_t *size);

// Writing a cart. Sections are given with their data (NULL for BSS); the
// offsets are worked out here. Writes into out (cap bytes) and returns the
// cart's size, or 0 if it does not fit in cap.
typedef struct pf8cart_input {
    uint32_t type, load_addr, size;
    const uint8_t *data;
} pf8cart_input;
size_t pf8cart_write(uint8_t *out, size_t cap, uint32_t entry, const pf8cart_input *sections, uint32_t count);

#endif
