# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the public repository's tree (strike-series) from this private one's last commit.

Usage: python -I tools/public_tree.py OUT_DIR
  OUT_DIR: a new or empty directory, or a checkout of the public repository (its files are replaced, .git is kept).

Only the paths of PUBLIC are taken, and every file is checked: no game file (by SHA-1 against _references/ and by
extension), no generated code, and no binary outside BINARY_OK. Nothing is written when a check fails. Committing
and pushing is done by hand.
"""
import hashlib, io, os, shutil, subprocess, sys, tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC = ['.gitattributes', '.gitignore', 'LICENSE', 'docs', 'public', 'src', 'tests', 'third_party', 'tools']
PRIVATE_TOOLS = ('tools/cd_parts.py',)
BINARY_OK = ('third_party/fonts/', 'docs/images/', 'src/res/')
BAD_EXT = ('.bin', '.sfc', '.smc', '.gen', '.md0', '.iso', '.cue', '.adf', '.lnx', '.gdv', '.raw', '.lff', '.dat',
           '.exe', '.dll', '.zip', '.srm')


def references():
    out = set()
    for d, _, files in os.walk(os.path.join(ROOT, '_references')):
        for f in files:
            with open(os.path.join(d, f), 'rb') as h:
                out.add(hashlib.file_digest(h, 'sha1').hexdigest())
    return out


def problems(name, data, refs):
    if name.startswith(('_', 'gen/', 'build/')) or '/gen/' in name:
        yield 'never public'
    if name.lower().endswith(BAD_EXT):
        yield 'extension of a game or program file'
    if hashlib.sha1(data).hexdigest() in refs:
        yield 'is a file of _references/'
    if b'\0' in data and not name.startswith(BINARY_OK):
        yield 'binary'
    if b'Generated from the game' in data and not name.startswith('tools/'):
        yield 'generated from a game'
    if len(data) > 2 << 20:
        yield 'larger than 2 MB'


def main(argv):
    if len(argv) != 1:
        print(__doc__)
        return 2
    out = os.path.abspath(argv[0])
    if os.path.isdir(out) and os.listdir(out) and not os.path.isdir(os.path.join(out, '.git')):
        print('%s is neither empty nor a checkout' % out)
        return 2
    have = subprocess.run(['git', '-C', ROOT, 'ls-tree', '--name-only', 'HEAD'], capture_output=True, text=True,
                          check=True).stdout.split('\n')
    data = subprocess.run(['git', '-C', ROOT, 'archive', 'HEAD', '--'] + [p for p in PUBLIC if p in have],
                          capture_output=True, check=True).stdout
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for m in tar:
            if m.isfile() and m.name not in PRIVATE_TOOLS:
                name = m.name[len('public/'):] if m.name.startswith('public/') else m.name
                files[name] = tar.extractfile(m).read()
    files['.gitignore'] = (b'# Your game files and everything made from them: never committed\n/games/\n/_references/\n'
                           + files['.gitignore'].split(b'# The two CD images')[0])
    files['.gitattributes'] = files['.gitattributes'].split(b"# the games' files")[0]
    refs = references()
    bad = [(n, p) for n, d in sorted(files.items()) for p in problems(n, d, refs)]
    for n, p in bad:
        print('public_tree: %s: %s' % (n, p))
    if bad:
        return 1
    os.makedirs(out, exist_ok=True)
    for e in os.listdir(out):
        if e != '.git':
            p = os.path.join(out, e)
            shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
    for n, d in files.items():
        p = os.path.join(out, n)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(d)
    print('public_tree: %d files in %s' % (len(files), out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
