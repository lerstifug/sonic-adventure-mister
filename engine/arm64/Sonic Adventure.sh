#!/bin/bash
# The game from a handheld's Ports menu. This goes in ports/ beside a folder
# sonicadventure/, which holds play, settings.txt and the disc's files under
# disc/. The save and the log go there too. Hold select and start to leave

if [ -d /opt/system/Tools/PortMaster ]; then
  controlfolder=/opt/system/Tools/PortMaster
elif [ -d /opt/tools/PortMaster ]; then
  controlfolder=/opt/tools/PortMaster
elif [ -d "${XDG_DATA_HOME:-$HOME/.local/share}/PortMaster" ]; then
  controlfolder="${XDG_DATA_HOME:-$HOME/.local/share}/PortMaster"
else
  controlfolder=/roms/ports/PortMaster
fi
# PortMaster names the pad's mapping and the games' directory
[ -f "$controlfolder/control.txt" ] && . "$controlfolder/control.txt" && get_controls
cd "$(dirname "$(readlink -f "$0")")/sonicadventure" || exit 1
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
export XDG_DATA_HOME="$PWD/save"
mkdir -p "$XDG_DATA_HOME"
chmod +x play 2>/dev/null
# the renderer's own times, in the log
export SA_GLES_TIMES=1
# the run's pad and the save it began from, to play it again elsewhere
cp "$XDG_DATA_HOME/sonic-adventure/card.bin" tape-card.bin 2>/dev/null
./play --record tape.txt --settings settings.txt > log.txt 2>&1
[ -w /dev/tty0 ] && printf '\033c' > /dev/tty0
exit 0
