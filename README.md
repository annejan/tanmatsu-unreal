# Unreal for Tanmatsu

Unreal (Epic MegaGames, 1998) on
[SurrealEngine](https://github.com/dpjudas/SurrealEngine), for the
[Tanmatsu](https://tanmatsu.cloud) badge (ESP32-P4, no GPU). SurrealEngine is
a reimplementation of Unreal Engine 1. This port adds a software renderer.

**This is a tech demo. You cannot play the game yet.** The app flies through
the castle of the game's intro, measures the speed and goes back to the
launcher. There is no input and no sound.

Speed of the castle flyby at 400x240, measured on a Tanmatsu:

| | Frames a second |
|---|---|
| First version | 2.94 |
| Now | 19.82 |

`NOTES.md` has each step, with what it gained, and what did not help.

## Game data

This repository does not include game data. You need your own copy of the
game. The tested edition is Unreal Gold 226b from Steam.

Copy these folders of the game to the folder `/unreal` on the SD card:

```
unreal/
  Maps/
  Music/
  Sounds/
  System/
  Textures/
```

The test badge has only the files that the flyby and the map DmDeathFan need.
A card with all files is not tested.

The optional file `/unreal/run.txt` holds the map on line 1 and the seconds
on line 2. Without it the app runs the flyby (`Unreal`). The app writes
`log.txt`, `frames.csv` and some pictures (`shot*.ppm`) in the same folder.

## Build and install

You need ESP-IDF v6.0.2.

```
git clone --recurse-submodules https://github.com/annejan/tanmatsu-unreal
cd tanmatsu-unreal
make badgelink
make build   DEVICE=tanmatsu PSRAM_CODE_KB=1376
make install DEVICE=tanmatsu PSRAM_CODE_KB=1376
make run     DEVICE=tanmatsu
```

The app goes on the badge over BadgeLink. Do not flash it over a serial port.
It needs 41 free pages of 64 KB in AppFS.

## How it works

- One core runs the game and finds the visible surfaces. The other core draws,
  at most one picture behind.
- Surfaces are drawn with the vector instructions of the ESP32-P4.
- Textures, meshes and sounds stay on the SD card until they are needed.
- `tools/rvsim` runs the badge's object code on a PC and counts instructions.

The engine is the branch `surrealengine` of this repository, as a submodule.
The port's own code is in its folder `badge/`.

## Made with an LLM

This port was written with Claude Code. SurrealEngine does not accept code
made with an LLM. Do not send code from this repository to SurrealEngine, and
do not report problems of this port there.

## Licences

The port's own code is GPL-3.0-or-later. SurrealEngine has the zlib licence,
and its parts have their own: see `SurrealEngine/LICENSE.md`.

Unreal is a trademark of Epic Games. This project has no connection with Epic
Games.
