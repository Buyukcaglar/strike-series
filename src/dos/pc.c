/* SPDX-License-Identifier: GPL-3.0-or-later
 * The PC around the 386: memory, interrupt controller, timer, keyboard, and the services of BIOS, DOS and EMS. */
#include "pc.h"
#include "rec.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define ROM 0xf000                          /* vectors point to F000:nn; EMS's to F100:0067 ("EMMXXXX0" at F100:000A) */
#define PIT_HZ 1193182u

uint8_t pc_mem[PAGES << 14];
unsigned pc_frame_no;
int pc_exit_code, pc_verbose;
bool (*pc_film)(const char *args);
static bool ended;

void pc_log(const char *fmt, ...)
{
    va_list a;
    if (!pc_verbose) return;
    va_start(a, fmt);
    fprintf(stderr, "%u %04x:%04x ", pc_frame_no, C.s[CS], C.ip);
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
}
void x86_bad(const char *what)
{
    static int n;
    const uint32_t a = LIN(CS, C.ip);
    if (n++ < 20) fprintf(stderr, "frame %u: %s at %04x:%04x (%02x %02x %02x %02x before)\n", pc_frame_no, what, C.s[CS], C.ip, rd(a - 4, 1), rd(a - 3, 1), rd(a - 2, 1), rd(a - 1, 1));
}

/* ---- interrupts ---- */
static uint8_t irr, isr, imr;
static uint8_t imr2 = 0xff;
void pc_soon(uint64_t when) { if (when < C.next) C.next = when; }
void pc_irq(int n) { irr |= (uint8_t)(1 << n); pc_soon(C.now); }
static void deliver(void)
{
    int n;
    uint8_t r = irr & (uint8_t)~imr;
    if (!C.ifl || !r) return;
    n = __builtin_ctz(r);
    if (isr && __builtin_ctz(isr) <= n) return;
    irr &= (uint8_t)~(1 << n); isr |= (uint8_t)(1 << n);
    C.halted = false;
    x86_int(8 + n);
}

/* ---- timer ---- */
static struct { uint32_t load; uint64_t from; uint16_t latch; bool latched, lo_hi_r, lo_hi_w; uint8_t mode, rw, low; } pit[3];
static uint64_t irq0;                       /* when the next timer interrupt is due */
static uint64_t ticks(uint64_t now) { return now * PIT_HZ / PC_HZ; }
static uint64_t insns(uint64_t t) { return (t * PC_HZ + PIT_HZ - 1) / PIT_HZ; }
static uint32_t divisor(int n) { return pit[n].load ? pit[n].load : 0x10000; }
static uint16_t count(int n)
{
    uint64_t t = ticks(C.now) - pit[n].from;
    uint32_t d = divisor(n);
    if ((pit[n].mode & 3) == 3) return (uint16_t)(d - (t * 2 % d & ~1u));
    if (pit[n].mode == 0 || pit[n].mode == 1 || pit[n].mode == 4) return (uint16_t)(d - t);
    return (uint16_t)(d - t % d);
}
static uint8_t port61;
static void speaker(void) { snd_speaker(divisor(2), (port61 & 3) == 3 && (pit[2].mode & 3) == 3); }
static void pit_out(int p, uint8_t v)
{
    if (p == 3) {
        int n = v >> 6;
        if (n == 3) return;
        if (!(v & 0x30)) { pit[n].latch = count(n); pit[n].latched = true; pit[n].lo_hi_r = false; return; }
        pit[n].mode = v >> 1 & 7; pit[n].rw = v >> 4 & 3; pit[n].lo_hi_w = pit[n].lo_hi_r = false; pit[n].latched = false;
        return;
    }
    if (pit[p].rw == 3 && !pit[p].lo_hi_w) { pit[p].low = v; pit[p].lo_hi_w = true; return; }
    pit[p].load = pit[p].rw == 3 ? pit[p].low | (uint32_t)v << 8 : pit[p].rw == 2 ? (uint32_t)v << 8 : v;
    pit[p].lo_hi_w = false;
    pit[p].from = ticks(C.now);
    if (p == 0) { irq0 = insns(pit[0].from + divisor(0)); pc_soon(irq0); }
    if (p == 2) speaker();
}
static uint8_t pit_in(int p)
{
    uint16_t v;
    bool hi;
    if (p == 3) return 0xff;
    v = pit[p].latched ? pit[p].latch : count(p);
    if (pit[p].rw != 3) { pit[p].latched = false; return (uint8_t)(pit[p].rw == 2 ? v >> 8 : v); }
    hi = pit[p].lo_hi_r;
    pit[p].lo_hi_r = !hi;
    if (hi) pit[p].latched = false;
    return (uint8_t)(hi ? v >> 8 : v);
}

/* ---- keyboard ---- */
static uint8_t keys[64], port60;
static unsigned k_in, k_out;
static uint64_t k_next;
static uint16_t bios_keys[16];
static unsigned b_in, b_out;
static uint8_t shifts;
void pc_key(int sc, bool down)
{
    if (k_in - k_out > 60) return;
    if (sc >> 8) keys[k_in++ % 64] = 0xe0;
    keys[k_in++ % 64] = (uint8_t)((sc & 0x7f) | (down ? 0 : 0x80));
    pc_soon(C.now);
}
static void bios_key(uint8_t sc)            /* int 9 as the BIOS does it */
{
    static const char lower[] = "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
    uint8_t bit = sc == 0x2a || sc == 0xaa ? 2 : sc == 0x36 || sc == 0xb6 ? 1 : sc == 0x1d || sc == 0x9d ? 4 : sc == 0x38 || sc == 0xb8 ? 8 : 0;
    uint8_t ch;
    if (bit) { shifts = (uint8_t)(sc & 0x80 ? shifts & ~bit : shifts | bit); pc_mem[0x417] = shifts; return; }
    if (sc & 0x80) return;
    ch = sc < sizeof lower ? (uint8_t)lower[sc] : 0;
    if (shifts & 3 && ch >= 'a' && ch <= 'z') ch -= 32;
    if (b_in - b_out < 15) bios_keys[b_in++ % 16] = (uint16_t)(sc << 8 | ch);
}

/* ---- events ---- */
static uint64_t blank;
static bool at_blank;
void pc_events(void)
{
    uint64_t n;
    snd_run();
    while (C.now >= irq0) { irr |= 1; irq0 += insns(divisor(0)); }
    if (k_in != k_out && !(irr & 2) && !(isr & 2) && C.now >= k_next) { port60 = keys[k_out++ % 64]; irr |= 2; k_next = C.now + PC_HZ / 1000; }
    if (C.now >= blank) at_blank = true;
    n = C.now + PC_HZ / 2000;               /* the sound card is looked at 2,000 times a second */
    if (irq0 < n) n = irq0;
    if (!at_blank && blank < n) n = blank;
    C.next = n;
    deliver();
}

/* ---- ports ---- */
uint32_t pc_in(uint16_t p, int w)
{
    if (w > 1) { uint32_t lo = pc_in(p, w / 2); return lo | pc_in((uint16_t)(p + w / 2), w / 2) << 4 * w; }
    if (p >= 0x3b0 && p <= 0x3df) return vga_in(p);
    if (p <= 0x0f || (p >= 0x80 && p <= 0x8f) || (p >= 0x220 && p <= 0x22f) || p == 0x388 || p == 0x389 || p == 0x330 || p == 0x331) return snd_in(p);
    switch (p) {
    case 0x20: return irr;
    case 0x21: return imr;
    case 0xa1: return imr2;
    case 0x40: case 0x41: case 0x42: case 0x43: return pit_in(p & 3);
    case 0x60: return port60;
    case 0x61: return (port61 & 15) | (count(2) < divisor(2) / 2 ? 0x20u : 0) | (uint32_t)(C.now >> 9 & 1) << 4;
    case 0x64: return irr & 2 ? 1 : 0;
    case 0x201: return 0xff;                /* no joystick */
    case 0x38a: case 0x38b: return 0xff;    /* not an OPL3 */
    }
    pc_log("in %03x", p);
    return 0xff;
}
void pc_out(uint16_t p, int w, uint32_t v)
{
    if (w > 1) { pc_out(p, w / 2, v & m_(w / 2)); pc_out((uint16_t)(p + w / 2), w / 2, v >> 4 * w); return; }
    if (p >= 0x3b0 && p <= 0x3df) { vga_out(p, (uint8_t)v); return; }
    if (p <= 0x0f || (p >= 0x80 && p <= 0x8f) || (p >= 0x220 && p <= 0x22f) || p == 0x388 || p == 0x389 || p == 0x330 || p == 0x331) { snd_out(p, (uint8_t)v); pc_soon(C.now); return; }
    switch (p) {
    case 0x20: if ((v & 0xf8) == 0x60) isr &= (uint8_t)~(1 << (v & 7)); else if (v == 0x20) isr &= (uint8_t)(isr - 1); pc_soon(C.now); return;
    case 0x21: imr = (uint8_t)v; pc_soon(C.now); return;
    case 0xa0: return;
    case 0xa1: imr2 = (uint8_t)v; return;
    case 0x40: case 0x41: case 0x42: case 0x43: pit_out(p & 3, (uint8_t)v); return;
    case 0x61: port61 = (uint8_t)v; speaker(); return;
    case 0x64: case 0x60: case 0x201: case 0x38a: case 0x38b: return;
    }
    pc_log("out %03x %02x", p, v);
}

/* ---- EMS ---- */
#define EMS_PAGES 512
static uint8_t *ems;
static uint16_t ems_of[EMS_PAGES];          /* the handle that owns a page, or 0 */
static int ems_map[4] = { -1, -1, -1, -1 };
static int ems_page(int handle, int logical)
{
    int i;
    for (i = 0; i < EMS_PAGES; i++) if (ems_of[i] == handle && !logical--) return i;
    return -1;
}
static int ems_set(int slot, int page)
{
    if (slot < 0 || slot > 3) return 0x8b;
    ems_map[slot] = page;
    x86_page[(EMS_SEG >> 10) + slot] = page < 0 ? pc_mem + (EMS_SEG << 4) + (slot << 14) : ems + ((size_t)page << 14);
    return 0;
}
static void int67(void)
{
    int i, n, p;
    uint32_t a;
    uint8_t r = 0;
    for (n = 0, i = 0; i < EMS_PAGES; i++) n += !ems_of[i];
    switch (H(AX)) {
    case 0x40: break;
    case 0x41: X(BX) = EMS_SEG; break;
    case 0x42: X(BX) = (uint16_t)n; X(DX) = EMS_PAGES; break;
    case 0x43:
        if (X(BX) > n) { r = 0x88; break; }
        for (p = 1; ems_page(p, 0) >= 0; p++) { }
        for (n = X(BX), i = 0; n; i++) if (!ems_of[i]) { ems_of[i] = (uint16_t)p; n--; }
        X(DX) = (uint16_t)p;
        break;
    case 0x44:
        if (X(BX) == 0xffff) p = -1; else if ((p = ems_page(X(DX), X(BX))) < 0) { r = 0x8a; break; }
        r = (uint8_t)ems_set(L(AX), p);
        break;
    case 0x45: for (i = 0; i < EMS_PAGES; i++) if (ems_of[i] == X(DX)) ems_of[i] = 0; break;
    case 0x46: L(AX) = 0x40; break;
    case 0x47: case 0x48: break;
    case 0x4b: X(BX) = 1; break;
    case 0x4c: for (n = 0; ems_page(X(DX), n) >= 0; n++) { } X(BX) = (uint16_t)n; break;
    case 0x50:
        for (a = LIN(DS, X(SI)), i = 0; i < X(CX); i++, a += 4) {
            int l = (int)rd(a, 2), s = (int)rd(a + 2, 2);
            if (L(AX) == 1) s = (s - EMS_SEG) >> 10;
            p = l == 0xffff ? -1 : ems_page(X(DX), l);
            ems_set(s, p);
        }
        break;
    default: pc_log("int 67h ax=%04x", X(AX)); r = 0x84;
    }
    H(AX) = r;
}

/* ---- DOS ---- */
static uint32_t dta;
static uint16_t mcb[64][2];                 /* blocks: segment, size (a block is free when its size is 0) */
static int mcbs;
static void name_at(uint32_t a, char *to, int n) { int i; for (i = 0; i < n - 1 && (to[i] = (char)rd(a + (uint32_t)i, 1)) != 0; i++) { } to[i] = 0; }
static void ok_(void) { C.cf = 0; }
static void fail(int e) { X(AX) = (uint16_t)e; C.cf = 1; }
static uint16_t free_from(void) { int i; uint16_t t = 0; for (i = 0; i < mcbs; i++) if (mcb[i][1] && mcb[i][0] + mcb[i][1] > t) t = (uint16_t)(mcb[i][0] + mcb[i][1]); return t; }
/* A read takes as long as on a fast CD drive of the time: Desert Strike asks for a black palette, then reads the first
 * pictures of its logo film and sets the film's colours; the black must come first, at the vertical blank between.
 * The game waits on its "int 21h", with its own interrupt flag, as in DOS. */
#define READ_RATE 2000000u                  /* bytes a second */
static bool reading(uint32_t n)
{
    static uint64_t until;
    static uint32_t sp;
    static bool waiting;
    if (rd(LIN(CS, (uint16_t)(C.ip - 2)), 2) != 0x21cd) return false;
    if (waiting && sp != LIN(SS, X(SP))) return false;          /* a read in an interrupt, while another waits: at once */
    if (!waiting) { waiting = true; sp = LIN(SS, X(SP)); until = C.now + (uint64_t)n * PC_HZ / READ_RATE; }
    if (C.now >= until) { waiting = false; return false; }
    C.ip = (uint16_t)(C.ip - 2);
    C.now = until - C.now > 2000 ? C.now + 2000 : until;
    return true;
}

static void int21(void)
{
    char n[128];
    static uint8_t b[65536];
    uint32_t a = LIN(DS, X(DX));
    int h, i, k;
    long l;
    switch (H(AX)) {
    case 0x02: fputc(L(DX), stderr); break;
    case 0x09: while ((i = (int)rd(a++, 1)) != '$') fputc(i, stderr); break;
    case 0x0b: L(AX) = b_in != b_out ? 0xff : 0; break;
    case 0x0c: case 0x07: case 0x08: case 0x01: L(AX) = b_in != b_out ? (uint8_t)bios_keys[b_out++ % 16] : 0; break;
    case 0x0e: L(AX) = 5; break;
    case 0x19: L(AX) = 2; break;
    case 0x1a: dta = a; break;
    case 0x2f: C.s[ES] = (uint16_t)(dta >> 4); X(BX) = dta & 15; break;
    case 0x25: wr(L(AX) * 4u, 2, X(DX)); wr(L(AX) * 4u + 2, 2, C.s[DS]); break;
    case 0x35: X(BX) = (uint16_t)rd(L(AX) * 4u, 2); C.s[ES] = (uint16_t)rd(L(AX) * 4u + 2, 2); break;
    case 0x2a: X(CX) = 1995; H(DX) = 6; L(DX) = 1; L(AX) = 4; break;
    case 0x2c: { uint64_t t = pc_us() / 10000; H(CX) = 12; L(CX) = (uint8_t)(t / 6000 % 60); H(DX) = (uint8_t)(t / 100 % 60); L(DX) = (uint8_t)(t % 100); break; }
    case 0x30: X(AX) = 0x0006; X(BX) = 0; X(CX) = 0; break;
    case 0x33: L(DX) = 0; break;
    case 0x3c: case 0x3d:
        name_at(a, n, sizeof n);
        h = file_open(n, H(AX) == 0x3c ? 2 : L(AX) & 3, H(AX) == 0x3c);
        pc_log("open %s: %d", n, h);
        if (h < 0) fail(2); else { X(AX) = (uint16_t)h; ok_(); }
        break;
    case 0x3e: file_close(X(BX)); ok_(); break;
    case 0x3f:
        if (reading(X(CX))) break;
        k = file_read(X(BX), b, X(CX));
        if (k < 0) { fail(6); break; }
        for (i = 0; i < k; i++) wr(a + (uint32_t)i, 1, b[i]);
        X(AX) = (uint16_t)k; ok_();
        break;
    case 0x40:
        for (i = 0; i < X(CX); i++) b[i] = (uint8_t)rd(a + (uint32_t)i, 1);
        if (X(BX) == 1 || X(BX) == 2) { fwrite(b, 1, X(CX), stderr); X(AX) = X(CX); ok_(); break; }
        k = file_write(X(BX), b, X(CX));
        if (k < 0) fail(5); else { X(AX) = (uint16_t)k; ok_(); }
        break;
    case 0x41: name_at(a, n, sizeof n); if (file_delete(n)) ok_(); else fail(2); break;
    case 0x42:
        l = file_seek(X(BX), (long)((uint32_t)X(CX) << 16 | X(DX)), L(AX));
        if (l < 0) fail(6); else { X(AX) = (uint16_t)l; X(DX) = (uint16_t)(l >> 16); ok_(); }
        break;
    case 0x43: name_at(a, n, sizeof n); h = file_open(n, 0, false); if (h < 0) fail(2); else { file_close(h); X(CX) = 0x20; ok_(); } break;
    case 0x44: if (L(AX) == 0) { X(DX) = X(BX) < 5 ? 0x80d3 : 2; ok_(); } else fail(1); break;
    case 0x47: wr(LIN(DS, X(SI)), 1, 0); ok_(); break;
    case 0x48:
        k = 0xa000 - free_from();
        if (X(BX) > k || mcbs == 64) { X(BX) = (uint16_t)k; fail(8); break; }
        mcb[mcbs][0] = free_from(); mcb[mcbs][1] = X(BX); X(AX) = mcb[mcbs++][0]; ok_();
        break;
    case 0x49: for (i = 0; i < mcbs; i++) if (mcb[i][0] == C.s[ES]) mcb[i][1] = 0; ok_(); break;
    case 0x4a:
        for (i = 0; i < mcbs && mcb[i][0] != C.s[ES]; i++) { }
        if (i == mcbs) { fail(9); break; }
        if (C.s[ES] + X(BX) > 0xa000) { X(BX) = (uint16_t)(0xa000 - C.s[ES]); fail(8); break; }
        mcb[i][1] = X(BX); ok_();
        break;
    case 0x4b: {                            /* run a program: only Jungle Strike's film player, done by the host */
        char args[128];
        uint32_t t = LIN(ES, X(BX)) + 2;
        name_at(a, n, sizeof n);
        t = (rd(t + 2, 2) << 4) + rd(t, 2);
        k = (int)rd(t, 1);
        for (i = 0; i < k && i < 127; i++) args[i] = (char)rd(t + 1 + (uint32_t)i, 1);
        args[i] = 0;
        pc_log("exec %s%s", n, args);
        if (pc_film && pc_film(args)) ok_(); else fail(2);
        break;
    }
    case 0x4d: X(AX) = 0; break;
    case 0x4c: ended = true; pc_exit_code = L(AX); break;
    case 0x4e: case 0x4f: fail(18); break;
    case 0x51: case 0x62: X(BX) = PSP_SEG; break;
    default: pc_log("int 21h ax=%04x", X(AX)); fail(1);
    }
}

/* ---- the ROM: every vector that the game did not take ---- */
void pc_rom(void)
{
    const int n = C.ip & 0xff;
    uint32_t ip = pop(2), cs = pop(2), f = pop(2);
    C.now += 20;
    C.ip = (uint16_t)ip; C.s[CS] = (uint16_t)cs;
    flags_set(f, 2);
    pc_soon(C.now);
    switch (n) {
    case 0x08:
        wr(0x46c, 4, rd(0x46c, 4) + 1);
        isr &= (uint8_t)~1;
        if (rd(0x1c * 4 + 2, 2) != ROM) x86_int(0x1c);
        break;
    case 0x09: bios_key(port60); isr &= (uint8_t)~2; break;
    case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: case 0x0f: isr &= (uint8_t)~(1 << (n - 8)); break;
    case 0x10: vga_bios(); break;
    case 0x11: X(AX) = 0x0021; break;
    case 0x12: X(AX) = 640; break;
    case 0x15: if (H(AX) == 0x88) X(AX) = 0; else { H(AX) = 0x86; C.cf = 1; } break;
    case 0x16:
        switch (H(AX) & 0xef) {
        case 0: if (b_in == b_out) { C.ip = (uint16_t)(C.ip - 2); C.now += 2000; } else X(AX) = bios_keys[b_out++ % 16]; break;
        case 1: C.zr = b_in != b_out; if (C.zr) X(AX) = bios_keys[b_out % 16]; break;
        case 2: L(AX) = shifts; break;
        }
        break;
    case 0x1a: if (!H(AX)) { uint32_t t = rd(0x46c, 4); X(CX) = (uint16_t)(t >> 16); X(DX) = (uint16_t)t; L(AX) = 0; } break;
    case 0x20: ended = true; break;
    case 0x21: int21(); break;
    case 0x2f: pc_log("int 2fh ax=%04x", X(AX)); if (H(AX) == 0x43) L(AX) = 0; break;
    case 0x33: X(AX) = 0; X(BX) = 0; break; /* no mouse */
    case 0x67: int67(); break;
    case 0x1c: case 0x23: case 0x24: case 0x1b: break;
    default: pc_log("int %02xh ax=%04x", n, X(AX));
    }
}

/* ---- the program ---- */
bool pc_start(const PcSetup *s)
{
    static const char env[] = "COMSPEC=C:\\COMMAND.COM\0PATH=C:\\\0BLASTER=A220 I7 D1 T3\0";
    const uint8_t *d = s->program;
    const uint32_t psp = PSP_SEG << 4, load = LOAD_SEG << 4;
    uint32_t hdr, size, i, n;
    if (s->size < 64 || d[0] != 'M' || d[1] != 'Z') return false;
#define W(o) ((uint32_t)d[o] | (uint32_t)d[(o) + 1] << 8)
    hdr = W(8) * 16; size = (W(4) - 1) * 512 + (W(2) ? W(2) : 512);
    if (size > s->size || hdr > size || load + size - hdr > 0xa0000 || W(0x18) + W(6) * 4 > hdr) return false;
    memset(&C, 0, sizeof C);
    memset(pc_mem, 0, sizeof pc_mem);
    if (!ems) ems = malloc((size_t)EMS_PAGES << 14);
    if (!ems) return false;
    memset(ems, 0, (size_t)EMS_PAGES << 14);
    memset(ems_of, 0, sizeof ems_of);
    for (i = 0; i < PAGES; i++) x86_page[i] = i >= 40 && i < 48 ? NULL : pc_mem + (i << 14);
    for (i = 0; i < 4; i++) ems_map[i] = -1;
    for (i = 0; i < 256; i++) { wr(i * 4, 2, i); wr(i * 4 + 2, 2, ROM); }
    wr(0x67 * 4 + 2, 2, ROM + 0x100);
    memcpy(pc_mem + ((ROM + 0x100) << 4) + 10, "EMMXXXX0", 8);
    memcpy(pc_mem + load, d + hdr, size - hdr);
    for (i = 0, n = W(6); i < n; i++) {
        uint32_t o = W(0x18) + i * 4, a = load + W(o + 2) * 16 + W(o);
        if (a + 2 > 0xa0000) return false;
        wr(a, 2, rd(a, 2) + LOAD_SEG);
    }
    wr(psp, 2, 0x20cd); wr(psp + 2, 2, 0xa000); wr(psp + 0x2c, 2, 0x700);
    memcpy(pc_mem + 0x7000, env, sizeof env);
    n = 0x7000 + sizeof env;                /* the last string ends with two zeros: sizeof counts the second */
    wr(n, 2, 1); n += 2;
    snprintf((char *)pc_mem + n, 64, "C:\\%s", s->name);
    n = (uint32_t)strlen(s->args);
    wr(psp + 0x80, 1, n); memcpy(pc_mem + psp + 0x81, s->args, n); wr(psp + 0x81 + n, 1, 13);
    wr(0x410, 2, 0x21); wr(0x413, 2, 640);
    dta = psp + 0x80;
    mcb[0][0] = PSP_SEG; mcb[0][1] = 0xa000 - PSP_SEG; mcbs = 1;
    C.s[DS] = C.s[ES] = PSP_SEG; C.s[FS] = C.s[GS] = 0;
    C.s[CS] = (uint16_t)(W(0x16) + LOAD_SEG); C.ip = (uint16_t)W(0x14);
    C.s[SS] = (uint16_t)(W(0x0e) + LOAD_SEG); X(SP) = (uint16_t)W(0x10);
#undef W
    C.ifl = 1; C.zr = 1; C.pr = 1;
    irr = isr = 0; imr = 0xb8; k_in = k_out = b_in = b_out = 0; ended = false; pc_frame_no = 0;
    memset(pit, 0, sizeof pit);
    for (i = 0; i < 3; i++) { pit[i].mode = 3; pit[i].rw = 3; }
    irq0 = insns(0x10000);
    vga_init();
    snd_init(s->rate);
    blank = vga_next_blank(0);
    rec_init(LOAD_SEG);
    return true;
}
void (*pc_on_picture)(void);
uint8_t pc_scratch[1 << 18];
static struct { X86 c; uint8_t mem[0xa0000]; uint8_t *page[PAGES]; int ems[4]; void (*hook)(int); uint16_t *seen; } kept;
void pc_borrow(void)
{
    int i;
    kept.c = C; kept.hook = x86_on_hook; x86_on_hook = NULL; kept.seen = x86_seen; x86_seen = NULL;
    memcpy(kept.mem, pc_mem, sizeof kept.mem);
    memcpy(kept.page, x86_page, sizeof kept.page);
    memcpy(kept.ems, ems_map, sizeof kept.ems);
    for (i = 0; i < 16; i++) x86_page[40 + i] = pc_scratch + (i << 14);
}
void pc_return(void)
{
    C = kept.c; x86_on_hook = kept.hook; x86_seen = kept.seen;
    memcpy(pc_mem, kept.mem, sizeof kept.mem);
    memcpy(x86_page, kept.page, sizeof kept.page);
    memcpy(ems_map, kept.ems, sizeof kept.ems);
}
bool pc_call(uint16_t seg, uint16_t off, bool far_)
{
    enum { BACK = 0xfff0 };                 /* F000:FFF0 for a far routine; a near one comes back in its own segment */
    const uint16_t cs = far_ ? ROM : seg;
    const uint64_t until = C.now + 200000000;
    if (far_) push(ROM, 2);
    push(BACK, 2);
    C.s[CS] = seg; C.ip = off;
    while (C.now < until) {
        if (C.ip == BACK && C.s[CS] == cs) return true;
        if (C.s[CS] >= ROM) pc_rom();
        else if (!(x86_use_rec && x86_rec_run(C.now + 1))) x86_step();
    }
    return false;
}
bool pc_frame(void)
{
    at_blank = false;
    pc_soon(blank);
    while (!at_blank && !ended) x86_run_until(C.next > C.now ? C.next : C.now + 1);
    blank = vga_next_blank(C.now);
    if (pc_on_picture && !ended) pc_on_picture();
    pc_frame_no++;
    return !ended;
}
uint32_t pc_hash(void)
{
    uint32_t h = 2166136261u, i;
    for (i = 0; i < 8; i++) h = (h ^ E(i)) * 16777619u;
    h = (h ^ C.ip ^ (uint32_t)C.s[CS] << 16) * 16777619u; h = (h ^ (uint32_t)C.now) * 16777619u;
    for (i = 0; i < 0xa0000; i += 4) { uint32_t v; memcpy(&v, pc_mem + i, 4); h = (h ^ v) * 16777619u; }
    for (i = 0; i < (uint32_t)EMS_PAGES << 14; i += 64) h = (h ^ ems[i]) * 16777619u;
    return h;
}
