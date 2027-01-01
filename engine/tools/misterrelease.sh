#!/bin/sh
# Make the MiSTer's release from the cards mistercard.sh built: one folder to
# zip, for the discs of both regions.
#
#   engine/tools/misterrelease.sh VERSION [REGION...]
#
# on Linux or WSL, for jp and us by default. It holds the scripts, setup-vr2 and a
# patch for each region, and nothing of the disc's, of Pinedra's or of the
# game whole: setup-vr2 makes that on the MiSTer from the player's disc
# (engine/mister/release/patch.h). Each patch is tried here, as the MiSTer will.
# MISTER_CARDS names the cards' folder, and MISTER_WORK where to work
set -e

tools=$(cd "$(dirname "$0")" && pwd)
tree=$(cd "$tools/../.." && pwd)
version=${1:?usage: misterrelease.sh VERSION [REGION...]}
shift
[ $# -gt 0 ] || set -- jp us
toolchain=${ARM32_TOOLCHAIN:-$HOME/arm32-toolchain/toolchain}
cards=${MISTER_CARDS:-$tree/build/mister-card}
work=${MISTER_WORK:-$tree/build/mister-release}
name=sonic-adventure-mister-$version
out=$work/$name
game=$out/games/sonicadventure
src=$tree/engine/mister/release
flags="-std=gnu17 -O2 -Wall -Wextra -Werror -D_GNU_SOURCE -I$src -I$tree/tools/gdi -I$tree/tools/prskit"
setup="-Wl,--wrap=fdopen $src/setup.c $tree/tools/gdi/gdi.c $tree/tools/prskit/prskit.c"

rm -rf "$out"
mkdir -p "$out/Scripts" "$game/disc" "$game/patch"
cp "$tree/engine/mister/card/Scripts/"*.sh "$out/Scripts/"
cp "$tree/engine/mister/card/games/sonicadventure/"* "$game/"
${CC:-cc} $flags -fopenmp -o "$work/mkpatch" "$src/mkpatch.c" "$tree/tools/prskit/prskit.c"
${CC:-cc} $flags -o "$work/setup" $setup
"$toolchain/bin/arm-none-linux-gnueabihf-gcc" $flags -mcpu=cortex-a9 -static -s -o "$game/setup-vr2" $setup
cp "$src/READ-ME-FIRST.txt" "$out/"
echo "Put your disc here: the .gdi or .cue with its tracks, or its files." > "$game/disc/PUT-YOUR-DISC-HERE.txt"

patch() {
    region=$1
    card=$cards/$region/games/sonicadventure
    label=$(awk -v r="$region" '$1 == r { print $3, $4 }' "$tree/config/regions.txt")
    [ -f "$card/play-vr2" ] || { echo "misterrelease: no $card/play-vr2: REGION=$region engine/tools/mistercard.sh makes it" >&2; exit 1; }
    "$work/mkpatch" "$card/disc" "$card/play-vr2" "$label" "$game/patch/$region.patch"
    try=$work/try-$region
    rm -rf "$try"
    mkdir -p "$try/patch"
    ln -s "$card/disc" "$try/disc"
    ln "$game/patch/$region.patch" "$try/patch/"
    "$work/setup" "$try"
    cmp "$try/play-vr2" "$card/play-vr2"
    rm -rf "$try"
}
pids=
for region; do
    patch "$region" &
    pids="$pids $!"
done
for pid in $pids; do
    wait "$pid"
done

# What was built here names no folder of this PC
if grep -rlF "$HOME" "$out"; then
    echo "misterrelease: these hold $HOME" >&2
    exit 1
fi
chmod +x "$out/Scripts/"*.sh "$game/"*.sh "$game/setup-vr2"
{
    cat "$tree/tools/LICENSE"
    printf '\nsetup-vr2 holds gdi and prskit:\n\n'
    cat "$tree/tools/gdi/LICENSE"
} > "$game/LICENSE.txt"
(cd "$out" && rm -f "$work/$name.zip" && python3 -m zipfile -c "$work/$name.zip" READ-ME-FIRST.txt Scripts games)
echo "The release is $work/$name.zip: $(du -h "$work/$name.zip" | cut -f1)"
