// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_jungle.c - where Jungle Strike (DOS, CD) keeps its world. See scene.h. */
#include "scene.h"

/* The map: one sheet of tiles of 16x16 pixels, 256 of them; the number's next bits mirror a tile. */
static void map(const SceneGame *g, Scene *s)
{
    static uint8_t tile[0x10000];
    const uint32_t t = (uint32_t)(uint16_t)(scene_map_ptr((uint16_t)scene_word(0x961d)) + 1) << 4, base = scene_word(0x961f);
    const uint32_t width = scene_word((uint16_t)(0x17ea + scene_word(0x5b0a) * 2));
    int x, y, i, r, c;
    (void)g;
    for (i = 0; i < 0x10000; i += 4) { const uint32_t v = rd(t + (uint32_t)i, 4); memcpy(tile + i, &v, 4); }
    for (y = s->y & ~15; y < s->y + s->h; y += 16) for (x = s->x & ~15; x < s->x + s->w; x += 16) {
        const uint32_t n = rd(((base + (uint32_t)(y >> 4) * width / 8) << 4 & 0xfffff) + (uint32_t)(x >> 4) * 2, 2);
        const uint8_t *p = tile + ((n & 255) << 8);
        for (r = 0; r < 16; r++) for (c = 0; c < 16; c++) {
            const int px = x + c - s->x, py = y + r - s->y;
            if (px >= 0 && px < s->w && py >= 0 && py < s->h)
                s->map[py * SCENE_W + px] = p[(n & 0x200 ? 15 - r : r) * 16 + (n & 0x100 ? 15 - c : c)];
        }
    }
}

const SceneGame scene_game = {
    .list = 0xe8a0, .list_static = 0xe9bb, .list_moving = 0xebea, .background = 0x1527, .replay = 0x16bd, .replayed = 0x16c2,
    .add_block = 0xe398, .map_ptr = 0x02b9, .sprite = 0x0fbe5c14, .replay_fn = 0x0fbe6530, .static_at = 8,
    .w = 0x93a, .h = 0x93c, .pitch = 0x948, .offset = 0x94a, .seg = 0x94c, .cam_x = 0x51d2, .cam_y = 0x51d4, .org_x = 0x16a3, .org_y = 0x16a5,
    .free_seg = 2, .queue_seg = 0x17d4, .queue_n = 0x17d6, .queue_max = 0x17d8, .sort_n = 0x5dc0, .statics = 0x5d10,
    .head_arg = 0x1fca, .block_arg = 0x1fe0, .blocks = 0x5ce4, .blocks_now = 0x5d1e,
    .emit_static = 0xf090, .emit_moving = 0xf5e0, .map = map};

/* the music device the player chose in the options: 0 none, 1 AdLib, 2 Sound Blaster, 3 MT-32, 4 Sound Canvas */
const uint32_t dos_music_at = 0x16d9 * 16 + 0x1dc9;     /* data segment, from where the program is loaded */
