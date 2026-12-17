# Strike Series 64bit: development plan

**State (2026-12-18):** phases 1, 2, 3 and 5 are built: the four anchors (and the Genesis versions of Desert and Jungle
Strike) are window programs with widescreen, zoom, smooth motion, CRT filter, the F1 panel and controls that can be
changed; Jungle Strike's films play. All were flown in their first mission by scripted input only. Open: playing each
game to its ending, sound checked by ear, real controllers, the SNES comparison, and the approval of how each
enhancement feels. Phase 4 (launcher) has not been started; phase 6 works as a script without a launcher.

## Proposed anchors
- **Desert Strike: DOS CD** (Gremlin, 1995). 256-colour art, and the CD needs no hard-disk install. The floppy version asks for a code wheel.
- **Jungle Strike: DOS CD** (Gremlin, 1995). 256-colour art, filmed briefings. The Amiga AGA/CD32 version is the runner-up, not yet run.
- **Urban Strike: Genesis (UEJ) [!]**. It has no DOS or Amiga version here; preferred over SNES for its wider picture (320 against 256 pixels).
- **BattleTech: Genesis (U) [!]**, over SNES MechWarrior 3050 for the same reason.
- Urban and BattleTech are not yet compared on screen. Phase 2 also runs Desert and Jungle from Genesis, and I confirm or change all four anchors then.

## Phases
1. **Repositories.** Private `strike-series-dev` gets everything, with the two CD images split into parts (GitHub's 100 MB limit). Public `strike-series` gets only an allow-listed export, checked for game data before each push.
2. **Genesis pipeline.** 68000-to-C recompiler built from your Maya one, plus video, Z80 and sound hardware. Instructions are tested against an independent 68000 core. Urban first, then BattleTech.
3. **DOS pipeline.** x86-to-C recompiler and DOS runtime built from your Worms ones, then Desert, then Jungle with its films.
4. **Launcher, as in eob.** Games, Settings and Saves pages, files identified by hash, per-game settings, key and gamepad mapping.
5. **Enhancements** (below), each one optional per game, with the original picture always available.
6. **User builds.** One script takes the user's own game files, fetches a pinned compiler and SDL3, and builds the program. No game files or generated code are published.

## Enhancements
- **Widescreen gameplay.** Draws more of the map at the sides, never a stretch. Objects must also appear and wake up correctly beyond the old edge. Menus, briefings and films keep their shape.
- **Frame interpolation.** Camera, vehicles and shots move between game frames at the screen's refresh rate; game speed and logic stay unchanged. Adds up to one game frame of delay. Objects that appear or jump are not blended.
- **CRT scanlines.** A GPU shader with linear-light scanlines, optional mask, glow and curvature, with presets. It stays even at any window size.
- **Multi-step zoom, as in Syndicate Plus.** Mouse wheel and Ctrl +/-/0, steps of about 12%, level remembered. It centres on the helicopter or mech; the status display keeps its size.
- **Controls that can be changed, for each game.** Keyboard and controller, with defaults named by what the button does in that game (from its own options and its reading of the pad: only Urban Strike reads X, Y, Z). Done for all (`src/host/input.c`); in the DOS games the actions are sent as the keys of the game's own DEFINE KEYS table.
- Widescreen, zoom and interpolation share one scene layer that records map, sprites and camera separately, so phases 2 and 3 build it in from the start.

## Main risks
- The DOS games draw straight into a 320x200 picture, so widescreen and zoom need their drawing code found and extended in each game.
- The consoles keep only a little map beyond the screen edge, so wide views there must read the map data directly.

## Done means
- Each game plays from start to ending, checked by scripted runs, and you approve the feel of each enhancement.
