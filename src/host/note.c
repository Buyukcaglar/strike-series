// SPDX-License-Identifier: GPL-3.0-or-later
/* note.c - see note.h. The letters come from the font the build puts into the program (font.c). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma clang diagnostic ignored "-Wunused-function"
#include "stb_truetype.h"
#include "note.h"
#include "video.h"

extern const unsigned char font_data[];

static char text[2048];
static double left, end;
static bool fresh, shown;
static int drawn_h;

void note_show(const char *t, double seconds)
{
    snprintf(text, sizeof text, "%s", t ? t : "");
    left = seconds;
    end = 0;
    fresh = true;
}

static void draw(int window_h)
{
    static uint32_t px[VIDEO_NOTE * VIDEO_NOTE];
    static stbtt_fontinfo font;
    static bool ready;
    float size = (float)window_h / 30, scale;
    int lines = 1, up, down, gap, pad, step, tab = 0, width = 0, pass, w = 0, h = 0, i;
    const char *s;
    if (!ready) ready = stbtt_InitFont(&font, font_data, 0) != 0;
    for (s = text; *s; s++) lines += *s == '\n';
    if (size < 14) size = 14;
    if (size > (float)VIDEO_NOTE / ((float)lines * 1.3f + 2)) size = (float)VIDEO_NOTE / ((float)lines * 1.3f + 2);
    scale = stbtt_ScaleForPixelHeight(&font, size);
    stbtt_GetFontVMetrics(&font, &up, &down, &gap);
    pad = (int)(size * 0.5f);
    step = (int)(size * 1.2f);
    for (pass = 0; pass < 3; pass++) {           /* where the second column starts; the size; the letters */
        float x = (float)pad;
        int y = pad + (int)((float)up * scale);
        if (pass == 2) {
            w = width + pad > VIDEO_NOTE ? VIDEO_NOTE : width + pad;
            h = lines * step + 2 * pad > VIDEO_NOTE ? VIDEO_NOTE : lines * step + 2 * pad;
            for (i = 0; i < w * h; i++) px[i] = 0xc8101418u;
        }
        for (s = text; *s; s++) {
            int adv, lsb, gw, gh, gx, gy, a, b;
            if (*s == '\n') { x = (float)pad; y += step; continue; }
            if (*s == '\t') { if (pass == 0 && (int)x > tab) tab = (int)x; if (pass) x = (float)(tab + pad); continue; }
            stbtt_GetCodepointHMetrics(&font, *s, &adv, &lsb);
            if (pass == 2) {
                unsigned char *g = stbtt_GetCodepointBitmap(&font, scale, scale, *s, &gw, &gh, &gx, &gy);
                for (b = 0; g && b < gh; b++)
                    for (a = 0; a < gw; a++) {
                        int X = (int)x + gx + a, Y = y + gy + b;
                        uint32_t v = g[b * gw + a], d;
                        if (X < 0 || Y < 0 || X >= w || Y >= h || !v) continue;
                        d = 0xc8 + (0xff - 0xc8) * v / 255;
                        px[Y * w + X] = d << 24 | (0x10 + 0xe0 * v / 255) << 16 | (0x14 + 0xe0 * v / 255) << 8 | (0x18 + 0xe0 * v / 255);
                    }
                stbtt_FreeBitmap(g, NULL);
            }
            x += (float)adv * scale;
            if (pass == 1 && (int)x > width) width = (int)x + 1;
        }
    }
    video_note(px, w, h);
}

void note_update(double now, int window_h)
{
    if (fresh || (shown && window_h != drawn_h)) {
        if (fresh) end = left > 0 ? now + left : 0;
        fresh = false;
        shown = text[0] != 0;
        drawn_h = window_h;
        if (shown) draw(window_h);
        else video_note(NULL, 0, 0);
    } else if (shown && end > 0 && now > end) {
        shown = false;
        text[0] = 0;
        video_note(NULL, 0, 0);
    }
}
