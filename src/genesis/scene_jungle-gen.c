// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_jungle-gen.c - the world of the Genesis version of Jungle Strike: the addresses for scene_strike.h. */
#include "genesis.h"
#include "scene.h"

enum {
    LOOP = 0x03d770, LOOP_END = 0x03d778,    /* waits for the vertical blank */
    PLANE_A = 0xff12e4, PLANE_B = 0xff133c,
    HEIGHTS = 0xff0000,                      /* two pointers */
    BUILDINGS = 0xff29cc,                    /* +0 next, +8 picture, +22 state */
    SETS_LOADED = 0xff2976,                  /* tile sets in the video memory */
    LEVEL = 0xff283c,                        /* the level's description in the cartridge */
    MESSAGE = 0xff12ac,                      /* a message covers the picture's lower part */
    PLAYER = 0xff29e8,                       /* the object the camera follows */
    VBLANK = 0xff1632, FLYING = 0x03de34,      /* the interrupt's routine, and which one it is in flight */
    OBJECTS = 0xff29dc,                      /* +0 next, +32 flags, +34 position, +76 parts - 1, +78 the parts */
    SPRITES = 0xff2a2a, SPRITE_COUNT = 0xff2a26,
    SET_REGION = 0x04017e, MAP_B = 0x040232, MAP_A = 0x04027a, LOAD_SETS = 0x0402c0,
    DRAW_A = 0x040050, DRAW_B = 0x03fcb6, DRAW_A_ALL = 0xff29c8,
    OBJECT_IMAGE = 0x04251c, OBJECT_SPRITES = 0x04259c
};

#define PARTS_ONLY 1                     /* 1: the objects' parts hold their sprites, there is no list */
#define OBJECT_POS 34                     /* where an object keeps its position; the rest follows it */
#define BUILDING_STATE(o) (RW((o) + 22) << 16 ^ RW((o) + 24))
#define APART 0
#define APART_BY 0

void scene_frame(void) {}

#include "scene_strike.h"
