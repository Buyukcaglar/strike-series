# Strike Series 64bit

A project to play *Desert Strike*, *Jungle Strike*, *Urban Strike* and *BattleTech / MechWarrior 3050* as native 64-bit
Windows programs, by recompiling the original games.

**In development.** Each game starts and its first mission can be played; nothing has been played to its end yet. A
launcher is still to come (see the plan).

| Game | Version it is made from |
|---|---|
| Desert Strike, Jungle Strike | DOS CD (Gremlin, 1995), best; or Genesis |
| Urban Strike, BattleTech | Genesis |

**You need your own copies of the games.** This repository contains scripts and the project's own code only. It has no
game files and no code generated from them, and never will: the scripts here make your build from your own files, on
your own computer.

## Building (Windows 10 or 11, 64-bit)

1. Install [Python](https://www.python.org/downloads/) 3.11 or later, with "Add to PATH".
2. Download this repository and put your game files into a folder `games` in it: cartridge images (unpacked) and CD images
   (`.bin` or `.iso`), any file name.
3. Start `build.cmd`. The first time it downloads a compiler and SDL3 (about 200 MB), then it recompiles your games.
4. The programs are in `build\bin`. They contain code made from your copy of the game: keep them to yourself.
   To give them an icon, put your own `icon.ico` into a folder `assets` before building.

| Key | |
|---|---|
| Arrows; Z, X, C; A, S, D; Enter | direction pad; A, B, C; X, Y, Z; Start (defaults, can be changed) |
| Game controller | direction pad or left stick; X, A, B are A, B, C; LB, Y, RB are X, Y, Z; Menu is Start (can be changed) |
| Alt+Enter, P | full screen, pause |
| Desert and Jungle Strike, DOS | arrows; C gun, X hydra, Z hellfire, left Ctrl jink; Tab map, F3 status, Space leaves them, Esc the game's options |
| F1, or View on a controller | panel: settings, and on its second page (Tab) the keys and buttons, set for each game separately; the game waits meanwhile |
| F6, F7 | widescreen; smooth motion between the game's ticks |
| mouse wheel, Ctrl with + - 0 | zoom |
| F8 | CRT filter: off, scanlines, full tube |
| F9, F10 | television or square pixel shape; integer scaling |

## Documents

* Plan: [`docs/90-roadmap.md`](docs/90-roadmap.md)
* The DOS versions: [`docs/20-dos.md`](docs/20-dos.md)
* Supported versions: [`docs/01-sources.md`](docs/01-sources.md)

## Licence

The project's own work is under the GNU General Public License v3.0 or later ([`LICENSE`](LICENSE)). Code in
`third_party/` keeps its own licences. The games are the property of their rights holders; this project is not
affiliated with them.
