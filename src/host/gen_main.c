// SPDX-License-Identifier: GPL-3.0-or-later
/* gen_main.c - a Genesis game in a window: picture, sound, keyboard and game controllers.
 *
 * Usage: GAME.exe [ROM] [--fullscreen] [--crt 0|1|2] [--shape tv|square] [--integer] [--scale N] [--size WxH] [--mute]
 *                 [--wide 0|1] [--smooth 0|1] [--zoom STEPS]
 *                 [--input LIST --shot FRAME:FILE --exit FRAME --poke FRAME:ADDR:WORD --vpad --key FRAME:NAME,Alt+NAME,@X:Y,#BUTTON..]   (these are for tests)
 * Without ROM: the path in GAME.rom beside the program, else any file there that is the cartridge. Settings changed by key are kept in GAME.ini there.
 *
 * Keys and controller buttons: input.c; F1 shows and changes them. */
#define SDL_MAIN_HANDLED
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include "genesis.h"
#include "input.h"
#include "scene.h"
#include "note.h"
#include "video.h"
#include "view.h"

#define NTSC_HZ (53693175.0 / (262 * 3420))

extern const char game_title[], game_id[];

static VideoOptions opt = {CRT_OFF, true, false};
static SDL_Gamepad *pads[2];
static char base[1024];

static void ini_path(char *p, size_t n, const char *ext) { snprintf(p, n, "%s%s%s", base, game_id, ext); }

static void settings(bool save)
{
    char p[1200], key[32];
    FILE *f;
    int v;
    ini_path(p, sizeof p, ".ini");
    if (!(f = fopen(p, save ? "w" : "r"))) return;
    if (save) {
        fprintf(f, "crt=%d\ntv_shape=%d\ninteger=%d\nwide=%d\nsmooth=%d\nzoom=%d\n", opt.crt, opt.tv_shape, opt.integer,
                view_opt.wide, view_opt.smooth, view_opt.zoom);
        input_save(f);
    } else while (fscanf(f, " %31[^=]=%d", key, &v) == 2) {
        if (input_load(key, v)) continue;
        if (!strcmp(key, "crt")) opt.crt = v < 0 || v >= CRT_COUNT ? 0 : v;
        else if (!strcmp(key, "tv_shape")) opt.tv_shape = v != 0;
        else if (!strcmp(key, "integer")) opt.integer = v != 0;
        else if (!strcmp(key, "wide")) view_opt.wide = v != 0;
        else if (!strcmp(key, "smooth")) view_opt.smooth = v != 0;
        else if (!strcmp(key, "zoom")) view_opt.zoom = SDL_clamp(v, VIEW_ZOOM_IN, VIEW_ZOOM_OUT);
    }
    fclose(f);
}

static const char *const crt_name[CRT_COUNT] = {"Off", "Scanlines", "Full tube"};
static bool helping;
static float screen_hz;

static const char *zoom_text(void)
{
    static char t[32];
    snprintf(t, sizeof t, "%.0f%%", 100 * SDL_pow(2, -view_opt.zoom / 6.0));
    return t;
}

static SDL_Window *win;

enum { ROW_WIDE, ROW_SMOOTH, ROW_CRT, ROW_SHAPE, ROW_INTEGER, ROW_ZOOM, ROW_FULL, ROW_COUNT };   /* the settings in the panel */
static int chosen, page;

/* the page of the controls: the actions the game reads, then the stick and the defaults */
static int bind_row[ACT_COUNT + 2], bind_rows;
enum { BIND_STICK = ACT_COUNT, BIND_RESET };

static bool full(void) { return (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0; }

static void help_controls(void)
{
    static const char *const stick[STICK_COUNT] = {"Off", "Left stick", "Right stick"};
    static char caps[ACT_COUNT][2][48];
    NoteRow rows[ACT_COUNT + 2] = {0};
    const char *about;
    int i, wait = input_waiting();
    bind_rows = 0;
    for (i = 0; i < ACT_COUNT + 2; i++) if (i >= ACT_PANEL || input_label(i)) bind_row[bind_rows++] = i;
    if (chosen >= bind_rows) chosen = bind_rows - 1;
    for (i = 0; i < bind_rows; i++) {
        int a = bind_row[i];
        if (a == BIND_STICK) rows[i] = (NoteRow){.label = "Directions also by", .value = stick[input_stick], .kind = NOTE_CHOICE};
        else if (a == BIND_RESET) rows[i] = (NoteRow){.label = "Back to the defaults", .kind = NOTE_DO};
        else {
            input_names(a, pads[0], caps[a][0], caps[a][1], sizeof caps[a][0]);
            rows[i] = (NoteRow){.keys = caps[a][0], .label = input_label(a), .kind = NOTE_BIND, .pad = caps[a][1], .wait = a == wait};
        }
    }
    i = bind_row[chosen];
    if (wait >= 0) about = wait == ACT_PANEL ? "Press a button of the controller.\nEsc: leave it as it is." :
                           "A key or button in use elsewhere changes places.\nEsc: leave it as it is.";
    else if (i == BIND_STICK) about = "This stick works as a second direction pad.";
    else if (i == BIND_RESET) about = "Enter: keys and buttons of this game as they were\nat first.";
    else if (*input_about(i)) about = input_about(i);
    else about = pads[0] ? "" : "No controller is connected: the names here are\nthose of an Xbox controller.";
    note_panel(game_title, 1, rows, bind_rows, chosen, about);
}

static void help(void)
{
    static const char *const about[ROW_COUNT] = {
        "Shows more of the map at the sides,\ninstead of black bars.",
        "Draws steps between the game's pictures, so that\nflying and scrolling look smoother.",
        "Off, the lines of a television, or a full picture tube\nwith mask, glow and curved glass.",
        "Television: the proportions of a real Genesis.\nSquare: every pixel as wide as it is high.",
        "Enlarges by 2, 3, 4... only: all pixels are equally\nlarge, but the picture may not fill the window.",
        "Also Ctrl with + and \xe2\x80\x93. Below 100% more of the map\nis visible. Enter here goes back to 100%.",
        "Borderless, at the size of the desktop."};
    const bool world = scene_exists;
    const NoteRow rows[] = {
        {"F6", "Widescreen", NULL, NOTE_SWITCH, view_opt.wide, !world, NULL, false},
        {"F7", "Smooth motion", NULL, NOTE_SWITCH, view_opt.smooth, !world, NULL, false},
        {"F8", "CRT filter", crt_name[opt.crt], NOTE_CHOICE, false, false, NULL, false},
        {"F9", "Picture shape", opt.tv_shape ? "Television" : "Square pixels", NOTE_CHOICE, false, false, NULL, false},
        {"F10", "Whole multiples only", NULL, NOTE_SWITCH, opt.integer, false, NULL, false},
        {"Mouse\xc2\xa0wheel", "Zoom", zoom_text(), NOTE_CHOICE, false, !world, NULL, false},
        {"Alt Enter", "Full screen", NULL, NOTE_SWITCH, full(), false, NULL, false}};
    char t[200];
    if (page) { help_controls(); return; }
    snprintf(t, sizeof t, "%s", about[chosen]);
    if (chosen == ROW_SMOOTH && world && screen_hz > 0 && screen_hz < 70)
        snprintf(t, sizeof t, "Draws steps between the game's pictures.\nHardly visible here: this screen has only %.0f Hz.", screen_hz);
    note_panel(game_title, 0, rows, (int)SDL_arraysize(rows), chosen, t);
}

/* tells what a key has done; with the panel open, that shows it */
static void announce(const char *what, const char *state)
{
    char t[200];
    if (helping) { help(); return; }
    snprintf(t, sizeof t, "%s: %s", what, state);
    note_show(t, 2.5);
}

/* changes a setting: dir 1 the next value, -1 the one before, 0 chosen by Enter or click */
static void change(int which, int dir)
{
    static const char *const none = "not in this game yet";
    char t[100];
    if (!page) chosen = which;
    switch (which) {
    case ROW_WIDE:
        if (scene_exists) view_opt.wide = !view_opt.wide;
        announce("Widescreen", !scene_exists ? none : view_opt.wide ? "on" : "off");
        break;
    case ROW_SMOOTH:
        if (scene_exists) view_opt.smooth = !view_opt.smooth;
        snprintf(t, sizeof t, "on (hardly visible at this screen's %.0f Hz)", screen_hz);
        announce("Smooth motion", !scene_exists ? none : !view_opt.smooth ? "off" : screen_hz > 0 && screen_hz < 70 ? t : "on");
        break;
    case ROW_CRT:
        opt.crt = (opt.crt + (dir < 0 ? CRT_COUNT - 1 : 1)) % CRT_COUNT;
        announce("CRT filter", crt_name[opt.crt]);
        break;
    case ROW_SHAPE:
        opt.tv_shape = !opt.tv_shape;
        announce("Picture shape", opt.tv_shape ? "television" : "square pixels");
        break;
    case ROW_INTEGER:
        opt.integer = !opt.integer;
        announce("Whole multiples only", opt.integer ? "on" : "off");
        break;
    case ROW_ZOOM:                                          /* 0: back to the game's own size */
        if (scene_exists) view_opt.zoom = dir ? SDL_clamp(view_opt.zoom - dir, VIEW_ZOOM_IN, VIEW_ZOOM_OUT) : 0;
        announce("Zoom", scene_exists ? zoom_text() : none);
        break;
    case ROW_FULL:                                          /* no mode is set: borderless, as large as the desktop */
        SDL_SetWindowFullscreenMode(win, NULL);
        if (!SDL_SetWindowFullscreen(win, !full())) announce("Full screen", SDL_GetError());
        break;                                              /* the panel follows by the window's event */
    }
    settings(true);
}

static void panel(bool open)
{
    helping = open;
    if (open) help();
    else { note_panel_close(); input_rest(); }
}

static void turn_page(int to)
{
    if (to == page) return;
    page = to;
    chosen = 0;
    help();
}

/* an arrow on the chosen row (dir), or Enter or a click (0) */
static void act(int dir)
{
    int i;
    if (!page) { change(chosen, dir); return; }
    i = bind_row[chosen];
    if (i == BIND_STICK) { input_stick = (input_stick + (dir < 0 ? STICK_COUNT - 1 : 1)) % STICK_COUNT; settings(true); }
    else if (dir) return;
    else if (i == BIND_RESET) { input_defaults(); settings(true); }
    else input_wait(i, pads, 2);
    help();
}

static void step(int by)
{
    int n = page ? bind_rows : ROW_COUNT;
    chosen = (chosen + n + by) % n;
    help();
}

/* A controller in the panel: direction pad or left stick, A (south) does, B (east) closes, the shoulders turn the page */
static void panel_pad(const SDL_Event *e)
{
    static int held;                                        /* the stick's last direction */
    if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
        int d = e->gaxis.value < -20000 ? -1 : e->gaxis.value > 20000 ? 1 : SDL_abs(e->gaxis.value) < 10000 ? 0 : held;
        if (d && d != held) step(d);
        held = d;
    }
    if (e->type != SDL_EVENT_GAMEPAD_BUTTON_DOWN) return;
    switch (e->gbutton.button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: step(-1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: step(1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: act(-1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: act(1); break;
    case SDL_GAMEPAD_BUTTON_SOUTH: act(0); break;
    case SDL_GAMEPAD_BUTTON_EAST: panel(false); break;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: turn_page(0); break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: turn_page(1); break;
    default: break;
    }
}

/* the world, or the game's own picture, `ahead` frames after the last one */
static void show(double ahead, int win_w, int win_h)
{
    static uint32_t px[VIEW_MAX_W * VIEW_MAX_H];
    int w, h, k, x, y;
    bool any = false;
    view_shape((double)win_w / win_h / (opt.tv_shape ? VIEW_PIXEL_SHAPE : 1));
    if (!view_draw(ahead, win_h, px, VIEW_MAX_W, &w, &h, &k)) {
        video_overlay(NULL, 0, 0);
        video_picture(&vdp_pic[0][0], VDP_W, vdp_pic_w, vdp_pic_h, 1, false);
        return;
    }
    for (y = 0; y < vdp_pic_h; y++)
        for (x = 0; x < VDP_W; x++) any |= vdp_over[y][x] != 0;
    video_overlay(any ? vdp_over[0] : NULL, VDP_W, vdp_pic_h);
    video_picture(px, VIEW_MAX_W, w, h, k, true);
}

static int fail(const char *what)
{
    fprintf(stderr, "%s\n", what);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, game_title, what, NULL);
    return 1;
}

/* the cartridge this program was made from, by its SHA-1 */
static void *load(const char *path, size_t *size)
{
    void *d = SDL_LoadFile(path, size);
    UCHAR h[20];
    char hex[41];
    int i;
    if (!d) return NULL;
    if (*size == rt_rom_size && BCryptHash(BCRYPT_SHA1_ALG_HANDLE, NULL, 0, d, (ULONG)*size, h, sizeof h) == 0) {
        for (i = 0; i < 20; i++) snprintf(hex + i * 2, 3, "%02x", h[i]);
        if (!SDL_strcasecmp(hex, rt_rom_sha1)) return d;
    }
    SDL_free(d);
    return NULL;
}

static void *find(size_t *size)                             /* beside the program, whatever its name */
{
    int n = 0, i;
    char **f = SDL_GlobDirectory(base, "*", 0, &n);
    void *d = NULL;
    for (i = 0; f && i < n && !d; i++) {
        char p[2048];
        SDL_PathInfo pi;
        snprintf(p, sizeof p, "%s%s", base, f[i]);
        if (SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE && pi.size == rt_rom_size) d = load(p, size);
    }
    SDL_free(f);
    return d;
}

/* Sound goes to the device through a reserve, so that a late picture leaves no gap. Its size is kept by playing a
 * little (at most 0.5%) faster or slower; after a gap it grows. */
static SDL_AudioStream *audio;
static double reserve = 0.06;                               /* seconds */
static unsigned gaps, sound_frames;

static void sound(void)
{
    static int16_t s[4096], none[16384];
    int n, have = audio ? SDL_GetAudioStreamQueued(audio) / 4 : 0, want = (int)(reserve * GEN_FM_RATE);
    if (audio && have == 0) {
        if (sound_frames) { gaps++; if (reserve < 0.15) reserve += 0.02; want = (int)(reserve * GEN_FM_RATE); }
        SDL_PutAudioStreamData(audio, none, SDL_min(want, (int)SDL_arraysize(none) / 2) * 4);
    }
    if (audio) SDL_SetAudioStreamFrequencyRatio(audio, (float)(1 + SDL_clamp((double)(have - want) / want, -1, 1) * 0.005));
    while ((n = gen_audio(s, 2048)) > 0) if (audio && have < want * 4) SDL_PutAudioStreamData(audio, s, n * 4);
    sound_frames++;
}

static uint16_t script(const char *s, uint32_t frame)       /* FRAME:BUTTONS[:HOLD],... as the headless runner's */
{
    static const char k[] = "UDLRBCASZYXM";
    uint16_t b = 0;
    while (s && *s) {
        char *e;
        uint32_t from = (uint32_t)strtoul(s, &e, 10), hold = 6;
        uint16_t v = 0;
        if (*e == ':') e++;
        for (; *e && *e != ':' && *e != ','; e++) { const char *q = strchr(k, *e); if (q) v |= (uint16_t)(1 << (q - k)); }
        if (*e == ':') hold = (uint32_t)strtoul(e + 1, &e, 10);
        if (frame >= from && frame < from + hold) b |= v;
        s = *e == ',' ? e + 1 : NULL;
    }
    return b;
}

int main(int argc, char **argv)
{
    const char *rom = NULL, *input = NULL, *shot = NULL;
    char path[2048];
    uint32_t shot_at = 0, exit_at = 0;
    unsigned poke_at = 0, poke_a = 0, poke_v = 0;
    int scale = 3, i, size_w = 0, size_h = 0;
    bool want_vpad = false, start_full = false, mute = false, run = true, pause = false;
    size_t size;
    const char *key[16];
    uint32_t key_at[16], keys = 0, j;
    SDL_Joystick *vpad = NULL;
    unsigned was_pad = 0;
    int hold[SDL_GAMEPAD_BUTTON_COUNT] = {0}, pull = 0;
    void *data;
    Uint64 t0;
    double owed = 0;
    float was_hz = 0;
    SDL_SetMainReady();
    snprintf(base, sizeof base, "%s", SDL_GetBasePath() ? SDL_GetBasePath() : "");
    input_init(game_id);
    settings(false);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (a[0] != '-') rom = a;
        else if (!strcmp(a, "--fullscreen")) start_full = true;
        else if (!strcmp(a, "--integer")) opt.integer = true;
        else if (!strcmp(a, "--mute")) mute = true;
        else if (!strcmp(a, "--crt")) { opt.crt = SDL_clamp(atoi(v), 0, CRT_COUNT - 1); i++; }
        else if (!strcmp(a, "--shape")) { opt.tv_shape = strcmp(v, "square") != 0; i++; }
        else if (!strcmp(a, "--scale")) { scale = SDL_clamp(atoi(v), 1, 12); i++; }
        else if (!strcmp(a, "--wide")) { view_opt.wide = atoi(v) != 0; i++; }
        else if (!strcmp(a, "--smooth")) { view_opt.smooth = atoi(v) != 0; i++; }
        else if (!strcmp(a, "--zoom")) { view_opt.zoom = SDL_clamp(atoi(v), VIEW_ZOOM_IN, VIEW_ZOOM_OUT); i++; }
        else if (!strcmp(a, "--size")) { if (sscanf(v, "%dx%d", &size_w, &size_h) != 2) return fail("--size WxH"); i++; }
        else if (!strcmp(a, "--input")) { input = v; i++; }
        else if (!strcmp(a, "--exit")) { exit_at = (uint32_t)atoi(v); i++; }
        else if (!strcmp(a, "--poke")) { if (sscanf(v, "%u:%x:%x", &poke_at, &poke_a, &poke_v) != 3) return fail("--poke FRAME:ADDR:WORD"); i++; }
        else if (!strcmp(a, "--key")) {
            if (keys < 16 && strchr(v, ':')) { key_at[keys] = (uint32_t)atoi(v); key[keys++] = strchr(v, ':') + 1; }
            i++;
        } else if (!strcmp(a, "--vpad")) want_vpad = true;
        else if (!strcmp(a, "--shot")) { shot_at = (uint32_t)atoi(v); shot = strchr(v, ':'); if (shot) shot++; i++; }
        else return fail("unknown option");
    }
    if (!rom) {
        FILE *f;
        ini_path(path, sizeof path, ".rom");
        if ((f = fopen(path, "r"))) {
            static char line[1024];
            if (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; rom = line; }
            fclose(f);
        }
    }
    data = rom ? load(rom, &size) : NULL;
    if (!data) data = find(&size);
    if (!data) return fail("The game's cartridge image was not found. Put it into the folder of this program, or drop it on the "
                           "program. It must be the very version the program was made from.");
    if (!gen_init(data, size)) return fail("This is not the cartridge the program was made from.");
    SDL_free(data);
    view_init();
    if (!size_w) { size_h = 224 * scale; size_w = view_opt.wide && scene_exists ? size_h * 16 / 9 : opt.tv_shape ? size_h * 4 / 3 : 320 * scale; }
    if (want_vpad) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");     /* a test's window may be behind others */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return fail(SDL_GetError());
    win = SDL_CreateWindow(game_title, size_w, size_h,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (start_full ? SDL_WINDOW_FULLSCREEN : 0));
    if (!win) return fail(SDL_GetError());
    if (!video_init(SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL)))
        return fail("Direct3D 11 cannot be started.");
    {
        SDL_AudioSpec sp = {SDL_AUDIO_S16, 2, (int)(GEN_FM_RATE + 0.5)};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, NULL, NULL);
        if (audio && mute) SDL_SetAudioStreamGain(audio, 0);
        if (audio) SDL_ResumeAudioStreamDevice(audio);
    }
    if (want_vpad) {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "Test controller";
        vpad = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&d));
        if (!vpad) return fail(SDL_GetError());
        SDL_SetJoystickVirtualAxis(vpad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
        SDL_SetJoystickVirtualAxis(vpad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    }
    note_show("F1  Settings and keys", 4);
    t0 = SDL_GetPerformanceCounter();
    while (run) {
        SDL_Event e;
        Uint64 t;
        int w, h;
        bool stop;
        while (SDL_PollEvent(&e)) {
            int got = helping ? input_catch(&e) : 0;
            if (got) {                                      /* the panel waited for this key or button */
                if (got == 1) settings(true);
                help();
                continue;
            }
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                for (i = 0; i < 2; i++) if (!pads[i]) { pads[i] = SDL_OpenGamepad(e.gdevice.which); break; }
                if (helping) help();
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (i = 0; i < 2; i++)
                    if (pads[i] && SDL_GetGamepadID(pads[i]) == e.gdevice.which) { SDL_CloseGamepad(pads[i]); pads[i] = NULL; }
                if (helping) help();
            } else if (input_panel(&e)) {
                panel(!helping);
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
                if (helping) panel_pad(&e);
            } else if (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
                if (helping) help();
            } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {
                if (e.wheel.y != 0) change(ROW_ZOOM, e.wheel.y > 0 ? 1 : -1);
            } else if (helping && (e.type == SDL_EVENT_MOUSE_MOTION || (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT))) {
                bool click = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                float d = SDL_GetWindowPixelDensity(win);
                int at = click ? note_row_at(e.button.x * d, e.button.y * d) : note_row_at(e.motion.x * d, e.motion.y * d);
                int tab = click ? note_page_at(e.button.x * d, e.button.y * d) : -1;
                if (tab >= 0) turn_page(tab);
                else if (at >= 0 && click) { chosen = at; act(0); }
                else if (at >= 0 && at != chosen) { chosen = at; help(); }
            } else if (e.type == SDL_EVENT_KEY_DOWN && (e.key.mod & SDL_KMOD_CTRL)) {
                SDL_Keycode c = e.key.key;
                if (c == SDLK_PLUS || c == SDLK_EQUALS || c == SDLK_KP_PLUS) change(ROW_ZOOM, 1);
                else if (c == SDLK_MINUS || c == SDLK_KP_MINUS) change(ROW_ZOOM, -1);
                else if (c == SDLK_0 || c == SDLK_KP_0) change(ROW_ZOOM, 0);
            } else if (e.type == SDL_EVENT_KEY_DOWN && helping && (e.key.key == SDLK_UP || e.key.key == SDLK_DOWN)) {
                step(e.key.key == SDLK_UP ? -1 : 1);
            } else if (e.type == SDL_EVENT_KEY_DOWN && helping && (e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT)) {
                if (!e.key.repeat || (!page && chosen == ROW_ZOOM)) act(e.key.key == SDLK_LEFT ? -1 : 1);
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                SDL_Keycode c = e.key.key;
                if (c == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)) change(ROW_FULL, 1);
                else if (c == SDLK_F1) panel(!helping);
                else if (c == SDLK_ESCAPE && helping) panel(false);
                else if (c == SDLK_RETURN && helping) act(0);
                else if (c == SDLK_TAB && helping) turn_page(!page);
                else if (c == SDLK_F6) change(ROW_WIDE, 1);
                else if (c == SDLK_F7) change(ROW_SMOOTH, 1);
                else if (c == SDLK_F8) change(ROW_CRT, 1);
                else if (c == SDLK_F9) change(ROW_SHAPE, 1);
                else if (c == SDLK_F10) change(ROW_INTEGER, 1);
                else if (c == SDLK_P && !helping) { pause = !pause; note_show(pause ? "Paused" : NULL, 0); }
            }
        }
        stop = pause || (helping && !shot);                 /* a test goes on, to take its picture */
        if (stop) sound_frames = 0;                         /* the silence is no gap */
        if (helping && was_hz != screen_hz) help();
        was_hz = screen_hz;
        t = SDL_GetPerformanceCounter();
        owed += (double)(t - t0) / (double)SDL_GetPerformanceFrequency() * NTSC_HZ;
        t0 = t;
        if (owed > 4) owed = 1;                              /* after a stall: go on, do not hurry */
        while (owed >= 1 && !stop) {
            owed -= 1;
            gen_pad[0] = input ? script(input, gen_frame_no) : helping ? 0 : input_read(0, pads[0]);
            gen_pad[1] = helping ? 0 : input_read(1, pads[1]);
            if (vpad && gen_pad[0] != was_pad) fprintf(stderr, "frame %u pad %03x\n", gen_frame_no, was_pad = gen_pad[0]);
            if (poke_a && gen_frame_no == poke_at) WW(poke_a, poke_v);
            gen_frame();
            sound();
            for (j = 0; j < SDL_GAMEPAD_BUTTON_COUNT; j++) if (hold[j] && !--hold[j]) SDL_SetJoystickVirtualButton(vpad, (int)j, false);
            if (pull && !--pull) SDL_SetJoystickVirtualAxis(vpad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
            for (j = 0; j < keys; j++) if (gen_frame_no == key_at[j]) {
                char name[200], *one;
                snprintf(name, sizeof name, "%s", key[j]);
                for (one = strtok(name, ","); one; one = strtok(NULL, ",")) {
                    SDL_Event k = {0};
                    if (*one == '#') {                      /* a button of the virtual controller, for four frames */
                        int b = SDL_GetGamepadButtonFromString(one + 1);
                        if (vpad && !strcmp(one, "#trigger")) { SDL_SetJoystickVirtualAxis(vpad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767); pull = 4; }
                        else if (vpad && b >= 0) { SDL_SetJoystickVirtualButton(vpad, b, true); hold[b] = 4; }
                        continue;
                    }
                    k.type = SDL_EVENT_KEY_DOWN;
                    if (!strncmp(one, "Alt+", 4)) { k.key.mod = SDL_KMOD_LALT; one += 4; }
                    k.key.key = SDL_GetKeyFromName(one);
                    k.key.scancode = SDL_GetScancodeFromKey(k.key.key, NULL);
                    if (sscanf(one, "@%f:%f", &k.button.x, &k.button.y) == 2) {
                        k.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                        k.button.button = SDL_BUTTON_LEFT;
                    }
                    SDL_PushEvent(&k);
                }
            }
            if (shot && gen_frame_no == shot_at) {
                SDL_GetWindowSizeInPixels(win, &w, &h);
                video_resize(w, h);
                show(0.5, w, h);
                note_update((double)SDL_GetTicks() / 1000, w, h);
                video_draw(&opt, false);
                video_save(shot);
            }
            if (exit_at && gen_frame_no >= exit_at) run = false;
        }
        if (stop) owed = 0;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        video_resize(w, h);
        if (w > 0 && h > 0) show(stop ? 1 : owed, w, h);
        {
            const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
            screen_hz = m ? m->refresh_rate : 0;
        }
        note_update((double)SDL_GetTicks() / 1000, w, h);
        video_draw(&opt, true);
        if (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) SDL_Delay(5);
    }
    if (exit_at) fprintf(stderr, "%u gaps in the sound, reserve %.0f ms\n", gaps, reserve * 1000);
    video_quit();
    SDL_Quit();
    return 0;
}
