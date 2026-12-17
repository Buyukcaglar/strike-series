// SPDX-License-Identifier: GPL-3.0-or-later
/* note.h - short messages and the list of keys over the picture. */
#ifndef NOTE_H
#define NOTE_H
#include <stdbool.h>

/* Shows text (lines by \n, columns by \t) for some seconds; 0: until the next one. NULL takes it away. */
void note_show(const char *text, double seconds);
void note_update(double now, int window_h);      /* before every picture: draws a new text, ends an old one */
#endif
