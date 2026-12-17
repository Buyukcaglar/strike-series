# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the games from the user's own files.

Usage: python tools/build.py [GAME]... [--games DIR]... [--headless]

Looks for the known game files below games/ and _references/ (and every --games DIR), recompiles each to C under
build/gen/ and compiles it. Needs what tools/fetch.py puts into tools/external/.
"""
import argparse, concurrent.futures, glob, os, shutil, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import games                                        # noqa: E402
from games import ROOT                              # noqa: E402

EXT = os.path.join(ROOT, 'tools', 'external')
B = os.path.join(ROOT, 'build')
TP = os.path.join(ROOT, 'third_party')
WARN = ['-Wall', '-Wextra', '-Wno-unused-label', '-Wno-unused-variable', '-Wno-unused-but-set-variable']


def tool(name):
    hit = glob.glob(os.path.join(EXT, 'llvm-mingw-*', 'bin', name + '.exe'))
    if not hit:
        sys.exit('the compiler is missing: run python tools/fetch.py')
    return sorted(hit)[-1]


def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.stdout.strip() or r.stderr.strip():
        print((r.stdout + r.stderr).strip()[:6000])
    if r.returncode:
        sys.exit('failed: ' + ' '.join(cmd)[:400])


def deps_changed(obj, src, flags):
    stamp = obj + '.cmd'
    if not os.path.exists(obj) or not os.path.exists(stamp) or open(stamp).read() != ' '.join(flags):
        return True
    t = os.path.getmtime(obj)
    try:
        text = open(obj + '.d').read().replace('\\\n', ' ').split(': ', 1)[1]
    except (OSError, IndexError):
        return True
    files = [p.replace('\\ ', ' ') for p in text.replace('\\ ', '\0').split()]
    return any(not os.path.exists(p.replace('\0', ' ')) or os.path.getmtime(p.replace('\0', ' ')) > t for p in files)


def compile_all(jobs):
    """jobs: (source, object, flags); compiles what changed, in parallel."""
    cc = tool('clang')

    def one(j):
        src, obj, flags = j
        if not deps_changed(obj, src, flags):
            return None
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        r = subprocess.run([cc, '-c', src, '-o', obj, '-MMD', '-MF', obj + '.d'] + flags, capture_output=True, text=True)
        if r.returncode == 0:
            open(obj + '.cmd', 'w').write(' '.join(flags))
        return src, r
    bad = False
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as ex:
        for res in ex.map(one, jobs):
            if res and (res[1].returncode or res[1].stderr):
                print(res[1].stderr[:4000])
                bad |= res[1].returncode != 0
    if bad:
        sys.exit('compilation failed')
    return [j[1] for j in jobs]


def musashi():
    out = os.path.join(B, 'musashi')
    if not os.path.exists(os.path.join(out, 'm68kops.c')):
        os.makedirs(out, exist_ok=True)
        exe = os.path.join(out, 'm68kmake.exe')
        run([tool('clang'), '-w', '-O1', '-o', exe, os.path.join(TP, 'musashi', 'm68kmake.c')])
        subprocess.run([exe, out, os.path.join(TP, 'musashi', 'm68k_in.c')], check=True, capture_output=True)
    return out


def genesis_jobs():
    ops = musashi()
    inc = ['-I' + os.path.join(ROOT, 'src', 'genesis'), '-I' + os.path.join(TP, 'musashi'), '-I' + ops,
           '-I' + os.path.join(TP, 'nuked-opn2'), '-I' + os.path.join(TP, 'z80')]
    o = os.path.join(B, 'obj', 'genesis')
    jobs = []
    for s in ('machine', 'vdp', 'sound', 'interp', 'scene', 'view'):
        jobs.append((os.path.join(ROOT, 'src', 'genesis', s + '.c'), os.path.join(o, s + '.o'), ['-O2'] + WARN + inc))
    for s in (os.path.join(TP, 'musashi', 'm68kcpu.c'), os.path.join(TP, 'musashi', 'softfloat', 'softfloat.c'),
              os.path.join(ops, 'm68kops.c'), os.path.join(TP, 'nuked-opn2', 'ym3438.c'),
              os.path.join(TP, 'z80', 'z80.c')):
        jobs.append((s, os.path.join(o, os.path.basename(s)[:-2] + '.o'), ['-O2', '-w'] + inc))
    return jobs, inc


def build_genesis(game, rom, headless):
    gen = os.path.join(B, 'gen', game)
    seeds = os.path.join(ROOT, 'tools', 'm68k', 'seeds', game + '.txt')
    tools = glob.glob(os.path.join(ROOT, 'tools', 'm68k', '*.py')) + [seeds]
    table = os.path.join(gen, 'table.c')
    if not os.path.exists(table) or any(os.path.exists(t) and os.path.getmtime(t) > os.path.getmtime(table) for t in tools):
        run([sys.executable, os.path.join(ROOT, 'tools', 'm68k', 'gen.py'), rom, gen, '--seeds', seeds])
    jobs, inc = genesis_jobs()
    o = os.path.join(B, 'obj', game)
    for s in sorted(glob.glob(os.path.join(gen, '*.c'))):
        jobs.append((s, os.path.join(o, os.path.basename(s)[:-2] + '.o'), ['-O1', '-w'] + inc))
    scene = os.path.join(ROOT, 'src', 'genesis', 'scene_%s.c' % game)
    if not os.path.exists(scene):
        scene = os.path.join(ROOT, 'src', 'genesis', 'scene_none.c')
    jobs.append((scene, os.path.join(o, 'scene_game.o'), ['-O2'] + WARN + inc))
    if headless:
        jobs.append((os.path.join(ROOT, 'src', 'genesis', 'headless.c'), os.path.join(o, 'headless.o'), ['-O2'] + WARN + inc))
        objs = compile_all(jobs)
        exe = os.path.join(B, 'bin', game + '_headless.exe')
        os.makedirs(os.path.dirname(exe), exist_ok=True)
        run([tool('clang'), '-o', exe] + objs)
        print(exe)
        return
    sdl = sorted(glob.glob(os.path.join(EXT, 'SDL3-3*', 'x86_64-w64-mingw32')))
    if not sdl:
        sys.exit('SDL3 is missing: run python tools/fetch.py')
    os.makedirs(o, exist_ok=True)
    name = os.path.join(o, 'name.c')
    text = 'const char game_title[] = "%s", game_id[] = "%s";\n' % (games.GAMES[game][1], game)
    if not os.path.exists(name) or open(name).read() != text:
        open(name, 'w').write(text)
    inc = inc + ['-I' + os.path.join(ROOT, 'src', 'host'), '-I' + os.path.join(sdl[-1], 'include')]
    jobs.append((name, os.path.join(o, 'name.o'), ['-O1']))
    font = os.path.join(B, 'obj', 'host', 'font.c')
    if not os.path.exists(font):
        os.makedirs(os.path.dirname(font), exist_ok=True)
        with open(os.path.join(TP, 'fonts', 'SourceSans3-Semibold.ttf'), 'rb') as f:
            data = f.read()
        with open(font, 'w') as f:
            f.write('const unsigned char font_data[] = {%s};\n' % ','.join(map(str, data)))
    jobs.append((font, os.path.join(B, 'obj', 'host', 'font.o'), ['-O1']))
    inc.append('-I' + os.path.join(TP, 'stb'))
    for s in ('video', 'note', 'input', 'gen_main'):
        jobs.append((os.path.join(ROOT, 'src', 'host', s + '.c'), os.path.join(B, 'obj', 'host', s + '.o'), ['-O2'] + WARN + inc))
    objs = compile_all(jobs)
    out = os.path.join(B, 'bin')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, game + '.exe')
    run([tool('clang'), '-mwindows', '-o', exe] + objs + ['-L' + os.path.join(sdl[-1], 'lib'), '-lSDL3', '-ld3d11',
                                                          '-ldxgi', '-ld3dcompiler_47', '-luuid', '-lbcrypt', '-static-libgcc'])
    shutil.copy2(os.path.join(sdl[-1], 'bin', 'SDL3.dll'), out)
    with open(os.path.join(out, game + '.rom'), 'w', encoding='utf-8') as f:
        f.write(os.path.abspath(rom) + '\n')
    print(exe)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('game', nargs='*')
    ap.add_argument('--games', action='append', default=[])
    ap.add_argument('--headless', action='store_true')
    arg = ap.parse_args()
    found = games.find(arg.games + [os.path.join(ROOT, 'games'), os.path.join(ROOT, '_references')])
    if not found:
        sys.exit('No known game file was found. Put yours into %s; docs/01-sources.md lists the versions.'
                 % os.path.join(ROOT, 'games'))
    for g in arg.game or sorted(found):
        if g not in found:
            sys.exit('%s: its file was not found' % g)
        build_genesis(g, found[g], arg.headless)


if __name__ == '__main__':
    main()
