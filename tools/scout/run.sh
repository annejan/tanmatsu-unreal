#!/bin/bash
# usage: run.sh map frames
S=/tmp/claude-1000/s/433655144963/scratchpad
export HOME=$S/home XDG_CONFIG_HOME=$S/home/.config SCOUT_GAME=$S/ug SCOUT_FRAMES=$2 SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null
unset WAYLAND_DISPLAY
cd $S/SurrealEngine/build
Xvfb :97 -screen 0 1024x768x24 >/dev/null 2>&1 & X=$!
sleep 1
DISPLAY=:97 timeout -s KILL 150 ${WRAP} ./SurrealScout --url=$1 2>&1
echo "exit $?"
kill $X
