/* SPDX-License-Identifier: GPL-3.0-or-later
 * The Roland synthesizers behind the MPU-401: an MT-32 (Munt's mt32emu) and a Sound Canvas (Nuked-SC55), each from
 * ROMs the player provides.  Files are recognised by their contents, whatever their names. */
#ifndef DOS_SYNTH_H
#define DOS_SYNTH_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { SYNTH_NONE, SYNTH_MT32, SYNTH_SC55 };

void synth_find(const char *dir, int rate);  /* look at the ROMs in DIR; output at RATE frames a second */
bool synth_has(int kind);                    /* its ROMs were found */
const char *synth_name(int kind);            /* "MT-32 (control ROM 1.07)", or what is missing */
bool synth_use(int kind);                    /* the MIDI goes to KIND from now on; false: no ROMs */
int synth_used(void);
void synth_byte(uint8_t b);                  /* a MIDI byte, now: after what synth_render made */
void synth_render(int16_t *lr, int frames);  /* the next FRAMES stereo frames; silence without a synthesizer */
void synth_record(const char *path);         /* a test: both are "there", a beep while notes sound; the bytes go to PATH */

#ifdef __cplusplus
}
#endif
#endif
