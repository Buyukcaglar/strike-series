// SPDX-License-Identifier: GPL-3.0-or-later
/* film.c - Gremlin Digital Video. See film.h.
 *
 * The format and its three ways of compression follow FFmpeg's libavcodec/gdv.c and libavformat/gdv.c,
 * Copyright (c) 2017 Konstantin Shishkov and Paul B Mahol, LGPL 2.1 or later.
 *
 * The double-width films have pixels of 16 bits (the header's colours are 2), which FFmpeg does not know: they are packed in
 * the same way, every pixel of the packed data being two bytes and all lengths and distances counting pixels.
 *
 * A film is a header, a palette, and for each picture a piece of sound and the changes to the picture before. */
#include "film.h"
#include <stdlib.h>

enum { BEFORE = 4096, KEEP = 1 << 15 };     /* copies may reach back before the picture, to lines of one colour */
static uint8_t *data;
static uint16_t *frame;                     /* 256 colours, or 5 bits each of red, green and blue */
static bool deep;
static size_t size, at;                     /* of the file */
static int w, h, pictures, shown, rate, piece, half_w, half_h;
static uint32_t pal[256];
static double time;                         /* in pictures */
static int16_t sound[KEEP];
static unsigned in, out;
static double phase;

static unsigned le16(size_t p) { return p + 2 <= size ? data[p] | (unsigned)data[p + 1] << 8 : 0; }
static uint32_t rgb(const uint8_t *p) { return (uint32_t)(p[0] & 63) << 18 | (uint32_t)(p[1] & 63) << 10 | (uint32_t)(p[2] & 63) << 2; }

/* ---- one picture's data: i reads it, o writes to the picture */
static const uint8_t *src;
static size_t i, n, o, total;
static unsigned get(void) { return i < n ? src[i++] : 0; }
static unsigned pixel(void) { unsigned v = get(); if (deep) v |= get() << 8; return v; }
static void put(unsigned v) { if (o < total) frame[o] = (uint16_t)v; o++; }
static void copy(int back, int len)         /* from that many bytes before */
{
    for (; len > 0; len--) put((size_t)back <= o && o - (size_t)back < total ? frame[o - (size_t)back] : 0);
}

static void unpack_2_5(bool five)
{
    unsigned queue = 0, left = 0, b;
    while (o < total && i < n) {
        unsigned tag;
        if (!left) { queue = get(); left = 4; }
        tag = queue >> 6 & 3; queue <<= 2; left--;
        if (tag == 0) put(pixel());
        else if (tag == 1) { b = get(); copy(4096 - (int)(get() << 4 | b >> 4), (int)(b & 15) + 3); }
        else if (tag == 2) {
            b = get();
            if (!five) { o += b + 2; continue; }
            if (!b) return;
            if (b == 255) { b = get(); b |= get() << 8; }
            o += b + 1;
        } else if (five) { b = get(); copy((int)(b >> 2) + 1, (int)(b & 3) + 2); }
        else return;
    }
}

static uint32_t queue;
static int fill;
static unsigned bits(int k)
{
    const unsigned v = queue & ((1u << k) - 1);
    queue >>= k;
    if ((fill -= k) <= 16) { const unsigned b = get(); queue |= (b | get() << 8) << fill; fill += 16; }
    return v;
}

static void unpack_6_8(bool eight)
{
    int k;
    for (queue = 0, k = 0; k < 32; k += 8) queue |= (uint32_t)get() << k;
    fill = 32;
    while (o < total && i < n) {
        const unsigned tag = bits(2);
        unsigned b, c, len;
        if (tag == 0) {
            len = 1;
            if (bits(1)) for (len = 2, k = 1; k <= 16; k++) { b = bits(k); len += b; if (b != (1u << k) - 1) break; }
            while (len--) put(pixel());
        } else if (tag == 1) {
            if (!bits(1)) len = bits(4) + 2;
            else if ((b = get()) < 128) len = b + 18;
            else { len = (b & 127) << 8; len += get() + 146; }
            o += len;
        } else if (tag == 2) {
            const unsigned sub = bits(2);
            if (sub == 3) { b = get(); copy((int)(b & 127) + 1, b & 128 ? 3 : 2); continue; }
            b = bits(4) << 8; b |= get();
            if (sub || b <= 0xf80) copy(4096 - (int)b, (int)sub + 3);
            else if (b == 0xfff) return;
            else {                                          /* two pixels, again and again */
                const size_t from = o - ((b >> 4 & 7) + 1);
                const unsigned c1 = from < total ? frame[from] : 0, c2 = from + 1 < total ? frame[from + 1] : 0;
                for (len = (b & 15) + 2; len; len--) { put(c1); put(c2); }
            }
        } else {
            b = get();
            if (!eight) {
                len = b >> 4 == 15 ? get() + 21 : (b >> 4) + 6;
                c = (b & 15) << 8;
            } else if (b >= 0xc0) {
                len = (b & 63) + 8;
                c = bits(4) << 8; c += get() + 1;           /* forward */
                copy(-(int)c, (int)len);
                continue;
            } else if (b & 128) { len = (b & 63) + 14; c = bits(4) << 8; }
            else { len = (b >> 4) + 6; c = (b & 15) << 8; }
            c |= get();
            copy(4096 - (int)c, (int)len);
        }
    }
}

/* the picture is kept at half its width or height while the film wants that */
static void shape(int hw, int hh)
{
    uint16_t *p = frame + BEFORE;
    int x, y;
    if (hw == half_w && hh == half_h) return;
    if (half_w) for (y = h - 1; y >= 0; y--) for (x = w - 1; x >= 0; x--) p[y * w + x] = p[(y >> half_h) * (w / 2) + x / 2];
    else if (half_h) for (y = h - 1; y >= 0; y--) memmove(p + y * w, p + y / 2 * w, (size_t)w * 2);
    if (hh && hw) { for (y = 0; y < h / 2; y++) for (x = 0; x < w / 2; x++) p[y * (w / 2) + x] = p[y * 2 * w + x * 2]; }
    else if (hh) for (y = 0; y < h / 2; y++) memmove(p + y * w, p + y * 2 * w, (size_t)w * 2);
    else if (hw) for (y = 0; y < h; y++) for (x = 0; x < w / 2; x++) p[y * (w / 2) + x] = p[y * w + x * 2];
    half_w = hw; half_h = hh;
}

static bool next(void)
{
    uint32_t flags;
    int k;
    const size_t s = at;
    at += (size_t)piece;
    if (at + 8 > size || le16(at) != 0x1305 || shown + 1 >= pictures) return false;
    src = data + at + 4;
    n = le16(at + 2) + 4u;
    if (n > size - at - 4) n = size - at - 4;
    at += 4 + n;
    for (k = 0; k < piece; k++) if (in - out < KEEP) sound[in++ % KEEP] = (int16_t)((data[s + (size_t)k] - 128) * 256);
    flags = src[0] | (uint32_t)src[1] << 8 | (uint32_t)src[2] << 16 | (uint32_t)src[3] << 24;
    i = 4; o = BEFORE; total = (size_t)(BEFORE + w * h);
    shape(flags >> 4 & 1, flags >> 5 & 1);
    switch (flags & 15) {
    case 1: memset(frame + BEFORE, 0, (size_t)(w * h) * 2);  /* fall through */
    case 0: if (!deep && n >= 772) for (k = 0; k < 256; k++) pal[k] = rgb(src + 4 + k * 3); break;
    case 2: for (k = 0; k < BEFORE; k++) frame[k] = (uint16_t)(k / 16); unpack_2_5(false); break;
    case 5: o += flags >> 8; unpack_2_5(true); break;
    case 6: o += flags >> 8; unpack_6_8(false); break;
    case 8: o += flags >> 8; unpack_6_8(true); break;
    }
    shown++;
    return true;
}

void film_stop(void) { free(data); free(frame); data = NULL; frame = NULL; }
bool film_on(void) { return data != NULL; }

bool film_start(const char *args)
{
    char name[16];
    int k;
    film_stop();
    while (*args == ' ') args++;
    for (k = 0; args[k] && args[k] != ' '; k++) { }
    while (k && args[k - 1] != '\\' && args[k - 1] != ':' && args[k - 1] != '/') k--;
    args += k;
    for (k = 0; k < 8 && args[k] && args[k] != ' ' && args[k] != '.'; k++) name[k] = args[k];
    if (!k) return false;
    strcpy(name + k, ".GDV");
    if (name[0] == 'V' || name[0] == 'v') { const char c = name[0]; name[0] = 'S'; if (!(data = file_load(name, &size))) name[0] = c; }
    if (!data && !(data = file_load(name, &size))) return false;
    w = (int)le16(20); h = (int)le16(22);
    if (!w || !h) {
        static const uint16_t kinds[][3] = {{0, 320, 200}, {2, 320, 167}, {3, 320, 180}, {5, 320, 170}, {6, 160, 85}, {7, 160, 83}, {8, 160, 90},
            {17, 640, 200}, {18, 640, 180}, {19, 640, 167}, {20, 640, 170}};
        for (k = 0; k < 11; k++) if (kinds[k][0] == le16(4)) { w = kinds[k][1]; h = kinds[k][2]; }
    }
    pictures = (int)le16(6);
    rate = (int)le16(12);
    if (size < 24 + 768 || le16(0) != 0x1994 || le16(2) != 0x2911 || w < 16 || w > 640 || w % 2 || h < 2 || h > 400 || !le16(8) ||
        (le16(10) & 15) != 1 || rate < 4000 || !(frame = calloc((size_t)(BEFORE + w * h), sizeof *frame))) { film_stop(); return false; }
    piece = rate / (int)le16(8);
    for (k = 0; k < BEFORE; k++) frame[k] = (uint16_t)(k / 8);
    at = 24;
    memset(pal, 0, sizeof pal);
    deep = (le16(14) & 3) == 2;
    if (le16(14) & 1) { for (k = 0; k < 256; k++) pal[k] = rgb(data + at + k * 3); at += 768; }
    half_w = half_h = 0;
    shown = -1; time = 0; in = out = 0; phase = 0;
    next();
    return true;
}

static int16_t made[KEEP];
static unsigned min_, mout;
void film_step(double seconds, int to_rate)
{
    static double owed;
    if (!data) return;
    time += seconds * rate / piece;                         /* the sound sets the pace */
    while (shown < time) if (!next()) { film_stop(); return; }
    for (owed += seconds * to_rate; owed >= 1; owed--) {
        const int a = in != out ? sound[out % KEEP] : 0, b = in - out > 1 ? sound[(out + 1) % KEEP] : a;
        made[min_++ % KEEP] = (int16_t)((a + (b - a) * phase) * 0.7);
        for (phase += (double)rate / to_rate; phase >= 1; phase--) if (in != out) out++;
    }
}

int film_take(int16_t *to, int frames)
{
    int k = 0;
    if (min_ - mout > KEEP) mout = min_ - KEEP;
    for (; k < frames && mout != min_; k++, mout++) to[k * 2] = to[k * 2 + 1] = made[mout % KEEP];
    return k;
}

const uint32_t *film_picture(int *pw, int *ph)     /* as on a screen of 640x400 */
{
    static uint32_t px[400][640];
    const uint16_t *f = frame + BEFORE;
    const int wide = 640 / w, high = h > 200 ? 1 : 400 / (h > 100 ? 200 : 100), top = (400 - h * high) / 2;
    int x, y;
    for (y = 0; y < 400; y++) for (x = 0; x < 640; x++) {
        const int sx = x / wide, sy = (y - top) / high;
        uint32_t v = 0;
        if (y >= top && sy < h && sx < w) {
            v = f[(sy >> half_h) * (half_w ? w / 2 : w) + (sx >> half_w)];
            v = !deep ? pal[v & 255] : (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31;
        }
        px[y][x] = 0xff000000 | v;
    }
    *pw = 640; *ph = 400;
    return px[0];
}
