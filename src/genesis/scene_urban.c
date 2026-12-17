// SPDX-License-Identifier: GPL-3.0-or-later
/* scene_urban.c - Urban Strike's world: the addresses for scene_strike.h. */
#include "genesis.h"
#include "scene.h"

enum {
    LOOP = 0x006e70, LOOP_END = 0x006e78,    /* waits for the vertical blank */
    PLANE_A = 0xff132a, PLANE_B = 0xff1382,
    HEIGHTS = 0xff0000,                      /* two pointers */
    BUILDINGS = 0xff4998,                    /* +0 next, +8 picture, +22 state */
    SETS_LOADED = 0xff4684,                  /* tile sets in the video memory */
    LEVEL = 0xff4542,                        /* the level's description in the cartridge */
    MESSAGE = 0xff12e4,                      /* a message covers the picture's lower part */
    PLAYER = 0xff49b4,                       /* the object the camera follows */
    VBLANK = 0xff2f02, FLYING = 0x7536,      /* the interrupt's routine, and which one it is in flight */
    OBJECTS = 0xff49a8,                      /* +0 next, +32 flags, +34 position, +76 parts - 1, +78 the parts */
    SPRITES = 0xff4a00, SPRITE_COUNT = 0xff49fc,
    SET_REGION = 0x008f46, MAP_B = 0x008ffa, MAP_A = 0x009042, LOAD_SETS = 0x009088,
    DRAW_A = 0x008df4, DRAW_B = 0x008a5a, DRAW_A_ALL = 0xff4994,
    OBJECT_IMAGE = 0x00c594, OBJECT_SPRITES = 0x00c614
};

#define PARTS_ONLY 0                     /* 1: the objects' parts hold their sprites, there is no list */
#define OBJECT_POS 34                     /* where an object keeps its position; the rest follows it */
#define BUILDING_STATE(o) (RW((o) + 22) << 16 ^ RW((o) + 24))
#define APART 0
#define APART_BY 0

/* JOYSTICK starts as 6 BUTTON instead of 3: set when the main menu first waits for a button, and at the first menu after
 * a demonstration (bit 0 of 0xff1056), which sets the options up anew and is played with 3 buttons. */
void scene_frame(void)
{
    static bool done;
    uint32_t pc = M.pc & 0xffffffu;
    if (RB(0xff1056) & 1) done = false;
    else if (!done && pc >= 0x00206a && pc <= 0x002074) { WL(0xff10b4, 1); done = true; }
}

#include "scene_strike.h"
