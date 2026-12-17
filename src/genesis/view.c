// SPDX-License-Identifier: GPL-3.0-or-later
/* view.c - see view.h. */
#include <math.h>
#include "genesis.h"
#include "scene.h"
#include "view.h"

enum { MARGIN = 16, JUMP = 12 };         /* the camera's way in a tick that is still a movement, and room for it */

typedef struct Shot {
    Scene scene;
    double x, y;                         /* the view's top left corner in the world */
    int w, h;                            /* its size */
    uint32_t frame;                      /* when the game finished this tick */
} Shot;

ViewOptions view_opt = {true, true, 0};
static Shot shots[2], *cur = &shots[0], *prev = &shots[1];
static double shape = 320.0 / 224.0;
static int missing;                      /* pictures since the last tick that was not the game being slow */

static double limit(double v, double lo, double hi) { return hi < lo ? lo : v < lo ? lo : v > hi ? hi : v; }

static void tick(void)
{
    SceneWhere at;
    Shot *s = prev;
    double f, cx, cy;
    int x0, y0, x1, y1, w, h;
    if (!scene_exists || (!view_opt.wide && !view_opt.smooth && !view_opt.zoom)) { cur->scene.valid = false; return; }
    if (!scene_now(&at)) {
        if (!scene_busy() && ++missing > 2) cur->scene.valid = false;
        if (gen_frame_no - cur->frame > 30) cur->scene.valid = false;
        return;
    }
    missing = 0;
    f = pow(2, view_opt.zoom / 6.0);
    h = (int)(vdp_pic_h * f + 0.5);
    w = (int)(vdp_pic_h * f * (view_opt.wide ? shape : (double)vdp_pic_w / vdp_pic_h) + 0.5);
    if (h > at.world_h) h = at.world_h;
    if (w > at.world_w) w = at.world_w;
    if (w > VIEW_MAX_W / 2) w = VIEW_MAX_W / 2;
    /* the zoom leaves the player at the same place of the picture */
    cx = at.cam_x + vdp_pic_w / 2;
    cy = at.cam_y + vdp_pic_h / 2;
    cx = at.focus_x + (cx - at.focus_x) * f;
    cy = at.focus_y + (cy - at.focus_y) * f;
    s->x = limit(cx - w / 2, 0, at.world_w - w);
    s->y = limit(cy - h / 2, 0, at.world_h - h);
    s->w = w;
    s->h = h;
    s->frame = gen_frame_no;
    s->scene.at = at;
    x0 = (int)limit(floor(s->x) - MARGIN, 0, at.world_w);
    y0 = (int)limit(floor(s->y) - MARGIN, 0, at.world_h);
    x1 = (int)limit(ceil(s->x) + w + MARGIN, 0, at.world_w);
    y1 = (int)limit(ceil(s->y) + h + MARGIN, 0, at.world_h);
    if (scene_take(&s->scene, x0, y0, x1 - x0, y1 - y0)) scene_link(&s->scene, &cur->scene);
    prev = cur;
    cur = s;
}

void view_init(void) { gen_on_vblank = tick; }

void view_shape(double s) { shape = limit(s, 1, 4); }

bool view_draw(double ahead, int max_h, uint32_t *out, int pitch, int *w, int *h, int *scale)
{
    double x = cur->x, y = cur->y, t = 1;
    int k = 1, ix, iy;
    if (!cur->scene.valid) return false;
    if (view_opt.smooth) {
        while (k < 4 && cur->h * (k + 1) <= max_h && cur->w * (k + 1) <= VIEW_MAX_W && cur->h * (k + 1) <= VIEW_MAX_H) k++;
        if (prev->scene.valid && cur->frame > prev->frame && cur->frame - prev->frame <= 4 && prev->w == cur->w && prev->h == cur->h) {
            /* the tick of cur->frame was complete when that frame's gen_frame was over, one before gen_frame_no */
            t = limit((gen_frame_no - cur->frame - 1 + ahead) / (cur->frame - prev->frame), 0, 1);
            if (fabs(prev->x - x) <= JUMP && fabs(prev->y - y) <= JUMP) {
                x = prev->x + (x - prev->x) * t;
                y = prev->y + (y - prev->y) * t;
            } else t = 1;
        }
    }
    scene_colors(&cur->scene);
    ix = (int)floor(x * k + 0.5);
    iy = (int)floor(y * k + 0.5);
    if (ix + cur->w * k > (cur->scene.x + cur->scene.w) * k) ix = (cur->scene.x + cur->scene.w - cur->w) * k;
    if (iy + cur->h * k > (cur->scene.y + cur->scene.h) * k) iy = (cur->scene.y + cur->scene.h - cur->h) * k;
    scene_draw(&cur->scene, t, k, ix, iy, cur->w * k, cur->h * k, out, pitch);
    *w = cur->w * k;
    *h = cur->h * k;
    *scale = k;
    return true;
}
