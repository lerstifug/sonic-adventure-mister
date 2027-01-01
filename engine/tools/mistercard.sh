#!/bin/sh
# Build the MiSTer's game and lay out all its SD card takes, in one folder to
# copy to the card's root.
#
#   engine/tools/mistercard.sh [FOLDER]
#
# on Linux or WSL. FOLDER is build/mister-card/REGION by default, or the card
# itself, where settings.txt and the saves stay as they are. REGION, the disc
# and the toolchain are misterwsl.sh's, which builds the game, and PINEDRA_SDK
# is Pinedra's SDK. The core is the one Pinedra Collection has on the card. For
# a card without it, VR2_CORE names one to put beside the game, as its releases
# do: Pinedra_SPEC_VR2_DATE.rbf. Neither the SDK nor the core is downloaded
# (engine/mister/BUILDING.md)
set -e

tools=$(cd "$(dirname "$0")" && pwd)
tree=$(cd "$tools/../.." && pwd)
region=${REGION:-jp}
case $region in
    jp) copy=sonic-mister ;;
    *) copy=sonic-mister-$region ;;
esac
export REGION="$region"
export MISTER_MIRROR="${MISTER_MIRROR:-$HOME/$copy}"
export ARM32_TOOLCHAIN="${ARM32_TOOLCHAIN:-$HOME/arm32-toolchain/toolchain}"
export PINEDRA_SDK="${PINEDRA_SDK:-$HOME/pinedra-sdk}"
strip=$ARM32_TOOLCHAIN/bin/arm-none-linux-gnueabihf-strip
core=$VR2_CORE
out=${1:-$tree/build/mister-card/$region}

# Name all that is missing before the build, which takes long
lacks=
need() {
    [ -f "$1" ] || { echo "mistercard: no $1: $2" >&2; lacks=1; }
}
if [ -n "$core" ]; then
    need "$core" "the core, from Pinedra SPEC VR2's releases"
    case ${core##*/} in
        Pinedra_SPEC_VR2*.rbf) ;;
        *) echo "mistercard: ${core##*/} is not named Pinedra_SPEC_VR2_DATE.rbf" >&2; lacks=1 ;;
    esac
fi
need "$strip" "Arm's GNU toolchain, or where ARM32_TOOLCHAIN says"
need "$PINEDRA_SDK/lib/libSDL2-2.0.so.0" "Pinedra's SDK, or where PINEDRA_SDK says"
need "$PINEDRA_SDK/standalone/launcher.sh" "Pinedra's SDK, or where PINEDRA_SDK says"
command -v rsync > /dev/null || { echo "mistercard: no rsync" >&2; lacks=1; }
[ -z "$lacks" ] || exit 1

"$tools/misterwsl.sh"

mkdir -p "$out"
out=$(cd "$out" && pwd)
game=$out/games/sonicadventure
mkdir -p "$out/Scripts" "$game/disc" "$game/lib"
card=$tree/engine/mister/card
cp "$card/Scripts/Sonic_Adventure_VR2.sh" "$out/Scripts/"
for f in "$card"/games/sonicadventure/*; do
    # the player's own settings stay
    [ "${f##*/}" = settings.txt ] && [ -e "$game/settings.txt" ] || cp "$f" "$game/"
done
cp "$PINEDRA_SDK/standalone/launcher.sh" "$game/"
cp "$PINEDRA_SDK/lib/libSDL2-2.0.so.0" "$game/lib/"
if [ -n "$core" ]; then
    mkdir -p "$game/vr2"
    cp "$core" "$game/vr2/"
fi
# play finds statics by its symbol table, so only the debugger's part goes
"$strip" --strip-debug -o "$game/play-vr2" "$MISTER_MIRROR/build/engine/native-arm32/play"

# The whole disc's files from its .gdi, as make extracts only those it reads
# and orig/ can hold files of no disc. One of the right size stays, so a second
# run is short, and one cut off is taken again. With no .gdi, orig/ is the disc
cd "$MISTER_MIRROR"
set -- orig/*.[Gg][Dd][Ii]
if [ $# -gt 1 ]; then
    echo "mistercard: the disc's folder has $# .gdi files, and one is taken" >&2
    exit 1
elif [ -f "$1" ]; then
    make -s build/gdi
    listed=$(build/gdi list "$1")
    lacking=$(echo "$listed" | while read -r size f; do
        [ "$(stat -c %s "$game/disc/$f" 2> /dev/null)" = "$size" ] && continue
        rm -f "$game/disc/$f"
        echo "$f"
    done)
    # the disc's names hold no spaces
    [ -z "$lacking" ] || build/gdi extract "$1" "$game/disc" $lacking
else
    rsync -rtL --exclude='.*' orig/ "$game/disc/"
fi
chmod +x "$out/Scripts/Sonic_Adventure_VR2.sh" "$game/launcher.sh" "$game/run-vr2.sh" "$game/play-vr2"

# What the Scripts entry looks for
for f in play-vr2 launcher.sh lib/libSDL2-2.0.so.0 disc/1ST_READ.BIN; do
    [ -s "$game/$f" ] || { echo "mistercard: $game/$f did not come out" >&2; exit 1; }
done
echo "The card's files are in $out: $(du -sh "$out" | cut -f1)"
echo "Copy what is in it to the SD card's root, and pick Sonic_Adventure_VR2 in MiSTer's Scripts menu"
