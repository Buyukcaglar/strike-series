# SPDX-License-Identifier: GPL-3.0-or-later
"""List or extract an ISO 9660 image (2048-byte .iso, or raw 2352-byte MODE1 .bin).

Usage: python -I tools/survey/iso9660.py IMAGE [OUT_DIR]
Without OUT_DIR the files are only listed.
"""
import os, re, struct, sys


class Image:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(16)
        raw = head[:12] == b'\x00' + b'\xff' * 10 + b'\x00'
        self.size = 2352 if raw else 2048
        self.off = (24 if raw and head[15] == 2 else 16) if raw else 0

    def read(self, lba, length):
        if self.size == 2048:
            self.f.seek(lba * 2048)
            return self.f.read(length)
        out = bytearray()
        while len(out) < length:
            self.f.seek(lba * self.size + self.off)
            part = self.f.read(2048)
            if not part:
                break
            out += part
            lba += 1
        return bytes(out[:length])


def walk(img, lba, length, prefix=''):
    data = img.read(lba, length)
    pos = 0
    while pos < len(data):
        n = data[pos]
        if not n:
            pos = (pos // 2048 + 1) * 2048
            continue
        rec = data[pos:pos + n]
        pos += n
        ext, size = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
        name = rec[33:33 + rec[32]]
        if name in (b'\0', b'\1'):
            continue
        # names come from the image: keep only plain characters, so that none can leave OUT_DIR
        name = re.sub(r'[^A-Za-z0-9_.\- ]', '_', name.decode('latin-1').split(';')[0]).strip('. ') or '_'
        if rec[25] & 2:
            yield from walk(img, ext, size, prefix + name + '/')
        else:
            yield prefix + name, ext, size


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    img = Image(argv[0])
    pvd = img.read(16, 2048)
    if pvd[1:6] != b'CD001':
        print('not an ISO 9660 image')
        return 1
    root = pvd[156:190]
    print('volume', pvd[40:72].decode('latin-1').strip(), 'made', pvd[813:829].decode('latin-1'))
    for name, ext, size in walk(img, struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0]):
        print('%10d  %s' % (size, name))
        if len(argv) > 1:
            path = os.path.join(argv[1], name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f:
                f.write(img.read(ext, size))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
