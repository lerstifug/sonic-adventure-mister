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
# MiSTer's menu has the game's aspect, resolution and frame rate from core
# 0.3.0 on, in byte 3's bits 1, 2 and 4. they start as settings.txt has them,
# once: bit 3 says the menu holds them (engine/mister/menu.cpp)
b=$(od -An -tu1 -j3 -N1 "$C" | tr -d ' ')
if [ $((${b:-0} & 8)) -eq 0 ]; then
  b=$(awk -v b=8 '$1 == "aspect" { w = $2 == "16:9" }
    $1 == "resolution" { l = $2 > 1 } $1 == "fps" { f = $2 == 60 }
    END { print b + 2 * w + 4 * l + 16 * f }' \
    "$D/settings.txt")
  printf "\\$(printf %03o "$b")" | dd of="$C" bs=1 seek=3 conv=notrunc 2> /dev/null
fi
echo "Starting Sonic Adventure..."
"$D/launcher.sh"
sleep 1
echo "load_core $D/$M" > /dev/MiSTer_cmd
