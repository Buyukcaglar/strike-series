// SPDX-License-Identifier: GPL-3.0-or-later
/* gen_main.c - a Genesis game in a window: picture, sound, keyboard and game controllers.
 *
 * Usage: GAME.exe [ROM] [--fullscreen] [--crt 0|1|2] [--shape tv|square] [--integer] [--scale N] [--size WxH] [--mute]
 *                 [--wide 0|1] [--smooth 0|1] [--zoom STEPS]
 *                 [--input LIST --shot FRAME:FILE --exit FRAME --poke FRAME:ADDR:WORD --key FRAME:NAME]   (these are for tests)
 * Without ROM: the path in GAME.rom beside the program, else any file there that is the cartridge. Settings changed by key are kept in GAME.ini there.
 *
 * Keys: arrows move, Z X C are A B C, A S D are X Y Z, Enter is Start. F1 shows the others (help()). */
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
    if (save)
        fprintf(f, "crt=%d\ntv_shape=%d\ninteger=%d\nwide=%d\nsmooth=%d\nzoom=%d\n", opt.crt, opt.tv_shape, opt.integer,
                view_opt.wide, view_opt.smooth, view_opt.zoom);
    else while (fscanf(f, " %31[^=]=%d", key, &v) == 2) {
        if (!strcmp(key, "crt")) opt.crt = v < 0 || v >= CRT_COUNT ? 0 : v;
        else if (!strcmp(key, "tv_shape")) opt.tv_shape = v != 0;
        else if (!strcmp(key, "integer")) opt.integer = v != 0;
        else if (!strcmp(key, "wide")) view_opt.wide = v != 0;
        else if (!strcmp(key, "smooth")) view_opt.smooth = v != 0;
        else if (!strcmp(key, "zoom")) view_opt.zoom = SDL_clamp(v, VIEW_ZOOM_IN, VIEW_ZOOM_OUT);
    }
    fclose(f);
}

static const char *const crt_name[CRT_COUNT] = {"off", "scanlines", "full tube"};
static bool helping;
static float screen_hz;

static const char *zoom_text(void)
{
    static char t[32];
    snprintf(t, sizeof t, "%.0f%%", 100 * SDL_pow(2, -view_opt.zoom / 6.0));
    return t;
}

static const char *smooth_text(void)
{
    static char t[80];
    if (!scene_exists) return "not in this game yet";
    if (!view_opt.smooth) return "off";
    if (screen_hz > 0 && screen_hz < 70) snprintf(t, sizeof t, "on (hardly visible: this screen shows %.0f pictures a second)", screen_hz);
    else snprintf(t, sizeof t, "on");
    return t;
}

static const char *wide_text(void) { return !scene_exists ? "not in this game yet" : view_opt.wide ? "on" : "off"; }
static const char *shape_text(void) { return opt.tv_shape ? "as on a television (4:3)" : "square pixels"; }

static void help(void)
{
    char t[2048];
    snprintf(t, sizeof t, "F1\tthis list\nF6\tWidescreen: %s\nF7\tSmooth motion: %s\nF8\tCRT filter: %s\nF9\tPicture shape: %s\n"
             "F10\tWhole multiples only: %s\nWheel, Ctrl + - 0\tZoom: %s\nAlt+Enter\tFull screen\nP\tPause\n"
             "Arrows, Enter\tMove, Start\nZ X C\tButtons A B C\nA S D\tButtons X Y Z", wide_text(), smooth_text(), crt_name[opt.crt],
             shape_text(), opt.integer ? "on" : "off", scene_exists ? zoom_text() : "not in this game yet");
    note_show(t, 0);
}

/* tells what a key has done; with the list of keys open, that shows it */
static void announce(const char *what, const char *state)
{
    char t[200];
    if (helping) { help(); return; }
    snprintf(t, sizeof t, "%s: %s", what, state);
    note_show(t, 2.5);
}

static void zoom(int steps)                                 /* 0: back to the game's own size */
{
    view_opt.zoom = steps ? SDL_clamp(view_opt.zoom + steps, VIEW_ZOOM_IN, VIEW_ZOOM_OUT) : 0;
    settings(true);
    announce("Zoom", scene_exists ? zoom_text() : "not in this game yet");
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

static uint16_t keyboard(void)
{
    static const struct { SDL_Scancode k; uint16_t b; } map[] = {
        {SDL_SCANCODE_UP, PAD_UP}, {SDL_SCANCODE_DOWN, PAD_DOWN}, {SDL_SCANCODE_LEFT, PAD_LEFT},
        {SDL_SCANCODE_RIGHT, PAD_RIGHT}, {SDL_SCANCODE_Z, PAD_A}, {SDL_SCANCODE_X, PAD_B}, {SDL_SCANCODE_C, PAD_C},
        {SDL_SCANCODE_A, PAD_X}, {SDL_SCANCODE_S, PAD_Y}, {SDL_SCANCODE_D, PAD_Z}, {SDL_SCANCODE_RETURN, PAD_START}};
    const bool *k = SDL_GetKeyboardState(NULL);
    uint16_t b = 0;
    size_t i;
    if (SDL_GetModState() & (SDL_KMOD_ALT | SDL_KMOD_CTRL)) return 0;
    for (i = 0; i < SDL_arraysize(map); i++) if (k[map[i].k]) b |= map[i].b;
    return b;
}

static uint16_t controller(SDL_Gamepad *g)
{
    static const struct { SDL_GamepadButton k; uint16_t b; } map[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_WEST, PAD_A}, {SDL_GAMEPAD_BUTTON_SOUTH, PAD_B}, {SDL_GAMEPAD_BUTTON_EAST, PAD_C},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_X}, {SDL_GAMEPAD_BUTTON_NORTH, PAD_Y},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_Z}, {SDL_GAMEPAD_BUTTON_START, PAD_START},
        {SDL_GAMEPAD_BUTTON_BACK, PAD_MODE}};
    uint16_t b = 0;
    int x, y;
    size_t i;
    if (!g) return 0;
    for (i = 0; i < SDL_arraysize(map); i++) if (SDL_GetGamepadButton(g, map[i].k)) b |= map[i].b;
    x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
    if (x < -14000) b |= PAD_LEFT;
    if (x > 14000) b |= PAD_RIGHT;
    if (y < -14000) b |= PAD_UP;
    if (y > 14000) b |= PAD_DOWN;
    return b;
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
    bool full = false, mute = false, run = true, pause = false;
    SDL_Window *win;
    size_t size;
    const char *key = NULL;
    uint32_t key_at = 0;
    void *data;
    Uint64 t0;
    double owed = 0;
    SDL_SetMainReady();
    snprintf(base, sizeof base, "%s", SDL_GetBasePath() ? SDL_GetBasePath() : "");
    settings(false);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (a[0] != '-') rom = a;
        else if (!strcmp(a, "--fullscreen")) full = true;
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
        else if (!strcmp(a, "--key")) { key_at = (uint32_t)atoi(v); key = strchr(v, ':'); if (key) key++; i++; }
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return fail(SDL_GetError());
    win = SDL_CreateWindow(game_title, size_w, size_h,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (full ? SDL_WINDOW_FULLSCREEN : 0));
    if (!win) return fail(SDL_GetError());
    if (!video_init(SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL)))
        return fail("Direct3D 11 cannot be started.");
    {
        SDL_AudioSpec sp = {SDL_AUDIO_S16, 2, (int)(GEN_FM_RATE + 0.5)};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, NULL, NULL);
        if (audio && mute) SDL_SetAudioStreamGain(audio, 0);
        if (audio) SDL_ResumeAudioStreamDevice(audio);
    }
    note_show("F1: keys and settings", 4);
    t0 = SDL_GetPerformanceCounter();
    while (run) {
        SDL_Event e;
        Uint64 t;
        int w, h;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                for (i = 0; i < 2; i++) if (!pads[i]) { pads[i] = SDL_OpenGamepad(e.gdevice.which); break; }
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (i = 0; i < 2; i++)
                    if (pads[i] && SDL_GetGamepadID(pads[i]) == e.gdevice.which) { SDL_CloseGamepad(pads[i]); pads[i] = NULL; }
            } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {
                if (e.wheel.y != 0) zoom(e.wheel.y > 0 ? -1 : 1);
            } else if (e.type == SDL_EVENT_KEY_DOWN && (e.key.mod & SDL_KMOD_CTRL)) {
                SDL_Keycode c = e.key.key;
                if (c == SDLK_PLUS || c == SDLK_EQUALS || c == SDLK_KP_PLUS) zoom(-1);
                else if (c == SDLK_MINUS || c == SDLK_KP_MINUS) zoom(1);
                else if (c == SDLK_0 || c == SDLK_KP_0) zoom(0);
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.key == SDLK_F1) { helping = !helping; if (helping) help(); else note_show(NULL, 0); }
                if (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)) { full = !full; SDL_SetWindowFullscreen(win, full); }
                else if (e.key.key == SDLK_F6) { view_opt.wide = !view_opt.wide; settings(true); announce("Widescreen", wide_text()); }
                else if (e.key.key == SDLK_F7) { view_opt.smooth = !view_opt.smooth; settings(true); announce("Smooth motion", smooth_text()); }
                else if (e.key.key == SDLK_F8) { opt.crt = (opt.crt + 1) % CRT_COUNT; settings(true); announce("CRT filter", crt_name[opt.crt]); }
                else if (e.key.key == SDLK_F9) { opt.tv_shape = !opt.tv_shape; settings(true); announce("Picture shape", shape_text()); }
                else if (e.key.key == SDLK_F10) { opt.integer = !opt.integer; settings(true); announce("Whole multiples only", opt.integer ? "on" : "off"); }
                else if (e.key.key == SDLK_P) { pause = !pause; helping = false; note_show(pause ? "Paused" : NULL, 0); }
            }
        }
        t = SDL_GetPerformanceCounter();
        owed += (double)(t - t0) / (double)SDL_GetPerformanceFrequency() * NTSC_HZ;
        t0 = t;
        if (owed > 4) owed = 1;                              /* after a stall: go on, do not hurry */
        while (owed >= 1 && !pause) {
            owed -= 1;
            gen_pad[0] = input ? script(input, gen_frame_no) : (uint16_t)(keyboard() | controller(pads[0]));
            gen_pad[1] = controller(pads[1]);
            if (poke_a && gen_frame_no == poke_at) WW(poke_a, poke_v);
            gen_frame();
            sound();
            if (key && gen_frame_no == key_at) {
                SDL_Event k = {0};
                k.type = SDL_EVENT_KEY_DOWN;
                k.key.key = SDL_GetKeyFromName(key);
                SDL_PushEvent(&k);
            }
            if (shot && gen_frame_no == shot_at) {
                SDL_GetWindowSizeInPixels(win, &w, &h);
                video_resize(w, h);
                show(0.5, w, h);
                note_update((double)SDL_GetTicks() / 1000, h);
                video_draw(&opt, false);
                video_save(shot);
            }
            if (exit_at && gen_frame_no >= exit_at) run = false;
        }
        if (pause) owed = 0;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        video_resize(w, h);
        if (w > 0 && h > 0) show(pause ? 1 : owed, w, h);
        {
            const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
            screen_hz = m ? m->refresh_rate : 0;
        }
        note_update((double)SDL_GetTicks() / 1000, h);
        video_draw(&opt, true);
        if (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) SDL_Delay(5);
    }
    if (exit_at) fprintf(stderr, "%u gaps in the sound, reserve %.0f ms\n", gaps, reserve * 1000);
    video_quit();
    SDL_Quit();
    return 0;
}
