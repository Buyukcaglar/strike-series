// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_strike.h - the world of Urban Strike and Jungle Strike, which are made with the same engine; included by
 * scene_GAME.c after its addresses.
 *
 * The game keeps 512x512 pixels of map in the two planes, for a region that follows the camera, and a list of objects.
 * Every tick its main loop moves the objects, then the camera, then builds the sprite list.
 * A plane is described by 0x58 bytes, PLANE_A (buildings and what stands above the ground) and PLANE_B (the ground):
 *   +16 region in tiles, +24 in pixels (top, left, bottom, right), +40 the region's limits, +64 the box in which
 *   objects count as visible, +72 camera (y, x), +80 the tile sets it needs. */
const bool scene_exists = true;

bool scene_busy(void) { return RL(VBLANK) == FLYING && (vdp_reg[1] & 0x40); }

bool scene_now(SceneWhere *w)
{
    uint32_t pc = M.pc & 0xffffffu, o;
    if (pc < LOOP || pc > LOOP_END || vdp_pic_w != 320 || !(vdp_reg[1] & 0x40)) return false;
    w->cam_x = (int16_t)RW(PLANE_B + 74);
    w->cam_y = (int16_t)RW(PLANE_B + 72);
    w->world_w = (int)RW(PLANE_B + 46) + 512;
    w->world_h = (int)RW(PLANE_B + 44) + 512;
    w->focus_x = w->cam_x + 160;
    w->focus_y = w->cam_y + 112;
    if ((o = RL(PLAYER))) {
        uint32_t pos = RL(o + 34);
        w->focus_x = (int16_t)RW(pos);
        w->focus_y = (int16_t)RW(pos + 4) - (int16_t)RW(pos + 8);
    }
    return true;
}

static void pixels(const SceneView *v, uint8_t *map)
{
    int cx, cy, r, i;
    for (cy = 0; cy < 64; cy++)
        for (cx = 0; cx < 64; cx++) {
            uint32_t at = (uint32_t)(((cy + v->y / 8) & 63) * 64 + ((cx + v->x / 8) & 63)) * 2;
            uint32_t a = be16(vdp_vram + 0xc000 + at), b = be16(vdp_vram + 0xe000 + at);
            uint8_t bg = vdp_reg[7] & 63;
            for (r = 0; r < 8; r++) {
                uint8_t ta[8], tb[8], *o = map + (cy * 8 + r) * SCENE_VIEW + cx * 8;
                vdp_tile(ta, a, (uint32_t)r);
                vdp_tile(tb, b, (uint32_t)r);
                for (i = 0; i < 8; i++) {
                    uint8_t p = ta[i], q = tb[i], c = bg, hi = 0;
                    if (q & 15) { c = q & 63; hi = q & 0x80; }
                    if (p & 15) { if ((p & 0x80) || !hi) c = p & 63; hi |= p & 0x80; }
                    o[i] = c | hi;
                }
            }
        }
}

/* sy, size, at, sx: the four words of a sprite as the hardware takes them */
static void sprite(SceneView *v, uint32_t sy, uint32_t size, uint32_t at, uint32_t sx, uint32_t obj, int ax, int ay)
{
    SceneSprite *s = &v->spr[v->sprites];
    uint32_t row, c;
    uint32_t w = (size >> 10 & 3) + 1, h = (size >> 8 & 3) + 1;
    s->x = (int16_t)(sx - 0x80) + v->x;
    s->y = (int16_t)(sy - 0x80) + v->y;
    s->w = (uint8_t)(w * 8);
    s->h = (uint8_t)(h * 8);
    if (v->sprites == SCENE_SPRITES || s->x >= v->x1 + 64 || s->y >= v->y1 + 64 || s->x + s->w <= v->x0 - 64 ||
        s->y + s->h <= v->y0 - 64) return;
    s->obj = obj;
    s->ax = ax;
    s->ay = ay;
    for (row = 0; row < h * 8; row++)
        for (c = 0; c < w; c++) {
            uint32_t tc = (at & 0x800) ? w - 1 - c : c, tr = (at & 0x1000) ? h * 8 - 1 - row : row;
            vdp_tile(v->pix[v->sprites] + row * 32 + c * 8, (at & 0xe800) | ((at + tc * h + (tr >> 3)) & 0x7ff), tr & 7);
        }
    v->sprites++;
}

static bool region(uint32_t plane, const SceneView *v)
{
    M.a[1] = plane;
    M.d[2] = (uint32_t)v->x;
    M.d[3] = (uint32_t)v->y;
    if (!gen_call(SET_REGION)) return false;
    WW(plane + 72, (uint32_t)v->y);
    WW(plane + 74, (uint32_t)v->x);
    M.a[1] = plane;
    return gen_call(plane == PLANE_B ? MAP_B : MAP_A);
}

/* stands for what plane A shows in this region: the buildings there and their states */
static uint32_t buildings(void)
{
    uint32_t o, h = RL(LEVEL) ^ RL(SETS_LOADED) * 31, n = 0;
    for (o = RL(BUILDINGS); o && n < 1000; o = RL(o), n++)
        h = ((((h ^ o) * 16777619u) ^ RL(o + 8)) * 16777619u ^ RW(o + 22) << 16 ^ RW(o + 24)) * 16777619u;
    return h;
}

/* what DRAW_A leaves for OBJECT_SPRITES: the heights of the ground's cells, and which sprites go behind them */
static void heights(uint8_t *keep, bool back)
{
    uint8_t *a = g_ram + (RW(HEIGHTS + 2) & 0xffff), *b = g_ram + (RW(HEIGHTS + 6) & 0xffff);
    if (back) { memcpy(a, keep, 0x1000); memcpy(b, keep + 0x1000, 0x2000); }
    else { memcpy(keep, a, 0x1000); memcpy(keep + 0x1000, b, 0x2000); }
}

static bool draw_map(const SceneView *v, SceneMap *m)
{
    if (!gen_call(LOAD_SETS)) return false;
    WW(DRAW_A_ALL, 1);
    M.a[1] = PLANE_A + 16;
    if (!gen_call(DRAW_A) || !gen_call(DRAW_B)) return false;
    pixels(v, m->pix);
    heights(m->extra, false);
    return true;
}

bool scene_view(SceneView *v)
{
    uint32_t o, guard = 0;
    SceneMap *m;
    bool found;
    WL(MESSAGE, 0xfe17b800);                             /* objects must not hide below a message */
    if (!region(PLANE_B, v) || !region(PLANE_A, v)) return false;
    m = scene_map(v->x, v->y, buildings(), &found);
    v->map = m->pix;
    if (found) heights(m->extra, true);
    else if (!draw_map(v, m)) { m->used = 0; return false; }
    v->sprites = 0;
    for (o = RL(OBJECTS); o && guard < 500; o = RL(o), guard++) {
        uint32_t pos = RL(o + 34), k, parts = RW(o + 76) + 1, n, e;
        int x = (int16_t)RW(pos), y = (int16_t)RW(pos + 4) - (int16_t)RW(pos + 8);
        bool shown = RW(o + 32) & 0x400;
        if (x < v->x0 - 128 || x > v->x1 + 128 || y < v->y0 - 128 || y > v->y1 + 128) continue;
        for (k = 0; k < parts && k < 16; k++) {
            uint32_t p = RL(o + 78 + k * 4);
            if (!shown) WW(p + 4, 0xffff);               /* its image was not loaded */
            WB(p + 34, RB(p + 34) & ~8u);                /* its animation moved on this tick already */
        }
        M.a[0] = o;
        M.a[2] = pos;
        if (!shown && !gen_call(OBJECT_IMAGE)) return false;
        WW(SPRITE_COUNT, 1);
        M.a[0] = o;
        M.a[2] = pos;
        M.a[3] = SPRITES;
        if (!gen_call(OBJECT_SPRITES)) return false;
        n = RW(SPRITE_COUNT) - 1;
        for (k = 0, e = 0; k < parts; k++) {             /* +28 of a part: its place on the screen */
            uint32_t p = RL(o + 78 + k * 4), image = RL(p), m = RW(image + 18) + 1, i;
            int px = v->x + (int16_t)RW(p + 28), py = v->y + (int16_t)RW(p + 30);
            if (PARTS_ONLY) {                            /* the vertical blank makes the sprites from the part */
                uint32_t at = RL(p + 46) + RW(image + 22), before = RB(p + 34) & 0x40 ? RW(p + 26) : 0;
                for (i = 0; i < m && i < 80; i++, at += 8)
                    sprite(v, RW(at) + RW(p + 30), RW(at + 2), RW(at + 4) | before, RW(at + 6) + RW(p + 28), p, px, py);
            } else for (; m && e < n; m--, e++) {
                i = SPRITES + e * 8;
                sprite(v, RW(i), RW(i + 2), RW(i + 4), RW(i + 6), p, px, py);
            }
        }
    }
    return true;
}
