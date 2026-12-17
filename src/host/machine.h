// SPDX-License-Identifier: GPL-3.0-or-later
/* machine.h - what the window program (main.c) needs of a machine: genesis_host.c and dos_host.c. */
#ifndef MACHINE_H
#define MACHINE_H
#include <stdbool.h>
#include <stdint.h>

extern const char game_title[], game_id[];      /* made by tools/build.py */

typedef struct Machine {
    int w, h;                                   /* the game's own picture */
    double rate;                                /* sound: samples a second */
    const char *screen;                         /* whose proportions "Television" are */
    const char *notes[2];                       /* more about the keys, for the panel; "" if nothing */
} Machine;
extern const Machine mach;

const char *mach_start(const char *path, const char *base);     /* path: the user's (NULL: none), base: beside the program;
                                                                   returns what is wrong, NULL: it runs */
double mach_hz(void);                           /* pictures a second, now */
bool mach_frame(uint16_t pad0, uint16_t pad1);  /* until the next picture; PAD_*. False: the game has ended */
uint32_t mach_frame_no(void);
int mach_audio(int16_t *out, int max);          /* stereo samples made since the last call */
const uint32_t *mach_picture(int *pitch, int *w, int *h);       /* 0xffRRGGBB */
const uint32_t *mach_overlay(int *h);           /* what lies in front of the world, 320 wide, 0: clear; NULL: nothing */
void mach_key(int scancode, bool down);         /* every other key of the keyboard (SDL_Scancode) */
void mach_poke(unsigned addr, unsigned word);   /* for tests */
#endif
