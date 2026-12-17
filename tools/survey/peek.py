# SPDX-License-Identifier: GPL-3.0-or-later
"""Printable strings and a hex head of a file.  Usage: python -I peek.py FILE [MINLEN] [MAX]"""
import re, sys
d = open(sys.argv[1], 'rb').read()
n = int(sys.argv[2]) if len(sys.argv) > 2 else 6
m = int(sys.argv[3]) if len(sys.argv) > 3 else 60
print(len(d), d[:64].hex(' '))
for i, s in enumerate(re.finditer(rb'[\x20-\x7e]{%d,}' % n, d)):
    if i >= m:
        break
    print('%07x %s' % (s.start(), s.group().decode()[:160]))
