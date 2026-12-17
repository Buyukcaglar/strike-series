// SPDX-License-Identifier: GPL-3.0-or-later
/* view.h - what of the game's world is shown: widescreen, zoom and the motion between two ticks. Uses scene.h. */
#ifndef VIEW_H
#define VIEW_H

#include <stdbool.h>
#include <stdint.h>

#define VIEW_ZOOM_IN (-6)                /* steps of 2^(1/6): twice as large */
#define VIEW_ZOOM_OUT 8                  /* two and a half times as much */
#define VIEW_PIXEL_SHAPE ((4.0 / 3.0) / (320.0 / 224.0))     /* width of a pixel by its height on a television */
#define VIEW_MAX_W 4096                  /* of view_draw's picture */
#define VIEW_MAX_H 2048

typedef struct ViewOptions {
    bool wide;                           /* as wide as the window */
    bool smooth;                         /* motion between ticks; shows everything up to one tick late */
    int zoom;                            /* VIEW_ZOOM_IN..VIEW_ZOOM_OUT, 0: as the game */
} ViewOptions;

extern ViewOptions view_opt;

void view_init(void);
/* The window's shape in game pixels (width by height), known before the next tick. */
void view_shape(double pixels_wide_by_high);
/* Draws the world as it is `ahead` frames (0..1) after the last gen_frame, at most max_h lines high, and gives its size
 * and how many of its pixels a game pixel has. False: the game's own picture (vdp_pic) is the one to show. */
bool view_draw(double ahead, int max_h, uint32_t *out, int pitch, int *w, int *h, int *k);

#endif
