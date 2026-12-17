// SPDX-License-Identifier: GPL-3.0-or-later
/* film.h - plays Jungle Strike's films (*.GDV) in place of the CD's PLAYGDV.EXE. The game stands still meanwhile. */
#ifndef FILM_H
#define FILM_H
#include "pc.h"

bool film_start(const char *args);          /* for pc_film; the double-width version of the film is taken if it is there */
bool film_on(void);
void film_step(double seconds, int rate);   /* time goes on by this; sound is made with this many frames a second */
void film_stop(void);
const uint32_t *film_picture(int *w, int *h);       /* 0xffRRGGBB */
int film_take(int16_t *to, int frames);     /* as snd_take */
#endif
