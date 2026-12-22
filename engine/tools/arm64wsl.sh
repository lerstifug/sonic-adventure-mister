#!/bin/sh
# Build the ARM64 Linux slice on WSL, from a copy of the tree on WSL's own
# filesystem, as ps2wsl.sh builds the PS2's.
#
#   engine/tools/arm64wsl.sh [MAKE'S ARGUMENTS]
#
# run from the Windows tree on WSL. The copy is ARM64_MIRROR, ~/sonic-arm64
# by default, apart from the PS2's. The disc is a link to this tree's orig/,
# or to ARM64_DISC. NATIVE_SYSROOT, ~/arm64-sysroot by default, holds ARM64
# Linux's libraries (engine/arm64/BUILDING.md). ARM64_JOBS, 6 by default, is
# make's jobs: 16 at once ran a PC of 24 GB out of memory, which ends WSL
set -e

tree=$(cd "$(dirname "$0")/../.." && pwd)
mirror=${ARM64_MIRROR:-$HOME/sonic-arm64}
mkdir -p "$mirror/build"
rsync -a --delete --exclude=/build/ --exclude=/orig --exclude=/tools/ --exclude=/.git/ "$tree/" "$mirror/"
git -C "$tree" ls-files tools | rsync -a --files-from=- "$tree/" "$mirror/"
if [ ! -e "$mirror/orig" ]; then
    ln -s "${ARM64_DISC:-$tree/orig}" "$mirror/orig"
fi
export NATIVE_HOST=arm64
export NATIVE_SYSROOT="${NATIVE_SYSROOT:-$HOME/arm64-sysroot}"
export QEMU_LD_PREFIX="$NATIVE_SYSROOT"
cd "$mirror"
exec make -j"${ARM64_JOBS:-6}" "${@:-pc}"
