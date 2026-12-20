// Reading, checking and writing .pf8 carts (the format is in pf8cart.h).
// No C library: this also builds for the console.
#include "pf8cart.h"

uint32_t pf8cart_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_u32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

// CRC-32 (zlib's), four bits at a time: crc4[i] is what shifting the four
// bits i out of the CRC does to it. A 16-entry table keeps the code small and
// is about four times faster than going bit by bit, which matters on the
// console's core, where checking a 128 KB cart bit by bit takes millions of
// cycles.
static const uint32_t crc4[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};

uint32_t pf8cart_crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        crc = (crc >> 4) ^ crc4[crc & 15];
        crc = (crc >> 4) ^ crc4[crc & 15];
    }
    return ~crc;
}

uint32_t pf8cart_entry(const uint8_t *cart) { return pf8cart_u32(cart + 8); }

uint32_t pf8cart_section_count(const uint8_t *cart) { return pf8cart_u32(cart + 12); }

pf8cart_section pf8cart_section_at(const uint8_t *cart, uint32_t i)
{
    const uint8_t *e = cart + PF8CART_HEADER_SIZE + PF8CART_ENTRY_SIZE * i;
    pf8cart_section s = {pf8cart_u32(e), pf8cart_u32(e + 4), pf8cart_u32(e + 8), pf8cart_u32(e + 12)};
    return s;
}

const char *pf8cart_check(const uint8_t *cart, size_t n)
{
    if (n < PF8CART_HEADER_SIZE) return "too short for a header";
    if (cart[0] != 'P' || cart[1] != 'F' || cart[2] != '8' || cart[3] != 0) return "not a .pf8 cart (bad magic)";
    if ((cart[4] | cart[5] << 8) != PF8CART_VERSION) return "unknown version";
    if (pf8cart_u32(cart + 20) != n) return "total size does not match the file";
    if (n > PF8CART_MAX_SIZE) return "bigger than the cart buffer (128 KB)";
    if (pf8cart_crc32(cart + PF8CART_HEADER_SIZE, n - PF8CART_HEADER_SIZE) != pf8cart_u32(cart + 16))
        return "bad checksum";
    uint32_t count = pf8cart_section_count(cart);
    if (count > (n - PF8CART_HEADER_SIZE) / PF8CART_ENTRY_SIZE) return "section table runs past the end";
    for (uint32_t i = 0; i < count; i++) {
        pf8cart_section s = pf8cart_section_at(cart, i);
        if (s.type == PF8CART_BSS) {
            if (s.offset != 0) return "a BSS section has data";
            continue;
        }
        if (s.offset % 4) return "a section does not start on a 4-byte boundary";
        if (s.offset > n || s.size > n - s.offset) return "a section runs past the end";
    }
    return 0;
}

const char *pf8cart_check_loadable(const uint8_t *cart, size_t n)
{
    const char *err = pf8cart_check(cart, n);
    if (err) return err;
    uint32_t count = pf8cart_section_count(cart), codes = 0, bsss = 0;
    pf8cart_section code = {0, 0, 0, 0};
    for (uint32_t i = 0; i < count; i++) {
        pf8cart_section s = pf8cart_section_at(cart, i);
        if (s.type != PF8CART_CODE && s.type != PF8CART_BSS) continue;
        if (s.load_addr > PF8CART_RAM_SIZE || s.size > PF8CART_RAM_SIZE - s.load_addr)
            return s.type == PF8CART_CODE ? "code does not fit in program RAM" : "BSS does not fit in program RAM";
        if (s.load_addr % 4) return "code or BSS not on a 4-byte boundary";
        if (s.type == PF8CART_BSS) {
            bsss++;
            continue;
        }
        codes++;
        code = s;
    }
    if (codes == 0) return "no code section";
    if (codes > 1) return "more than one code section";
    if (bsss > 1) return "more than one BSS section";
    uint32_t entry = pf8cart_entry(cart);
    if (entry < code.load_addr || entry - code.load_addr >= code.size) return "the entry point is outside the code";
    return 0;
}

const uint8_t *pf8cart_find(const uint8_t *cart, uint32_t type, uint32_t *size)
{
    uint32_t count = pf8cart_section_count(cart);
    for (uint32_t i = 0; i < count; i++) {
        pf8cart_section s = pf8cart_section_at(cart, i);
        if (s.type == type && type != PF8CART_BSS) {
            if (size) *size = s.size;
            return cart + s.offset;
        }
    }
    return 0;
}

size_t pf8cart_write(uint8_t *out, size_t cap, uint32_t entry, const pf8cart_input *sections, uint32_t count)
{
    size_t table = PF8CART_HEADER_SIZE + (size_t)PF8CART_ENTRY_SIZE * count, end = table;
    for (uint32_t i = 0; i < count; i++)
        if (sections[i].type != PF8CART_BSS) end = ((end + 3) & ~(size_t)3) + sections[i].size;
    end = (end + 3) & ~(size_t)3;
    if (end > cap) return 0;
    for (size_t i = 0; i < end; i++) out[i] = 0;

    out[0] = 'P', out[1] = 'F', out[2] = '8', out[3] = 0;
    out[4] = (uint8_t)PF8CART_VERSION, out[5] = 0;
    put_u32(out + 8, entry);
    put_u32(out + 12, count);
    put_u32(out + 20, (uint32_t)end);
    size_t at = table;
    for (uint32_t i = 0; i < count; i++) {
        const pf8cart_input *s = &sections[i];
        uint8_t *e = out + PF8CART_HEADER_SIZE + PF8CART_ENTRY_SIZE * i;
        put_u32(e, s->type);
        put_u32(e + 4, s->load_addr);
        put_u32(e + 8, s->size);
        if (s->type == PF8CART_BSS) continue;   // offset stays 0
        at = (at + 3) & ~(size_t)3;
        put_u32(e + 12, (uint32_t)at);
        for (uint32_t b = 0; b < s->size; b++) out[at + b] = s->data[b];
        at += s->size;
    }
    put_u32(out + 16, pf8cart_crc32(out + PF8CART_HEADER_SIZE, end - PF8CART_HEADER_SIZE));
    return end;
}
