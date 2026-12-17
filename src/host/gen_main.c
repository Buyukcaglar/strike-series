// SPDX-License-Identifier: GPL-3.0-or-later
/* gen_main.c - a Genesis game in a window: picture, sound, keyboard and game controllers.
 *
 * Usage: GAME.exe [ROM] [--fullscreen] [--crt 0|1|2] [--shape tv|square] [--integer] [--scale N] [--mute]
 *                 [--input LIST --shot FRAME:FILE --exit FRAME]   (the last three are for tests)
 * Without ROM: the path in GAME.rom beside the program. Settings changed by key are kept in GAME.ini there.
 *
 * Keys: arrows move, Z X C are A B C, A S D are X Y Z, Enter is Start. Alt+Enter: full screen, F8: CRT filter,
 * F9: picture shape, F10: whole multiples, P: pause. */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include "genesis.h"
#include "video.h"

#define NTSC_HZ (53693175.0 / (262 * 3420))

extern const char game_title[], game_id[];

static VideoOptions opt = {CRT_OFF, true, false};
static SDL_Gamepad *pads[2];
static char base[1024];

static void ini_path(char *p, size_t n, const char *ext) { snprintf(p, n, "%s%s%s", base, game_id, ext); }

static void settings(bool save)
{
    char p[1200];
    FILE *f;
    int a, b, c;
    ini_path(p, sizeof p, ".ini");
    if (!(f = fopen(p, save ? "w" : "r"))) return;
    if (save) fprintf(f, "crt=%d\ntv_shape=%d\ninteger=%d\n", opt.crt, opt.tv_shape, opt.integer);
    else if (fscanf(f, "crt=%d tv_shape=%d integer=%d", &a, &b, &c) == 3) {
        opt.crt = a < 0 || a >= CRT_COUNT ? 0 : a;
        opt.tv_shape = b != 0;
        opt.integer = c != 0;
    }
    fclose(f);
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
    if (SDL_GetModState() & SDL_KMOD_ALT) return 0;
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
    int scale = 3, i;
    bool full = false, mute = false, run = true, pause = false;
    SDL_Window *win;
    SDL_AudioStream *audio = NULL;
    size_t size;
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
        else if (!strcmp(a, "--input")) { input = v; i++; }
        else if (!strcmp(a, "--exit")) { exit_at = (uint32_t)atoi(v); i++; }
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
    if (!rom) return fail("Start the program with the path of your cartridge image.");
    if (!(data = SDL_LoadFile(rom, &size))) return fail("The cartridge image cannot be read.");
    if (!gen_init(data, size)) return fail("This is not the cartridge the program was made from.");
    SDL_free(data);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return fail(SDL_GetError());
    win = SDL_CreateWindow(game_title, opt.tv_shape ? 224 * scale * 4 / 3 : 320 * scale, 224 * scale,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (full ? SDL_WINDOW_FULLSCREEN : 0));
    if (!win) return fail(SDL_GetError());
    if (!video_init(SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL)))
        return fail("Direct3D 11 cannot be started.");
    if (!mute) {
        SDL_AudioSpec sp = {SDL_AUDIO_S16, 2, (int)(GEN_FM_RATE + 0.5)};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, NULL, NULL);
        if (audio) SDL_ResumeAudioStreamDevice(audio);
    }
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
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT)) { full = !full; SDL_SetWindowFullscreen(win, full); }
                else if (e.key.key == SDLK_F8) { opt.crt = (opt.crt + 1) % CRT_COUNT; settings(true); }
                else if (e.key.key == SDLK_F9) { opt.tv_shape = !opt.tv_shape; settings(true); }
                else if (e.key.key == SDLK_F10) { opt.integer = !opt.integer; settings(true); }
                else if (e.key.key == SDLK_P) pause = !pause;
            }
        }
        t = SDL_GetPerformanceCounter();
        owed += (double)(t - t0) / (double)SDL_GetPerformanceFrequency() * NTSC_HZ;
        t0 = t;
        if (owed > 4) owed = 1;                              /* after a stall: go on, do not hurry */
        while (owed >= 1 && !pause) {
            static int16_t s[4096];
            owed -= 1;
            gen_pad[0] = input ? script(input, gen_frame_no) : (uint16_t)(keyboard() | controller(pads[0]));
            gen_pad[1] = controller(pads[1]);
            gen_frame();
            while ((i = gen_audio(s, 2048)) > 0)
                if (audio && SDL_GetAudioStreamQueued(audio) < GEN_FM_RATE * 4 / 8) SDL_PutAudioStreamData(audio, s, i * 4);
            if (shot && gen_frame_no == shot_at) {
                video_picture(&vdp_pic[0][0], VDP_W, vdp_pic_w, vdp_pic_h);
                video_draw(&opt, false);
                video_save(shot);
            }
            if (exit_at && gen_frame_no >= exit_at) run = false;
        }
        if (pause) owed = 0;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        video_resize(w, h);
        video_picture(&vdp_pic[0][0], VDP_W, vdp_pic_w, vdp_pic_h);
        video_draw(&opt, true);
        if (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) SDL_Delay(5);
    }
    video_quit();
    SDL_Quit();
    return 0;
}
