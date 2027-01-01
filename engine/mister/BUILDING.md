# Building the 32-bit ARM port for the MiSTer

The game for a MiSTer's ARM side, two Cortex-A9 at 800 MHz with 491 MB for
Linux and glibc 2.31. It draws at 640 by 480 and up to 30 pictures a second on
[Pinedra SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2),
a core that takes the Dreamcast chip's own commands.

It is the PC game's native slice ([ENGINE.md](../../ENGINE.md#native-game))
under `NATIVE_HOST=arm32`, cross-compiled on x86-64 Linux or WSL2, from the
Japanese disc or the [US one](#the-us-disc).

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

The game is `play` in `build/engine/native-arm32/`. **Mind the
memory**: one step on a large generated source (`build/gen/*/content.c`) takes 1.2 GB. Four of those
at once passed 3.4 GB, and a PC short of memory ends WSL, which leaves empty
objects that make takes for finished ones. Two at a time stayed within it.

## The US disc

US 1.005 (`MK-51000`) builds the US game, with its English voices, text and
menus, from the US sources and the US disc's files. Put the disc's tracks and
a `.gdi` that names them in `disc_usa/`, and on WSL:

```sh
REGION=us engine/tools/misterwsl.sh
```

It has a copy of its own, `~/sonic-mister-us`. The card's `disc/` takes the same
disc's files: a `play` of one region refuses another's disc. Texts start in
English, and `SA_LANGUAGE` names another by number, from 0, Japanese, to 5,
Italian.

The US game keeps its progress in a file of its own on the memory card,
`SONICADV_INT`, and leaves the Japanese game's `SONICADV_SYS` as it is. So
one `card.bin` serves both, and neither shows the other's progress. Delete
`save/textures.txt` when the disc changes: it lists the old one's textures,
and the next start makes it again.

## Installing and playing

This builds the game and lays out all the SD card takes:

```sh
engine/tools/mistercard.sh             # Japanese
REGION=us engine/tools/mistercard.sh   # US
```

Copy what is in `build/mister-card/jp/`, or `us/`, to the card's root. It is
1.2 GB, most of it the disc's files. An argument names another folder. To
update a card, leave out `settings.txt`, or name the card itself as the folder:
the script keeps the settings there. It never touches `save/`.

The folder holds:

- `Scripts/Sonic_Adventure_VR2.sh` and `games/sonicadventure/`, from
  `engine/mister/card/`.
- In `games/sonicadventure/`, the stripped `play`, named `play-vr2`, and every file
  of the disc in `disc/`, from its `.gdi`.

**The card needs Pinedra Collection installed.** `run-vr2.sh` takes SDL2 from its
`pinedra/lib/`, and nothing of Pinedra's is copied. The game is built on the SDK's
0.5.84 and was tried on the Collection's 20261231b, whose driver is 0.5.87.

The core is the Collection's too, `pinedra/vr2core/Pinedra SPEC VR2.rbf`, which
the Collection installs with the first of its games that runs on it, such as
Crazy Taxi, and updates. For a card without it, unpack
`Pinedra_SPEC_VR2_DATE.rbf` from
[the core's releases](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2/releases)
and give `mistercard.sh` its path as `VR2_CORE`. It goes to
`games/sonicadventure/vr2/`, and the Scripts entry takes it where the
Collection's is not there. The game was tried on 20261224 (core 0.2.3) and
20261228 (0.3.0), with the same pictures and speed. Take the later one, as it
mends a stop in the middle of a picture that the earlier ones can have.

"Sonic_Adventure_VR2" in the Scripts menu starts it. Its name has no space, as
MiSTer runs a script by its unquoted path. MiSTer loads cores but starts
no programs, so the entry starts `start-vr2.sh`, which waits for the core
and stays until the MiSTer is switched off. Nothing changes at boot. Holding
select and start for a moment quits to MiSTer's menu.

From core 0.3.0 on, MiSTer's menu also has the game's aspect, its resolution, its
frame rate and a line that quits (`menu.cpp`). The game writes the menu's whole text, the
core's own lines with it, as the core keeps one text. MiSTer's "Save settings"
keeps the choices in `/media/fat/config/Sonic Adventure VR2.CFG`, bits 25, 26
and 28.
The first start from the Scripts menu puts `settings.txt`'s there, and sets bit 27
to say so. From then on the menu's choices go before the file's.

`settings.txt` holds the size and the buttons, and the aspect, the resolution and
the rate for a core without the menu's lines. The memory card is
`save/sonic-adventure/card.bin`, and `log-vr2.txt` is the last run's log.

The first logo comes 13 seconds after the entry is picked, and 26 the first
time: `run-vr2.sh` names a file by `SA_TEXTURE_INDEX`, `save/textures.txt`, where
the first start keeps its list of the disc's textures. About 4 of the 13 go to
checking that the disc is the build's.

## Releases

```sh
engine/tools/misterrelease.sh v0.1.0
```

makes `build/mister-release/sonic-adventure-mister-v0.1.0.zip` from the cards
`mistercard.sh` built for `jp` and `us`. `play` holds 74 MB of the discs' own models,
motions and stages, so a release has no `play`. It has a patch for each disc and
`setup-vr2`, which makes `play-vr2` from the patch and the player's disc, byte for byte
the one built here. The sources are in `engine/mister/release/`.

- `mkpatch.c` finds which parts of `play` lie in the disc's files, with PRS undone.
  What is left, 21 MB, is the compiled code, its symbols and the addresses the
  build set.
- `setup.c` unpacks `disc/` from a `.gdi`, or Redump's `.bin` tracks, where its files
  are not there yet. `1ST_READ.BIN` says which patch is the disc's. Every file copied
  from is checked by its SHA-256, and so is the game that comes out. That takes 76
  seconds on the MiSTer, and unpacking a disc's tracks first some 8 minutes more.
  Then `play-vr2.made` tells later starts that it was done.
- `patch.h` has the patch's layout.

The script makes each game from its patch before it packs them, and stops if one
differs or if anything names the builder's home folder. `tests/test_mister_release.py`
tries both programs on a made-up disc.

## Running by hand

```sh
export QEMU_LD_PREFIX=$HOME/arm32-toolchain/toolchain/arm-none-linux-gnueabihf/libc
build/engine/native-arm32/play DISC 1500 1 0
```

This runs 1500 vsyncs, into Emerald Coast's first act. The MiSTer runs the
same file, with no `QEMU_LD_PREFIX`. `strip --strip-debug` takes it to 93 MB.
A full `strip` breaks it, as `play` reads its own symbol table.

For a picture, the MiSTer needs Pinedra Collection's SDL2 and the core loaded, by an `.mgl` with its path as `rbf` and a
`setname`:

```sh
echo "load_core /media/fat/games/sonicadventure/Sonic Adventure VR2.mgl" > /dev/MiSTer_cmd
LD_LIBRARY_PATH=/media/fat/pinedra/lib ./play --window 1 disc 3000 1 0
```

`--headless` draws to the screen too, with no pads or sound. MiSTer's own
screenshot command doesn't see the picture.

`--capture FILE`, ahead of the disc, records each picture's draws. For 1500
vsyncs of stages 1 and 6 on the MiSTer, and of 1, 2, 4 and 6 under QEMU, a
capture is x86-64's but for one field: the angle of the HUD timer's digits.
The game leaves it unset and draws them unturned, so it holds what the stack
held.

## Drawing on Pinedra SPEC VR2

The core does a PowerVR2's work: it takes the tile accelerator's parameters,
the chip's registers and its textures. `SA_VR2` marks what is its own in the
sources all builds share.

- `core.cpp` reaches the core: its memory, its registers, and the ring where
  it puts what MiSTer reads from the keyboard and the pads.
- `vr2.cpp` is the raster. It places each corner on the screen, joins
  triangles into strips and writes them as the chip's parameters. The core
  sorts what blends for each pixel, fogs by the table and adds the offset
  colors. It has no fog by corners, which goes into their colors.
- The scene (`engine/pc/scene.cpp`) gives triangles indexed, with their corners
  shared, and leaves out a mesh off the screen, by the ball around it.
- `window.cpp` gives SDL each pad as a virtual one, as Pinedra's SDL2 opens no
  window on this core. Its sound works there.
- `play.c` has a second thread, as on the handhelds: the drawer builds and
  sends the pictures on the ARM's core 1, a picture behind the game on
  core 0. MiSTer's own program fills core 1, so the drawer goes ahead of it by
  its nice level, and the sound ahead of both.

The code was written from the core's documents, and holds none of its
repository's, which is under the GPL 3 and, for what ports take in, the LGPL 3.

The core runs at 100 MHz. Its menu also has 133 MHz, an overclock that was not
tried. Where the player has chosen no clock, the Scripts entry writes
100 MHz to `/media/fat/config/Sonic Adventure VR2.CFG`.

**16:9** is drawn 854 pixels wide, or 960 at `resolution 2`, and 4:3 is 640 or
720. The core tells MiSTer each picture's size, and its scaler keeps the pixels
square, so a 4:3 picture gets bars and a 16:9 one fills a wide screen. The
analog output squeezes every width into its 640. The title and the menus keep
their 4:3 art, with bars drawn by `engine/sa1/records.c`.

The core draws Sky Deck's third act in 16 ms at 640x480, 21 at 854x480 and 25 at
960x540, of the 33 a picture has. Eight other stages and fields took 8 to 23 at
960x540.

When MiSTer loads another core, the game ends without a word, since the
memory is that core's then.

With sound, Emerald Coast ran at 30 pictures a second and Sky Deck's third act
at 28, and at 30 in later builds of both discs. Without it, 51 acts, bosses, towns and minigames each ran for about 20
seconds, and nearly all held 30. The player ran and jumped in 29 of them, and
stood at the start in the rest. Sky Chase runs at 60.

The game keeps its own 59.94 Hz clock, which nothing ties to the screen's
refresh. In some runs a picture now and then stays up for three refreshes and
the next for one, where each should have two.

The d-pad steers, and the right stick looks round, where the Dreamcast's d-pad
did. `input.cpp` gives the right stick as a second d-pad's buttons, which no
menu reads, and `native_look` in `engine/native/prelude.h` says which
directions look. `marks.py` writes it into the first-person view, the kart's
cameras, the garden's zoom and the Egg Carrier over Red Mountain.

MiSTer gives a pad its player number at its first button press, so a stick
does nothing before that.

`SA_VR2_TIMES=100` prints a line each 100 pictures: what placing and writing
took, the core's own time, and the textures held, of 16 MB.
`make ARM32_RASTER=none pc` builds with `raster_none.cpp`, which draws nothing.

## Speed

On the MiSTer at its menu, on 2026-12-24, a game frame's CPU time over vsyncs
900 to 1500 of a run with no input. A frame at 30 a second is 33.3 ms.

| | The game alone | With its draws recorded | With the engine, `ARM32_RASTER=none` |
|---|---|---|---|
| Emerald Coast, act 1 | 6 ms | not measured | 23 ms |
| Sky Deck, act 3 | 10 ms | 20 ms | 39 ms |

The first build took 30 and 48 ms with the engine. FIPR and FTRV then went by
the FPU's doubles (`engine/numeric/fast.c`), each draw compared only the
palettes it reads, and the scene wrote an opaque mesh's corners in place and
turned no normal that nothing read.

That ran on one core, and the drawer has since moved the engine's part to the
other. MiSTer's own program is pinned to that core, 1, and fills it with a
polling loop. Pinedra's notes measured that it yields to threads of a higher
priority and then keeps about a tenth.

### With sound

The sound chip's full emulation took 96% of the core the game runs on, and the
game crawled at an eighth of its speed. So 32-bit ARM takes the PSP's mixer
(`engine/pc/mixer.h`), **without the DSP: no echo or reverb**. It takes 12 to
20% of a core, on core 1. On a PC, 20 seconds of stage 1 are as loud as the
full emulation's.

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
