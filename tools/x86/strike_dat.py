# SPDX-License-Identifier: GPL-3.0-or-later
"""Read the packed files of the DOS versions of Desert Strike and Jungle Strike (DESERT.DAT, JUNGLE.DAT).

    python tools/x86/strike_dat.py FILE.DAT            list the entries
    python tools/x86/strike_dat.py FILE.DAT NAME OUT   unpack one ("!" is the program itself)

A DAT is a count (32 bytes of header with the first entry), then entries of 16 bytes: name (8), offset (4), size in
paragraphs (2), a number (2).  An entry is packed as the small loader DESERT.EXE unpacks it: runs, over pairs of bytes.
"""
import struct
import sys


def entries(d):
    n = struct.unpack_from('<H', d)[0]
    for i in range(n):
        name, off, para, num = struct.unpack_from('<8sIHH', d, 16 + i * 16)
        yield name.decode('latin1').rstrip(), off, para * 16, num


def unpack(d, at):
    """the bytes packed at d[at:], and where they end"""
    out = bytearray()

    def stream():
        nonlocal at
        while True:                                     # one table of pairs, until the runs ask for another
            pairs, n, esc = {}, d[at], d[at + 1]        # the escape byte is there even without pairs
            at += 2
            for _ in range(n):
                pairs[d[at]] = d[at + 1], d[at + 2], d[at + 1] in pairs, d[at + 2] in pairs
                at += 3
            again = False
            while not again:
                b = d[at]
                at += 1
                if n and b == esc:
                    b = d[at]
                    at += 1
                    again = yield b
                    continue
                todo = [(b, b in pairs)]
                while todo:
                    b, more = todo.pop()
                    if more:
                        a, c, ma, mc = pairs[b]
                        todo += [(c, mc), (a, ma)]
                    else:
                        again = (yield b) or again

    s = stream()
    b = next(s)
    while b:
        if b == 0x80:
            b = s.send(True)
            continue
        n = b & 0x3f
        if b & 0x40:
            n = n << 8 | s.send(False)
        if b & 0x80:
            out += bytes([s.send(False)]) * n
        else:
            for _ in range(n):
                out.append(s.send(False))
        b = s.send(False)
    return bytes(out), at


if __name__ == '__main__':
    data = open(sys.argv[1], 'rb').read()
    for name, off, size, num in entries(data):
        if len(sys.argv) == 2:
            print('%-8s %8x %7d %5d' % (name, off, size, num))
        elif name == sys.argv[2]:
            out, end = unpack(data, off)
            open(sys.argv[3], 'wb').write(out)
            print('%s: %d bytes, packed %d of %d' % (name, len(out), end - off, size))
            break
