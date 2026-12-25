#!/bin/sh
# the game on a MiSTer. Pinedra's launcher.sh runs it once the core is loaded
# (launcher.txt). lib/ beside it holds Pinedra's driver and SDL2, and disc/ the
# disc's files. the save goes to save/ and the run's words to log.txt. hold
# select and start to leave
cd "$(dirname "$0")" || exit 1
export LD_LIBRARY_PATH="$PWD/lib"
export XDG_DATA_HOME="$PWD/save"
mkdir -p "$XDG_DATA_HOME"
# the list of the disc's textures, which takes 10 seconds to make
export SA_TEXTURE_INDEX="$XDG_DATA_HOME/textures.txt"
# Pinedra's start animation takes 7 seconds more
export PND_SPLASH="${PND_SPLASH:-0}"
[ -f log.txt ] && mv log.txt log-before.txt
if [ $# -gt 0 ]; then
  exec ./play "$@"
fi
exec ./play --settings settings.txt > log.txt 2>&1
