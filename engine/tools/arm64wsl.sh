#!/bin/sh
# Build the ARM64 Linux slice on WSL, from a copy of the tree on WSL's own
# filesystem, as ps2wsl.sh builds the PS2's.
#
#   engine/tools/arm64wsl.sh [MAKE'S ARGUMENTS]
#
# run from the Windows tree on WSL. The copy is ARM64_MIRROR, ~/sonic-arm64
# by default, apart from the PS2's. The disc is a link to this tree's orig/,
# or to ARM64_DISC. REGION=us builds the US game in a copy of its own,
# ~/sonic-arm64-us, from disc_usa/, and REGION=eu in ~/sonic-arm64-eu, from
# disc_eu/: a build/ holds one region's files. NATIVE_SYSROOT,
# ~/arm64-sysroot by default, holds ARM64 Linux's libraries
# (engine/arm64/BUILDING.md). ARM64_JOBS, 6 by default, is make's jobs: 16
# at once ran a PC of 24 GB out of memory, which ends WSL
set -e

tree=$(cd "$(dirname "$0")/../.." && pwd)
region=${REGION:-jp}
case $region in
    jp) copy=sonic-arm64 disc=orig ;;
    us) copy=sonic-arm64-us disc=disc_usa ;;
    *) copy=sonic-arm64-$region disc=disc_$region ;;
esac
export REGION="$region"
mirror=${ARM64_MIRROR:-$HOME/$copy}
mkdir -p "$mirror/build"
rsync -a --delete --exclude=/build/ --exclude=/orig --exclude='/disc_*/' --exclude=/tools/ --exclude=/.git/ "$tree/" "$mirror/"
git -C "$tree" ls-files tools | rsync -a --files-from=- "$tree/" "$mirror/"
if [ ! -e "$mirror/orig" ]; then
    ln -s "${ARM64_DISC:-$tree/$disc}" "$mirror/orig"
fi
export NATIVE_HOST=arm64
export NATIVE_SYSROOT="${NATIVE_SYSROOT:-$HOME/arm64-sysroot}"
export QEMU_LD_PREFIX="$NATIVE_SYSROOT"
cd "$mirror"
exec make -j"${ARM64_JOBS:-6}" "${@:-pc}"
