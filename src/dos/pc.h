/* SPDX-License-Identifier: GPL-3.0-or-later
 * The PC around the 386: DOS, BIOS, EMS, interrupts, timer, keyboard, VGA, sound.  Everything runs on virtual time
 * (instructions), so a run with the same input is the same to the last bit. */
#pragma once
#include "x86.h"
#include <stddef.h>

#define PC_HZ 33000000u                     /* instructions a second */
#define PSP_SEG 0x800
#define LOAD_SEG 0x810                      /* as LOAD in tools/x86/gen.py */
#define EMS_SEG 0xe000

static inline uint64_t pc_us(void) { return C.now * 1000000u / PC_HZ; }

/* pc.c */
typedef struct {
    const uint8_t *program; size_t size;    /* the unpacked MZ program */
    const char *name, *args;                /* "DESERT.EXE", its command line */
    int rate;                               /* sound, frames a second */
} PcSetup;
bool pc_start(const PcSetup *s);            /* false: not a program */
bool pc_frame(void);                        /* run to the next vertical blank; false: the program has ended */
extern unsigned pc_frame_no;
extern int pc_exit_code;
extern int pc_verbose;
extern bool (*pc_film)(const char *args);   /* the game starts PLAYGDV.EXE with these arguments; false: cannot */
void pc_key(int scancode, bool down);       /* set 1; 0xe000 | code for the extended keys */
void pc_log(const char *fmt, ...);
uint32_t pc_hash(void);                     /* of registers and memory */
void pc_irq(int n);                         /* an interrupt request, 0 to 7 */
void pc_soon(uint64_t when);                /* look at the events no later than this */

extern void (*pc_on_picture)(void);         /* called at every vertical blank */
/* Between pc_borrow and pc_return the game's routines can be called (registers in C) on the real memory; nothing else
 * of the machine runs, no time passes, and pc_return puts everything back.  Meanwhile pc_scratch is at A0000h-DFFFFh. */
extern uint8_t pc_scratch[1 << 18];
void pc_borrow(void);
void pc_return(void);
bool pc_call(uint16_t seg, uint16_t off, bool far_);        /* false: it did not come back */

/* files.c: the game's files, read from a folder or from a CD image (one in the folder, or given itself); written to
 * another folder */
bool files_init(const char *game, const char *save_dir);
int file_open(const char *dos_name, int mode, bool create);     /* a handle from 5 on, or -1 */
void file_close(int h);
int file_read(int h, void *to, int n);
int file_write(int h, const void *from, int n);
long file_seek(int h, long pos, int whence);
bool file_delete(const char *dos_name);
uint8_t *file_load(const char *dos_name, size_t *size);         /* malloc'ed */

/* vga.c */
void vga_init(void);
void vga_mode(int mode);
uint32_t vga_in(int port);
void vga_out(int port, uint8_t v);
typedef struct { int w, h; uint8_t pix[480][640]; uint32_t pal[256]; } VgaPicture;   /* pal: 0x00RRGGBB */
void vga_picture(VgaPicture *p);            /* what the screen shows, now */
void vga_colors(uint32_t *pal);             /* as in VgaPicture */
bool vga_shows(const uint8_t *pix);         /* the screen shows these 320x200 pixels */
void vga_bios(void);                        /* int 10h */
uint64_t vga_next_blank(uint64_t now);      /* when the next vertical blank starts, in instructions */

uint64_t vga_frame(void);                   /* how long a picture lasts, in instructions */

/* sound.c */
void snd_init(int rate);
void snd_out(int port, uint8_t v);
uint8_t snd_in(int port);
void snd_run(void);                         /* make the sound up to now */
void snd_speaker(uint32_t divisor, bool on);
int snd_take(int16_t *to, int frames);
int snd_midi_missing(void);                 /* the Roland synthesizer the game asked for and found no ROMs of, once; synth.h */
extern const uint32_t dos_music_at;         /* the game's music device, from the load address: 3 MT-32, 4 Sound Canvas (scene_GAME.c) */
