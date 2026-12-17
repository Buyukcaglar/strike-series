# SPDX-License-Identifier: GPL-3.0-or-later
"""Find the code of a real-mode 16-bit program: everything reachable from its entry and from given addresses.

    python tools/x86/explore.py PROG.BIN [SEEDS]      a listing on stdout

Addresses are (segment, offset) with the segment counted from the start of the image.
"""
import struct
import sys

import capstone
from capstone import x86

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
md.detail = True
JCC = {'jo', 'jno', 'jb', 'jae', 'je', 'jne', 'jbe', 'ja', 'js', 'jns', 'jp', 'jnp', 'jl', 'jge', 'jle', 'jg', 'jcxz',
       'jecxz', 'loop', 'loope', 'loopne'}
END = {'ret', 'retf', 'iret', 'jmp', 'ljmp', 'iretd', 'retfd', 'hlt'}


class Program:
    def __init__(self, path):
        d = open(path, 'rb').read()
        h = struct.unpack_from('<14H', d)
        self.image = bytearray(d[h[4] * 16:])
        self.entry, self.stack = (h[11], h[10]), (h[7], h[8])
        self.minalloc = h[5]
        self.relocs = set()
        for i in range(h[3]):
            o, s = struct.unpack_from('<HH', d, h[12] + 4 * i)
            self.relocs.add(s * 16 + o)

    def decode(self, s, o):
        a = s * 16 + o
        return next(md.disasm(bytes(self.image[a:a + 15]), o), None)


def explore(p, seeds=()):
    """{(segment, offset): instruction}, the starts of blocks, the starts of routines"""
    insns, leaders, calls = {}, set(), set()
    todo = [p.entry, *seeds]
    leaders.update(todo)
    calls.update(todo)
    while todo:
        s, o = todo.pop()
        while (s, o) not in insns:
            i = p.decode(s, o)
            if i is None:
                break
            insns[s, o] = i
            m = i.mnemonic
            n = (o + i.size) & 0xffff
            op = i.operands
            if m in JCC or m in ('call', 'jmp', 'lcall', 'ljmp'):
                t = None
                if len(op) == 1 and op[0].type == x86.X86_OP_IMM:
                    t = s, op[0].imm & 0xffff
                elif len(op) == 2 and op[0].type == x86.X86_OP_IMM:
                    t = op[0].imm & 0xffff, op[1].imm & 0xffff
                if t:
                    leaders.add(t)
                    todo.append(t)
                    if 'call' in m:
                        calls.add(t)
                if m not in END:
                    leaders.add((s, n))
            if m in END:
                break
            o = n
    return insns, leaders, calls


def seeds_of(path):
    out = []
    for line in open(path):
        line = line.split('#')[0].strip()
        if line:
            s, o = line.split(':')
            out.append((int(s, 16), int(o, 16)))
    return out


if __name__ == '__main__':
    p = Program(sys.argv[1])
    ins, lead, calls = explore(p, seeds_of(sys.argv[2]) if len(sys.argv) > 2 else ())
    last = None
    for (s, o) in sorted(ins):
        i = ins[s, o]
        if last != (s, o):
            print()
        if (s, o) in calls:
            print('sub_%04x_%04x:' % (s, o))
        print('%04x:%04x %s %-20s %s %s' % (s, o, '*' if (s, o) in lead else ' ', i.bytes.hex(), i.mnemonic, i.op_str))
        last = s, (o + i.size) & 0xffff
