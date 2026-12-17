// SPDX-License-Identifier: GPL-3.0-or-later
/* scene.c - see scene.h. */
#include "scene.h"
#include "view.h"
#include <stdlib.h>

#define G scene_game
const bool scene_exists = true;
void (*scene_on_own)(const Scene *s);
static unsigned flushes;
static uint16_t ds;                         /* the game's data segment */

uint32_t scene_word(uint16_t at) { return rd(((uint32_t)ds << 4) + at, 2); }
static void put(uint16_t at, uint32_t v) { wr(((uint32_t)ds << 4) + at, 2, v); }
static uint32_t code(uint32_t off) { return ((uint32_t)LOAD_SEG << 4) + off; }

/* ---- pictures, drawn by the game itself on two different grounds */
enum { SCR_W = 512, SCR_H = 432, SCR_AT = 32, LIST_SEG = 0xd800, HASH = 4096 };       /* A0000h to D7FFFh; the list behind */
static struct { uint64_t key; ScenePart part; } *cache;
static int cached;

static void flush(void)
{
    int i;
    for (i = 0; cache && i < HASH; i++) { free(cache[i].part.pix); free(cache[i].part.shade); cache[i].part = (ScenePart){ 0 }; cache[i].key = 0; }
    cached = 0;
    flushes++;
}

static void window(int w, int h, uint16_t pitch)
{
    put(G.w, (uint32_t)w); put(G.h, (uint32_t)h);
    put(G.pitch, pitch); put(G.offset, 0); put(G.seg, 0xa000);
}

/* 0, 1 or 2 by what became of two grounds; a shadow has one ground and what became of it */
static uint8_t how(uint8_t a, uint8_t b, uint8_t fa, uint8_t fb) { return fa == fb ? (a == b ? 0 : 2) : a == b ? 1 : a == fa && b == fb ? 0 : 2; }

static bool sprite(uint16_t handle, uint16_t n, uint16_t flags)
{
    window(SCR_W, SCR_H, SCR_W);
    put(G.org_x, 0); put(G.org_y, 0);
    C.s[DS] = ds;
    X(AX) = flags & 4 ? SCR_W / 2 : SCR_AT;
    X(BX) = flags & 4 ? SCR_H / 2 : SCR_AT;
    X(CX) = n; X(DX) = flags; X(BP) = handle;
    return pc_call((uint16_t)(LOAD_SEG + (G.sprite >> 16)), (uint16_t)G.sprite, true);
}

static const ScenePart *part(uint16_t handle, uint16_t n, uint16_t flags)
{
    static uint8_t first[SCR_W * SCR_H];
    const uint64_t key = 1ull << 63 | (uint64_t)handle << 32 | (uint64_t)n << 16 | flags;
    uint32_t i = (uint32_t)(key * 0x9e3779b97f4a7c15ull >> 52);
    int x, y, x0 = SCR_W, y0 = SCR_H, x1 = 0, y1 = 0, w, h;
    int dark = 0;
    int ga = 0, gb = 0x55;
    enum { SHADOW = 8 };
    ScenePart *p;
    for (; cache[i].key; i = (i + 1) % HASH) if (cache[i].key == key) return &cache[i].part;
    cache[i].key = key;
    cached++;
    p = &cache[i].part;
    if (flags & SHADOW) for (ga = 0; ga < 256; ga++) {       /* a ground that it changes shows its shape */
        memset(pc_scratch, ga, SCR_W * SCR_H);
        memset(first, gb = ga, sizeof first);
        if (!sprite(handle, n, flags)) return p;
        if (memcmp(first, pc_scratch, sizeof first)) break;
    } else for (y = 0; y < 2; y++) {
        memset(pc_scratch, y ? gb : ga, SCR_W * SCR_H);
        if (!sprite(handle, n, flags)) return p;
        if (!y) memcpy(first, pc_scratch, sizeof first);
    }
    for (y = 0; y < SCR_H; y++) for (x = 0; x < SCR_W; x++) if (how(first[y * SCR_W + x], pc_scratch[y * SCR_W + x], (uint8_t)ga, (uint8_t)gb)) {
        if (x < x0) x0 = x;
        if (x >= x1) x1 = x + 1;
        if (y < y0) y0 = y;
        if (y >= y1) y1 = y + 1;
    }
    if (x0 >= x1) return p;
    w = x1 - x0; h = y1 - y0;
    if (!(p->pix = malloc((size_t)(w * h) * 2))) return p;
    p->how = p->pix + w * h;
    p->x = x0 - (flags & 4 ? SCR_W / 2 : SCR_AT); p->y = y0 - (flags & 4 ? SCR_H / 2 : SCR_AT);
    p->w = w; p->h = h;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        const int a = (y + y0) * SCR_W + x + x0;
        p->pix[y * w + x] = first[a];
        p->how[y * w + x] = how(first[a], pc_scratch[a], (uint8_t)ga, (uint8_t)gb);
        if (flags & SHADOW && p->how[y * w + x]) { p->how[y * w + x] = 2; dark++; }
    }
    /* a shadow replaces every colour by another: what it makes of each of the 256 */
    if (dark && (p->shade = malloc(256))) {
        int r, j;
        for (x = 0; x < 256; x++) p->shade[x] = (uint8_t)x;
        for (r = 0; r * dark < 256; r++) {
            for (j = y = 0; y < h; y++) for (x = 0; x < w; x++) if (p->how[y * w + x])
                pc_scratch[(y + y0) * SCR_W + x + x0] = (uint8_t)(j++ + r * dark);
            if (!sprite(handle, n, flags)) break;
            for (j = y = 0; y < h; y++) for (x = 0; x < w; x++) if (p->how[y * w + x])
                p->shade[(uint8_t)(j++ + r * dark)] = pc_scratch[(y + y0) * SCR_W + x + x0];
        }
    }
    return p;
}

/* ---- the world */
uint16_t scene_map_ptr(uint16_t v)
{
    C.s[DS] = ds;
    X(AX) = v;
    return pc_call(LOAD_SEG, G.map_ptr, true) ? X(AX) : 0;
}

static struct { int from; uint16_t obj; } owner[SCENE_THINGS];      /* whose the queued pictures are, from this one on */
static int owners;
static void on_emit(int which)
{
    if (which < 4 || owners == SCENE_THINGS) return;
    owner[owners].from = (int)scene_word(G.queue_n) / 12;
    owner[owners++].obj = X(SI);
}

bool scene_take(Scene *s, int x, int y, int w, int h)
{
    static struct { uint16_t ax, bx, cx, dx, bp; uint32_t obj; } q[SCENE_THINGS];
    int i, n = 0, bx, by, cols, rows;
    uint16_t di, first, stat;
    uint32_t t;
    bool ok = false;
    s->valid = false;
    if (w > SCENE_W || h > SCENE_H) return false;
    if (!cache) cache = calloc(HASH, sizeof *cache);
    if (!s->map) { s->map = malloc(SCENE_W * SCENE_H); s->thing = malloc(SCENE_THINGS * sizeof *s->thing); }
    if (!cache || !s->map || !s->thing) return false;
    if (cached > HASH / 2) flush();
    s->x = x; s->y = y; s->w = w; s->h = h; s->flush = flushes; s->things = 0;
    pc_borrow();
    stat = (uint16_t)rd(code(G.static_at), 2);
    /* the buildings of the blocks of the map that the game does not use now */
    t = ((uint32_t)ds << 4) + scene_word(G.blocks);
    cols = (int)rd(t + 2, 2); rows = (int)rd(t + 4, 2);
    for (by = (y - 256) >> 9; by <= (y + h + 256) >> 9; by++) for (bx = (x - 256) >> 9; bx <= (x + w + 256) >> 9; bx++) {
        const int b = by * cols + bx;
        if (bx < 0 || by < 0 || bx >= cols || by >= rows) continue;
        for (i = 0; i < 4 && (int)scene_word((uint16_t)(G.blocks_now + i * 2)) != b; i++) { }
        if (i < 4) continue;
        put(G.head_arg, G.statics); put(G.block_arg, (uint32_t)b);
        C.s[DS] = ds; C.s[FS] = stat;
        if (!pc_call(LOAD_SEG, G.add_block, false)) goto out;
    }
    /* sorted by the game, then listed by its own drawing routines */
    put(G.cam_x, (uint32_t)x); put(G.cam_y, (uint32_t)y);
    window(w, h, SCR_W);
    wr(0xa0000, 4, 0);
    put(G.sort_n, 4);
    put(G.free_seg, LIST_SEG); put(G.queue_seg, LIST_SEG); put(G.queue_n, 0); put(G.queue_max, 0x7f00);
    owners = 0;
    x86_on_hook = on_emit;
    C.s[DS] = ds; C.s[FS] = stat; C.s[ES] = 0xa000;
    if (!pc_call(LOAD_SEG, G.list_static, false)) goto out;
    C.s[DS] = ds; C.s[FS] = stat; C.s[ES] = 0xa000;
    if (!pc_call(LOAD_SEG, G.list_moving, false)) goto out;
    for (di = (uint16_t)rd(0xa0000, 2); di; di = (uint16_t)rd(0xa0000 + di, 2)) {
        first = di;
        do {
            const uint16_t kind = (uint16_t)rd(0xa0000 + di + 10, 2);
            C.s[DS] = ds; C.s[FS] = stat; X(SI) = (uint16_t)rd(0xa0000 + di + 8, 2);
            if (!pc_call(LOAD_SEG, (uint16_t)(kind == 1 ? G.emit_static : G.emit_moving), false)) goto out;
            di = (uint16_t)rd(0xa0000 + di + 4, 2);
        } while (di != first);
    }
    x86_on_hook = NULL;
    for (n = 0, i = -1; n < (int)scene_word(G.queue_n) / 12 && n < SCENE_THINGS; n++) {
        const uint32_t a = (LIST_SEG << 4) + (uint32_t)n * 12;
        while (i + 1 < owners && owner[i + 1].from <= n) i++;
        q[n].ax = (uint16_t)rd(a, 2); q[n].bx = (uint16_t)rd(a + 2, 2); q[n].cx = (uint16_t)rd(a + 4, 2);
        q[n].dx = (uint16_t)rd(a + 6, 2); q[n].bp = (uint16_t)rd(a + 8, 2);
        q[n].obj = i < 0 ? 0 : (uint32_t)owner[i].obj << 16 | (uint32_t)(n - owner[i].from);
    }
    G.map(&G, s);                           /* only now: it maps other memory over the things */
    for (i = 0; i < n; i++) {
        const ScenePart *p = part(q[i].bp, q[i].cx, q[i].dx);
        SceneThing *o = &s->thing[s->things];
        const int px = x + (int16_t)q[i].ax, py = y + (int16_t)q[i].bx;
        if (!p->pix || px + p->x >= x + w || py + p->y >= y + h || px + p->x + p->w <= x || py + p->y + p->h <= y) continue;
        *o = (SceneThing){ p, px, py, q[i].obj, 0, 0 };
        s->things++;
    }
    ok = true;
out:
    pc_return();
    s->valid = ok;
    return ok;
}

void scene_link(Scene *s, const Scene *prev)
{
    enum { JUMP = 48 };                     /* further in a tick is not a movement */
    static struct { uint32_t obj; int n; } was[16384];
    int i, n;
    uint32_t a;
    memset(was, 0, sizeof was);
    if (!prev->valid) return;
    for (n = 0; n < prev->things; n++) {
        for (a = prev->thing[n].obj * 2654435761u >> 18; was[a].n && was[a].obj != prev->thing[n].obj; a = (a + 1) & 16383) { }
        was[a].obj = prev->thing[n].obj; was[a].n = n + 1;
    }
    for (i = 0; i < s->things; i++) {
        SceneThing *o = &s->thing[i];
        for (a = o->obj * 2654435761u >> 18; was[a].n && was[a].obj != o->obj; a = (a + 1) & 16383) { }
        if (was[a].n) {
            const int x = prev->thing[was[a].n - 1].x - o->x, y = prev->thing[was[a].n - 1].y - o->y;
            if (abs(x) <= JUMP && abs(y) <= JUMP) { o->dx = x; o->dy = y; }
        }
    }
}

void scene_colors(Scene *s)
{
    int i;
    vga_colors(s->rgb);
    for (i = 0; i < 256; i++) s->rgb[i] |= 0xff000000;
}

static int nearest(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

/* line y (in pixels that are 1/k of the game's) as colour numbers; wide: the map's line, enlarged */
typedef struct Spot { const SceneThing *o; int x, y; } Spot;
static void line(const Spot *spot, int n, int k, int ox, int w, int y, const uint8_t *wide, uint8_t *to)
{
    int i, x;
    memcpy(to, wide, (size_t)w);
    for (i = 0; i < n; i++) {
        const ScenePart *p = spot[i].o->part;
        const int r = y - spot[i].y;
        int a, b, c, f;
        const uint8_t *pix, *hw;
        if (r < 0 || r >= p->h * k) continue;
        a = spot[i].x - ox; b = a + p->w * k;
        pix = p->pix + r / k * p->w; hw = p->how + r / k * p->w;
        if (b > w) b = w;
        x = a < 0 ? 0 : a;
        c = (x - a) / k; f = (x - a) % k;
        for (; x < b; x++) {
            if (hw[c] == 1) to[x] = pix[c];
            else if (hw[c] && p->shade) to[x] = p->shade[to[x]];
            if (++f == k) { f = 0; c++; }
        }
    }
}

static int spots(const Scene *s, double t, int k, int ox, int oy, int w, int h, Spot *spot)
{
    int i, n = 0;
    for (i = 0; i < s->things; i++) {
        const SceneThing *o = &s->thing[i];
        const int x = (o->x + o->part->x) * k + nearest(o->dx * (1 - t) * k), y = (o->y + o->part->y) * k + nearest(o->dy * (1 - t) * k);
        if (x < ox + w && x + o->part->w * k > ox && y < oy + h && y + o->part->h * k > oy) spot[n++] = (Spot){ o, x, y };
    }
    return n;
}

static void enlarge(const uint8_t *from, int k, int skip, int w, uint8_t *to)
{
    int x = 0, f = skip;
    if (k == 1) { memcpy(to, from, (size_t)w); return; }
    while (x < w) { for (; f < k && x < w; f++) to[x++] = *from; f = 0; from++; }
}

void scene_draw(const Scene *s, double t, int k, int ox, int oy, int w, int h, uint32_t *out, int pitch)
{
    static Spot spot[SCENE_THINGS];
    static uint8_t wide[8192], row[8192];
    const int n = s->flush == flushes ? spots(s, t, k, ox, oy, w, h, spot) : 0;
    int x, y, last = -1;
    for (y = 0; y < h; y++) {
        const int my = (y + oy) / k;
        if (my != last) enlarge(s->map + (my - s->y) * SCENE_W + ox / k - s->x, k, ox % k, w, wide);
        last = my;
        line(spot, n, k, ox, w, y + oy, wide, row);
        for (x = 0; x < w; x++) out[y * pitch + x] = s->rgb[row[x]];
    }
}

const uint32_t *scene_overlay(const Scene *s)
{
    static uint32_t px[200][320];
    int x, y;
    if (!s->has_over) return NULL;
    for (y = 0; y < 200; y++) for (x = 0; x < 320; x++)
        px[y][x] = !s->over_how[y][x] ? 0 : s->over_how[y][x] == 1 ? s->rgb[s->over[y][x]] : 0xa0000000;
    return px[0];
}

int scene_differs(const Scene *s)
{
    static Spot spot[SCENE_THINGS];
    uint8_t row[320];
    const int cx = s->at.cam_x, cy = s->at.cam_y, n = spots(s, 1, 1, cx, cy, 320, 200, spot);
    int x, y, bad = 0;
    if (cx < s->x || cy < s->y || cx + 320 > s->x + s->w || cy + 200 > s->y + s->h) return -1;
    for (y = 0; y < 200; y++) {
        line(spot, n, 1, cx, 320, y + cy, s->map + (y + cy - s->y) * SCENE_W + cx - s->x, row);
        for (x = 0; x < 320; x++) {
            if (s->over_how[y][x] == 1) row[x] = s->over[y][x];
            else if (s->over_how[y][x]) continue;
            bad += row[x] != s->own[y][x];
        }
    }
    return bad;
}

/* ---- following the game */
enum { AT_LIST, AT_BACKGROUND, AT_REPLAY, AT_REPLAYED };
static Scene *now;                          /* the tick that is being drawn */
static uint32_t world_n;                    /* where the texts begin in the list of pictures */
static Scene *wait[8];                      /* taken, not yet shown */
static unsigned in, out;
static unsigned last_tick;
static int missing;

static void texts(Scene *s)                 /* what the game draws after the world */
{
    static uint8_t first[320 * 200], list[0x8000];
    const uint32_t n = scene_word(G.queue_n);
    int i, r;
    s->has_over = false;
    memset(s->over_how, 0, sizeof s->over_how);
    if (scene_word(G.queue_seg) != scene_word(G.free_seg) || n <= world_n || n - world_n > 0x7000) return;
    for (i = 0; i < (int)(n - world_n); i++) list[i] = (uint8_t)rd((scene_word(G.queue_seg) << 4) + world_n + (uint32_t)i, 1);
    pc_borrow();
    for (r = 0; r < 2; r++) {
        memset(pc_scratch, r ? 0x55 : 0, 320 * 200);
        window(320, 200, 320);
        for (i = 0; i < (int)(n - world_n); i++) wr((LIST_SEG << 4) + (uint32_t)i, 1, list[i]);
        put(G.free_seg, LIST_SEG); put(G.queue_seg, LIST_SEG); put(G.queue_n, n - world_n);
        C.s[DS] = ds;
        if (!pc_call((uint16_t)(LOAD_SEG + (G.replay_fn >> 16)), (uint16_t)G.replay_fn, true)) break;
        if (!r) memcpy(first, pc_scratch, sizeof first);
    }
    if (r == 2) for (i = 0; i < 320 * 200; i++) {
        (&s->over[0][0])[i] = first[i];
        if (((&s->over_how[0][0])[i] = how(first[i], pc_scratch[i], 0, 0x55))) s->has_over = true;
    }
    pc_return();
}

static void on_hook(int which)
{
    uint32_t a;
    int y, w;
    switch (which) {
    case AT_LIST: {
        SceneWhere at;
        ds = C.s[DS];
        if (scene_word(G.w) != 320 || scene_word(G.h) != 200) { now = NULL; return; }
        if (pc_frame_no - last_tick > 120) flush();         /* another level may have other pictures */
        last_tick = pc_frame_no;
        a = ((uint32_t)ds << 4) + scene_word(G.blocks);
        at.cam_x = (int16_t)scene_word(G.cam_x); at.cam_y = (int16_t)scene_word(G.cam_y);
        at.world_w = (int)rd(a + 2, 2) * 512; at.world_h = (int)rd(a + 4, 2) * 512;
        at.focus_x = at.cam_x + 160; at.focus_y = at.cam_y + 100;
        now = at.cam_x < 0 || at.cam_y < 0 || at.cam_x + 320 > at.world_w || at.cam_y + 200 > at.world_h ? NULL : view_take(&at);
        break;
    }
    case AT_BACKGROUND: world_n = scene_word(G.queue_n); break;
    case AT_REPLAY: if (now) texts(now); break;
    case AT_REPLAYED:
        if (!now) break;
        a = (scene_word(G.seg) << 4) + scene_word(G.offset); w = (int)scene_word(G.pitch);
        for (y = 0; y < 200; y++) memcpy(now->own[y], pc_flat(a + (uint32_t)(y * w)), 320);
        if (scene_on_own) scene_on_own(now);
        if (in - out < 8) wait[in++ % 8] = now;
        now = NULL;
        break;
    }
}

static void on_picture(void)                /* a vertical blank: is one of the waiting ticks on the screen? */
{
    unsigned i;
    for (i = in; i != out; i--) if (vga_shows(wait[(i - 1) % 8]->own[0])) {
        for (; out != i; out++) view_show(wait[out % 8]);
        missing = 0;
        return;
    }
    if (view_scene() && vga_shows(view_scene()->own[0])) { missing = 0; return; }
    if (++missing > 3 && view_scene()) view_lost();
    if (in - out > 6) out = in - 6;
}

void scene_start(void)
{
    static const uint16_t *const at[] = { &G.list, &G.background, &G.replay, &G.replayed };
    int i;
    for (i = 0; i < 4; i++) x86_hook[i] = code(*at[i]);
    x86_hook[4] = code(G.emit_static); x86_hook[5] = code(G.emit_moving);
    rec_hook();
    x86_on_hook = on_hook;
    pc_on_picture = on_picture;
    in = out = 0;
    now = NULL;
}
