// SPDX-License-Identifier: GPL-3.0-or-later
/* scene.h - the DOS games' world beyond the screen's edges, for widescreen, zoom and interpolation.
 *
 * Desert Strike and Jungle Strike share their engine. Before a game draws a tick, scene.c lets its own routines list the
 * things of a larger piece of the map, and draw each picture they use once, on other memory (pc_borrow); then the game
 * goes on exactly as without it. The background comes straight from the map. The status texts the game puts in front
 * are kept apart. A tick counts as shown when the VGA shows the very picture the game made of it. */
#ifndef DOS_SCENE_H
#define DOS_SCENE_H
#include "pc.h"

/* for view.c */
#define SCENE_PIC_W 320
#define SCENE_PIC_H 200
#define SCENE_FRAME pc_frame_no
enum { SCENE_JUMP = 48 };                /* the camera's way in a tick that is still a movement */
enum { SCENE_SLOW = 16 };                /* frames: the longest tick that is drawn in steps */

#define SCENE_W 2200                     /* the largest piece of the world */
#define SCENE_H 1200
#define SCENE_THINGS 6000

typedef struct ScenePart {               /* a picture the games draw whole, made once */
    int x, y, w, h;                      /* where it is from the place it is drawn at */
    uint8_t *pix, *how;                  /* how: 0 nothing, 1 the colour pix, 2 the shadow of what is below */
    uint8_t *shade;                      /* what a shadow makes of each colour */
} ScenePart;

typedef struct SceneThing {
    const ScenePart *part;
    int x, y;                            /* the place, in the world */
    uint32_t obj;                        /* what it belongs to, and which part of that */
    int dx, dy;                          /* from here to where it was a tick ago */
} SceneThing;

typedef struct SceneWhere {
    int cam_x, cam_y;                    /* the game's camera: the top left corner of its own 320x200 picture */
    int world_w, world_h;
    int focus_x, focus_y;                /* the player, or the middle of the picture */
} SceneWhere;

typedef struct Scene {
    bool valid;
    SceneWhere at;
    int x, y, w, h;                      /* what is covered */
    uint8_t *map;                        /* SCENE_W bytes a line */
    int things;                          /* the first is behind */
    SceneThing *thing;
    uint32_t rgb[256];
    uint8_t own[200][320];               /* the game's own picture of this tick */
    uint8_t over[200][320], over_how[200][320];     /* the texts in front, as in a ScenePart */
    bool has_over;
    unsigned flush;                      /* the parts were thrown away since: not to be drawn */
} Scene;

/* ---- scene_GAME.c: where things are in the game's memory. Addresses: code from the image's start, else data segment */
typedef struct SceneGame {
    uint16_t list, list_static, list_moving, background, replay, replayed;      /* code: starts of blocks the game runs through */
    uint16_t add_block, map_ptr;         /* code: near and far routine */
    uint32_t sprite, replay_fn;          /* segment << 16 | offset */
    uint16_t static_at;                  /* cs:[..]: the segment of the map's things */
    uint16_t w, h, pitch, offset, seg;   /* the window that is drawn to */
    uint16_t cam_x, cam_y, org_x, org_y;
    uint16_t free_seg, queue_seg, queue_n, queue_max;   /* the list of pictures to draw */
    uint16_t sort_n;                     /* end of the sorted list */
    uint16_t statics;                    /* head of the list of buildings */
    uint16_t head_arg, block_arg;        /* arguments of add_block */
    uint16_t blocks, blocks_now;         /* pointer to the size of the map in blocks of 512; the four in use */
    uint32_t emit_static, emit_moving;   /* code */
    void (*map)(const struct SceneGame *g, Scene *s);
} SceneGame;
extern const SceneGame scene_game;
uint32_t scene_word(uint16_t at);        /* in the data segment */
uint16_t scene_map_ptr(uint16_t v);      /* the segment for one of the games' memory numbers, between pc_borrow and pc_return */

/* ---- scene.c */
void scene_start(void);                  /* from now on every tick is taken (view.c) */
bool scene_take(Scene *s, int x, int y, int w, int h);
void scene_link(Scene *s, const Scene *prev);
void scene_colors(Scene *s);
void scene_draw(const Scene *s, double t, int k, int x, int y, int w, int h, uint32_t *out, int pitch);
const uint32_t *scene_overlay(const Scene *s);       /* 320x200, 0: clear; NULL: nothing is in front */
extern void (*scene_on_own)(const Scene *s);         /* for tests: the game has finished its own picture of this one */
int scene_differs(const Scene *s);       /* pixels of the game's own picture that this scene would show otherwise */
#endif
