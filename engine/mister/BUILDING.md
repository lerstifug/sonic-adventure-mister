# Building the 32-bit ARM port for the MiSTer

The game for a MiSTer's ARM side, two Cortex-A9 at 800 MHz with 491 MB for
Linux and glibc 2.31. The work is preliminary: the game draws on the board
through [Pinedra](https://github.com/catallo/pinedra-gpu), a GPU core with a
fixed-function OpenGL driver, at 640 by 480, but at **11 to 19 pictures a
second** where it should give 30. The window and the sound device open and
the game finds a pad. Nobody has played it with one or listened to it yet.

It is the PC game's native slice ([ENGINE.md](../../ENGINE.md#native-game))
under `NATIVE_HOST=arm32`, cross-compiled on x86-64 Linux or WSL2, from the
Japanese disc alone.

## What it needs

- What `make pc` needs, with clang 21.
- **Arm's GNU toolchain** for `arm-none-linux-gnueabihf`, 10.2-2020.11, whose
  glibc is the MiSTer's 2.31. `ARM32_TOOLCHAIN` names its directory, and is
  `~/arm32-toolchain/toolchain` by default.
- **Pinedra's SDK**, 0.5.84, unpacked in `~/pinedra-sdk` or where `PINEDRA_SDK`
  says, for the window, the sound and the pads. Without it the build is
  headless.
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

For a picture, the MiSTer needs from the SDK `lib/libGL.so.1` and
`lib/libSDL2-2.0.so.0` in a `lib/` beside `play`, and `core/Pinedra SDK.rbf`.
An `.mgl` with the core's path as `rbf` and a `setname` loads it:

```sh
echo "load_core /media/fat/sonicadventure/Sonic Adventure.mgl" > /dev/MiSTer_cmd
LD_LIBRARY_PATH=$PWD/lib ./play --window /tmp disc 3000 1 0
```

`--headless` draws to the screen too, with no pads or sound. `PND_STATS=300`
prints Pinedra's times. MiSTer's own screenshot command doesn't see the
picture.

`--capture FILE`, ahead of the disc, records each picture's draws. For 1500
vsyncs of stages 1 and 6 on the MiSTer, and of 1, 2, 4 and 6 under QEMU, a
capture is x86-64's but for one field: the angle of the HUD timer's digits.
The game leaves it unset and draws them unturned, so it holds what the stack
held.

## The raster

`raster.cpp` draws with OpenGL 1.4 alone, from whatever `libGL.so.1` it finds
as it runs. A texel times the corner's color and the fog are OpenGL's own. What
is not:

- **The offset color**, the highlights, is a second texture: a row for each
  tint, from black to its brightest. A batch lit by two lights has two tints,
  in rows side by side. A batch of more tints is drawn a second time.
- **The fog table** goes as linear fog where it is a line, as in each stage
  looked at. Else each corner has a fog coordinate, which Pinedra's driver
  takes its slow way.
- **Blending triangles** are ordered by Pinedra's driver
  (`GL_PND_ordered_translucency`), which costs it much (see Speed). On a PC the
  scene sorts them.

A PC checks it without a MiSTer: linked in the x86-64 game in place of the
Vulkan raster, it draws off the screen through EGL. Over stages 1, 2, 5 and 6
its pictures lie 0.3 to 0.5 of 255 from the Vulkan raster's on average, with
the triangles sorted alike.

`make ARM32_RASTER=none pc` builds with `raster_none.cpp`, which draws nothing.

## Speed

On the MiSTer at its menu, on 2026-12-24, a game frame's CPU time over vsyncs
900 to 1500 of a run with no input. A frame at 30 a second is 33.3 ms.

| | The game alone | With its draws recorded | With the engine, `ARM32_RASTER=none` |
|---|---|---|---|
| Emerald Coast, act 1 | 6 ms | not measured | 23 ms |
| Sky Deck, act 3 | 10 ms | 20 ms | 39 ms |

With Pinedra drawing, a picture's median over the last 120 of a headless run
of 1500 and of 1300 vsyncs, each cut off by a time limit before its end:

| | A picture | The driver's thread | The GPU |
|---|---|---|---|
| Emerald Coast, act 1 | 54 ms | 48 ms | 11 ms |
| Sky Deck, act 3 | 95 ms | 85 ms | 18 ms |

The driver's thread is the limit, not the GPU. In Emerald Coast it orders 2,200
blending triangles a picture in 1,300 parts, and works on each corner of the
unindexed triangles the raster gives it.

The first build took 30 and 48 ms with the engine. FIPR and FTRV then went by
the FPU's doubles (`engine/numeric/fast.c`), each draw compared only the
palettes it reads, and the scene wrote an opaque mesh's corners in place and
turned no normal that nothing read.

All of it runs on one core. The engine's part, 11 and 19 ms, could go on the
other beside the game's. MiSTer's own program is pinned to that core, 1, and
fills it with a polling loop. Pinedra's notes measured that it yields to
threads of a higher priority and then keeps about a tenth. Pinedra's driver
has its thread there too.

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
