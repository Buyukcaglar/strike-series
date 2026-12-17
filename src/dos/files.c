/* SPDX-License-Identifier: GPL-3.0-or-later
 * The files a DOS game sees: what it wrote before (the folder of saved games), then the game's folder, then a CD image
 * (ISO, or BIN with raw sectors) in that folder.  Only names in the root are used: the games keep everything there. */
#include "pc.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>

static char game[1024], save[1024];
static FILE *cd;
static int cd_sector, cd_skip;
typedef struct { char name[16]; uint32_t at, size; } CdFile;
static CdFile cdf[512];
static int cdn;
static struct { FILE *f; long start, size, pos; bool used, writes; } fh[32];

static bool cd_read(uint32_t pos, void *to, uint32_t n)      /* pos: bytes of data from the disc's start */
{
    uint8_t *p = to;
    while (n) {
        uint32_t in = pos & 2047, k = 2048 - in < n ? 2048 - in : n;
        if (_fseeki64(cd, (int64_t)(pos >> 11) * cd_sector + cd_skip + in, SEEK_SET) || fread(p, 1, k, cd) != k) return false;
        p += k; pos += k; n -= k;
    }
    return true;
}
static uint32_t le(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static bool cd_mount(const char *path)
{
    uint8_t h[16], v[2048], *d;
    uint32_t i, n, at;
    cd = fopen(path, "rb");
    if (!cd) return false;
    if (fread(h, 1, 16, cd) != 16) goto no;
    cd_sector = h[0] == 0 && h[1] == 0xff && h[11] == 0 ? 2352 : 2048;
    cd_skip = cd_sector == 2352 ? (h[15] == 2 ? 24 : 16) : 0;
    if (!cd_read(16 * 2048, v, 2048) || memcmp(v + 1, "CD001", 5)) goto no;
    at = le(v + 158) * 2048; n = le(v + 166);
    if (n > 1 << 20 || !(d = malloc(n))) goto no;
    cdn = 0;
    if (cd_read(at, d, n)) for (i = 0; i + 33 < n;) {
        const uint8_t *r = d + i;
        if (!r[0]) { i = (i / 2048 + 1) * 2048; continue; }
        if (!(r[25] & 2) && cdn < 512 && i + r[0] <= n && r[32] < 60) {
            int k = 0;
            while (k < r[32] && k < 15 && r[33 + k] != ';') { cdf[cdn].name[k] = (char)r[33 + k]; k++; }
            cdf[cdn].name[k] = 0; cdf[cdn].at = le(r + 2) * 2048; cdf[cdn].size = le(r + 10); cdn++;
        }
        i += r[0];
    }
    free(d);
    if (cdn) return true;
no: fclose(cd); cd = NULL;
    return false;
}
bool files_init(const char *game_dir, const char *save_dir)
{
    DIR *d = opendir(game_dir);
    struct dirent *e;
    snprintf(game, sizeof game, "%s", game_dir); snprintf(save, sizeof save, "%s", save_dir);
    if (cd) { fclose(cd); cd = NULL; cdn = 0; }
    if (!d) { snprintf(game, sizeof game, "%s", save_dir); return cd_mount(game_dir); }
    while (!cd && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n > 4 && (!_stricmp(e->d_name + n - 4, ".bin") || !_stricmp(e->d_name + n - 4, ".iso") || !_stricmp(e->d_name + n - 4, ".img"))) {
            char p[1400];
            snprintf(p, sizeof p, "%s/%s", game, e->d_name);
            cd_mount(p);
        }
    }
    closedir(d);
    return true;
}
static const char *base(const char *n)
{
    const char *p = n;
    for (; *n; n++) if (*n == '\\' || *n == '/' || *n == ':') p = n + 1;
    return p;
}
static bool sane(const char *n)
{
    size_t k = strlen(n);
    if (!k || k > 12 || *n == '.') return false;
    for (; *n; n++) if ((uint8_t)*n <= ' ' || strchr("\"*/:<>?\\|", *n)) return false;
    return true;
}
int file_open(const char *name, int mode, bool create)
{
    char p[1100];
    int h;
    const char *n = base(name);
    for (h = 5; h < 32 && fh[h].used; h++) { }
    if (h == 32 || !sane(n)) return -1;
    memset(&fh[h], 0, sizeof fh[h]);
    snprintf(p, sizeof p, "%s/%s", save, n);
    fh[h].f = fopen(p, create ? "w+b" : mode ? "r+b" : "rb");
    fh[h].writes = create || mode;
    if (!fh[h].f && create) return -1;
    if (!fh[h].f) { snprintf(p, sizeof p, "%s/%s", game, n); fh[h].f = fopen(p, "rb"); fh[h].writes = false; }
    if (fh[h].f) { fseek(fh[h].f, 0, SEEK_END); fh[h].size = ftell(fh[h].f); fseek(fh[h].f, 0, SEEK_SET); }
    else {
        int i;
        for (i = 0; i < cdn && _stricmp(cdf[i].name, n); i++) { }
        if (i == cdn) return -1;
        fh[h].start = (long)cdf[i].at; fh[h].size = (long)cdf[i].size;
    }
    fh[h].used = true;
    return h;
}
static bool ok(int h) { return h >= 5 && h < 32 && fh[h].used; }
void file_close(int h) { if (ok(h)) { if (fh[h].f) fclose(fh[h].f); fh[h].used = false; } }
int file_read(int h, void *to, int n)
{
    if (!ok(h)) return -1;
    if (fh[h].f) { fseek(fh[h].f, fh[h].pos, SEEK_SET); n = (int)fread(to, 1, (size_t)n, fh[h].f); }
    else {
        if (fh[h].pos >= fh[h].size) return 0;
        if (n > fh[h].size - fh[h].pos) n = (int)(fh[h].size - fh[h].pos);
        if (!cd_read((uint32_t)(fh[h].start + fh[h].pos), to, (uint32_t)n)) return -1;
    }
    fh[h].pos += n;
    return n;
}
int file_write(int h, const void *from, int n)
{
    if (!ok(h) || !fh[h].writes) return -1;
    fseek(fh[h].f, fh[h].pos, SEEK_SET);
    n = (int)fwrite(from, 1, (size_t)n, fh[h].f);
    fflush(fh[h].f);
    fh[h].pos += n;
    if (fh[h].pos > fh[h].size) fh[h].size = fh[h].pos;
    return n;
}
long file_seek(int h, long pos, int whence)
{
    if (!ok(h)) return -1;
    pos += whence == 1 ? fh[h].pos : whence == 2 ? fh[h].size : 0;
    if (pos < 0) return -1;
    return fh[h].pos = pos;
}
bool file_delete(const char *name)
{
    char p[1100];
    if (!sane(base(name))) return false;
    snprintf(p, sizeof p, "%s/%s", save, base(name));          /* only what the game wrote itself */
    return !remove(p);
}
uint8_t *file_load(const char *name, size_t *size)
{
    int h = file_open(name, 0, false);
    uint8_t *d;
    if (h < 0) return NULL;
    *size = (size_t)fh[h].size;
    d = malloc(*size + 1);
    if (d && file_read(h, d, (int)*size) != (int)*size) { free(d); d = NULL; }
    file_close(h);
    return d;
}
