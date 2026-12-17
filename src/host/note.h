// SPDX-License-Identifier: GPL-3.0-or-later
/* note.h - short messages and the panel of settings and keys over the picture. */
#ifndef NOTE_H
#define NOTE_H
#include <stdbool.h>

/* Shows a line of text for some seconds; 0: until the next one. NULL takes it away. */
void note_show(const char *text, double seconds);

enum { NOTE_SWITCH, NOTE_CHOICE, NOTE_KEYS };
typedef struct {
    const char *keys;        /* the caps, separated by blanks */
    const char *label;
    const char *value;       /* NOTE_CHOICE: the present one */
    int kind;
    bool on;                 /* NOTE_SWITCH */
    bool dead;               /* not in this game */
} NoteRow;
/* The panel: rows with a value first, the keys of the game after them. row: the chosen one. hint: up to two lines about it. */
void note_panel(const char *title, const NoteRow *rows, int count, int row, const char *hint);
void note_panel_close(void);
int note_row_at(float x, float y);               /* the row with a value at this window pixel, else -1 */

void note_update(double now, int window_w, int window_h);   /* before every picture: draws what is new, ends an old message */
#endif
