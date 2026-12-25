# Building the 32-bit ARM port for the MiSTer

The game for a MiSTer's ARM side, two Cortex-A9 at 800 MHz with 491 MB for
Linux and glibc 2.31. The work is preliminary: the game's code runs on the
board and its draws match x86-64's, but **it has no picture, sound or pads
yet**. The raster here, `raster_none.cpp`, draws nothing, so that a run times
all but the graphics. The picture is to come from
[Pinedra](https://github.com/catallo/pinedra-gpu), a GPU core with a
fixed-function OpenGL driver, at 640 by 480 and 30 pictures a second.

It is the PC game's native slice ([ENGINE.md](../../ENGINE.md#native-game))
under `NATIVE_HOST=arm32`, cross-compiled on x86-64 Linux or WSL2, from the
Japanese disc alone.

## What it needs

- What `make pc` needs, with clang 21.
- **Arm's GNU toolchain** for `arm-none-linux-gnueabihf`, 10.2-2020.11, whose
  glibc is the MiSTer's 2.31. `ARM32_TOOLCHAIN` names its directory, and is
  `~/arm32-toolchain/toolchain` by default.
- `qemu-user` with binfmt, to run the program on the PC.

## Building

On WSL, from the Windows tree:

```sh
engine/tools/misterwsl.sh
```

It copies the sources to `~/sonic-mister`, and links to the disc under this
tree's `orig/`, or `MISTER_DISC`. On Linux:

```sh
NATIVE_HOST=arm32 make -j4 pc
```

The game is `build/engine/native-arm32/play`. **Mind the memory**: one step on
a large generated source (`build/gen/*/content.c`) takes 1.2 GB. Four of those
at once passed 3.4 GB, and a PC short of memory ends WSL, which leaves empty
objects that make takes for finished ones. Two at a time stayed within it.

## Running

```sh
export QEMU_LD_PREFIX=$HOME/arm32-toolchain/toolchain/arm-none-linux-gnueabihf/libc
build/engine/native-arm32/play DISC 1500 1 0
```

This runs 1500 vsyncs, into Emerald Coast's first act. The MiSTer runs the
same file, with no `QEMU_LD_PREFIX`. `strip --strip-debug` takes it to 93 MB.
A full `strip` breaks it, as `play` reads its own symbol table.

`--capture FILE`, ahead of the disc, records each picture's draws. For 1500
vsyncs of stages 1 and 6 on the MiSTer, and of 1, 2, 4 and 6 under QEMU, a
capture is x86-64's but for one field: the angle of the HUD timer's digits.
The game leaves it unset and draws them unturned, so it holds what the stack
held.

## Speed

On the MiSTer at its menu, on 2026-12-24, a game frame's CPU time over vsyncs
900 to 1500 of a run with no input. A frame at 30 a second is 33.3 ms.

| | The game alone | With its draws recorded | With the engine, drawing nothing |
|---|---|---|---|
| Emerald Coast, act 1 | 6 ms | not measured | 23 ms |
| Sky Deck, act 3 | 10 ms | 20 ms | 39 ms |

The first build took 30 and 48 ms with the engine. FIPR and FTRV then went by
the FPU's doubles (`engine/numeric/fast.c`), each draw compared only the
palettes it reads, and the scene wrote an opaque mesh's corners in place and
turned no normal that nothing read.

All of it runs on one core. The engine's part, 11 and 19 ms, could go on the
other beside the game's. MiSTer's own program is pinned to that core, 1, and
fills it with a polling loop. Pinedra's notes measured that it yields to
threads of a higher priority and then keeps about a tenth. Pinedra's driver
wants a thread there too, at some 10 us a draw, and Sky Deck gives 546 draws
a picture. So Sky Deck needs the recording and the scene cheaper as well.

## Where 32-bit ARM differs from x86-64

- **Addresses.** Pointers are the console's 4 bytes. Its memory is mapped
  where the SH-4 has it, but the store queues (0xe0000000) and the registers
  (0xff000000) lie in the kernel's gigabyte, so `marks.py --mapped` sends
  those to arrays.
- **Rounding.** The slice rounds toward zero. clang ignores `-frounding-math`
  on 32-bit ARM and folds constants to the nearest, unless given
  `-Xclang -fexperimental-strict-floating-point`.
- **Fused sums.** The Cortex-A9 has none, so `refs.py --arm32` takes them in
  doubles, which gives the same bits when rounding toward zero.
- **Shift counts** past 31, and a **negative float as an unsigned number**,
  come out otherwise. `refs.py --arm32` keeps x86-64's bits.
- **NEON** rounds to the nearest whatever the mode, so the build uses VFPv3
  alone.
- **Files.** A 32-bit glibc lists no directory with 64-bit entry numbers, as
  ext4's are, without `-D_FILE_OFFSET_BITS=64`.
