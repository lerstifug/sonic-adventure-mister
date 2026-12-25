#!/bin/sh
# the game over Pinedra SPEC VR2, the core that is a PowerVR2, where run.sh's is
# over Pinedra's OpenGL. both read the same settings and disc and keep the same
# save. the run's words go to log-vr2.txt. hold select and start to leave
cd "$(dirname "$0")" || exit 1
export LD_LIBRARY_PATH="$PWD/lib"
export XDG_DATA_HOME="$PWD/save"
mkdir -p "$XDG_DATA_HOME"
export SA_TEXTURE_INDEX="$XDG_DATA_HOME/textures.txt"
[ -f log-vr2.txt ] && mv log-vr2.txt log-vr2-before.txt
if [ $# -gt 0 ]; then
  exec ./play-vr2 "$@"
fi
exec ./play-vr2 --settings settings.txt > log-vr2.txt 2>&1
