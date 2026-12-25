#!/bin/bash
# Sonic Adventure from MiSTer's Scripts menu. MiSTer loads cores but starts no
# programs, so Pinedra's launcher waits for the core and starts the game. it
# stays until the MiSTer is switched off, and nothing changes at boot
D=/media/fat/sonicadventure
for f in play launcher.sh lib/libGL.so.1 disc/1ST_READ.BIN; do
  [ -e "$D/$f" ] || { echo "Sonic Adventure: no $D/$f"; exit 1; }
done
echo "Starting Sonic Adventure..."
"$D/launcher.sh"
sleep 1
echo "load_core $D/Sonic Adventure.mgl" > /dev/MiSTer_cmd
