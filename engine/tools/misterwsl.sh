#!/bin/sh
# Build the MiSTer's 32-bit ARM slice on WSL, from a copy of the tree on
# WSL's own filesystem, as arm64wsl.sh builds the handhelds'.
#
#   engine/tools/misterwsl.sh [MAKE'S ARGUMENTS]
#
# run from the Windows tree on WSL. The copy is MISTER_MIRROR, ~/sonic-mister
# by default. The disc is a link to this tree's orig/, or to MISTER_DISC.
# REGION=us builds the US game in a copy of its own, ~/sonic-mister-us, from
# disc_usa/, and REGION=eu in ~/sonic-mister-eu, from disc_eu/: a build/ holds
# one region's files.
# ARM32_TOOLCHAIN is Arm's GNU toolchain (engine/mister/BUILDING.md).
# MISTER_JOBS, 6 by default, is make's jobs: 16 at once ran a PC of 24 GB out
# of memory, which ends WSL
set -e

tree=$(cd "$(dirname "$0")/../.." && pwd)
region=${REGION:-jp}
case $region in
    jp) copy=sonic-mister disc=orig ;;
    us) copy=sonic-mister-us disc=disc_usa ;;
    *) copy=sonic-mister-$region disc=disc_$region ;;
esac
export REGION="$region"
mirror=${MISTER_MIRROR:-$HOME/$copy}
mkdir -p "$mirror/build"
rsync -a --delete --exclude=/build/ --exclude=/orig --exclude='/disc_*/' --exclude=/tools/ --exclude=/.git --exclude=/.claude/ "$tree/" "$mirror/"
rsync -a --exclude=__pycache__/ "$tree/tools/" "$mirror/tools/"
if [ ! -e "$mirror/orig" ]; then
    ln -s "${MISTER_DISC:-$tree/$disc}" "$mirror/orig"
fi
export NATIVE_HOST=arm32
export ARM32_TOOLCHAIN="${ARM32_TOOLCHAIN:-$HOME/arm32-toolchain/toolchain}"
cd "$mirror"
exec make -j"${MISTER_JOBS:-6}" "${@:-pc}"
