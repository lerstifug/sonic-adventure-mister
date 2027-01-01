#!/bin/sh
# the game over Pinedra SPEC VR2, the core that is a PowerVR2. Pinedra's
# launcher.sh runs it once the core is loaded (launcher.txt). lib/ beside it
# holds Pinedra's SDL2, and disc/ the disc's files. the save goes to save/ and
# the run's words to log-vr2.txt. hold select and start to leave
cd "$(dirname "$0")" || exit 1
export LD_LIBRARY_PATH="$PWD/lib"
export XDG_DATA_HOME="$PWD/save"
mkdir -p "$XDG_DATA_HOME"
# the list of the disc's textures, which takes 10 seconds to make
export SA_TEXTURE_INDEX="$XDG_DATA_HOME/textures.txt"
[ -f log-vr2.txt ] && mv log-vr2.txt log-vr2-before.txt
if [ $# -gt 0 ]; then
  exec ./play-vr2 "$@"
fi
exec ./play-vr2 --settings settings.txt > log-vr2.txt 2>&1
