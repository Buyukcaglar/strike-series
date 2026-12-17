// SPDX-License-Identifier: GPL-3.0-or-later
/* headless.c - runs a game without a window, for the tests and for finding code.
 *
 * Usage: GAME_headless ROM [--frames N] [--input FRAME:BUTTONS[:HOLD],...] [--shots DIR --every N] [--wav FILE]
 *                      [--misses FILE] [--interp] [--hash N]
 * BUTTONS are letters: U D L R A B C X Y Z S (start). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "genesis.h"

static struct { uint32_t from, to; uint16_t b; } in[1024];
static int nin;

static uint16_t buttons(const char *s)
{
    static const char k[] = "UDLRBCASZYXM";
    uint16_t b = 0;
    for (; *s && *s != ':' && *s != ','; s++) { const char *p = strchr(k, *s); if (p) b |= (uint16_t)(1 << (p - k)); }
    return b;
}

static void shot(const char *dir)
{
    char p[512];
    FILE *f;
    int x, y;
    snprintf(p, sizeof p, "%s/%06u.ppm", dir, gen_frame_no);
    if (!(f = fopen(p, "wb"))) return;
    fprintf(f, "P6 %d %d 255\n", vdp_pic_w, vdp_pic_h);
    for (y = 0; y < vdp_pic_h; y++)
        for (x = 0; x < vdp_pic_w; x++) {
            uint32_t c = vdp_pic[y][x];
            fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f);
        }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *shots = NULL, *wav = NULL, *misses = NULL;
    uint32_t frames = 600, every = 60, hash = 0, i;
    FILE *f, *fw = NULL;
    uint8_t *rom;
    long n;
    uint32_t total = 0;
    clock_t t0;
    int a;
    if (argc < 2) { fprintf(stderr, "usage: %s ROM [options]\n", argv[0]); return 2; }
    for (a = 2; a < argc; a++) {
        if (!strcmp(argv[a], "--interp")) gen_interp_only = true;
        else if (a + 1 >= argc) return 2;
        else if (!strcmp(argv[a], "--frames")) frames = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--every")) every = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--hash")) hash = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--shots")) shots = argv[++a];
        else if (!strcmp(argv[a], "--wav")) wav = argv[++a];
        else if (!strcmp(argv[a], "--misses")) misses = argv[++a];
        else if (!strcmp(argv[a], "--input")) {
            const char *s = argv[++a];
            while (s && *s && nin < 1024) {
                char *e;
                in[nin].from = (uint32_t)strtoul(s, &e, 10);
                in[nin].b = buttons(e + 1);
                e = strpbrk(e + 1, ":,");
                in[nin].to = in[nin].from + (e && *e == ':' ? (uint32_t)atoi(e + 1) : 6);
                nin++;
                s = strchr(s, ',');
                if (s) s++;
            }
        } else return 2;
    }
    if (!(f = fopen(argv[1], "rb"))) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    rom = malloc((size_t)n);
    if (!rom || fread(rom, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    if (!gen_init(rom, (size_t)n)) { fprintf(stderr, "not the cartridge this program was made from\n"); return 1; }
    if (wav && (fw = fopen(wav, "wb"))) fseek(fw, 44, SEEK_SET);
    t0 = clock();
    for (i = 0; i < frames; i++) {
        static int16_t s[4096];
        int k;
        gen_pad[0] = 0;
        for (k = 0; k < nin; k++) if (i >= in[k].from && i < in[k].to) gen_pad[0] |= in[k].b;
        gen_frame();
        while ((k = gen_audio(s, 2048)) > 0) { if (fw) fwrite(s, 4, (size_t)k, fw); total += (uint32_t)k; }
        if (shots && gen_frame_no % every == 0) shot(shots);
        if (hash && gen_frame_no % hash == 0) printf("%u %08x\n", gen_frame_no, gen_state_hash());
    }
    {
        const uint32_t *m;
        int k, c = gen_misses(&m);
        double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fprintf(stderr, "%u frames in %.2f s (%.0f a second), pc %06x, %d addresses interpreted\n", frames, s,
                frames / (s > 0 ? s : 1), M.pc, c);
        if (misses && (f = fopen(misses, "w"))) { for (k = 0; k < c; k++) fprintf(f, "%06x\n", m[k]); fclose(f); }
    }
    if (fw) {
        uint32_t h[11] = {0x46464952, 36 + total * 4, 0x45564157, 0x20746d66, 16, 0x00020001, 53267, 53267 * 4,
                          0x00100004, 0x61746164, total * 4};
        rewind(fw);
        fwrite(h, 4, 11, fw);
        fclose(fw);
    }
    return 0;
}
