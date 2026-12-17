# SPDX-License-Identifier: GPL-3.0-or-later
"""The games the project knows: which file each is made from, found by its SHA-1 wherever it lies."""
import hashlib, os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# id: (machine, title, version, size)
GAMES = {
    'urban': ('genesis', 'Urban Strike', 'Genesis, USA/Europe/Japan', 0x200000),
    'battletech': ('genesis', 'BattleTech', 'Genesis, USA', 0x200000),
    'desert-gen': ('genesis', 'Desert Strike', 'Genesis, USA', 0x100000),
    'jungle-gen': ('genesis', 'Jungle Strike', 'Genesis, USA/Europe/Japan', 0x200000),
}
SHA1 = {
    'urban': '897a8f6a08d6d7d6e5316f8047532b3e4603e705', 'battletech': 'ee22ae12053928b652f9b9f513499181b01c8429', 'desert-gen': 'd7e7d8c358eb845b84fb08f904cc0b95d0a4053d', 'jungle-gen': '7a7568e39341b1bb218280ee05c2b37c273317b5',
}


def find(folders):
    """{id: path} of the known files below the folders."""
    want = {SHA1[g]: g for g in GAMES}
    sizes = {GAMES[g][3] for g in GAMES}
    out = {}
    for folder in folders:
        for d, _, files in os.walk(folder):
            for f in sorted(files):
                p = os.path.join(d, f)
                if os.path.getsize(p) in sizes:
                    with open(p, 'rb') as h:
                        g = want.get(hashlib.file_digest(h, 'sha1').hexdigest())
                    if g:
                        out.setdefault(g, p)
    return out
