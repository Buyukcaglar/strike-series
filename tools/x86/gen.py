# SPDX-License-Identifier: GPL-3.0-or-later
"""Recompile a real-mode 16-bit program to C.

    python tools/x86/gen.py PROG.BIN OUT_DIR [--seeds FILE]

Every block (from a jump target to the next instruction that transfers control) becomes a C function that calls the
helpers of src/dos/x86.h, the ones the interpreter uses.  A block runs only while its original bytes are in memory:
code that the program changes or replaces goes to the interpreter.  SEEDS: addresses found by running the program
(segment:offset from the start of the image), one a line.
"""
import argparse
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from explore import Program, explore, seeds_of        # noqa: E402

R = ['AX', 'CX', 'DX', 'BX', 'SP', 'BP', 'SI', 'DI']
S = ['ES', 'CS', 'SS', 'DS', 'FS', 'GS']


class Unknown(Exception):
    pass


def s8(b):
    return b - 256 if b > 127 else b


def h(v):
    return hex(v) if v > 9 else str(v)


class Insn:
    """one instruction at b[0:], as C text; mirrors one() in src/dos/x86.c"""

    def __init__(self, b, ip):
        self.b, self.at, self.ip = b, 0, ip
        self.os, self.a32, self.sg = 2, False, None
        self.end = False
        self.c = self.one()

    def f(self, w):
        v = int.from_bytes(self.b[self.at:self.at + w], 'little')
        self.at += w
        return v

    def next(self):
        return (self.ip + self.at) & 0xffff

    def modrm(self):
        m = self.f(1)
        self.mod, self.reg, self.rm = m >> 6, m >> 3 & 7, m & 7
        if self.mod == 3:
            return
        seg, t, d = 'DS', [], 0
        if self.a32:
            base = self.rm
            if self.rm == 4:
                x = self.f(1)
                base = x & 7
                if (x >> 3 & 7) != 4:
                    t.append('(E(%s) << %d)' % (R[x >> 3 & 7], x >> 6))
            if base == 5 and not self.mod:
                d += self.f(4)
            else:
                t.append('E(%s)' % R[base])
                if base in (4, 5):
                    seg = 'SS'
            if self.mod == 1:
                d += s8(self.f(1))
            elif self.mod == 2:
                d += self.f(4)
            d &= 0xffffffff
            self.off = ' + '.join(t + ([h(d) + 'u'] if d or not t else []))
        else:
            if self.rm == 6 and not self.mod:
                d = self.f(2)
            else:
                t = [['X(BX)', 'X(SI)'], ['X(BX)', 'X(DI)'], ['X(BP)', 'X(SI)'], ['X(BP)', 'X(DI)'], ['X(SI)'], ['X(DI)'],
                     ['X(BP)'], ['X(BX)']][self.rm]
                if t[0] == 'X(BP)':
                    seg = 'SS'
                if self.mod == 1:
                    d = s8(self.f(1))
                elif self.mod == 2:
                    d = self.f(2)
            d &= 0xffff
            e = ' + '.join(t + ([h(d)] if d or not t else []))
            self.off = e if len(t) + (d != 0) <= 1 or not t else '(uint16_t)(%s)' % e
        self.seg = self.sg or seg

    def addr(self, plus=0):
        return 'LIN(%s, %s%s)' % (self.seg, self.off, ' + %d' % plus if plus else '')

    def ge(self, w):
        return 'rg(%s, %d)' % (R[self.rm], w) if self.mod == 3 and w > 1 else 'rg(%d, 1)' % self.rm if self.mod == 3 else 'rd(%s, %d)' % (self.addr(), w)

    def pe(self, w, v):
        if self.mod == 3:
            return 'rs(%d, %d, %s);' % (self.rm, w, v)
        return '{ uint32_t v = %s; wr(%s, %d, v); }' % (v, self.addr(), w)

    def rmw(self, w, fn):
        """read, change, write back: the address is taken once"""
        if self.mod == 3:
            return 'rs(%d, %d, %s);' % (self.rm, w, fn('rg(%d, %d)' % (self.rm, w)))
        return '{ uint32_t p = %s, v = %s; wr(p, %d, v); }' % (self.addr(), fn('rd(p, %d)' % w), w)

    def jump(self, t):
        return 'C.ip = %s;' % h(t & 0xffff)

    def sib(self):
        return self.sg or 'DS'

    def one(self):
        rep = 0
        while True:
            op = self.f(1)
            if op in (0x26, 0x2e, 0x36, 0x3e):
                self.sg = S[op >> 3 & 3]
            elif op in (0x64, 0x65):
                self.sg = S[op - 0x60]
            elif op == 0x66:
                self.os = 4
            elif op == 0x67:
                self.a32 = True
            elif op in (0xf2, 0xf3):
                rep = op
            elif op != 0xf0:
                break
        o = self.os
        w = o if op & 1 else 1
        if op < 0x40 and (op & 7) < 6:
            f, k = op >> 3, op & 7
            if k < 4:
                self.modrm()
            g = 'rg(%d, %d)' % (self.reg, w) if k < 4 else ''
            fn = lambda a, b: 'alu(%d, %s, %s, %d)' % (f, a, b, w)
            if k < 2:
                return fn(self.ge(w), g) + ';' if f == 7 else self.rmw(w, lambda a: fn(a, g))
            if k < 4:
                if f in (6, 3) and self.mod == 3 and self.reg == self.rm and f == 6:
                    return 'rs(%d, %d, logic(0, %d));' % (self.reg, w, w)
                return fn(g, self.ge(w)) + ';' if f == 7 else 'rs(%d, %d, %s);' % (self.reg, w, fn(g, self.ge(w)))
            e = fn('rg(0, %d)' % w, h(self.f(w)) + 'u')
            return e + ';' if f == 7 else 'rs(0, %d, %s);' % (w, e)
        hi, lo = op >> 4, op & 7
        if op in (6, 0xe, 0x16, 0x1e):
            return 'push(C.s[%s], %d);' % (S[op >> 3], o)
        if op in (7, 0x17, 0x1f):
            return 'C.s[%s] = (uint16_t)pop(%d);' % (S[op >> 3], o)
        if op == 0x0f:
            return self.two()
        if op in (0x27, 0x2f, 0x37, 0x3f):
            return 'adjust(%d);' % op
        if hi == 4:
            return 'rs(%d, %d, %s(rg(%d, %d), %d));' % (lo, o, 'dec' if op & 8 else 'inc', lo, o, o)
        if hi == 5:
            return '{ uint32_t v = pop(%d); rs(%d, %d, v); }' % (o, lo, o) if op & 8 else 'push(rg(%d, %d), %d);' % (lo, o, o)
        if op == 0x60:
            return 'pusha_(%d);' % o
        if op == 0x61:
            return 'popa_(%d);' % o
        if op == 0x68:
            return 'push(%su, %d);' % (h(self.f(o)), o)
        if op == 0x6a:
            return 'push((uint32_t)%d, %d);' % (s8(self.f(1)), o)
        if op in (0x69, 0x6b):
            self.modrm()
            a = self.ge(o)
            return 'rs(%d, %d, imul2(%s, (uint32_t)%d, %d));' % (self.reg, o, a, s8(self.f(1)) if op == 0x6b else self.f(o), o)
        if op in (0x6c, 0x6d, 0x6e, 0x6f):
            self.end = True
            return 'C.ip = %s; string_(%d, %d, %d, %s, %d);' % (h(self.next()), op & 0xfe, w, rep, self.sib(), self.a32)
        if hi == 7:
            t = s8(self.f(1))
            self.end = True
            return 'C.ip = cc(%d) ? %s : %s;' % (op & 15, h((self.next() + t) & 0xffff), h(self.next()))
        if 0x80 <= op <= 0x83:
            self.modrm()
            a = self.ge(w)
            v = s8(self.f(1)) & (1 << 8 * w) - 1 if op == 0x83 else self.f(w)
            if self.reg == 7:
                return 'alu(7, %s, %su, %d);' % (a, h(v), w)
            return self.rmw(w, lambda x: 'alu(%d, %s, %su, %d)' % (self.reg, x, h(v), w))
        if op in (0x84, 0x85):
            self.modrm()
            return 'logic(%s & rg(%d, %d), %d);' % (self.ge(w), self.reg, w, w)
        if op in (0x86, 0x87):
            self.modrm()
            return '{ uint32_t a = %s, b = rg(%d, %d); %s rs(%d, %d, a); }' % (self.ge(w), self.reg, w, self.pe(w, 'b'), self.reg, w)
        if op in (0x88, 0x89):
            self.modrm()
            return self.pe(w, 'rg(%d, %d)' % (self.reg, w))
        if op in (0x8a, 0x8b):
            self.modrm()
            return 'rs(%d, %d, %s);' % (self.reg, w, self.ge(w))
        if op == 0x8c:
            self.modrm()
            return self.pe(o if self.mod == 3 else 2, 'C.s[%s]' % S[self.reg])
        if op == 0x8d:
            self.modrm()
            return 'rs(%d, %d, %s);' % (self.reg, o, self.off)
        if op == 0x8e:
            self.modrm()
            return 'C.s[%s] = (uint16_t)%s;' % (S[self.reg], self.ge(2))
        if op == 0x8f:
            self.modrm()
            return '{ uint32_t x = pop(%d); %s }' % (o, self.pe(o, 'x'))
        if op in (0x90, 0x9b):
            return ''
        if 0x91 <= op <= 0x97:
            return '{ uint32_t a = rg(0, %d); rs(0, %d, rg(%d, %d)); rs(%d, %d, a); }' % (o, o, lo, o, lo, o)
        if op == 0x98:
            return 'E(AX) = (uint32_t)(int16_t)X(AX);' if o == 4 else 'X(AX) = (uint16_t)(int8_t)L(AX);'
        if op == 0x99:
            return 'rs(DX, %d, sx(rg(AX, %d), %d) < 0 ? ~0u : 0);' % (o, o, o)
        if op == 0x9a:
            a, b = self.f(o), self.f(2)
            self.end = True
            return 'push(C.s[CS], %d); push(%s, %d); C.s[CS] = %s; C.ip = %s;' % (o, h(self.next()), o, h(b), h(a))
        if op == 0x9c:
            return 'push(flags_get(), %d);' % o
        if op == 0x9d:
            self.end = True
            return 'C.ip = %s; flags_set(pop(%d), %d);' % (h(self.next()), o, o)
        if op == 0x9e:
            return '{ uint8_t of = C.of; flags_set((flags_get() & 0xff00) | H(AX), 2); C.of = of; }'
        if op == 0x9f:
            return 'H(AX) = (uint8_t)flags_get();'
        if op in (0xa0, 0xa1):
            return 'rs(AX, %d, rd(LIN(%s, %s), %d));' % (w, self.sib(), h(self.f(4 if self.a32 else 2)), w)
        if op in (0xa2, 0xa3):
            return 'wr(LIN(%s, %s), %d, rg(AX, %d));' % (self.sib(), h(self.f(4 if self.a32 else 2)), w, w)
        if op in (0xa8, 0xa9):
            return 'logic(rg(AX, %d) & %su, %d);' % (w, h(self.f(w)), w)
        if 0xa4 <= op <= 0xaf:
            if not rep and not self.a32 and op in (0xa4, 0xa5, 0xaa, 0xab, 0xac, 0xad):
                d = '(uint16_t)(C.df ? -%d : %d)' % (w, w)
                k = op & 0xfe
                si, di = 'X(SI) = (uint16_t)(X(SI) + %s);' % d, 'X(DI) = (uint16_t)(X(DI) + %s);' % d
                src = 'rd(LIN(%s, X(SI)), %d)' % (self.sib(), w)
                if k == 0xa4:
                    return 'wr(LIN(ES, X(DI)), %d, %s); %s %s' % (w, src, si, di)
                if k == 0xaa:
                    return 'wr(LIN(ES, X(DI)), %d, rg(AX, %d)); %s' % (w, w, di)
                return 'rs(AX, %d, %s); %s' % (w, src, si)
            return 'string_(%d, %d, %d, %s, %d);' % (op & 0xfe, w, rep, self.sib(), self.a32)
        if hi == 11:
            return 'rs(%d, %d, %su);' % (lo, o, h(self.f(o))) if op & 8 else 'rs(%d, 1, %s);' % (lo, h(self.f(1)))
        if op in (0xc0, 0xc1, 0xd0, 0xd1, 0xd2, 0xd3):
            self.modrm()
            self.ge(w)
            n = self.f(1) if op < 0xd0 else 1 if op < 0xd2 else None
            if n is not None and self.reg in (4, 5, 6, 7) and 0 < (n & 31) < 8 * w:
                fn = {4: 'shl1', 6: 'shl1', 5: 'shr1', 7: 'sar1'}[self.reg]
                return self.rmw(w, lambda a: '%s(%s, %d, %d)' % (fn, a, n & 31, w))
            return self.rmw(w, lambda a: 'shift(%d, %s, %s, %d)' % (self.reg, a, 'L(CX)' if n is None else n, w))
        if op in (0xc2, 0xc3):
            n = self.f(2) if op == 0xc2 else 0
            self.end = True
            return 'C.ip = (uint16_t)pop(%d);' % o + (' X(SP) = (uint16_t)(X(SP) + %d);' % n if n else '')
        if op in (0xc4, 0xc5):
            self.modrm()
            return '{ uint32_t a = %s, b = rd(%s, 2); rs(%d, %d, a); C.s[%s] = (uint16_t)b; }' % (
                self.ge(o), self.addr(o), self.reg, o, 'ES' if op == 0xc4 else 'DS')
        if op in (0xc6, 0xc7):
            self.modrm()
            return self.pe(w, h(self.f(w)) + 'u')
        if op == 0xc9:
            return 'X(SP) = X(BP); rs(BP, %d, pop(%d));' % (o, o)
        if op in (0xca, 0xcb):
            n = self.f(2) if op == 0xca else 0
            self.end = True
            return 'C.ip = (uint16_t)pop(%d); C.s[CS] = (uint16_t)pop(%d);' % (o, o) + (' X(SP) = (uint16_t)(X(SP) + %d);' % n if n else '')
        if op == 0xcd:
            n = self.f(1)
            self.end = True
            return 'C.ip = %s; x86_int(%s);' % (h(self.next()), h(n))
        if op == 0xcf:
            self.end = True
            return '{ uint32_t b = pop(%d), a = pop(%d); C.s[CS] = (uint16_t)a; C.ip = (uint16_t)b; flags_set(pop(%d), %d); }' % (o, o, o, o)
        if op in (0xd4, 0xd5):
            return '%s(%d);' % ('aam' if op == 0xd4 else 'aad', self.f(1))
        if op == 0xd7:
            return 'L(AX) = (uint8_t)rd(LIN(%s, (uint16_t)(X(BX) + L(AX))), 1);' % self.sib()
        if op in (0xe0, 0xe1, 0xe2):
            t = s8(self.f(1))
            self.end = True
            c = '--%s(CX)' % ('E' if self.a32 else 'X')
            c += '' if op == 0xe2 else ' && C.zr' if op == 0xe0 else ' && !C.zr'
            return 'C.ip = %s ? %s : %s;' % (c, h((self.next() + t) & 0xffff), h(self.next()))
        if op == 0xe3:
            t = s8(self.f(1))
            self.end = True
            return 'C.ip = !%s(CX) ? %s : %s;' % ('E' if self.a32 else 'X', h((self.next() + t) & 0xffff), h(self.next()))
        if op in (0xe4, 0xe5, 0xec, 0xed, 0xe6, 0xe7, 0xee, 0xef):
            p = 'X(DX)' if op & 8 else h(self.f(1))
            self.end = True
            return 'C.ip = %s; ' % h(self.next()) + ('pc_out(%s, %d, rg(AX, %d));' % (p, w, w) if op & 2 else 'rs(AX, %d, pc_in(%s, %d));' % (w, p, w))
        if op in (0xe8, 0xe9):
            t = self.f(o)
            self.end = True
            return ('push(%s, %d); ' % (h(self.next()), o) if op == 0xe8 else '') + self.jump(self.next() + t)
        if op == 0xea:
            a, b = self.f(o), self.f(2)
            self.end = True
            return 'C.s[CS] = %s; C.ip = %s;' % (h(b), h(a))
        if op == 0xeb:
            t = s8(self.f(1))
            self.end = True
            return self.jump(self.next() + t)
        if op == 0xf4:
            self.end = True
            return 'C.ip = %s; C.halted = true;' % h(self.next())
        if op in (0xf5, 0xf8, 0xf9, 0xfa, 0xfc, 0xfd):
            return {0xf5: 'C.cf ^= 1;', 0xf8: 'C.cf = 0;', 0xf9: 'C.cf = 1;', 0xfa: 'C.ifl = 0;', 0xfc: 'C.df = 0;', 0xfd: 'C.df = 1;'}[op]
        if op == 0xfb:
            self.end = True
            return 'C.ip = %s; x86_ints_on();' % h(self.next())
        if op in (0xf6, 0xf7):
            self.modrm()
            a = self.ge(w)
            if self.reg < 2:
                return 'logic(%s & %su, %d);' % (a, h(self.f(w)), w)
            if self.reg == 2:
                return self.rmw(w, lambda x: '~%s' % x)
            if self.reg == 3:
                return self.rmw(w, lambda x: 'sbb_(0, %s, 0, %d)' % (x, w))
            if self.reg < 6:
                return '%s(%s, %d);' % ('mul' if self.reg == 4 else 'imul1', a, w)
            return 'if (!%s(%s, %d)) { x86_bad("divide error"); C.ip = %s; x86_int(0); return; }' % (
                'div_' if self.reg == 6 else 'idiv_', a, w, h(self.next()))
        if op == 0xfe:
            self.modrm()
            return self.rmw(1, lambda x: '%s(%s, 1)' % ('dec' if self.reg else 'inc', x))
        if op == 0xff:
            self.modrm()
            if self.reg < 2:
                return self.rmw(o, lambda x: '%s(%s, %d)' % ('dec' if self.reg else 'inc', x, o))
            a = self.ge(o)
            if self.reg == 6:
                return 'push(%s, %d);' % (a, o)
            self.end = True
            if self.reg == 2:
                return '{ uint32_t a = %s; push(%s, %d); C.ip = (uint16_t)a; }' % (a, h(self.next()), o)
            if self.reg == 4:
                return 'C.ip = (uint16_t)%s;' % a
            if self.reg in (3, 5) and self.mod != 3:
                return '{ uint32_t a = %s, b = rd(%s, 2); %sC.s[CS] = (uint16_t)b; C.ip = (uint16_t)a; }' % (
                    a, self.addr(o), 'push(C.s[CS], %d); push(%s, %d); ' % (o, h(self.next()), o) if self.reg == 3 else '')
        raise Unknown('%02x' % op)

    def two(self):
        op, w = self.f(1), self.os
        if op >> 4 == 8:
            t = self.f(w)
            self.end = True
            return 'C.ip = cc(%d) ? %s : %s;' % (op & 15, h((self.next() + t) & 0xffff), h(self.next()))
        if 0xc8 <= op <= 0xcf:
            return 'E(%s) = __builtin_bswap32(E(%s));' % (R[op & 7], R[op & 7])
        if op in (0xa0, 0xa8):
            return 'push(C.s[%s], %d);' % ('GS' if op & 8 else 'FS', w)
        if op in (0xa1, 0xa9):
            return 'C.s[%s] = (uint16_t)pop(%d);' % ('GS' if op & 8 else 'FS', w)
        self.modrm()
        g = 'rg(%d, %d)' % (self.reg, w)
        if op >> 4 == 9:
            return self.pe(1, 'cc(%d)' % (op & 15))
        if op in (0xa3, 0xab, 0xb3, 0xbb):
            k = op >> 3 & 3
            if self.mod != 3:
                self.off = '(%s)(%s + (uint32_t)(sx(%s, %d) >> %d) * %d)' % ('uint32_t' if self.a32 else 'uint16_t', self.off, g, w, 5 if w == 4 else 4, w)
            if not k:
                return 'bitop(0, %s, %s, %d);' % (self.ge(w), g, w)
            return self.rmw(w, lambda a: 'bitop(%d, %s, %s, %d)' % (k, a, g, w))
        if op == 0xba:
            a, n = self.ge(w), self.f(1)
            if self.reg == 4:
                return 'bitop(0, %s, %d, %d);' % (a, n, w)
            return self.rmw(w, lambda x: 'bitop(%d, %s, %d, %d)' % (self.reg & 3, x, n, w))
        if op in (0xa4, 0xa5, 0xac, 0xad):
            n = 'L(CX)' if op & 1 else self.f(1)
            return self.rmw(w, lambda a: '%s(%s, %s, %s, %d)' % ('shrd' if op & 8 else 'shld', a, g, n, w))
        a = self.ge(w)
        if op == 0xaf:
            return 'rs(%d, %d, imul2(%s, %s, %d));' % (self.reg, w, g, a, w)
        if op in (0xb2, 0xb4, 0xb5):
            return '{ uint32_t a = %s, b = rd(%s, 2); rs(%d, %d, a); C.s[%s] = (uint16_t)b; }' % (
                a, self.addr(w), self.reg, w, {0xb2: 'SS', 0xb4: 'FS', 0xb5: 'GS'}[op])
        if op in (0xb6, 0xb7):
            return 'rs(%d, %d, %s);' % (self.reg, w, self.ge(op - 0xb5))
        if op in (0xbe, 0xbf):
            return 'rs(%d, %d, (uint32_t)sx(%s, %d));' % (self.reg, w, self.ge(op - 0xbd), op - 0xbd)
        if op in (0xbc, 0xbd):
            return 'rs(%d, %d, %s(%s, %s, %d));' % (self.reg, w, 'bsr' if op & 1 else 'bsf', g, a, w)
        raise Unknown('0f %02x' % op)


LOAD = 0x810            # where src/dos/pc.c puts the program (a segment)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('prog')
    ap.add_argument('out')
    ap.add_argument('--seeds')
    arg = ap.parse_args()
    p = Program(arg.prog)
    seeds = seeds_of(arg.seeds) if arg.seeds and os.path.exists(arg.seeds) else []
    ins, leaders, _ = explore(p, seeds)
    for a in p.relocs:                                   # as the loader leaves the program in memory
        v = int.from_bytes(p.image[a:a + 2], 'little') + LOAD
        p.image[a:a + 2] = (v & 0xffff).to_bytes(2, 'little')
    os.makedirs(arg.out, exist_ok=True)
    for old in glob.glob(os.path.join(arg.out, '*.c')):
        os.remove(old)
    blocks, text, n, skipped = [], [], 0, []

    def flush():
        with open(os.path.join(arg.out, 'code_%02d.c' % n), 'w', newline='\n') as f:
            f.write('#include "x86.h"\n' + ''.join(text))
        text.clear()
    for s, o in sorted(leaders):
        at, lines, cnt = o, [], 0
        try:
            while True:
                a = s * 16 + at
                if a >= len(p.image):
                    raise Unknown('outside')
                i = Insn(bytes(p.image[a:a + 15]), at)
                cnt += 1
                at += i.at
                if i.c:
                    lines.append('    ' + i.c + '\n')
                if i.end:
                    break
                if cnt > 400 or at > 0xffff:
                    raise Unknown('long')
        except Unknown as e:
            skipped.append('%04x:%04x %s' % (s, o, e))
            continue
        blocks.append((s, o, at - o))
        text.append('void b_%04x_%04x(void)\n{\n    C.now += %d;\n%s}\n' % (s, o, cnt, ''.join(lines)))
        if len(text) >= 400:
            flush()
            n += 1
    flush()
    with open(os.path.join(arg.out, 'table.c'), 'w', newline='\n') as f:
        f.write('#include "rec.h"\n' + ''.join('void b_%04x_%04x(void);\n' % b[:2] for b in blocks))
        f.write('const RecBlock rec_blocks[] = {\n' + ''.join('{ b_%04x_%04x, 0x%x, 0x%x, %d },\n' % (s, o, s, o, l) for s, o, l in blocks) + '};\n')
        f.write('const int rec_count = %d;\n' % len(blocks))
    print('%d blocks, %d instructions reached, %d blocks left to the interpreter' % (len(blocks), len(ins), len(skipped)))
    for s in skipped[:20]:
        print('  ' + s)


if __name__ == '__main__':
    main()
