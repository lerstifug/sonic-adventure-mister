# Building the ARM64 Linux port

The game for 64-bit ARM Linux handhelds. The first target is an R36S-type
handheld under PAN4ELEC, an AmberELEC fork: an RK3326 (four Cortex-A35, a
Mali-G31), a 640 by 480 screen, 1 GB of memory, glibc 2.38, SDL2 2.30 and
ARM's own OpenGL ES driver. The work is preliminary: the game's code runs on
it and matches x86-64's. Its **pictures, sound and pads** are written, and
have yet to run on the handheld's own screen.

It is the PC game's native slice ([ENGINE.md](../../ENGINE.md#native-game))
under `NATIVE_HOST=arm64`, cross-compiled on x86-64 Linux or WSL2, from the
Japanese disc or the [US one](#the-us-disc).

## What it needs

- What `make pc` needs, with clang 21.
- ARM64's binutils: `binutils-aarch64-linux-gnu` on Ubuntu.
- **A sysroot**: a directory with the target's `usr/include`,
  `usr/lib/aarch64-linux-gnu` and `usr/lib/gcc/aarch64-linux-gnu`, from
  Ubuntu 20.04 for ARM64 with `libc6-dev` and `libstdc++-9-dev`. Its glibc,
  2.31, bounds what the program asks of a handheld's. The program now asks
  for 2.29. It holds `libsdl2-dev` and `libgles-dev` too: the program links
  SDL2, EGL and GLESv2, which the handheld brings.
- `qemu-user` with binfmt, to run the program on the PC.

Two things a copied sysroot needs:

- `lib` at its root as a link to `usr/lib`.
- **No absolute links.** Ubuntu's `libdl.so` links to `/lib/...`, which on
  the PC is another glibc or nothing. Make each such link relative, or the
  link fails for want of `dlopen`.

## Building

On WSL, from the Windows tree:

```sh
engine/tools/arm64wsl.sh
```

It copies the sources to `~/sonic-arm64`, and links to the disc under this
tree's `orig/`, or `ARM64_DISC`. The copy's `tools/` and `build/` need what
`make pc` fetches and writes there. On Linux:

```sh
NATIVE_HOST=arm64 NATIVE_SYSROOT=$HOME/arm64-sysroot make -j6 pc
```

`ARM64_CPU` is clang's `-mcpu`, `cortex-a35` by default. The game is
`build/engine/native-arm64/play`. Six jobs took 7 GB of memory at most;
sixteen ran a PC of 24 GB out of it, which ends WSL.

## The US disc

US 1.005 (`MK-51000`) builds the US game, with its English voices, text and
menus, from the US sources and the US disc's files. Put the disc's tracks and
a `.gdi` that names them in `disc_usa/`, and on WSL:

```sh
REGION=us engine/tools/arm64wsl.sh
```

It has a copy of its own, `~/sonic-arm64-us`. A new one needs the fetched
tools of `~/sonic-arm64/tools`, or `make` fetches them. The handheld's
`disc/` then takes the files `make` extracted into `disc_usa/`: a `play` of
one region refuses another's disc. Texts start in English, and `SA_LANGUAGE`
names another by number, from 0, Japanese, to 5, Italian.

## Running

```sh
export QEMU_LD_PREFIX=$HOME/arm64-sysroot
build/engine/native-arm64/play DISC 1500 1 0
```

This runs 1500 vsyncs, into Emerald Coast's first act, with no engine open.
A handheld runs the same file, with no `QEMU_LD_PREFIX`. `strip --strip-debug`
takes it from 138 MB to 96. A full `strip` breaks it, as `play` reads its own
symbol table.

`--capture FILE`, ahead of the disc, records each picture's draws. A capture
from the handheld, from QEMU and from the x86-64 build should be the same
bytes, which is the port's best check. They were for 1500 vsyncs of stages 1
and 6 on the handheld, and of stages 1, 2, 4 and 6 under QEMU.

## On a handheld

The handheld's `ports/` takes [`Sonic Adventure.sh`](Sonic%20Adventure.sh)
and a folder `sonicadventure/` with the stripped `play`,
[`settings.txt`](settings.txt) and the disc's extracted files under `disc/`.
Start it from the Ports menu. Holding select and start leaves it. `log.txt`
there ends with the run's figures: the time each picture took on the
processor and on the GPU.

**Start nothing that draws over SSH.** The menu holds the screen then. An
off-screen context of ARM's driver opens the screen's device itself, and
PAN4ELEC's kernel 4.4 crashed in `drm_setversion` as it did. After that,
whatever opens the screen hangs until the handheld restarts. So the raster
draws off the screen under Mesa's driver alone, and `--headless` on a
handheld ends with a reason. A run with neither `--headless` nor `--window`
opens no engine, and is safe.

## The raster

[`engine/gles/raster.cpp`](../gles/raster.cpp) stands behind
`engine/pc/raster.h` in Vulkan's place, over OpenGL ES 3.0:

- **Blends** go in the scene's order, each triangle from the farthest
  (`SA_PC_BLEND_TRIANGLE`), where Vulkan's sorts them per pixel.
- **The near clip** of a batch is the depth's own, as OpenGL ES 3 has no clip
  distances.
- **Fog** and the textures' modes each take a program, 20 in all, made as the
  game starts.

The window and its sound are SDL2's (`window.cpp`), and `SDL3/SDL.h` there
gives `engine/pc/input.cpp` SDL3's names over SDL2.

Under Mesa's software drivers on x86-64, every 8th of 340 pictures of stages
1 and 6 differed from Vulkan's, given the same order of blends, by under 0.03
of 255 on average, and in at most 0.04% of a picture's pixels by more than
16. That order alone changed at most 0.33% of them.

## Speed

On the handheld, a game frame's time over vsyncs 900 to 1500 of a run with
no input. A frame at 30 a second is 33.3 ms, and the renderer, the sound and
the driver need what is left.

| | The game alone | With its draws recorded |
|---|---|---|
| Emerald Coast, act 1 | 5.5 ms | 12.0 ms |
| Sky Deck, act 3 | 10.4 ms | 20.0 ms |

The first run on the screen, on 2026-12-22, was far slower in 3D: about 10
pictures a second by an estimate from its log. The adapter and the scene take
5 to 24 ms of CPU a picture there, measured with a raster that draws nothing.
A 3D picture held 860 to 2650 batches, a draw call each. The raster now draws
batches of one state as one and skips those off the screen
(`Raster::Impl::group`), under half as many draws. Every 8th picture of six
stages differed from the ungrouped ones in at most 0.02% of its pixels, and
of a run through Emerald Coast in at most 0.12%.

With the draws grouped, the second run took, in ms a picture on average:

| | Draw calls | The GPU |
|---|---|---|
| Station Square | 10 to 15 | 7 to 29 |
| Emerald Coast | 10 to 55, at most 587 | 7 to 14 |

The raster has since moved to a thread of its own, so the game goes on while
it draws. The third run's times there showed the worst pictures' cost: it is
the driver's CPU, and each draw takes longer the more a picture holds, 0.04 ms
at 350 draws and 0.44 ms at 2000. A picture of 2082 took 915 ms.

So textures of one size share texture arrays (`Page`), and a blended draw may
take four of them. Of the title's demos and a run through Emerald Coast on a
PC, the worst picture went from 2078 draws to 221, and the average is under
50. The pictures stayed the same but for rounding in the smaller mipmap levels
and one picture of coplanar surfaces, 0.12% of its pixels.

`SA_GLES_TIMES=1`, which the Ports launcher sets, has the raster report each
of its steps every 300 pictures in `log.txt`. One picture in 32 waits for the
GPU's end, as the driver's own timer query reads 0.1 ms for any picture.

## Where ARM64 differs from x86-64

- **char** is unsigned by default. SHC's is signed, so the slice compiles
  with `-fsigned-char`.
- **A store through a 32-bit pointer** comes out too wide where it narrows
  its value: clang 21's ARM64 backend writes 32 bits for a byte, and 64 for a
  static's address, over what follows. `refs.py --arm64` has each load and
  store go by a host pointer.
- **A negative float as an unsigned number** is 0 by ARM64's instruction,
  and wraps by x86-64's code. `refs.py --arm64` keeps x86-64's bits.
- **Denormal operands** read as zero under FPCR's FZ, as on the SH-4 with
  FPSCR.DN set. x86-64's slice keeps their value.
- **A NaN** from an operation has its sign clear, where x86-64's is set.

The runs after that still met pictures of 500 to 700 draws, 45 to 104 ms each.
Sorted triangles took turns between states that differ in little: a corner in
the world or on the screen, a fog, an offset, a blend that adds, and
`BATCH_NEAR`. One program (`MIXED`) now takes those by the corner, and a batch
wholly past the near plane drops `BATCH_NEAR`. On a PC a run through Emerald
Coast went from 411 draws at most to 74, and the title's demos from 221 to 91.
On the handheld, two plays of Emerald Coast went from 659 at most to 135, and
its longest draw step from 64 ms to 15. It keeps 29.8 frames a second.

The launcher tapes each run's pad to `tape.txt`, and keeps the card it began
from as `tape-card.bin`. `play --replay tape.txt --card tape-card.bin
--settings settings.txt` plays that run again, so a picture the log names can
be drawn on a PC.

## The clock

A run over one vsync behind starts its clock over (`SLIP_NS`, `play.c`), where
a PC catches up on as much as 100 ms. Catching up showed as bursts of speed:
frozen 80 ms about once a second, a run still made 600 vsyncs in 10.01 s. It
now takes 10.8 s. A movie still catches up, to stay with its sound.

## What comes next

1. Play the other stages on the handheld. Its screen has shown Station Square,
   Chaos 0 and Emerald Coast. Sky Deck takes the most of the CPU.
2. Try 60 frames a second.
