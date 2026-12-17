// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_desert-gen.c - the world of the Genesis version of Desert Strike: the addresses for scene_strike.h. */
#include "genesis.h"
#include "scene.h"

enum {
    LOOP = 0x007bf0, LOOP_END = 0x007bf8,    /* waits for the vertical blank */
    PLANE_A = 0xff1a50, PLANE_B = 0xff1aa8,
    HEIGHTS = 0xff0000,                      /* two pointers */
    BUILDINGS = 0xff2508,                    /* +0 next, +8 picture, +12 and +24..29 state */
    SETS_LOADED = 0xff25b0,                  /* tile sets in the video memory */
    LEVEL = 0xff24ba,                        /* the level's description in the cartridge */
    MESSAGE = 0,                             /* no message hides objects here */
    PLAYER = 0xff251c,                       /* the object the camera follows */
    VBLANK = 0xff1c74, FLYING = 0x007eca,    /* the interrupt's routine, and which one it is in flight */
    OBJECTS = 0xff2510,                      /* +0 next, +38 flags, +40 position, +82 parts - 1, +84 the parts */
    SPRITES = 0, SPRITE_COUNT = 0xff25bc,
    SET_REGION = 0x00b394, MAP_B = 0x00b772, MAP_A = 0x00b7b8, LOAD_SETS = 0x00bbec,
    DRAW_A = 0x00b834, DRAW_B = 0x00b8e2, DRAW_A_ALL = 0xff2504,
    OBJECT_IMAGE = 0x00a284, OBJECT_SPRITES = 0x00a302
};

#define PARTS_ONLY 1                         /* 1: the objects' parts hold their sprites, there is no list */
#define OBJECT_POS 40                        /* where an object keeps its position; the rest follows it */
#define BUILDING_STATE(o) (RL((o) + 12) * 31 ^ RL((o) + 24) ^ RW((o) + 28) * 65537)
#define APART 0xff268a                       /* set while plane A moves by itself */
#define APART_BY 0xff1b02

void scene_frame(void) {}

#include "scene_strike.h"
