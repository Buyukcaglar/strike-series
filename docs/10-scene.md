# The scene: widescreen, zoom and smooth motion

The Genesis draws 320x224 pixels. For more, `src/genesis/scene_GAME.c` borrows the game's own routines:

1. At the vertical blank, when the game's main loop has finished a tick and waits, the whole machine (processor, RAM,
   video memory and registers) is saved (`gen_borrow`).
2. The game's routines draw the 512x512 pixels of map around another place, and each object's sprites. From these come
   map pixels and loose sprites in world coordinates.
3. The machine is put back (`gen_return`). For the game this never happened: RAM and video memory are the same with and
   without it.

The views lie on a grid of 256 pixels. Their maps are kept until something in them changes (a building destroyed).
`view.c` chooses what is shown, and places camera and objects between the last two ticks; a thing that moved more than
40 pixels in a tick, or was not there, is shown at its new place at once. The helicopter keeps its place in the picture
at every zoom. Messages (the hardware's window plane) are a layer of their own and keep their size.

## Urban Strike
The routines and variables are named in `scene_urban.c`. They were found with `tools/m68k/lst.py urban` (a listing with
callers) and the headless program's `--trace FROM:TO:FILE` (calls and video transfers).

What it does not do: the game itself is not changed, so shots still end 64 pixels beyond the original screen's edge and
enemies act as they always did. Zoomed out far, one can see both.

## Checks
- `GAME_headless ROM --input ... --wide WxH` takes the scene every tick and compares its middle with the game's own next
  picture. The rotor and other animations are one step ahead in the scene; everything else must be equal. First mission
  of Urban Strike, several scripted flights (about 8,500 pictures): equal but for one picture (375 pixels, at the moment
  a building collapses; the cause was not looked into).
- `--steps FRAME:DIR` writes the view at eighths between two ticks and measures the time.
- `--hash N` with and without `--steps` or `--wide` must print the same.
- Only the first mission has been tried.
