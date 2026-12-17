# 01 - Sources, versions and anchors

Every supported version is identified by its hash. `[!]` marks a dump whose header checksum was recomputed and agrees.

| Game | Anchor | File | Size | CRC-32 |
|---|---|---|---|---|
| Desert Strike | DOS CD (Gremlin, 1995) | `DESERT.DAT` on the CD | 2,462,767 | `d6bafa9a` |
| Jungle Strike | DOS CD (Gremlin, 1995) | `JUNGLE.DAT` on the CD | 3,499,047 | `7aca80d9` |
| Urban Strike | Genesis (UEJ) [!] | cartridge image | 2,097,152 | `cf690a75` |
| BattleTech | Genesis (U) [!] | cartridge image | 2,097,152 | `409e5d14` |
| Desert Strike (comparison) | Genesis (U) [!] | cartridge image | 1,048,576 | `67a9860b` |
| Jungle Strike (comparison) | Genesis (UEJ) [!] | cartridge image | 2,097,152 | `a5d29735` |

The anchors are provisional until all four games have been compared on screen (roadmap, phase 2).

## Findings so far

* Both DOS games run in DOSBox-X from the files at hand: 320x200, 256 colours. `JUNGLE.DAT`, `JUNGLE.EXE` and
  `HMIDRV.386` are identical on the Jungle Strike CD and on the Desert/Jungle double CD, so either disc serves.
* The floppy release of Desert Strike shows a code-wheel question at the start; its `DESERT.DAT` differs from the CD's.
* Jungle Strike's CD carries its briefings as films (`*.GDV`, 12 frames a second, three sizes) and as sound (`*.RAW`).
  Started from a hard disk without its CD it stops with "Not running from CD-ROM".
* The Amiga CD32 Jungle Strike is a 7 MB data track of the AGA version's files. Not yet run.
* Urban Strike has no DOS or Amiga version among the sources: Genesis, SNES and Game Gear only.
