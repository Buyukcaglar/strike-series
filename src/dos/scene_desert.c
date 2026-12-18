// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_desert.c - where Desert Strike (DOS, CD) keeps its world. See scene.h. */
#include "scene.h"

/* The map: blocks of 64x64 tiles, 12 in a row whatever the level; a tile is 8x8 pixels. */
static void map(const SceneGame *g, Scene *s)
{
    static uint8_t tile[0x10000];
    const uint32_t t = (uint32_t)(uint16_t)(scene_map_ptr((uint16_t)scene_word(0xaf6c)) + 1) << 4, base = scene_word(0xaf6e);
    const uint16_t table = (uint16_t)scene_word((uint16_t)(0xb10c + scene_word(0x664a) * 2));
    int x, y, i, r;
    (void)g;
    for (i = 0; i < 0x10000; i += 4) { const uint32_t v = rd(t + (uint32_t)i, 4); memcpy(tile + i, &v, 4); }
    for (y = s->y & ~7; y < s->y + s->h; y += 8) for (x = s->x & ~7; x < s->x + s->w; x += 8) {
        const uint32_t seg = scene_word((uint16_t)(table + (y >> 9) * 24 + (x >> 9) * 2)) + base;
        const uint8_t *p = tile + (rd((seg << 4 & 0xfffff) + (uint32_t)((y >> 3 & 63) * 128 + (x >> 3 & 63) * 2), 2) << 6 & 0xffff);
        for (r = 0; r < 8; r++) {
            const int py = y + r - s->y, a = x < s->x ? s->x - x : 0, b = x + 8 > s->x + s->w ? s->x + s->w - x : 8;
            if (py >= 0 && py < s->h) memcpy(s->map + py * SCENE_W + x + a - s->x, p + r * 8 + a, (size_t)(b - a));
        }
    }
}

const SceneGame scene_game = {
    .list = 0xdb00, .list_static = 0xdc16, .list_moving = 0xdddf, .background = 0xeca0, .replay = 0x142f, .replayed = 0x1434,
    .add_block = 0xd5e3, .map_ptr = 0x0252, .sprite = 0x0ef25c14, .replay_fn = 0x0ef2635c, .static_at = 6,
    .w = 0x8b8, .h = 0x8ba, .pitch = 0x8c6, .offset = 0x8c8, .seg = 0x8ca, .cam_x = 0x5d52, .cam_y = 0x5d54, .org_x = 0x1c22, .org_y = 0x1c24,
    .free_seg = 2, .queue_seg = 0x1d52, .queue_n = 0x1d54, .queue_max = 0x1d56, .sort_n = 0x6990, .statics = 0x68e0,
    .head_arg = 0x258a, .block_arg = 0x25a0, .blocks = 0x68b4, .blocks_now = 0x68ee,
    .emit_static = 0xe170, .emit_moving = 0xe740, .map = map};

/* the music device the player chose in the options: 0 none, 1 AdLib, 2 Sound Blaster, 3 MT-32, 4 Sound Canvas */
const uint32_t dos_music_at = 0x1532 * 16 + 0x2329;     /* data segment, from where the program is loaded */
