// SPDX-License-Identifier: GPL-3.0-or-later
/* video.h - the picture on the window, by Direct3D 11. */
#ifndef VIDEO_H
#define VIDEO_H
#include <stdbool.h>
#include <stdint.h>

enum { CRT_OFF, CRT_SCANLINES, CRT_TUBE, CRT_COUNT };    /* plain; scanlines; scanlines, mask, glow and curve */
typedef struct {
    int crt;                 /* CRT_* */
    bool tv_shape;           /* the picture 4:3 as on a television, else square pixels */
    bool integer;            /* whole multiples of the picture's lines only */
} VideoOptions;

bool video_init(void *hwnd);
void video_resize(int w, int h);
void video_picture(const uint32_t *px, int pitch, int w, int h);     /* 0xffRRGGBB, pitch in pixels */
void video_draw(const VideoOptions *o, bool vsync);
bool video_save(const char *path);                                   /* what the window shows, as .ppm */
void video_quit(void);
#endif
