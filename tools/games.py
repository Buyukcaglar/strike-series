# SPDX-License-Identifier: GPL-3.0-or-later
"""The games the project knows: which file each is made from, found by its SHA-1 wherever it lies."""
import hashlib, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'x86'))
import iso                                          # noqa: E402

# id: (machine, title, version, size of the cartridge, or name of the data file on the CD, SHA-1 of that)
GAMES = {
    'desert': ('dos', 'Desert Strike', 'DOS, CD (with Jungle Strike)', 'DESERT.DAT', '99b6e110b7e24299eaf3c1da7c42b0ef16c16a03'),
    'jungle': ('dos', 'Jungle Strike', 'DOS, CD (with Desert Strike)', 'JUNGLE.DAT', '1406dc0d29e6809312d4e8bd67c43c692a781481'),
    'urban': ('genesis', 'Urban Strike', 'Genesis, USA/Europe/Japan', 0x200000, '897a8f6a08d6d7d6e5316f8047532b3e4603e705'),
    'battletech': ('genesis', 'BattleTech', 'Genesis, USA', 0x200000, 'ee22ae12053928b652f9b9f513499181b01c8429'),
    'desert-gen': ('genesis', 'Desert Strike', 'Genesis, USA', 0x100000, 'd7e7d8c358eb845b84fb08f904cc0b95d0a4053d'),
    'jungle-gen': ('genesis', 'Jungle Strike', 'Genesis, USA/Europe/Japan', 0x200000, '7a7568e39341b1bb218280ee05c2b37c273317b5'),
}
IMAGES = ('.bin', '.iso', '.img')


def data_file(path, name):
    """A file of a DOS game: path is a CD image or the folder with the CD's files. None: not there."""
    if os.path.isdir(path):
        for f in os.listdir(path):
            if f.upper() == name:
                with open(os.path.join(path, f), 'rb') as h:
                    return h.read()
        return None
    image = iso.Image(path)
    return image.file(name) if name in image.files else None


def find(folders):
    """{id: path} of the known files below the folders; for a DOS game a CD image, or a folder with the CD's files."""
    want = {GAMES[g][4]: g for g in GAMES}
    sizes = {GAMES[g][3] for g in GAMES if GAMES[g][0] == 'genesis'}
    data = [GAMES[g][3] for g in GAMES if GAMES[g][0] == 'dos']
    out = {}
    for folder in folders:
        for d, _, files in os.walk(folder):
            for f in sorted(files):
                p = os.path.join(d, f)
                if f.upper() in data:
                    with open(p, 'rb') as h:
                        g = want.get(hashlib.sha1(h.read()).hexdigest())
                    if g:
                        out.setdefault(g, d)
                elif os.path.getsize(p) in sizes:
                    with open(p, 'rb') as h:
                        g = want.get(hashlib.file_digest(h, 'sha1').hexdigest())
                    if g:
                        out.setdefault(g, p)
                elif f.lower().endswith(IMAGES) and os.path.getsize(p) > 20 << 20:
                    image = iso.Image(p)
                    for n in data:
                        g = want.get(hashlib.sha1(image.file(n)).hexdigest()) if n in image.files else None
                        if g:
                            out.setdefault(g, p)
    return out
