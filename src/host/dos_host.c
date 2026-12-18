// SPDX-License-Identifier: GPL-3.0-or-later
/* dos_host.c - a DOS game for the window program. See machine.h.
 *
 * Both games have nine keys of their own choice in a table (DEFINE KEYS); the actions of input.c are sent as whatever is
 * there now. All other keys go to the game as they are, its F keys that this program uses with Shift. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include "dat.h"
#include "film.h"
#include "machine.h"
#include "pad.h"
#include "pc.h"
#include "note.h"
#include "scene.h"
#include "synth.h"
#include "view.h"

const Machine mach = {320, 200, 48000, "a real PC monitor",
    {"No controller is connected: these are an Xbox one's\nnames. The game's own F keys: with Shift.", "The game's own F keys: hold Shift, too."}};
extern const char game_dos[];                               /* "DESERT" or "JUNGLE" */

static const struct { uint16_t sdl, pc; } code[] = {
    {SDL_SCANCODE_ESCAPE, 1}, {SDL_SCANCODE_1, 2}, {SDL_SCANCODE_2, 3}, {SDL_SCANCODE_3, 4}, {SDL_SCANCODE_4, 5}, {SDL_SCANCODE_5, 6}, {SDL_SCANCODE_6, 7},
    {SDL_SCANCODE_7, 8}, {SDL_SCANCODE_8, 9}, {SDL_SCANCODE_9, 10}, {SDL_SCANCODE_0, 11}, {SDL_SCANCODE_MINUS, 12}, {SDL_SCANCODE_EQUALS, 13},
    {SDL_SCANCODE_BACKSPACE, 14}, {SDL_SCANCODE_TAB, 15}, {SDL_SCANCODE_Q, 16}, {SDL_SCANCODE_W, 17}, {SDL_SCANCODE_E, 18}, {SDL_SCANCODE_R, 19},
    {SDL_SCANCODE_T, 20}, {SDL_SCANCODE_Y, 21}, {SDL_SCANCODE_U, 22}, {SDL_SCANCODE_I, 23}, {SDL_SCANCODE_O, 24}, {SDL_SCANCODE_P, 25},
    {SDL_SCANCODE_LEFTBRACKET, 26}, {SDL_SCANCODE_RIGHTBRACKET, 27}, {SDL_SCANCODE_RETURN, 28}, {SDL_SCANCODE_LCTRL, 29}, {SDL_SCANCODE_A, 30},
    {SDL_SCANCODE_S, 31}, {SDL_SCANCODE_D, 32}, {SDL_SCANCODE_F, 33}, {SDL_SCANCODE_G, 34}, {SDL_SCANCODE_H, 35}, {SDL_SCANCODE_J, 36}, {SDL_SCANCODE_K, 37},
    {SDL_SCANCODE_L, 38}, {SDL_SCANCODE_SEMICOLON, 39}, {SDL_SCANCODE_APOSTROPHE, 40}, {SDL_SCANCODE_GRAVE, 41}, {SDL_SCANCODE_LSHIFT, 42},
    {SDL_SCANCODE_BACKSLASH, 43}, {SDL_SCANCODE_Z, 44}, {SDL_SCANCODE_X, 45}, {SDL_SCANCODE_C, 46}, {SDL_SCANCODE_V, 47}, {SDL_SCANCODE_B, 48},
    {SDL_SCANCODE_N, 49}, {SDL_SCANCODE_M, 50}, {SDL_SCANCODE_COMMA, 51}, {SDL_SCANCODE_PERIOD, 52}, {SDL_SCANCODE_SLASH, 53}, {SDL_SCANCODE_RSHIFT, 54},
    {SDL_SCANCODE_KP_MULTIPLY, 55}, {SDL_SCANCODE_LALT, 56}, {SDL_SCANCODE_SPACE, 57}, {SDL_SCANCODE_CAPSLOCK, 58}, {SDL_SCANCODE_F1, 59},
    {SDL_SCANCODE_F2, 60}, {SDL_SCANCODE_F3, 61}, {SDL_SCANCODE_F4, 62}, {SDL_SCANCODE_F5, 63}, {SDL_SCANCODE_F6, 64}, {SDL_SCANCODE_F7, 65},
    {SDL_SCANCODE_F8, 66}, {SDL_SCANCODE_F9, 67}, {SDL_SCANCODE_F10, 68}, {SDL_SCANCODE_KP_7, 71}, {SDL_SCANCODE_KP_8, 72}, {SDL_SCANCODE_KP_9, 73},
    {SDL_SCANCODE_KP_MINUS, 74}, {SDL_SCANCODE_KP_4, 75}, {SDL_SCANCODE_KP_5, 76}, {SDL_SCANCODE_KP_6, 77}, {SDL_SCANCODE_KP_PLUS, 78}, {SDL_SCANCODE_KP_1, 79},
    {SDL_SCANCODE_KP_2, 80}, {SDL_SCANCODE_KP_3, 81}, {SDL_SCANCODE_KP_0, 82}, {SDL_SCANCODE_KP_PERIOD, 83}, {SDL_SCANCODE_NONUSBACKSLASH, 86},
    {SDL_SCANCODE_F11, 87}, {SDL_SCANCODE_F12, 88}, {SDL_SCANCODE_KP_ENTER, 0x9c}, {SDL_SCANCODE_RCTRL, 0x9d}, {SDL_SCANCODE_KP_DIVIDE, 0xb5},
    {SDL_SCANCODE_RALT, 0xb8}, {SDL_SCANCODE_HOME, 0xc7}, {SDL_SCANCODE_UP, 0xc8}, {SDL_SCANCODE_PAGEUP, 0xc9}, {SDL_SCANCODE_LEFT, 0xcb},
    {SDL_SCANCODE_RIGHT, 0xcd}, {SDL_SCANCODE_END, 0xcf}, {SDL_SCANCODE_DOWN, 0xd0}, {SDL_SCANCODE_PAGEDOWN, 0xd1}, {SDL_SCANCODE_INSERT, 0xd2},
    {SDL_SCANCODE_DELETE, 0xd3}};                           /* as the games write them: 0x80 for the extended ones */

/* the games' table: left, right, up, down, jink, gun, hydra, hellfire, and the key that leaves the cockpit */
enum { KEYS = 9, K_ESC = 1, K_F1 = 59, K_F3 = 61 };
static const uint8_t usual[KEYS] = {0xcb, 0xcd, 0xc8, 0xd0, 0x1d, 0x2e, 0x2d, 0x2c, 0x39};
static const struct { uint16_t pad; int8_t entry; uint8_t key; } action[] = {
    {PAD_LEFT, 0, 0}, {PAD_RIGHT, 1, 0}, {PAD_UP, 2, 0}, {PAD_DOWN, 3, 0}, {PAD_X, 4, 0}, {PAD_C, 5, 0}, {PAD_B, 6, 0}, {PAD_A, 7, 0}, {PAD_START, 8, 0},
    {PAD_Y, -1, K_F1}, {PAD_Z, -1, K_F3}, {PAD_MODE, -1, K_ESC}};
static uint32_t table;                                      /* its address */
static uint8_t sent[SDL_arraysize(action)];                 /* what each action holds down now */
static uint8_t raw[256], held[256];                         /* by code: the keyboard's own keys, and what the game sees */

static void set(void)                                       /* tells the game what changed */
{
    uint8_t want[256];
    size_t i;
    memcpy(want, raw, sizeof want);
    for (i = 0; i < SDL_arraysize(sent); i++) if (sent[i]) want[sent[i]] = 1;
    for (i = 1; i < 256; i++) if (want[i] != held[i]) {
        pc_key(i & 0x80 ? 0xe000 | (int)(i & 0x7f) : (int)i, want[i]);
        held[i] = want[i];
    }
}

static bool film(const char *args) { if (film_start(args)) view_lost(); return true; }     /* without it the game goes on, too */

static const char *begin(const char *dir, const char *save)
{
    char name[32];
    size_t n = 0, size = 0;
    uint8_t *dat, *prog;
    uint32_t a;
    if (!files_init(dir, save)) return "The game's folder cannot be read.";
    snprintf(name, sizeof name, "%s.DAT", game_dos);
    dat = file_load(name, &n);
    if (!dat) return "The game's files were not found. Put the image of its CD (.bin or .iso), or all files of the CD, into "
                     "the folder of this program, or drop the image on the program.";
    prog = dat_unpack(dat, n, "!", &size);
    free(dat);
    snprintf(name, sizeof name, "%s.EXE", game_dos);
    if (!prog || !pc_start(&(PcSetup){prog, size, name, "", (int)mach.rate})) return "The game's data file is damaged, or it is an unknown version.";
    free(prog);
    for (a = LOAD_SEG << 4; a < 0xa0000 - KEYS && memcmp(pc_mem + a, usual, KEYS); a++) { }
    table = a < 0xa0000 - KEYS ? a : 0;
    pc_film = film;
    return NULL;
}

const char *mach_start(const char *path, const char *base)
{
    char save[1200];
    const char *wrong = "";
    snprintf(save, sizeof save, "%s%s-saves", base, game_id);
    SDL_CreateDirectory(save);
    snprintf(save, sizeof save, "%sroms", base);             /* MT-32 and Sound Canvas ROMs, any names */
    synth_find(save, (int)mach.rate);
    snprintf(save, sizeof save, "%s%s-saves", base, game_id);
    if (path) wrong = begin(path, save);
    return wrong ? begin(base, save) : NULL;
}

/* the game's choice of a Roland synthesizer, in its options: which one plays, or why it cannot */
static void music(void)
{
    static int was;
    char t[200];
    const int now = synth_used(), missing = snd_midi_missing();
    if (missing) {
        snprintf(t, sizeof t, "%s: no ROMs\nPut them into the folder \"roms\" beside this program.", missing == SYNTH_MT32 ? "MT-32" : "Sound Canvas");
        note_show(t, 5);
    } else if (now != was && now) {
        snprintf(t, sizeof t, "Music: %s", synth_name(now));
        note_show(t, 3);
    }
    was = now;
}

double mach_hz(void) { return (double)PC_HZ / (double)vga_frame(); }

bool mach_frame(uint16_t p0, uint16_t p1)
{
    static bool skip;
    size_t i;
    (void)p1;
    for (i = 0; i < SDL_arraysize(action); i++) {
        bool on = p0 & action[i].pad;
        if (!on) sent[i] = 0;
        else if (!sent[i]) sent[i] = action[i].entry < 0 ? action[i].key : table ? pc_mem[table + (uint32_t)action[i].entry] : usual[action[i].entry];
    }
    if (film_on()) {                                        /* the game waits; a key that goes down ends the film */
        static bool was;
        bool any = false;
        for (i = 0; i < 256; i++) any |= raw[i];
        for (i = 0; i < SDL_arraysize(sent); i++) any |= sent[i] != 0;
        if (any && !was) skip = true;
        was = any;
        pc_frame_no++;
        film_step(1 / mach_hz(), (int)mach.rate);
        if (skip && !any) { film_stop(); skip = false; }    /* when it is up again, so that the game does not see it */
        if (!film_on()) skip = was = false;
        return true;
    }
    set();
    if (!pc_frame()) return false;
    music();
    return true;
}

uint32_t mach_frame_no(void) { return pc_frame_no; }
int mach_audio(int16_t *out, int max) { return film_on() ? film_take(out, max) : snd_take(out, max); }

const uint32_t *mach_picture(int *pitch, int *w, int *h)
{
    static VgaPicture p;
    static uint32_t px[480][640];
    int x, y;
    *pitch = 640;
    if (film_on()) return film_picture(w, h);
    vga_picture(&p);
    for (x = 0; x < 256; x++) p.pal[x] |= 0xff000000;
    for (y = 0; y < p.h; y++) for (x = 0; x < p.w; x++) px[y][x] = p.pal[p.pix[y][x]];
    *w = p.w; *h = p.h;
    return px[0];
}

const uint32_t *mach_overlay(int *h) { *h = 200; return view_scene() ? scene_overlay(view_scene()) : NULL; }

/* A key that is an action already is sent by that; where the game has another meaning for it, that one counts only
 * while no action uses its code. */
void mach_key(int scancode, bool down)
{
    size_t i;
    int k;
    for (i = 0; i < SDL_arraysize(code); i++) if (code[i].sdl == scancode) {
        if (down) {
            for (k = 0; table && k < KEYS; k++) if (pc_mem[table + (uint32_t)k] == code[i].pc) return;
            if (code[i].pc == K_ESC) return;
        }
        raw[code[i].pc] = down;
    }
}

void mach_poke(unsigned addr, unsigned word) { wr(addr, 2, word); }
