# Building the 32-bit ARM port for the MiSTer

The game for a MiSTer's ARM side, two Cortex-A9 at 800 MHz with 491 MB for
Linux and glibc 2.31. It draws at 640 by 480 and up to 30 pictures a second,
on either of two [Pinedra](https://github.com/catallo/pinedra-gpu) cores, and
each has its own program and its own entry in MiSTer's Scripts menu:

| Program | Core | Speed |
|---|---|---|
| `play-vr2` | Pinedra SPEC VR2, which takes the Dreamcast chip's own commands | 30 a second in nearly all that was tried |
| `play` | Pinedra's GPU, by its OpenGL driver | about 26 in Emerald Coast with sound, and half speed in the Mystic Ruins demo |

Both read the same disc and settings and keep the same save.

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

The games are `play` and `play-vr2` in `build/engine/native-arm32/`. **Mind the
memory**: one step on a large generated source (`build/gen/*/content.c`) takes 1.2 GB. Four of those
at once passed 3.4 GB, and a PC short of memory ends WSL, which leaves empty
objects that make takes for finished ones. Two at a time stayed within it.

## Installing and playing

On the SD card:

- `engine/mister/card/` holds what goes to its root: `Scripts/Sonic_Adventure.sh`
  and `sonicadventure/`.
- `sonicadventure/` also needs the stripped `play`, the disc's files in
  `disc/`, and from the SDK `standalone/launcher.sh`, `lib/libGL.so.1` and
  `lib/libSDL2-2.0.so.0` in `lib/`, and `core/Pinedra SDK.rbf` as
  `core/Sonic Adventure.rbf`.
- For SPEC VR2 it also needs the stripped `play-vr2`, and in `vr2/` the core,
  `Pinedra_SPEC_VR2_*.rbf`, from
  [its releases](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2/releases).

"Sonic_Adventure" in the Scripts menu starts `play`, and
"Sonic_Adventure_VR2" starts `play-vr2`. Its name has no space, as
MiSTer runs a script by its unquoted path. MiSTer loads cores but starts
no programs, so the entry starts Pinedra's launcher, which waits for the core
and stays until the MiSTer is switched off. Nothing changes at boot. Holding
select and start for a moment quits to MiSTer's menu.

`settings.txt` holds the size, the rate and the buttons. The memory card is
`save/sonic-adventure/card.bin`, and `log.txt`, or `log-vr2.txt`,
is the last run's log.

The first logo comes 13 seconds after the entry is picked, and 26 the first
time: `run.sh` names a file by `SA_TEXTURE_INDEX`, `save/textures.txt`, where
the first start keeps its list of the disc's textures. About 4 of the 13 go to
checking that the disc is the build's.

## Running by hand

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
- **Triangles are indexed**, with their corners shared, as Pinedra's driver
  works on each corner once. A draw's corners lie side by side, since the driver
  copies all from a draw's first to its last.
- **Blending triangles** are sorted by the scene, from the farthest. A change
  of state costs the driver far more than a triangle, so a triangle then joins
  an earlier group of its state where nothing between them covers a pixel it
  does (`Scene::join`). The picture is the sorted one, in 155 groups in place of
  1,300 in Emerald Coast. Sorting whole draws was 3 ms faster, but in stage
  5 it lost an item's picture in its balloon.
- **A mesh off the screen** is left out, by the ball around it.

A PC checks it without a MiSTer: linked in the x86-64 game in place of the
Vulkan raster, it draws off the screen through EGL. Over stages 1, 2, 5 and 6
its pictures lie 0.2 to 0.4 of 255 from the Vulkan raster's on average, whose
blending is sorted at each pixel. In stage 5, 0.06% of pixels differ by more
than 48, as they do where the Vulkan raster sorts by triangle.

`make ARM32_RASTER=none pc` builds with `raster_none.cpp`, which draws nothing.

## Over Pinedra SPEC VR2

[SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2) is a
core that does a PowerVR2's work: it takes the tile accelerator's parameters,
the chip's registers and its textures. `mister.mk` builds `play-vr2` from
`play`'s objects but for these:

- `core.cpp` reaches the core: its memory, its registers, and the ring where
  it puts what MiSTer reads from the keyboard and the pads.
- `vr2.cpp` is the raster. It places each corner on the screen, joins
  triangles into strips and writes them as the chip's parameters. The core
  sorts what blends for each pixel, fogs by the table and adds the offset
  colors, so none of `raster.cpp`'s ways round OpenGL are needed. The core has
  no fog by corners, which goes into their colors.
- `window.cpp` gives SDL each pad as a virtual one, as Pinedra's SDL2 opens no
  window on this core. Its sound works there.
- `play.c` is built with `SA_HANDHELD`: a second thread, the drawer, builds
  and sends the pictures on the ARM's core 1, a picture behind the game on
  core 0. MiSTer's own program fills core 1, so the drawer goes ahead of it by
  its nice level, and the sound ahead of both.

The code was written from the core's documents. Its repository names no
licence, so nothing of it is here.

The core runs at 100 MHz. Its menu also has 133 MHz, an overclock that was not
tried. Where the player has chosen no clock, the Scripts entry writes
100 MHz to `/media/fat/config/Sonic Adventure VR2.CFG`.

**16:9 is not done**: `Raster::wide` does nothing, and a wide picture shows as
4:3. When MiSTer loads another core, the game ends without a word, since the
memory is that core's then.

With sound, Emerald Coast ran at 30 pictures a second and Sky Deck's third act
at 28. Without it, 51 acts, bosses, towns and minigames each ran for about 20
seconds, and nearly all held 30. The player ran and jumped in 29 of them, and
stood at the start in the rest. Sky Chase runs at 60.

The game keeps its own 59.94 Hz clock, which nothing ties to the screen's
refresh. In some runs a picture now and then stays up for three refreshes and
the next for one, where each should have two.

MiSTer gives a pad its player number at its first button press, so a stick
does nothing before that.

`SA_VR2_TIMES=100` prints a line each 100 pictures: what placing and writing
took, the core's own time, and the textures held, of 16 MB.

## Speed

On the MiSTer at its menu, on 2026-12-24, a game frame's CPU time over vsyncs
900 to 1500 of a run with no input. A frame at 30 a second is 33.3 ms.

| | The game alone | With its draws recorded | With the engine, `ARM32_RASTER=none` |
|---|---|---|---|
| Emerald Coast, act 1 | 6 ms | not measured | 23 ms |
| Sky Deck, act 3 | 10 ms | 20 ms | 39 ms |

With Pinedra drawing, on 2026-12-25, a picture's median over the last 150 of a
headless run of 1500 vsyncs with no input:

| | A picture | The driver's thread | The GPU | Before |
|---|---|---|---|---|
| Emerald Coast, act 1 | 32 ms | 19 ms | 12 ms | 54 ms |
| Sky Deck, act 3 | 51 ms | 25 ms | 17 ms | 95 ms |

"Before" is the raster's first version. It gave the driver unindexed triangles
and had it order the blending ones (`GL_PND_ordered_translucency`), 2,200 in
1,300 parts in Emerald Coast.

The game's thread is the limit now: the game, the scene and the raster's own
work, on one core. The worst pictures took 71 and 93 ms.

The first build took 30 and 48 ms with the engine. FIPR and FTRV then went by
the FPU's doubles (`engine/numeric/fast.c`), each draw compared only the
palettes it reads, and the scene wrote an opaque mesh's corners in place and
turned no normal that nothing read.

All of it runs on one core. The engine's part, 11 and 19 ms, could go on the
other beside the game's. MiSTer's own program is pinned to that core, 1, and
fills it with a polling loop. Pinedra's notes measured that it yields to
threads of a higher priority and then keeps about a tenth. Pinedra's driver
has its thread there too.

### With sound

The sound chip's full emulation took 96% of the core the game runs on, and the
game crawled at an eighth of its speed. So 32-bit ARM takes the PSP's mixer
(`engine/pc/mixer.h`), **without the DSP: no echo or reverb**. It takes 12 to
20% of a core, on core 1. On a PC, 20 seconds of stage 1 are as loud as the
full emulation's.

Emerald Coast with sound and the pad takes 38 ms a picture. The game's thread
keeps core 0 at 95%, and the driver and the sound take 65% of core 1.

### Movies

A picture of the opening, 320 by 448, takes 36 ms at the median, of 148 before
the decoder was fed in pieces. The movie's file is read whole first, which
takes 1.6 seconds for its 42 MB.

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
