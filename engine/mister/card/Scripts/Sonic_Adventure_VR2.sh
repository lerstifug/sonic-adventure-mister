#!/bin/bash
# Sonic Adventure over Pinedra SPEC VR2, from MiSTer's Scripts menu. MiSTer
# loads cores but starts no programs, so start-vr2.sh waits for the core and
# starts the game. it stays until the MiSTer is switched off, and nothing
# changes at boot
D=/media/fat/games/sonicadventure
P=/media/fat/pinedra
no() {
  echo
  echo "Sonic Adventure: $1"
  [ -z "$2" ] || echo "$2"
  exit 1
}
for f in start-vr2.sh run-vr2.sh settings.txt; do
  [ -e "$D/$f" ] || no "no $D/$f" "Copy the whole download to the SD card."
done
# the picture, the sound and the pads go through Pinedra's SDL2, and the core is
# its too. the Collection brings the core with one of its SPEC VR2 games. a core
# of the game's own may be in vr2/
[ -e "$P/lib/libSDL2-2.0.so.0" ] ||
  no "Pinedra Collection is not installed." "It has to be, before this game can run."
if [ -e "$P/vr2core/Pinedra SPEC VR2.rbf" ]; then
  M="Sonic Adventure VR2.mgl"
elif ls "$D"/vr2/Pinedra_SPEC_VR2*.rbf > /dev/null 2>&1; then
  M=own-core.mgl
else
  no "no Pinedra SPEC VR2 core." \
    "Install a game that uses it in Pinedra Collection, such as Crazy Taxi."
fi
# a release makes the game from the player's disc, the first time. what is
# built at home comes whole, with no setup-vr2
if [ -e "$D/setup-vr2" ]; then
  "$D/setup-vr2" "$D" || exit 1
fi
[ -e "$D/play-vr2" ] || no "no $D/play-vr2"
[ -e "$D/disc/1ST_READ.BIN" ] || no "no disc files in $D/disc"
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
# a card from before start-vr2.sh has Pinedra's launcher, which with no list
# starts nothing
rm -f "$D/launcher.txt"
echo "Starting Sonic Adventure..."
setsid "$D/start-vr2.sh" > /dev/null 2>&1 < /dev/null &
sleep 1
echo "load_core $D/$M" > /dev/MiSTer_cmd
