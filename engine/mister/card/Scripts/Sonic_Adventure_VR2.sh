#!/bin/bash
# Sonic Adventure over Pinedra SPEC VR2, from MiSTer's Scripts menu. MiSTer
# loads cores but starts no programs, so Pinedra's launcher waits for the core
# and starts the game. it stays until the MiSTer is switched off, and nothing
# changes at boot
D=/media/fat/games/sonicadventure
for f in play-vr2 launcher.sh lib/libSDL2-2.0.so.0 disc/1ST_READ.BIN; do
  [ -e "$D/$f" ] || { echo "Sonic Adventure: no $D/$f"; exit 1; }
done
# the core is Pinedra Collection's, which has it once one of its SPEC VR2 games
# is installed, or else one of the game's own in vr2/
if [ -e "/media/fat/pinedra/vr2core/Pinedra SPEC VR2.rbf" ]; then
  M="Sonic Adventure VR2.mgl"
elif ls "$D"/vr2/Pinedra_SPEC_VR2*.rbf > /dev/null 2>&1; then
  M=own-core.mgl
else
  echo "Sonic Adventure: no Pinedra SPEC VR2 core. Install one of its games in"
  echo "Pinedra Collection, such as Crazy Taxi, or put the core in $D/vr2"
  exit 1
fi
# the core runs at 100 MHz where the player has not chosen otherwise
C="/media/fat/config/Sonic Adventure VR2.CFG"
[ -e "$C" ] || printf '\0\0\0\0\0\0\0\0\014\0\0\0\0\0\0\0' > "$C"
echo "Starting Sonic Adventure..."
"$D/launcher.sh"
sleep 1
echo "load_core $D/$M" > /dev/MiSTer_cmd
