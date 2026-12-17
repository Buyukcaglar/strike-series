/* SPDX-License-Identifier: GPL-3.0-or-later
 * A register-level VGA: four planes of 64 KB behind the window at A0000h, the sequencer, the graphics controller, the
 * CRTC's addressing, the attribute controller and the palette, on virtual time.  From the author's Worms United 64bit
 * project (src/rt/vga.c). */
#include "pc.h"

static uint8_t g_plane[4][65536];
static uint8_t g_latch[4];
static uint8_t g_seq[8], g_seq_idx;
static uint8_t g_gc[16], g_gc_idx;
static uint8_t g_crtc[32], g_crtc_idx;
static uint8_t g_attr[32], g_attr_idx, g_attr_flip;
static uint8_t g_dac[256][3], g_dac_widx, g_dac_ridx, g_dac_comp, g_dac_rcomp, g_pel_mask = 0xFF;
static uint8_t g_misc = 0x63;
static int g_mode = 3;
static uint32_t g_start;                      /* the start address this frame shows */

/* ---- standard register sets (as the BIOS programs them) --------------------------------------------- */
typedef struct ModeRegs {
    uint8_t misc;
    uint8_t seq[5];
    uint8_t crtc[25];
    uint8_t gc[9];
    uint8_t attr[21];
} ModeRegs;

static const ModeRegs MODE13 = {
    0x63,
    {0x03, 0x01, 0x0F, 0x00, 0x0E},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x9C, 0x0E,
     0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
    {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00,
     0x0F, 0x00, 0x00}};

static const ModeRegs MODE12 = {
    0xE3,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xEA, 0x8C,
     0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
    {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x01, 0x00,
     0x0F, 0x00, 0x00}};

static const ModeRegs MODE0D = {
    0x63,
    {0x09, 0x09, 0x0F, 0x00, 0x06},
    {0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x9C, 0x8E,
     0x8F, 0x14, 0x00, 0x96, 0xB9, 0xE3, 0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
    {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x01, 0x00,
     0x0F, 0x00, 0x00}};

static const ModeRegs MODE03 = {
    0x67,
    {0x00, 0x00, 0x03, 0x00, 0x02},
    {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x9C, 0x8E,
     0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x0C, 0x00,
     0x0F, 0x08, 0x00}};

static void load_regs(const ModeRegs *m)
{
    memcpy(g_seq, m->seq, 5);
    memcpy(g_crtc, m->crtc, 25);
    memcpy(g_gc, m->gc, 9);
    memcpy(g_attr, m->attr, 21);
    g_misc = m->misc;
}

/* the default 256-colour DAC: the 16 EGA colours, 16 greys, then the 216-colour hue table (approximated) */
static void default_dac(void)
{
    static const uint8_t ega[16][3] = {{0, 0, 0},    {0, 0, 42},   {0, 42, 0},   {0, 42, 42},  {42, 0, 0},   {42, 0, 42},
                                       {42, 21, 0},  {42, 42, 42}, {21, 21, 21}, {21, 21, 63}, {21, 63, 21}, {21, 63, 63},
                                       {63, 21, 21}, {63, 21, 63}, {63, 63, 21}, {63, 63, 63}};
    int i;
    for (i = 0; i < 256; i++) {
        if (i < 16) {
            memcpy(g_dac[i], ega[i], 3);
        } else if (i < 32) {
            uint8_t v = (uint8_t)((i - 16) * 63 / 15);
            g_dac[i][0] = g_dac[i][1] = g_dac[i][2] = v;
        } else {
            g_dac[i][0] = (uint8_t)((i * 7) & 63);
            g_dac[i][1] = (uint8_t)((i * 13) & 63);
            g_dac[i][2] = (uint8_t)((i * 3) & 63);
        }
    }
}

void vga_init(void)
{
    memset(g_plane, 0, sizeof g_plane);
    load_regs(&MODE03);
    default_dac();
    g_mode = 3;
}

void vga_mode(int mode)
{
    int clear = !(mode & 0x80);
    mode &= 0x7F;
    switch (mode) {
    case 0x13:
        load_regs(&MODE13);
        break;
    case 0x12:
    case 0x11:
        load_regs(&MODE12);
        break;
    case 0x0D:
        load_regs(&MODE0D);
        break;
    default:
        load_regs(&MODE03);
        break;
    }
    g_mode = mode;
    if (clear) memset(g_plane, 0, sizeof g_plane);
    if (mode != 3) default_dac();
    pc_mem[0x449] = (uint8_t)mode;
    g_start = 0;
}

/* ---- CPU access --------------------------------------------------------------------------------------- */
static int map_offset(uint32_t a, uint32_t *off)
{
    uint32_t o = a - 0xA0000u;
    switch ((g_gc[6] >> 2) & 3) {
    case 0:
        *off = o & 0xFFFFu;
        return 1;
    case 1:
        if (o >= 0x10000u) return 0;
        *off = o;
        return 1;
    case 2:
        if (o < 0x10000u || o >= 0x18000u) return 0;
        *off = o - 0x10000u;
        return 1;
    default:
        if (o < 0x18000u) return 0;
        *off = o - 0x18000u;
        return 1;
    }
}

static uint8_t read8(uint32_t a)
{
    uint32_t off;
    int p;
    if (!map_offset(a, &off)) return 0xFF;
    if (g_seq[4] & 0x08) { /* chain 4 */
        p = (int)(off & 3u);
        off &= 0xFFFCu;
        return g_plane[p][off];
    }
    if (!(g_seq[4] & 0x04)) { /* odd/even */
        p = (int)(off & 1u) | (g_gc[4] & 2);
        return g_plane[p & 3][off & ~1u];
    }
    for (p = 0; p < 4; p++) g_latch[p] = g_plane[p][off];
    if (g_gc[5] & 0x08) { /* read mode 1: colour compare */
        uint8_t res = 0;
        int bit;
        for (bit = 0; bit < 8; bit++) {
            int match = 1;
            for (p = 0; p < 4; p++) {
                if (!(g_gc[7] & (1 << p))) continue;
                if ((((g_latch[p] >> bit) & 1) != ((g_gc[2] >> p) & 1))) match = 0;
            }
            if (match) res |= (uint8_t)(1 << bit);
        }
        return res;
    }
    return g_latch[g_gc[4] & 3];
}

static uint8_t mix(uint8_t v, uint8_t latch)
{
    switch ((g_gc[3] >> 3) & 3) {
    case 1:
        return v & latch;
    case 2:
        return v | latch;
    case 3:
        return v ^ latch;
    default:
        return v;
    }
}

static void write8(uint32_t a, uint8_t v)
{
    uint32_t off;
    int p;
    uint8_t mask = g_seq[2] & 0x0F;
    if (!map_offset(a, &off)) return;
    if (g_seq[4] & 0x08) { /* chain 4: the mode 13h fast path */
        p = (int)(off & 3u);
        if (mask & (1 << p)) {
            g_plane[p][off & 0xFFFCu] = v;
        }
        return;
    }
    if (!(g_seq[4] & 0x04)) { /* odd/even */
        p = (int)(off & 1u);
        if (mask & (1 << p)) g_plane[p][off & ~1u] = v;
        if (mask & (4 << p)) g_plane[p + 2][off & ~1u] = v;
        return;
    }
    {
        int wm = g_gc[5] & 3;
        uint8_t rot = g_gc[3] & 7, bitmask = g_gc[8];
        uint8_t val[4];
        if (rot) v = (uint8_t)((v >> rot) | (v << (8 - rot)));
        for (p = 0; p < 4; p++) {
            uint8_t d;
            switch (wm) {
            case 0:
                d = (g_gc[1] & (1 << p)) ? ((g_gc[0] & (1 << p)) ? 0xFF : 0x00) : v;
                d = mix(d, g_latch[p]);
                d = (uint8_t)((d & bitmask) | (g_latch[p] & ~bitmask));
                break;
            case 1:
                d = g_latch[p];
                break;
            case 2:
                d = (v & (1 << p)) ? 0xFF : 0x00;
                d = mix(d, g_latch[p]);
                d = (uint8_t)((d & bitmask) | (g_latch[p] & ~bitmask));
                break;
            default: {
                uint8_t m = v & bitmask;
                d = (g_gc[0] & (1 << p)) ? 0xFF : 0x00;
                d = mix(d, g_latch[p]);
                d = (uint8_t)((d & m) | (g_latch[p] & ~m));
                break;
            }
            }
            val[p] = d;
        }
        for (p = 0; p < 4; p++)
            if (mask & (1 << p)) g_plane[p][off] = val[p];
    }
}

/* ---- ports -------------------------------------------------------------------------------------------- */
/* 25.175 MHz, 800 dots a line, 449 lines: 70 frames a second (525 lines: 60) */
#define LINE_NS 31778u
static uint32_t lines(void) { return (g_crtc[6] | (uint32_t)(g_crtc[7] & 1) << 8 | (uint32_t)(g_crtc[7] & 0x20) << 4) + 2u; }
static uint32_t blank_line(void) { return g_crtc[0x10] | (uint32_t)(g_crtc[7] & 4) << 6 | (uint32_t)(g_crtc[7] & 0x80) << 2; }
static uint64_t frame_at;                   /* when this frame's first line began, in instructions */
static uint64_t ns_insns(uint64_t ns) { return ns * (PC_HZ / 1000000u) / 1000u; }
uint64_t vga_next_blank(uint64_t now)
{
    uint64_t f = ns_insns((uint64_t)lines() * LINE_NS), b = ns_insns((uint64_t)blank_line() * LINE_NS);
    while (frame_at + b <= now) frame_at += f;
    g_start = (uint32_t)g_crtc[0x0C] << 8 | g_crtc[0x0D];
    return frame_at + b;
}
uint64_t vga_frame(void) { return ns_insns((uint64_t)lines() * LINE_NS); }
static uint32_t status(void)
{
    uint64_t f = ns_insns((uint64_t)lines() * LINE_NS), b = ns_insns((uint64_t)blank_line() * LINE_NS), l = ns_insns(LINE_NS);
    uint64_t t = (C.now + 64 * f - frame_at) % f;        /* frame_at may be one frame ahead */
    bool blank = t >= b && t < b + 2 * l * 8, off = t / l >= 400 * lines() / 449u || t % l > l * 4 / 5;
    return (off || blank ? 1u : 0) | (blank ? 8u : 0);
}

uint32_t vga_in(int port)
{
    switch (port) {
    case 0x3C0:
        return g_attr_idx;
    case 0x3C1:
        return g_attr[g_attr_idx & 0x1F];
    case 0x3C2:
        return 0x10;
    case 0x3C4:
        return g_seq_idx;
    case 0x3C5:
        return g_seq[g_seq_idx & 7];
    case 0x3C6:
        return g_pel_mask;
    case 0x3C7:
        return 0x03;
    case 0x3C8:
        return g_dac_widx;
    case 0x3C9: {
        uint8_t v = g_dac[g_dac_ridx][g_dac_rcomp];
        if (++g_dac_rcomp == 3) {
            g_dac_rcomp = 0;
            g_dac_ridx++;
        }
        return v;
    }
    case 0x3CC:
        return g_misc;
    case 0x3CE:
        return g_gc_idx;
    case 0x3CF:
        return g_gc[g_gc_idx & 15];
    case 0x3D4:
    case 0x3B4:
        return g_crtc_idx;
    case 0x3D5:
    case 0x3B5:
        return g_crtc[g_crtc_idx & 31];
    case 0x3DA:
    case 0x3BA: {
        g_attr_flip = 0;
        return status();
    }
    default:
        return 0xFF;
    }
}

void vga_out(int port, uint8_t v)
{
    switch (port) {
    case 0x3C0:
        if (!g_attr_flip)
            g_attr_idx = v;
        else
            g_attr[g_attr_idx & 0x1F] = v;
        g_attr_flip ^= 1;
        return;
    case 0x3C2:
        g_misc = v;
        return;
    case 0x3C4:
        g_seq_idx = v;
        return;
    case 0x3C5:
        g_seq[g_seq_idx & 7] = v;
        return;
    case 0x3C6:
        g_pel_mask = v;
        return;
    case 0x3C7:
        g_dac_ridx = v;
        g_dac_rcomp = 0;
        return;
    case 0x3C8:
        g_dac_widx = v;
        g_dac_comp = 0;
        return;
    case 0x3C9:
        g_dac[g_dac_widx][g_dac_comp] = v & 63;
        if (++g_dac_comp == 3) {
            g_dac_comp = 0;
            g_dac_widx++;
        }
        return;
    case 0x3CE:
        g_gc_idx = v;
        return;
    case 0x3CF:
        g_gc[g_gc_idx & 15] = v;
        return;
    case 0x3D4:
    case 0x3B4:
        g_crtc_idx = v;
        return;
    case 0x3D5:
    case 0x3B5:
        if ((g_crtc_idx & 31) < 8 && (g_crtc[0x11] & 0x80)) {
            if ((g_crtc_idx & 31) == 7) g_crtc[7] = (uint8_t)((g_crtc[7] & ~0x10) | (v & 0x10));
            return; /* write-protected */
        }
        g_crtc[g_crtc_idx & 31] = v;
        if (status() & 8) g_start = (uint32_t)g_crtc[0x0C] << 8 | g_crtc[0x0D];
        return;
    default:
        return;
    }
}

/* ---- the picture ---------------------------------------------------------------------------------------- */
static uint32_t rgb(int i)
{
    uint32_t r = g_dac[i][0], g = g_dac[i][1], b = g_dac[i][2];
    return (r << 2 | r >> 4) << 16 | (g << 2 | g >> 4) << 8 | (b << 2 | b >> 4);
}
void vga_picture(VgaPicture *p)
{
    const int c256 = g_attr[0x10] & 0x40, wide = (g_crtc[1] + 1) * (c256 ? 4 : 8);
    const uint32_t split = g_crtc[0x18] | (uint32_t)(g_crtc[7] & 0x10) << 4 | (uint32_t)(g_crtc[9] & 0x40) << 3;
    const uint32_t offset = g_crtc[0x13] * 2u;
    const int shift = g_crtc[0x14] & 0x40 ? 2 : g_crtc[0x17] & 0x40 ? 0 : 1;
    int vdisp = (g_crtc[0x12] | (g_crtc[7] & 2) << 7 | (g_crtc[7] & 0x40) << 3) + 1, row = (g_crtc[9] & 31) + 1, x, y, i;
    uint32_t line = g_start;
    if (g_crtc[9] & 0x80) row *= 2;
    p->w = wide > 640 ? 640 : wide;
    p->h = vdisp / row > 480 ? 480 : vdisp / row;
    for (i = 0; i < 256; i++) p->pal[i] = rgb(i);
    if (!(g_gc[6] & 1)) { p->w = 320; p->h = 200; memset(p->pix, 0, sizeof p->pix); p->pal[0] = 0; return; }   /* text */
    for (y = 0; y < p->h; y++, line += offset) {
        if (y && (uint32_t)(y * row) > split && (uint32_t)((y - 1) * row) <= split) line = 0;
        if (c256) for (x = 0; x < p->w; x++) p->pix[y][x] = g_plane[x & 3][((line + (uint32_t)(x >> 2)) << shift) & 0xffff] & g_pel_mask;
        else for (x = 0; x < p->w; x++) {
            uint32_t a = ((line + (uint32_t)(x >> 3)) << shift) & 0xffff;
            int b = 7 - (x & 7), c = (g_plane[0][a] >> b & 1) | (g_plane[1][a] >> b & 1) << 1 | (g_plane[2][a] >> b & 1) << 2 | (g_plane[3][a] >> b & 1) << 3;
            uint8_t v = g_attr[c & g_attr[0x12] & 15] & 0x3f;
            p->pix[y][x] = g_attr[0x10] & 0x80 ? (uint8_t)((v & 15) | (g_attr[0x14] & 15) << 4) : (uint8_t)(v | (g_attr[0x14] & 12) << 4);
        }
    }
}
void vga_colors(uint32_t *pal) { int i; for (i = 0; i < 256; i++) pal[i] = rgb(i); }
bool vga_shows(const uint8_t *pix)
{
    static VgaPicture p;
    int y;
    vga_picture(&p);
    if (p.w != 320 || p.h != 200) return false;
    for (y = 0; y < 200; y++) if (memcmp(p.pix[y], pix + y * 320, 320)) return false;
    return true;
}
uint32_t vga_read(uint32_t a, int w) { uint32_t v = 0; int i; for (i = 0; i < w; i++) v |= (uint32_t)read8(a + (uint32_t)i) << 8 * i; return v; }
void vga_write(uint32_t a, int w, uint32_t v) { int i; for (i = 0; i < w; i++) write8(a + (uint32_t)i, (uint8_t)(v >> 8 * i)); }

void vga_bios(void)
{
    int i, n;
    uint32_t a;
    switch (H(AX)) {
    case 0x00: vga_mode(L(AX)); break;
    case 0x0f: L(AX) = (uint8_t)g_mode; H(AX) = g_mode == 0x13 || g_mode == 0x0d ? 40 : 80; H(BX) = 0; break;
    case 0x10:
        a = LIN(ES, X(DX));
        n = X(BX);
        switch (L(AX)) {
        case 0x00: g_attr[L(BX) & 31] = H(BX); break;
        case 0x01: g_attr[0x11] = H(BX); break;
        case 0x02: for (i = 0; i < 16; i++) g_attr[i] = (uint8_t)rd(a + (uint32_t)i, 1); g_attr[0x11] = (uint8_t)rd(a + 16, 1); break;
        case 0x10: g_dac[n & 255][0] = H(DX) & 63; g_dac[n & 255][1] = H(CX) & 63; g_dac[n & 255][2] = L(CX) & 63; break;
        case 0x12: for (i = 0; i < X(CX) * 3; i++) g_dac[(n + i / 3) & 255][i % 3] = rd(a + (uint32_t)i, 1) & 63; break;
        case 0x15: H(DX) = g_dac[n & 255][0]; H(CX) = g_dac[n & 255][1]; L(CX) = g_dac[n & 255][2]; break;
        case 0x17: for (i = 0; i < X(CX) * 3; i++) wr(a + (uint32_t)i, 1, g_dac[(n + i / 3) & 255][i % 3]); break;
        default: pc_log("int 10h ax=%04x", X(AX));
        }
        break;
    case 0x12: if (L(BX) == 0x10) { X(BX) = 3; X(CX) = 9; } break;
    case 0x1a: if (L(AX) == 0) { L(AX) = 0x1a; X(BX) = 0x0008; } break;      /* a VGA with a colour monitor */
    case 0x01: case 0x02: case 0x05: case 0x06: case 0x0b: break;
    case 0x03: X(CX) = 0x0607; X(DX) = 0; break;
    case 0x09: case 0x0a: case 0x0e: break;
    case 0x4f: X(AX) = 0x0100; break;                                        /* no VESA */
    default: pc_log("int 10h ax=%04x", X(AX));
    }
}
