#!/bin/bash
# Sonic Adventure over Pinedra SPEC VR2, from MiSTer's Scripts menu. MiSTer
# loads cores but starts no programs, so Pinedra's launcher waits for the core
# and starts the game. it stays until the MiSTer is switched off, and nothing
# changes at boot
D=/media/fat/sonicadventure
for f in play-vr2 launcher.sh lib/libSDL2-2.0.so.0 disc/1ST_READ.BIN; do
  [ -e "$D/$f" ] || { echo "Sonic Adventure: no $D/$f"; exit 1; }
done
ls "$D"/vr2/Pinedra_SPEC_VR2*.rbf > /dev/null 2>&1 ||
  { echo "Sonic Adventure: no core in $D/vr2"; exit 1; }
# the core runs at 100 MHz where the player has not chosen otherwise
C="/media/fat/config/Sonic Adventure VR2.CFG"
[ -e "$C" ] || printf '\0\0\0\0\0\0\0\0\014\0\0\0\0\0\0\0' > "$C"
echo "Starting Sonic Adventure..."
"$D/launcher.sh"
sleep 1
echo "load_core $D/Sonic Adventure VR2.mgl" > /dev/MiSTer_cmd
