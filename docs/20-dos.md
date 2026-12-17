# 20 - The DOS versions: Desert Strike and Jungle Strike

Both are real-mode 386 programs on one engine (Gremlin, 1995); the CD's `DESERT.DAT` / `JUNGLE.DAT` holds the program as its
entry `!`.

* **Recompiler** (`tools/x86`): follows the code from the seeds (`tools/x86/seeds`, addresses only) and writes one C function a
  block. A block runs only while the bytes it was made from are in memory; everything else goes to the interpreter
  (`src/dos/x86.c`). Both give the same state: time is counted in instructions.
* **Machine** (`src/dos`): DOS, EMS, VGA, timer, keyboard, Sound Blaster and FM, files from a folder or a CD image. What
  the games write goes to `GAME-saves` beside the program.
* **World beyond the screen** (`scene.c`, `scene_desert.c`, `scene_jungle.c`): before the game draws a tick, the machine is
  borrowed: the game's own routines list the things of a larger piece of the map and draw each picture once, on other memory;
  then everything is put back. The background is read from the map. Status texts are kept apart. The scene appears when the
  screen shows the very picture the game made of that tick; otherwise (cockpit, menus) the game's own picture does.
* **Films** (`film.c`): played in place of `PLAYGDV.EXE`; the game stands still meanwhile; any key or button ends one.

## Checks

* `GAME_headless CD --frames N --input ... --view` compares every tick's scene with the game's own picture, pixel by pixel.
  2026-12-18: no pixel differs in 2,494 ticks of Jungle Strike and 2,409 of Desert Strike (first missions: flight, all
  weapons, cockpit, options menu).
* `--hash N` with and without `--view` or `--interp`: the same state in both games, through the first minutes of a mission.
* Films: the 26 of Q and V are the same as FFmpeg's, every picture. FFmpeg cannot decode the 13 S films; here every picture's
  data ends exactly at its last pixel.

## Not known yet

Later campaigns may use routines these runs did not reach. If such a place shows a wrong picture, F6, F7 off and zoom at 100%
leave the game's own picture.
