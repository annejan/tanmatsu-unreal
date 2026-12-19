# Unreal for Tanmatsu

Unreal (Epic MegaGames, 1998) and Unreal Tournament (1999) on
[SurrealEngine](https://github.com/dpjudas/SurrealEngine), for the
[Tanmatsu](https://tanmatsu.cloud) badge (ESP32-P4, no GPU). SurrealEngine is
a reimplementation of Unreal Engine 1. This port adds a software renderer.

You can play the game, with sound, music, saving and loading. The game runs
at 400x240. On the badge, a player and scripted runs went through parts of
the campaign: from the start through NyLeve, and from Terraniux to
DasaCellars, without a crash. On a PC build of the same code, a scripted run
goes through all 39 levels, from Vortex2 to the end.

| | Frames a second on the badge |
|---|---|
| Castle flyby (the intro) | about 20 |
| Most levels | 12 to 30 |
| Large outdoor levels (Bluff, TerraLift) | 5 to 9 |

`NOTES.md` has each step of the port, with what it gained, and what did not
help.

## Game data

This repository and the app do not include game data. You need your own copy
of the game. The tested edition is Unreal Gold 226b from Steam.

Copy these folders of the game to the folder `/unreal` on the SD card:

```
unreal/
  Maps/
  Music/
  Sounds/
  System/
  Textures/
```

Unreal Tournament (the Steam GOTY edition, version 436) runs from the folder
`/ut`, with the same five folders in it. It is new in 0.2.0 and less tested
than Unreal. Practice matches with bots work, and the tournament starts, goes
on to the next match after a win, and saves its progress. Only the deathmatch
ladder was tried, with scripts. A match with five bots runs at about 8 to 13
frames a second, a match against one bot at 14 to 17. With both games on the
card, the app asks which one to start.

Without game files the app shows where the files go, and a key takes you back to
the launcher. Each game keeps its settings and saved games in its own
folder. The log is in `/unreal` (`log.txt`).

## Controls

The game's own keys, which you can change in the menu (Options, Customize
Controls). The badge has F1 to F6 only: hold Fn for F7 to F12, and Fn with
the arrow keys for Page Up, Page Down, Home and End. The three space bars
are all Space. A USB keyboard and a USB mouse also work. The power button
leaves the game.

## Install

From the badge's app repository, once it has the app (pull request
[#324](https://github.com/Nicolai-Electronics/app-repository/pull/324)):
Unreal is in the Games category. It installs to the SD card. The release
binaries are on the
[releases page](https://github.com/annejan/tanmatsu-unreal/releases).

Or build it yourself. You need ESP-IDF v6.0.2.

```
git clone --recurse-submodules https://github.com/annejan/tanmatsu-unreal
cd tanmatsu-unreal
make badgelink
make build   DEVICE=tanmatsu RELEASE=1
make install DEVICE=tanmatsu RELEASE=1
make run     DEVICE=tanmatsu
```

The app goes on the badge over BadgeLink. Do not flash it over a serial port.
It needs 43 free pages of 64 KB in AppFS. Without `RELEASE=1` you get the
debug build, which also writes more to its log.

The optional file `/unreal/run.txt` is for tests without hands: with a map
name on line 1 and seconds on line 2, the app flies through that map,
measures the speed and goes back to the launcher (`main/main.c` has the
other forms).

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
