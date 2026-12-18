/* SPDX-License-Identifier: GPL-3.0-or-later
 * Run a DOS game without a window: scripted keys, pictures, sound, state hashes.
 *
 *   GAME_headless GAME_DIR --frames N [--every N --shots DIR] [--input FRAME:KEY[:LENGTH],...] [--wav FILE] [--hash N]
 *                 [--interp] [--misses FILE] [--args TEXT] [--save DIR] [--dump FRAME:FILE] [-v]
 *                 [--roms DIR] [--midi FILE: both synthesizers are there, silent; the game's MIDI goes to FILE] */
#include "dat.h"
#include "pc.h"
#include "rec.h"
#include "scene.h"
#include "synth.h"
#include "view.h"
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

static double cpu_s(void) { FILETIME a, b, c, d; GetProcessTimes(GetCurrentProcess(), &a, &b, &c, &d); return (d.dwLowDateTime + 4294967296.0 * d.dwHighDateTime) / 1e7; }

extern const char game_dos[];               /* "DESERT" or "JUNGLE" */
static const struct { const char *n; int sc; } keys[] = {
    { "esc", 1 }, { "enter", 0x1c }, { "space", 0x39 }, { "up", 0xe048 }, { "down", 0xe050 }, { "left", 0xe04b }, { "right", 0xe04d },
    { "ctrl", 0x1d }, { "alt", 0x38 }, { "shift", 0x2a }, { "rshift", 0x36 }, { "tab", 0xf }, { "bs", 0xe }, { "caps", 0x3a },
    { "kp8", 0x48 }, { "kp2", 0x50 }, { "kp4", 0x4b }, { "kp6", 0x4d }, { "kp5", 0x4c }, { "kp0", 0x52 }, { "kpdot", 0x53 }, { "kpenter", 0xe01c },
    { "f1", 0x3b }, { "f2", 0x3c }, { "f3", 0x3d }, { "f4", 0x3e }, { "f5", 0x3f }, { "f6", 0x40 }, { "f7", 0x41 }, { "f8", 0x42 }, { "f9", 0x43 }, { "f10", 0x44 } };
static int scan(const char *s)
{
    static const char rows[] = "\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0\\" "zxcvbnm,./";
    size_t i;
    if (s[0] && !s[1]) for (i = 0; i < sizeof rows - 1; i++) if (rows[i] == *s) return (int)i;
    for (i = 0; i < sizeof keys / sizeof *keys; i++) if (!strcmp(keys[i].n, s)) return keys[i].sc;
    fprintf(stderr, "unknown key %s\n", s);
    exit(2);
}
static FILE *calls;
static void on_call(void)
{
    fprintf(calls, "%*s%04x:%04x ax=%x bx=%x cx=%x dx=%x si=%x di=%x bp=%x fs=%x gs=%x ds=%x es=%x t=%llu\n", (0x800 - X(SP)) / 4 & 31, "", C.s[CS] - LOAD_SEG, C.ip, E(AX), E(BX), E(CX), E(DX), E(SI), E(DI), E(BP), C.s[FS], C.s[GS], C.s[DS], C.s[ES], (unsigned long long)C.now);
}
/* --view: what the window program does with the world, and how its scene compares with the game's own picture */
static unsigned ticks, same, worst_at;
static int worst;
static void on_own(const Scene *s)
{
    const int n = s->valid ? scene_differs(s) : -2;
    ticks++;
    if (!n) same++;
    else if (pc_verbose) printf("frame %u: %d pixels differ, %d things\n", pc_frame_no, n, s->things);
    if (n > worst || n < 0) { worst = n; worst_at = pc_frame_no; }
}
static bool view_shot(const char *path, double ahead)
{
    static uint32_t px[VIEW_MAX_W * VIEW_MAX_H];
    int w, h, k, x, y;
    FILE *f;
    if (!view_draw(ahead, 720, px, VIEW_MAX_W, &w, &h, &k)) return false;
    if (!path || !(f = fopen(path, "wb"))) return true;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) { uint32_t c = px[y * VIEW_MAX_W + x]; fputc((int)(c >> 16 & 255), f); fputc((int)(c >> 8 & 255), f); fputc((int)(c & 255), f); }
    fclose(f);
    return true;
}
static bool no_film(const char *args) { printf("frame %u: film%s\n", pc_frame_no, args); return true; }
static void shot(const char *path)
{
    static VgaPicture p;
    FILE *f = fopen(path, "wb");
    int x, y;
    if (!f) return;
    vga_picture(&p);
    fprintf(f, "P6\n%d %d\n255\n", p.w, p.h);
    for (y = 0; y < p.h; y++) for (x = 0; x < p.w; x++) { uint32_t c = p.pal[p.pix[y][x]]; fputc((int)(c >> 16), f); fputc((int)(c >> 8 & 255), f); fputc((int)(c & 255), f); }
    fclose(f);
}
int main(int argc, char **argv)
{
    static struct { unsigned from, to; int sc; } in[512];
    const char *dir = NULL, *shots = NULL, *wav = NULL, *misses = NULL, *args = "", *save = "build/dos/save", *dump = NULL;
    unsigned frames = 600, every = 100, hash = 0, dump_at = 0, f, total = 0, c_from = 0, c_to = 0;
    int i, nin = 0;
    bool view = false;
    char name[64], *t;
    size_t ds = 0, ps = 0;
    uint8_t *dat, *prog;
    FILE *w = NULL;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "-v")) pc_verbose = 1;
        else if (!strcmp(a, "--view")) view = true;
        else if (!strcmp(a, "--plain")) view_opt.smooth = false;
        else if (!strcmp(a, "--interp")) x86_use_rec = false;
        else if (a[0] != '-') dir = a;
        else {
            i++;
            if (!strcmp(a, "--frames")) frames = (unsigned)atoi(v);
            else if (!strcmp(a, "--every")) every = (unsigned)atoi(v);
            else if (!strcmp(a, "--shots")) shots = v;
            else if (!strcmp(a, "--wav")) wav = v;
            else if (!strcmp(a, "--hash")) hash = (unsigned)atoi(v);
            else if (!strcmp(a, "--misses")) misses = v;
            else if (!strcmp(a, "--args")) args = v;
            else if (!strcmp(a, "--save")) save = v;
            else if (!strcmp(a, "--roms")) synth_find(v, 48000);
            else if (!strcmp(a, "--midi")) synth_record(v);
            else if (!strcmp(a, "--zoom")) { view_opt.zoom = atoi(v); view = true; }
            else if (!strcmp(a, "--calls")) { sscanf(v, "%u:%u", &c_from, &c_to); calls = fopen(strrchr(v, ':') + 1, "w"); }     /* FROM:TO:FILE */
            else if (!strcmp(a, "--dump")) { dump_at = (unsigned)atoi(v); dump = strchr(v, ':'); if (dump) dump++; }
            else if (!strcmp(a, "--input")) {
                for (t = strtok(argv[i], ","); t && nin < 512; t = strtok(NULL, ",")) {
                    char k[16] = "";
                    unsigned at = 0, len = 4;
                    if (sscanf(t, "%u:%15[^:]:%u", &at, k, &len) < 2) { fprintf(stderr, "bad input %s\n", t); return 2; }
                    in[nin].from = at; in[nin].to = at + len; in[nin++].sc = scan(k);
                }
            } else { fprintf(stderr, "unknown option %s\n", a); return 2; }
        }
    }
    if (!dir || !files_init(dir, save)) { fprintf(stderr, "no game folder\n"); return 2; }
    snprintf(name, sizeof name, "%s.DAT", game_dos);
    dat = file_load(name, &ds);
    prog = dat ? dat_unpack(dat, ds, "!", &ps) : NULL;
    snprintf(name, sizeof name, "%s.EXE", game_dos);
    if (!prog || !pc_start(&(PcSetup){ prog, ps, name, args, 48000 })) { fprintf(stderr, "cannot start %s\n", name); return 2; }
    pc_film = no_film;
    if (view) { view_init(); view_shape(16.0 / 9 / ((4.0 / 3.0) / (320.0 / 200.0))); scene_on_own = on_own; }
    if (misses) x86_seen = calloc(1 << 20, 2);
    if (wav && (w = fopen(wav, "wb"))) fseek(w, 44, SEEK_SET);
    for (f = 1; f <= frames; f++) {
        static int16_t s[8192][2];
        int n;
        for (i = 0; i < nin; i++) { if (in[i].from == f) pc_key(in[i].sc, true); if (in[i].to == f) pc_key(in[i].sc, false); }
        if (calls && f == c_from) { x86_use_rec = false; x86_on_call = on_call; }
        if (calls && f == c_to) { x86_use_rec = true; x86_on_call = NULL; }
        if (calls && x86_on_call) fprintf(calls, "--- frame %u\n", f);
        if (!pc_frame()) { printf("the program ended in frame %u, code %d\n", f, pc_exit_code); break; }
        while ((n = snd_take(&s[0][0], 8192)) > 0) { if (w) fwrite(s, 4, (size_t)n, w); total += (unsigned)n; }
        if (shots && f % every == 0) { char p[600]; snprintf(p, sizeof p, "%s/%06u.ppm", shots, f); if (!view || !view_shot(p, 1)) shot(p); }
        if (hash && f % hash == 0) printf("%u %08x\n", f, pc_hash());
        if (dump && f == dump_at) { FILE *o = fopen(dump, "wb"); if (o) { fwrite(pc_mem, 1, 1 << 20, o); fclose(o); } }
    }
    if (w) {
        uint32_t h[11] = { 0x46464952, 36 + total * 4, 0x45564157, 0x20746d66, 16, 0x20001, 48000, 192000, 0x100004, 0x61746164, total * 4 };
        fseek(w, 0, SEEK_SET); fwrite(h, 4, 11, w); fclose(w);
    }
    if (misses) {
        FILE *o = fopen(misses, "w");
        int n = 0, own = 0;
        for (i = 0; o && i < 1 << 20; i++) if (x86_seen[i]) {
            uint32_t seg = x86_seen[i], off = (uint32_t)i - (seg << 4);
            n++;
            if (rec_original((uint32_t)i)) { fprintf(o, "%04x:%04x\n", seg - LOAD_SEG, off); own++; }
            else fprintf(o, "# elsewhere or changed: %04x:%04x\n", seg, off);
        }
        if (o) fclose(o);
        printf("%d places were interpreted, %d of them the program's own code\n", n, own);
    }
    if (view) printf("%u ticks, %u of them the same as the game's own picture; worst %d pixels in frame %u\n", ticks, same, worst, worst_at);
    printf("%.1f s of processor time, %.0f million instructions a second\n", cpu_s(), (double)C.now / 1e6 / cpu_s());
    printf("%u frames, cs:ip %04x:%04x (image %04x:%04x)\n", f - 1, C.s[CS], C.ip, C.s[CS] - LOAD_SEG, C.ip);
    return 0;
}
