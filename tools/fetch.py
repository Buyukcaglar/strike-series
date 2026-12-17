# SPDX-License-Identifier: GPL-3.0-or-later
"""Download the pinned compiler and SDL3 into tools/external/ (about 200 MB, once). Checked by SHA-256.

Usage: python tools/fetch.py
"""
import hashlib, os, sys, urllib.request, zipfile

EXT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'external')
GH = 'https://github.com/'
FILES = [
    ('llvm-mingw-20261215-ucrt-x86_64.zip', '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797',
     GH + 'mstorsjo/llvm-mingw/releases/download/20261215/', 'llvm-mingw-20261215-ucrt-x86_64/bin/clang.exe'),
    ('SDL3-devel-3.4.18-mingw.zip', 'cd98158c8d025a816f430a600b4e9526524e6219ee884ec72bd498b80fd3bf58',
     GH + 'libsdl-org/SDL/releases/download/release-3.4.18/', 'SDL3-3.4.18/x86_64-w64-mingw32/bin/SDL3.dll'),
]


def sha(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def main():
    down = os.path.join(EXT, '_downloads')
    os.makedirs(down, exist_ok=True)
    for name, want, url, probe in FILES:
        if os.path.exists(os.path.join(EXT, probe)):
            continue
        path = os.path.join(down, name)
        for attempt in range(5):
            if os.path.exists(path) and sha(path) == want:
                break
            print('downloading %s ...' % name, flush=True)
            try:
                urllib.request.urlretrieve(url + name, path)
            except OSError as e:
                print('  %s, trying again' % e)
        else:
            sys.exit('%s could not be downloaded, or is not the expected file' % name)
        print('unpacking %s ...' % name, flush=True)
        with zipfile.ZipFile(path) as z:
            z.extractall(EXT)


if __name__ == '__main__':
    main()
