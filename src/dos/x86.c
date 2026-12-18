/* SPDX-License-Identifier: GPL-3.0-or-later
 * The 386 of x86.h: the larger instructions, and the interpreter for code that was not recompiled. */
#include "x86.h"
#include <stdio.h>

X86 C;
uint8_t *x86_page[PAGES];
bool x86_use_rec = true;
uint16_t *x86_seen;
void (*x86_on_call)(void);
uint32_t x86_hook[6];
void (*x86_on_hook)(int);

uint32_t shift(int op, uint32_t a, uint32_t n, int w)
{
    const uint32_t bits = 8 * (uint32_t)w, m = m_(w);
    uint32_t v, i;
    n &= 31;
    a &= m;
    if (!n) return a;
    switch (op) {
    case 0: case 1:                                                     /* rol, ror */
        i = n % bits;
        if (op) i = (bits - i) % bits;
        v = i ? (a << i | a >> (bits - i)) & m : a;
        if (op) { C.cf = v >> (bits - 1) & 1; C.of = (v >> (bits - 1) ^ v >> (bits - 2)) & 1; }
        else { C.cf = v & 1; C.of = (v >> (bits - 1) & 1) ^ C.cf; }
        return v;
    case 2:                                                             /* rcl */
        for (n %= bits + 1, v = a; n; n--) { uint32_t o = v >> (bits - 1) & 1; v = (v << 1 | C.cf) & m; C.cf = (uint8_t)o; }
        C.of = (v >> (bits - 1) & 1) ^ C.cf;
        return v;
    case 3:                                                             /* rcr */
        C.of = (a >> (bits - 1) & 1) ^ C.cf;
        for (n %= bits + 1, v = a; n; n--) { uint32_t o = v & 1; v = v >> 1 | (uint32_t)C.cf << (bits - 1); C.cf = (uint8_t)o; }
        C.of = (v >> (bits - 1) ^ v >> (bits - 2)) & 1;
        return v;
    case 5:
        if (n < bits) return shr1(a, n, w);
        C.cf = n == bits ? a >> (bits - 1) & 1 : 0; C.of = 0; C.af = 0; szp(0, w);
        return 0;
    case 7:
        return sar1(a, n < bits ? n : bits - 1, w) | (n >= bits ? (C.cf = a >> (bits - 1) & 1, 0) : 0);
    default:
        if (n < bits) return shl1(a, n, w);
        C.cf = n == bits ? a & 1 : 0; C.of = C.cf; C.af = 0; szp(0, w);
        return 0;
    }
}
uint32_t shld(uint32_t a, uint32_t b, uint32_t n, int w)
{
    const uint32_t bits = 8 * (uint32_t)w;
    uint64_t t;
    uint32_t v;
    n &= 31;
    if (!n) return a & m_(w);
    if (n > bits) n %= bits;
    t = (uint64_t)(a & m_(w)) << bits | (b & m_(w));
    v = (uint32_t)(t << n >> bits) & m_(w);
    C.cf = (a & m_(w)) >> (bits - n) & 1; C.of = ((v ^ a) >> (bits - 1)) & 1; C.af = 0;
    szp(v, w);
    return v;
}
uint32_t shrd(uint32_t a, uint32_t b, uint32_t n, int w)
{
    const uint32_t bits = 8 * (uint32_t)w;
    uint64_t t;
    uint32_t v;
    n &= 31;
    if (!n) return a & m_(w);
    if (n > bits) n %= bits;
    t = (uint64_t)(b & m_(w)) << bits | (a & m_(w));
    v = (uint32_t)(t >> n) & m_(w);
    C.cf = t >> (n - 1) & 1; C.of = ((v ^ a) >> (bits - 1)) & 1; C.af = 0;
    szp(v, w);
    return v;
}
void mul(uint32_t a, int w)
{
    uint64_t v = (uint64_t)rg(AX, w) * (a & m_(w));
    if (w == 1) X(AX) = (uint16_t)v; else { rs(AX, w, (uint32_t)v); rs(DX, w, (uint32_t)(v >> 8 * w)); }
    C.cf = C.of = (v >> 8 * w) != 0;
    szp((uint32_t)v, w); C.af = 0;
}
void imul1(uint32_t a, int w)
{
    int64_t v = (int64_t)sx(rg(AX, w), w) * sx(a, w);
    if (w == 1) X(AX) = (uint16_t)v; else { rs(AX, w, (uint32_t)v); rs(DX, w, (uint32_t)((uint64_t)v >> 8 * w)); }
    C.cf = C.of = v != sx((uint32_t)v, w);
    szp((uint32_t)v, w); C.af = 0;
}
uint32_t imul2(uint32_t a, uint32_t b, int w)
{
    int64_t v = (int64_t)sx(a, w) * sx(b, w);
    C.cf = C.of = v != sx((uint32_t)v, w);
    szp((uint32_t)v, w); C.af = 0;
    return (uint32_t)v & m_(w);
}
bool div_(uint32_t a, int w)
{
    uint64_t n = w == 1 ? X(AX) : (uint64_t)rg(DX, w) << 8 * w | rg(AX, w), q;
    a &= m_(w);
    if (!a || (q = n / a) > m_(w)) return false;
    if (w == 1) X(AX) = (uint16_t)((n % a) << 8 | q); else { rs(AX, w, (uint32_t)q); rs(DX, w, (uint32_t)(n % a)); }
    return true;
}
bool idiv_(uint32_t a, int w)
{
    int64_t n = w == 1 ? (int16_t)X(AX) : w == 2 ? (int32_t)((uint32_t)X(DX) << 16 | X(AX)) : (int64_t)((uint64_t)E(DX) << 32 | E(AX));
    int64_t d = sx(a, w), q;
    if (!d || (d == -1 && n == INT64_MIN)) return false;
    q = n / d;
    if (q != sx((uint32_t)q, w)) return false;
    if (w == 1) { L(AX) = (uint8_t)q; H(AX) = (uint8_t)(n % d); } else { rs(AX, w, (uint32_t)q); rs(DX, w, (uint32_t)(n % d)); }
    return true;
}
uint32_t bitop(int op, uint32_t a, uint32_t n, int w)
{
    uint32_t b = 1u << (n & (8 * (uint32_t)w - 1));
    C.cf = (a & b) != 0;
    return op == 1 ? a | b : op == 2 ? a & ~b : op == 3 ? a ^ b : a;
}
uint32_t bsf(uint32_t old, uint32_t a, int w) { a &= m_(w); C.zr = a; return a ? (uint32_t)__builtin_ctz(a) : old; }
uint32_t bsr(uint32_t old, uint32_t a, int w) { a &= m_(w); C.zr = a; return a ? 31u - (uint32_t)__builtin_clz(a) : old; }
void adjust(int op)
{
    uint8_t a = L(AX), c = C.cf;
    if (op == 0x27 || op == 0x2f) {
        int s = op == 0x27 ? 1 : -1;
        bool low = (a & 15) > 9 || C.af;
        C.cf = 0;
        if (low) { C.cf = c || (s > 0 ? a > 0xf9 : a < 6); L(AX) = (uint8_t)(L(AX) + 6 * s); }
        C.af = low;
        if (a > 0x99 || c) { L(AX) = (uint8_t)(L(AX) + 0x60 * s); C.cf = 1; }
        szp(L(AX), 1);
    } else {
        C.af = C.cf = (a & 15) > 9 || C.af;
        if (C.cf) X(AX) = (uint16_t)(op == 0x37 ? X(AX) + 0x106 : X(AX) - 0x106);
        L(AX) &= 15;
        szp(L(AX), 1);
    }
}
void aam(int n) { uint8_t a = L(AX); H(AX) = (uint8_t)(a / n); L(AX) = (uint8_t)(a % n); szp(L(AX), 1); C.cf = C.of = C.af = 0; }
void aad(int n) { X(AX) = (uint8_t)(L(AX) + H(AX) * n); szp(L(AX), 1); C.cf = C.of = C.af = 0; }
void pusha_(int w) { uint32_t sp = E(SP); int i; for (i = 0; i < 8; i++) push(i == SP ? sp : E(i), w); }
void popa_(int w) { int i; for (i = 7; i >= 0; i--) { uint32_t v = pop(w); if (i != SP) rs(i, w, v); } }

void string_(int op, int w, int rep, int seg, bool a32)
{
    const uint32_t m = a32 ? ~0u : 0xffff;
    uint32_t si = E(SI) & m, di = E(DI) & m, n = rep ? E(CX) & m : 1;
    const uint32_t d = C.df ? (uint32_t)-w : (uint32_t)w;
    const uint32_t sb = (uint32_t)C.s[seg] << 4, db = (uint32_t)C.s[ES] << 4;
    uint32_t done = 0;
    for (; done < n;) {
        bool stop = false;
        switch (op) {
        case 0xa4: wr(db + di, w, rd(sb + si, w)); si = (si + d) & m; di = (di + d) & m; break;
        case 0xaa: wr(db + di, w, rg(AX, w)); di = (di + d) & m; break;
        case 0xac: rs(AX, w, rd(sb + si, w)); si = (si + d) & m; break;
        case 0xa6: sbb_(rd(sb + si, w), rd(db + di, w), 0, w); si = (si + d) & m; di = (di + d) & m; stop = true; break;
        case 0xae: sbb_(rg(AX, w), rd(db + di, w), 0, w); di = (di + d) & m; stop = true; break;
        case 0x6e: pc_out(X(DX), w, rd(sb + si, w)); si = (si + d) & m; break;
        case 0x6c: wr(db + di, w, pc_in(X(DX), w)); di = (di + d) & m; break;
        }
        done++;
        if (stop && rep && (!C.zr) != (rep == 0xf3)) break;
    }
    if (a32) { E(SI) = si; E(DI) = di; if (rep) E(CX) -= done; }
    else { X(SI) = (uint16_t)si; X(DI) = (uint16_t)di; if (rep) X(CX) = (uint16_t)(X(CX) - done); }
    C.now += done / 2;
}

void x86_int(int n)
{
    push(flags_get(), 2); push(C.s[CS], 2); push(C.ip, 2);
    C.ifl = C.tf = 0;
    C.ip = (uint16_t)rd((uint32_t)n * 4, 2);
    C.s[CS] = (uint16_t)rd((uint32_t)n * 4 + 2, 2);
}

/* ---- the interpreter ---- */
static int os, as, sg;                      /* operand size, 32-bit addresses, segment prefix or -1 */
static int mod, reg, rm;
static uint32_t ea;

static uint32_t fetch(int w) { uint32_t v = rd(LIN(CS, C.ip), w); C.ip = (uint16_t)(C.ip + w); return v; }
static void modrm(void)
{
    int b = (int)fetch(1), seg = DS;
    uint32_t o = 0;
    mod = b >> 6; reg = b >> 3 & 7; rm = b & 7;
    if (mod == 3) return;
    if (as) {
        int base = rm;
        if (rm == 4) {
            int s = (int)fetch(1), i = s >> 3 & 7;
            base = s & 7;
            if (i != 4) o = E(i) << (s >> 6);
        }
        if (base == 5 && !mod) o += fetch(4);
        else { o += E(base); if (base == SP || base == BP) seg = SS; }
        if (mod == 1) o += (uint32_t)(int8_t)fetch(1); else if (mod == 2) o += fetch(4);
    } else {
        static const int8_t b1[8] = { BX, BX, BP, BP, SI, DI, BP, BX }, b2[8] = { SI, DI, SI, DI, -1, -1, -1, -1 };
        if (rm == 6 && !mod) o = fetch(2);
        else {
            o = X(b1[rm]);
            if (b2[rm] >= 0) o += X(b2[rm]);
            if (b1[rm] == BP) seg = SS;
            if (mod == 1) o += (uint32_t)(int8_t)fetch(1); else if (mod == 2) o += fetch(2);
        }
        o &= 0xffff;
    }
    ea = o;
    rm |= 8 * (sg >= 0 ? sg : seg);          /* the segment travels in rm's upper bits */
}
static uint32_t ge(int w) { return mod == 3 ? rg(rm, w) : rd(LIN(rm >> 3, ea), w); }
static void pe(int w, uint32_t v) { if (mod == 3) rs(rm, w, v); else wr(LIN(rm >> 3, ea), w, v); }
static void near_(uint32_t t) { C.ip = (uint16_t)t; }
static void far_(uint32_t cs, uint32_t ip) { C.s[CS] = (uint16_t)cs; C.ip = (uint16_t)ip; }

static bool two(void)                       /* 0f xx; true: ends a block */
{
    int op = (int)fetch(1), w = os;
    uint32_t n;
    if (op >= 0x80 && op <= 0x8f) { n = (uint32_t)sx(fetch(w), w); if (cc(op & 15)) near_(C.ip + n); return true; }
    if (op >= 0x90 && op <= 0x9f) { modrm(); pe(1, cc(op & 15)); return false; }
    if (op >= 0xc8 && op <= 0xcf) { E(op & 7) = __builtin_bswap32(E(op & 7)); return false; }
    switch (op) {
    case 0xa0: push(C.s[FS], w); break;
    case 0xa1: C.s[FS] = (uint16_t)pop(w); break;
    case 0xa8: push(C.s[GS], w); break;
    case 0xa9: C.s[GS] = (uint16_t)pop(w); break;
    case 0xa3: case 0xab: case 0xb3: case 0xbb:
        modrm(); n = rg(reg, w);
        if (mod != 3) ea += (uint32_t)(sx(n, w) >> (w == 4 ? 5 : 4)) * (uint32_t)w;
        if (!as) ea &= 0xffff;
        n = bitop(op >> 3 & 3, ge(w), n, w);
        if (op != 0xa3) pe(w, n);
        break;
    case 0xba: modrm(); n = bitop(reg & 3, ge(w), fetch(1), w); if (reg & 3) pe(w, n); break;
    case 0xa4: modrm(); n = fetch(1); pe(w, shld(ge(w), rg(reg, w), n, w)); break;
    case 0xa5: modrm(); pe(w, shld(ge(w), rg(reg, w), L(CX), w)); break;
    case 0xac: modrm(); n = fetch(1); pe(w, shrd(ge(w), rg(reg, w), n, w)); break;
    case 0xad: modrm(); pe(w, shrd(ge(w), rg(reg, w), L(CX), w)); break;
    case 0xaf: modrm(); rs(reg, w, imul2(rg(reg, w), ge(w), w)); break;
    case 0xb2: case 0xb4: case 0xb5:
        modrm(); n = rd(LIN(rm >> 3, ea + (uint32_t)w), 2); rs(reg, w, ge(w)); C.s[op == 0xb2 ? SS : op == 0xb4 ? FS : GS] = (uint16_t)n; break;
    case 0xb6: modrm(); rs(reg, w, ge(1)); break;
    case 0xb7: modrm(); rs(reg, w, ge(2)); break;
    case 0xbe: modrm(); rs(reg, w, (uint32_t)sx(ge(1), 1)); break;
    case 0xbf: modrm(); rs(reg, w, (uint32_t)sx(ge(2), 2)); break;
    case 0xbc: modrm(); rs(reg, w, bsf(rg(reg, w), ge(w), w)); break;
    case 0xbd: modrm(); rs(reg, w, bsr(rg(reg, w), ge(w), w)); break;
    case 0x01: modrm(); if (reg == 4) pe(2, 0x10); else x86_bad("0f 01"); break;     /* smsw: real mode */
    case 0x20: modrm(); E(rm & 7) = 0x10; break;
    default: x86_bad("0f");
    }
    return false;
}

static bool one(void)                       /* one instruction; true: it ends a block */
{
    int op, w, rep = 0;
    uint32_t a, b;
    os = 2; as = 0; sg = -1;
    for (;;) {
        op = (int)fetch(1);
        if (op == 0x26) sg = ES; else if (op == 0x2e) sg = CS; else if (op == 0x36) sg = SS; else if (op == 0x3e) sg = DS;
        else if (op == 0x64) sg = FS; else if (op == 0x65) sg = GS; else if (op == 0x66) os = 4; else if (op == 0x67) as = 1;
        else if (op == 0xf2 || op == 0xf3) rep = op; else if (op != 0xf0) break;
    }
    w = op & 1 ? os : 1;
    if (op < 0x40 && (op & 7) < 6) {
        int f = op >> 3;
        switch (op & 7) {
        case 0: case 1: modrm(); a = alu(f, ge(w), rg(reg, w), w); if (f != 7) pe(w, a); break;
        case 2: case 3: modrm(); a = alu(f, rg(reg, w), ge(w), w); if (f != 7) rs(reg, w, a); break;
        default: a = alu(f, rg(AX, w), fetch(w), w); if (f != 7) rs(AX, w, a); break;
        }
        return false;
    }
    switch (op) {
    case 0x06: case 0x0e: case 0x16: case 0x1e: push(C.s[op >> 3], os); return false;
    case 0x07: case 0x17: case 0x1f: C.s[op >> 3] = (uint16_t)pop(os); return false;
    case 0x0f: return two();
    case 0x27: case 0x2f: case 0x37: case 0x3f: adjust(op); return false;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: rs(op & 7, os, inc(rg(op & 7, os), os)); return false;
    case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f: rs(op & 7, os, dec(rg(op & 7, os), os)); return false;
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: push(rg(op & 7, os), os); return false;
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f: a = pop(os); rs(op & 7, os, a); return false;
    case 0x60: pusha_(os); return false;
    case 0x61: popa_(os); return false;
    case 0x68: push(fetch(os), os); return false;
    case 0x6a: push((uint32_t)sx(fetch(1), 1), os); return false;
    case 0x69: modrm(); a = ge(os); b = fetch(os); rs(reg, os, imul2(a, b, os)); return false;
    case 0x6b: modrm(); a = ge(os); b = (uint32_t)sx(fetch(1), 1); rs(reg, os, imul2(a, b, os)); return false;
    case 0x6c: case 0x6d: case 0x6e: case 0x6f: string_(op & 0xfe, w, rep, sg >= 0 ? sg : DS, as); return true;
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
        a = (uint32_t)sx(fetch(1), 1); if (cc(op & 15)) near_(C.ip + a); return true;
    case 0x80: case 0x81: case 0x82: case 0x83:
        modrm(); a = ge(w); b = op == 0x83 ? (uint32_t)sx(fetch(1), 1) : fetch(w); a = alu(reg, a, b, w); if (reg != 7) pe(w, a); return false;
    case 0x84: case 0x85: modrm(); logic(ge(w) & rg(reg, w), w); return false;
    case 0x86: case 0x87: modrm(); a = ge(w); pe(w, rg(reg, w)); rs(reg, w, a); return false;
    case 0x88: case 0x89: modrm(); pe(w, rg(reg, w)); return false;
    case 0x8a: case 0x8b: modrm(); rs(reg, w, ge(w)); return false;
    case 0x8c: modrm(); pe(mod == 3 ? os : 2, C.s[reg]); return false;
    case 0x8d: modrm(); rs(reg, os, ea); return false;
    case 0x8e: modrm(); C.s[reg] = (uint16_t)ge(2); return false;
    case 0x8f: a = pop(os); modrm(); pe(os, a); return false;
    case 0x90: return false;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: a = rg(AX, os); rs(AX, os, rg(op & 7, os)); rs(op & 7, os, a); return false;
    case 0x98: if (os == 4) E(AX) = (uint32_t)(int16_t)X(AX); else X(AX) = (uint16_t)(int8_t)L(AX); return false;
    case 0x99: rs(DX, os, sx(rg(AX, os), os) < 0 ? ~0u : 0); return false;
    case 0x9a: a = fetch(os); b = fetch(2); push(C.s[CS], os); push(C.ip, os); far_(b, a); return true;
    case 0x9b: return false;
    case 0x9c: push(flags_get(), os); return false;
    case 0x9d: flags_set(pop(os), os); return true;
    case 0x9e: { uint8_t of = C.of; flags_set((flags_get() & 0xff00) | H(AX), 2); C.of = of; return false; }
    case 0x9f: H(AX) = (uint8_t)flags_get(); return false;
    case 0xa0: case 0xa1: a = fetch(as ? 4 : 2); rs(AX, w, rd(LIN(sg >= 0 ? sg : DS, a), w)); return false;
    case 0xa2: case 0xa3: a = fetch(as ? 4 : 2); wr(LIN(sg >= 0 ? sg : DS, a), w, rg(AX, w)); return false;
    case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
        string_(op & 0xfe, w, rep, sg >= 0 ? sg : DS, as); return false;
    case 0xa8: case 0xa9: logic(rg(AX, w) & fetch(w), w); return false;
    case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7: rs(op & 7, 1, fetch(1)); return false;
    case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf: rs(op & 7, os, fetch(os)); return false;
    case 0xc0: case 0xc1: modrm(); a = ge(w); pe(w, shift(reg, a, fetch(1), w)); return false;
    case 0xd0: case 0xd1: modrm(); pe(w, shift(reg, ge(w), 1, w)); return false;
    case 0xd2: case 0xd3: modrm(); pe(w, shift(reg, ge(w), L(CX), w)); return false;
    case 0xc2: a = fetch(2); near_(pop(os)); X(SP) = (uint16_t)(X(SP) + a); return true;
    case 0xc3: near_(pop(os)); return true;
    case 0xc4: case 0xc5: modrm(); a = ge(os); b = rd(LIN(rm >> 3, ea + (uint32_t)os), 2); rs(reg, os, a); C.s[op == 0xc4 ? ES : DS] = (uint16_t)b; return false;
    case 0xc6: case 0xc7: modrm(); pe(w, fetch(w)); return false;
    case 0xc8: a = fetch(2); if (fetch(1)) x86_bad("enter"); push(rg(BP, os), os); X(BP) = X(SP); X(SP) = (uint16_t)(X(SP) - a); return false;
    case 0xc9: X(SP) = X(BP); rs(BP, os, pop(os)); return false;
    case 0xca: a = fetch(2); b = pop(os); far_(pop(os), b); X(SP) = (uint16_t)(X(SP) + a); return true;
    case 0xcb: b = pop(os); far_(pop(os), b); return true;
    case 0xcc: x86_int(3); return true;
    case 0xcd: x86_int((int)fetch(1)); return true;
    case 0xce: if (C.of) x86_int(4); return true;
    case 0xcf: b = pop(os); a = pop(os); far_(a, b); flags_set(pop(os), os); return true;
    case 0xd4: aam((int)fetch(1)); return false;
    case 0xd5: aad((int)fetch(1)); return false;
    case 0xd6: L(AX) = C.cf ? 0xff : 0; return false;
    case 0xd7: L(AX) = (uint8_t)rd(LIN(sg >= 0 ? sg : DS, (X(BX) + L(AX)) & 0xffff), 1); return false;
    case 0xe0: case 0xe1: case 0xe2:
        a = (uint32_t)sx(fetch(1), 1);
        b = as ? --E(CX) : --X(CX);
        if (b && (op == 0xe2 || !C.zr == (op == 0xe1))) near_(C.ip + a);
        return true;
    case 0xe3: a = (uint32_t)sx(fetch(1), 1); if (!(as ? E(CX) : X(CX))) near_(C.ip + a); return true;
    case 0xe4: case 0xe5: rs(AX, w, pc_in((uint16_t)fetch(1), w)); return true;
    case 0xe6: case 0xe7: pc_out((uint16_t)fetch(1), w, rg(AX, w)); return true;
    case 0xe8: a = fetch(os); push(C.ip, os); near_(C.ip + a); return true;
    case 0xe9: a = fetch(os); near_(C.ip + a); return true;
    case 0xea: a = fetch(os); b = fetch(2); far_(b, a); return true;
    case 0xeb: a = (uint32_t)sx(fetch(1), 1); near_(C.ip + a); return true;
    case 0xec: case 0xed: rs(AX, w, pc_in(X(DX), w)); return true;
    case 0xee: case 0xef: pc_out(X(DX), w, rg(AX, w)); return true;
    case 0xf4: C.halted = true; return true;
    case 0xf5: C.cf ^= 1; return false;
    case 0xf6: case 0xf7:
        modrm();
        switch (reg) {
        case 0: case 1: a = ge(w); logic(a & fetch(w), w); break;
        case 2: pe(w, ~ge(w)); break;
        case 3: a = ge(w); pe(w, sbb_(0, a, 0, w)); break;
        case 4: mul(ge(w), w); break;
        case 5: imul1(ge(w), w); break;
        default: if (!(reg == 6 ? div_(ge(w), w) : idiv_(ge(w), w))) { x86_bad("divide error"); x86_int(0); return true; }
        }
        return false;
    case 0xf8: C.cf = 0; return false;
    case 0xf9: C.cf = 1; return false;
    case 0xfa: C.ifl = 0; return false;
    case 0xfb: x86_ints_on(); return true;
    case 0xfc: C.df = 0; return false;
    case 0xfd: C.df = 1; return false;
    case 0xfe: modrm(); pe(1, reg ? dec(ge(1), 1) : inc(ge(1), 1)); return false;
    case 0xff:
        modrm();
        switch (reg) {
        case 0: pe(os, inc(ge(os), os)); return false;
        case 1: pe(os, dec(ge(os), os)); return false;
        case 2: a = ge(os); push(C.ip, os); near_(a); return true;
        case 3: a = ge(os); b = rd(LIN(rm >> 3, ea + (uint32_t)os), 2); push(C.s[CS], os); push(C.ip, os); far_(b, a); return true;
        case 4: near_(ge(os)); return true;
        case 5: a = ge(os); b = rd(LIN(rm >> 3, ea + (uint32_t)os), 2); far_(b, a); return true;
        case 6: push(ge(os), os); return false;
        }
        break;
    }
    x86_bad("unknown instruction");
    return true;
}
void x86_one(void);
void x86_one(void) { C.now++; one(); }        /* for the test */
void x86_step(void)
{
    bool end;
    if (x86_seen) x86_seen[LIN(CS, C.ip) & 0xfffff] = C.s[CS];
    do {
        C.now++;
        if (x86_on_call) {
            uint32_t a = LIN(CS, C.ip);
            uint8_t op = (uint8_t)rd(a, 1);
            bool call = op == 0xe8 || op == 0x9a || (op == 0xff && (rd(a + 1, 1) >> 4 & 3) == 1 && (rd(a + 1, 1) & 0x38) != 0) || (op >= 0x26 && op <= 0x66 && rd(a + 1, 1) == 0xff && (rd(a + 2, 1) & 0x30) == 0x10);
            end = one();
            if (call) x86_on_call();
        } else end = one();
    } while (!end);
}
void x86_run_until(uint64_t when)
{
    while (C.now < when) {
        if (x86_due()) { pc_events(); continue; }
        if (C.halted) { C.now = C.next < when ? C.next : when; continue; }
        if (C.s[CS] >= 0xf000) { pc_rom(); continue; }
        if (x86_use_rec && x86_rec_run(when)) continue;
        if (x86_on_hook) { int i; for (i = 0; i < 6; i++) if (x86_hook[i] == LIN(CS, C.ip)) x86_on_hook(i); }
        x86_step();
    }
}
