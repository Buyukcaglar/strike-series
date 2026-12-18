/* SPDX-License-Identifier: GPL-3.0-or-later
 * A 386 in real mode: its registers, its memory, and what each kind of instruction does.  The interpreter
 * (x86.c) and the recompiled code (tools/x86/gen.py) are built from the same functions, so they agree flag for flag.
 *
 * Time is counted in instructions.  Interrupts and other events are looked at only after an instruction that ends a
 * block (a jump, taken or not, a call, a return, port access, sti, popf), so both run the same way to the last bit. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS, FS, GS };

typedef struct {
    union { uint32_t e; uint16_t x; struct { uint8_t l, h; }; } r[8];
    uint16_t s[6];
    uint16_t ip;
    uint8_t cf, of, af, df, ifl, tf;
    uint8_t pr;                             /* parity of this byte */
    uint32_t zr;                            /* zero flag: this is 0 */
    int32_t sr;                             /* sign flag: this is negative */
    uint32_t high;                          /* the flags above bit 11, as written */
    uint64_t now, next;                     /* instructions so far; when to look at the events */
    bool halted;
} X86;
extern X86 C;

#define E(n) (C.r[n].e)
#define X(n) (C.r[n].x)
#define L(n) (C.r[n].l)
#define H(n) (C.r[n].h)

/* ---- memory: 1 MB and the 64 KB above it in pages of 16 KB, so that EMS pages are mapped by a pointer ---- */
#define PAGES 68
extern uint8_t *x86_page[PAGES];            /* 0: video memory (or nothing) */
extern uint8_t pc_mem[PAGES << 14];         /* conventional memory and ROM */
static inline const uint8_t *pc_flat(uint32_t a) { return pc_mem + a; }
uint32_t vga_read(uint32_t a, int w);
void vga_write(uint32_t a, int w, uint32_t v);
uint32_t pc_in(uint16_t port, int w);
void pc_out(uint16_t port, int w, uint32_t v);
void pc_events(void);                       /* called when now >= next */
void pc_rom(void);                          /* cs:ip is in the ROM: do the service there and return from it */
void x86_bad(const char *what);

static inline uint32_t rd(uint32_t a, int w)
{
    uint8_t *p;
    uint32_t v = 0;
    a &= 0x1fffff;
    if (a >= PAGES << 14) return ~0u;
    p = x86_page[a >> 14];
    if (!p) return vga_read(a, w);
    if ((a & 0x3fff) + (uint32_t)w > 0x4000) return rd(a, 1) | rd(a + 1, 1) << 8 | (w == 4 ? rd(a + 2, 1) << 16 | rd(a + 3, 1) << 24 : 0);
    memcpy(&v, p + (a & 0x3fff), (size_t)w);
    return v;
}
static inline void wr(uint32_t a, int w, uint32_t v)
{
    uint8_t *p;
    a &= 0x1fffff;
    if (a >= PAGES << 14) return;
    p = x86_page[a >> 14];
    if (!p) { vga_write(a, w, v); return; }
    if ((a & 0x3fff) + (uint32_t)w > 0x4000) { int i; for (i = 0; i < w; i++) wr(a + (uint32_t)i, 1, v >> 8 * i); return; }
    memcpy(p + (a & 0x3fff), &v, (size_t)w);
}
#define LIN(seg, off) (((uint32_t)C.s[seg] << 4) + (off))

static inline uint32_t m_(int w) { return w == 4 ? ~0u : w == 2 ? 0xffffu : 0xffu; }
static inline int32_t sx(uint32_t v, int w) { return w == 4 ? (int32_t)v : w == 2 ? (int16_t)v : (int8_t)v; }

/* ---- registers by number and size ---- */
static inline uint32_t rg(int n, int w) { return w == 4 ? E(n) : w == 2 ? X(n) : n < 4 ? L(n) : H(n & 3); }
static inline void rs(int n, int w, uint32_t v)
{
    if (w == 4) E(n) = v; else if (w == 2) X(n) = (uint16_t)v; else if (n < 4) L(n) = (uint8_t)v; else H(n & 3) = (uint8_t)v;
}

/* ---- flags ---- */
static inline void szp(uint32_t v, int w) { C.zr = v & m_(w); C.sr = sx(v, w); C.pr = (uint8_t)v; }
static inline bool pf_(void) { return !(__builtin_popcount(C.pr) & 1); }
static inline bool cc(int n)
{
    bool r;
    switch (n >> 1) {
    case 0: r = C.of; break;
    case 1: r = C.cf; break;
    case 2: r = !C.zr; break;
    case 3: r = C.cf || !C.zr; break;
    case 4: r = C.sr < 0; break;
    case 5: r = pf_(); break;
    case 6: r = (C.sr < 0) != C.of; break;
    default: r = !C.zr || (C.sr < 0) != C.of; break;
    }
    return r != (n & 1);
}
static inline uint32_t flags_get(void)
{
    return C.cf | 2u | (uint32_t)pf_() << 2 | (uint32_t)C.af << 4 | (uint32_t)!C.zr << 6 | (uint32_t)(C.sr < 0) << 7
        | (uint32_t)C.tf << 8 | (uint32_t)C.ifl << 9 | (uint32_t)C.df << 10 | (uint32_t)C.of << 11 | C.high;
}
/* interrupts turned on: look at the waiting ones after the next instruction, not at the next timed event */
static inline void x86_ints_on(void) { if (!C.ifl && C.next > C.now + 1) C.next = C.now + 1; C.ifl = 1; }
static inline void flags_set(uint32_t f, int w)
{
    if (f & 0x200) x86_ints_on();
    C.cf = f & 1; C.pr = f & 4 ? 0 : 1; C.af = f >> 4 & 1; C.zr = !(f >> 6 & 1); C.sr = f & 0x80 ? -1 : 0;
    C.tf = f >> 8 & 1; C.ifl = f >> 9 & 1; C.df = f >> 10 & 1; C.of = f >> 11 & 1;
    C.high = w == 4 ? f & 0x47000 : (C.high & 0x40000) | (f & 0x7000);
}

/* ---- arithmetic ---- */
static inline uint32_t adc_(uint32_t a, uint32_t b, uint32_t c, int w)
{
    uint64_t r;
    uint32_t v;
    a &= m_(w); b &= m_(w);
    r = (uint64_t)a + b + c; v = (uint32_t)r;
    C.cf = r >> 8 * w & 1; C.of = ((a ^ v) & (b ^ v)) >> (8 * w - 1) & 1; C.af = (a ^ b ^ v) >> 4 & 1;
    szp(v, w);
    return v & m_(w);
}
static inline uint32_t sbb_(uint32_t a, uint32_t b, uint32_t c, int w)
{
    uint32_t v;
    a &= m_(w); b &= m_(w);
    v = a - b - c;
    C.cf = (uint64_t)a < (uint64_t)b + c; C.of = ((a ^ b) & (a ^ v)) >> (8 * w - 1) & 1; C.af = (a ^ b ^ v) >> 4 & 1;
    szp(v, w);
    return v & m_(w);
}
static inline uint32_t logic(uint32_t v, int w) { C.cf = C.of = C.af = 0; szp(v, w); return v & m_(w); }
static inline uint32_t alu(int op, uint32_t a, uint32_t b, int w)       /* 7 is cmp: its result is not stored */
{
    switch (op) {
    case 0: return adc_(a, b, 0, w);
    case 1: return logic(a | b, w);
    case 2: return adc_(a, b, C.cf, w);
    case 3: return sbb_(a, b, C.cf, w);
    case 4: return logic(a & b, w);
    case 6: return logic(a ^ b, w);
    default: return sbb_(a, b, 0, w);
    }
}
static inline uint32_t inc(uint32_t a, int w) { uint8_t c = C.cf; a = adc_(a, 1, 0, w); C.cf = c; return a; }
static inline uint32_t dec(uint32_t a, int w) { uint8_t c = C.cf; a = sbb_(a, 1, 0, w); C.cf = c; return a; }

uint32_t shift(int op, uint32_t a, uint32_t n, int w);                  /* rol ror rcl rcr shl shr shl sar */
uint32_t shld(uint32_t a, uint32_t b, uint32_t n, int w);
uint32_t shrd(uint32_t a, uint32_t b, uint32_t n, int w);
static inline uint32_t shl1(uint32_t a, uint32_t n, int w)              /* 0 < n < bits */
{
    uint32_t v = a << n;
    C.cf = (a & m_(w)) >> (8 * w - (int)n) & 1; C.of = (v >> (8 * w - 1) & 1) ^ C.cf; C.af = 0;
    szp(v, w);
    return v & m_(w);
}
static inline uint32_t shr1(uint32_t a, uint32_t n, int w)
{
    uint32_t v = (a &= m_(w)) >> n;
    C.cf = a >> (n - 1) & 1; C.of = (a >> (8 * w - 1) & 1) && n == 1; C.af = 0;
    szp(v, w);
    return v;
}
static inline uint32_t sar1(uint32_t a, uint32_t n, int w)
{
    int32_t v = sx(a, w) >> n;
    C.cf = sx(a, w) >> (n - 1) & 1; C.of = 0; C.af = 0;
    szp((uint32_t)v, w);
    return (uint32_t)v & m_(w);
}
void mul(uint32_t a, int w);
void imul1(uint32_t a, int w);
uint32_t imul2(uint32_t a, uint32_t b, int w);
bool div_(uint32_t a, int w);                                           /* false: divide error */
bool idiv_(uint32_t a, int w);
uint32_t bitop(int op, uint32_t a, uint32_t n, int w);                  /* bt bts btr btc; cf is the old bit */
uint32_t bsf(uint32_t old, uint32_t a, int w);
uint32_t bsr(uint32_t old, uint32_t a, int w);
void adjust(int op);                                                    /* daa das aaa aas, by opcode */
void aam(int n);
void aad(int n);

/* ---- stack ---- */
static inline void push(uint32_t v, int w) { X(SP) = (uint16_t)(X(SP) - w); wr(LIN(SS, X(SP)), w, v); }
static inline uint32_t pop(int w) { uint32_t v = rd(LIN(SS, X(SP)), w); X(SP) = (uint16_t)(X(SP) + w); return v; }
void pusha_(int w);
void popa_(int w);

/* ---- string instructions: op is the opcode with its lowest bit cleared; rep 0, 0xf2 or 0xf3; seg is the source's ---- */
void string_(int op, int w, int rep, int seg, bool a32);

void x86_int(int n);                        /* push flags, cs, ip and go to vector n */
void x86_step(void);                        /* interpret one instruction */
void x86_run_until(uint64_t when);          /* run (recompiled where it can) */
bool x86_rec_run(uint64_t when);                     /* run recompiled blocks from cs:ip until then or until an event is due; false: there is none */
extern bool x86_use_rec;
extern uint16_t *x86_seen;                  /* [1 << 20]: the segment of each block the interpreter ran, by address */
extern uint32_t x86_hook[6];                /* x86_on_hook(n) is called before the block at this address runs */
extern void (*x86_on_hook)(int n);
void rec_hook(void);                        /* after a change of x86_hook */
extern void (*x86_on_call)(void);           /* the interpreter has just entered a routine (for traces) */
static inline bool x86_due(void) { return C.now >= C.next; }
