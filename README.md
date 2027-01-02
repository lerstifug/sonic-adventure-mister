<div align="center">
  <img src=".github/logo.svg" alt="Sonic Adventure" width="180">
  <h1>sonic adventure for MiSTer</h1>
  <p align="center">
    <em>Sonic Adventure</em> running natively on the MiSTer FPGA, drawn by a PowerVR2 core
    <br />
    <a href="#on-the-mister">On the MiSTer</a> · <a href="#your-disc">Your disc</a> · <a href="#install">Install</a> · <a href="engine/mister/BUILDING.md">Build guide</a> · <a href="#credits">Credits</a>
  </p>
  <p align="center">
    <img src="https://img.shields.io/badge/platform-MiSTer%20FPGA-orange" alt="Platform: MiSTer FPGA">
    <img src="https://img.shields.io/badge/picture-640x480%20at%2030%20fps-brightgreen" alt="640x480 at 30 fps">
    <img src="https://img.shields.io/badge/disc-Japan%20%7C%20US-informational" alt="Discs: Japan | US">
    <a href="#license"><img src="https://img.shields.io/badge/tools%20%26%20engine-MIT-blue" alt="Tools &amp; engine: MIT"></a>
  </p>
</div>

This is a port of [reshaped/sonic-adventure](https://github.com/reshaped/sonic-adventure), the complete matching decompilation of the Dreamcast game, to the [MiSTer](https://github.com/MiSTer-devel). It isn't a Dreamcast core and emulates no SH-4: the game's own C code is compiled for the MiSTer's ARM processor, and the FPGA draws the picture through [Pinedra SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2), a core that takes the Dreamcast graphics chip's commands.

**You need your own disc and an installed [Pinedra Collection](https://github.com/pinedra-collection/collection).** No game files and nothing of Pinedra's are included: your MiSTer makes the game from your disc the first time you start it.

## On the MiSTer

| | |
|---|---|
| Picture | 640x480 in 4:3 or 854x480 in 16:9, or 540 lines of either, at up to 30 fps |
| Discs | Japan 1.007 (HDR-0001) and US 1.005 (MK-51000) |
| Sound | Music, voices and effects, without the Dreamcast's echo and reverb |
| Movies | Yes |
| Saves | A memory card file on the SD card |
| Core clock | 100 MHz, with no overclock |

Emerald Coast and Sky Deck, one of the heaviest stages, hold 30 fps. An earlier build ran 51 acts, bosses, towns and minigames for about 20 seconds each without a crash. The longest session with the US disc so far was 35 minutes of Sonic's story, from Chaos 0 to Chaos 4. Nobody has played it from start to finish yet.

**Known limits**

- 60 fps is out of reach: in a test of Emerald Coast, one frame in ten managed it.
- Now and then a frame stays up a little too long and the next one is short, because the game's clock isn't tied to the screen's.
- A pad's stick does nothing until you press one of its buttons.
- The Japanese version has had less testing on the MiSTer than the US one, and hasn't been run there since the latest changes.
- The European disc doesn't work here yet.

### Your disc

These are the two discs that work, by their Redump names. No other release does, including the US 1.004, *Sonic Adventure International* and the European disc.

**Japan 1.007**, HDR-0001: [Sonic Adventure (Japan)](http://redump.org/disc/5853/)

| Track | Bytes | CRC-32 | SHA-1 |
|---|---:|---|---|
| 1 | 27,530,160 | `c58b5d08` | `3723997027355996f4e281ca373163400e900d10` |
| 2 | 2,389,632 | `b818e036` | `70ff7ffbfc1e66bdf5596578a1b2fb49f7dfb592` |
| 3 | 1,185,760,800 | `4e7e341a` | `c98509d77792be67791b15f762a2019aa85cfbba` |

**US 1.005**, MK-51000: [Sonic Adventure (USA) (En,Ja,Fr,De,Es) (Rev A)](http://redump.org/disc/2877/)

| Track | Bytes | CRC-32 | SHA-1 |
|---|---:|---|---|
| 1 | 34,254,528 | `ab4c7e18` | `ccfcd5a46924c66454451353b916b96360ab5539` |
| 2 | 2,500,176 | `acfb1b45` | `0fbfde20b242982862a011ba8ed8031e2c6f24a4` |
| 3 | 1,185,760,800 | `00c55860` | `965dc5def50f6b8c6e9776c292c1a13a0947c403` |

The hashes are of the `.bin` tracks as Redump lists them, before any conversion to GDI. The game is on track 3. Track 2 is audio, and a GDI tool may trim 352,800 bytes from its start, so its hash can differ on a good copy. You don't have to check any of this yourself: the first start looks at the files it needs, and says if they're from another disc or damaged.

### Install

**You need first:**

- **[Pinedra Collection](https://github.com/pinedra-collection/collection), installed on your MiSTer.** The game uses its SDL2 library for the picture, sound and pads, and doesn't bring one.
- **One game in Pinedra Collection that uses the SPEC VR2 core**, such as Crazy Taxi. That puts the core on your MiSTer. Version 0.3.0 or later adds the game's settings to MiSTer's menu.
- **Your own disc**, [Japan 1.007 or US 1.005](#your-disc), as a `.gdi` or `.cue` with its `.bin` tracks.
- **2.6 GB free** on the SD card. You can get nearly half of it back after the first start.

Then, with a [release](https://github.com/lerstifug/sonic-adventure-mister/releases):

1. Unzip it, and copy `Scripts` and `games` to the SD card's root.
2. Copy your disc's tracks and its `.gdi` or `.cue` to `games/sonicadventure/disc/`.
3. Pick **Sonic_Adventure_VR2** in MiSTer's Scripts menu. The first time, it unpacks your disc and makes the game from it, which takes about 10 minutes. If a file is missing or the disc is another release, it says so and stops.
4. Once the game has started, you can delete the disc's tracks from `disc/`. Keep everything else there.

To update, copy the new release over the old one, but leave out `settings.txt` to keep yours. The game is made again at the next start, and your saves stay. Nothing is added to MiSTer's startup.

**Why it's made on your MiSTer:** the finished game holds models, animations and stages from the disc, so it can't be handed out. A release has only a patch, with this port's compiled code and the places in your disc's files to take the rest from.

**Something wrong?** Open an issue with the stage, your disc's version and `games/sonicadventure/log-vr2.txt` from the SD card.

You can also [build it yourself](engine/mister/BUILDING.md) on Linux or WSL2. Copy what is in `build/mister-card/jp/`, or `us/`, to the SD card's root. It needs Pinedra Collection too.

### Playing

| Control | Does |
|---|---|
| Left stick or D-pad | Moves the player and the menus |
| Right stick | Looks around in first person while you stand still |
| Face buttons | A, B, X and Y, as on the Dreamcast |
| L and R | Turn the camera |
| Start | Pauses |
| Select + Start, held | Quits to MiSTer's menu |
| Menu button (home) | Opens MiSTer's menu, with the game's settings |

### Settings

With core 0.3.0 or later, MiSTer's own menu has these lines while the game runs:

| Line | Does |
|---|---|
| Aspect | 4:3, or 16:9, which shows a third more of the world to the sides |
| Resolution | 480 lines, or 540, which double exactly to 1080p and look sharper on HDMI. 480 fits a CRT best |
| Frame rate | 30 fps, or 60, which most places are too heavy for |
| Quit game | Ends the game and goes back to MiSTer's menu. Save in the game first |

A change shows at once. Pick **Save settings** in the same menu to keep it for the next start.

The Dreamcast looked around by the D-pad. Here the right stick does everything the D-pad did besides menus: it also switches the camera in Twinkle Circuit and zooms in the Chao gardens. It never moves the player or a menu.

The title, menus and movies stay 4:3, with black bars. The shortcuts that other builds have for these, **L + R** with the D-pad, do nothing here.

An older core shows none of these lines. There, set `aspect 16:9`, `resolution 2` or `fps 60` in `games/sonicadventure/settings.txt` on the SD card. The menu takes its first choices from that file too, and after that the menu's own count.

The Japanese and US games keep separate progress, even on the same memory card file. To change discs, empty `disc/`, delete `save/textures.txt`, and put the other disc's tracks there. The next start makes that game.

---

The rest of this page is about the decompilation and its other builds, and comes from the [original project](https://github.com/reshaped/sonic-adventure).

## Build

Put your disc’s `.gdi` and tracks in [`orig/`](orig).

### GCC build

Build on **x86-64 Linux or macOS**. On a Mac, [install GNU Make](#requirements) and use `gmake`.

| [Japan 1.007](config/jp/SHA256SUMS) | [US 1.005](config/us/SHA256SUMS) | [Europe 1.003](config/eu/SHA256SUMS) |
|---|---|---|
| HDR-0001 | MK-51000 | MK-51000-50 |
| `make dc-disc` | `make dc-disc REGION=us` | `make dc-disc REGION=eu` |

Copy the `.gdi` and tracks from `build/dc/disc/` to your optical drive emulator.

The first build compiles [GCC 16.2](GCC.md#toolchain) and fetches [SH4ZAM](https://github.com/gyrovorbis/sh4zam). For the game files alone, use `make dc`.

### Matching build

Run `make` on **x86-64 Linux** to rebuild the original binaries under `build/`. The build fails if even one byte differs from the disc, including in [compressed files](TOOLCHAIN.md#build-model).

Install `timeout` alongside the [common tools](#requirements). Make downloads [Hitachi’s SHC compilers](TOOLCHAIN.md#releases) and [wibo](https://github.com/decompals/wibo). If SHC hangs under wibo, the build stops it after ten minutes. Run the same command again to pick up where it left off.

Without a disc, [`make check`](TESTING.md#matching-build) checks the linked outputs it can build against their recorded hashes.

### PC port

On **x86-64 Linux**, use a Japanese, US or European disc and install the [PC build tools](TESTING.md#pc-and-engine), SDL3 and Vulkan. The game opens at the menus and saves to a [local VMU](ENGINE.md#starting-the-game).

```sh
make pc
build/engine/native/play
```

For a US or European disc, use `make pc REGION=us` or `make pc REGION=eu`.

After `make pc`, `make play` jumps straight to Emerald Coast without loading your usual VMU.

### Requirements

All builds use GNU Make 4.3 or later, a C compiler, `sha256sum` and `cmp`. Use Python 3.8 or later for Dreamcast and 3.9 or later for PC. The GCC build also needs a C++ compiler. Downloads use `curl` and `tar` with gzip and xz. The build checks downloads against [`tools/SHA256SUMS`](tools/SHA256SUMS).

On macOS, install Xcode’s command line tools and run `brew install make`. On Apple silicon, use a native terminal.

Run one `make` command at a time per checkout. Use `-j` to build in parallel.

### Regions

The Dreamcast and PC builds default to Japan. For a US or European disc, pass `REGION=us` or `REGION=eu` to each build command.

**Switching regions?** Use a separate checkout or run `make clean` and replace the contents of `orig/`. Cleaning removes `build/` and leaves `orig/` alone. Extraction skips files that already exist.

<details>
<summary>Building from extracted files</summary>

`make` and `make dc` also accept files extracted into `orig/` at their original paths. All releases need `1ST_READ.BIN`. Japan also needs `LOADER.BIN`. The game directory is `SONICADV/` for Japan and the US, `SONICAD/` for Europe.

`make dc-disc` needs the `.gdi` and tracks to write a disc.

</details>

## Controls

In the GCC build and PC port, hold **L + R** on controller 1 and tap the D-pad.

| D-pad | Action |
|---|---|
| Right | Switch between 4:3 and [16:9](ENGINE.md#169) |
| Down | Toggle [60 fps](ENGINE.md#60-fps) |
| Up | Cycle through the [performance readout](ENGINE.md#the-readout), starting with FPS |

The defaults are 4:3 and the original frame rate. Your save remembers both settings. The readout starts hidden on every boot.

60 fps needs a 60 Hz display mode. Twinkle Circuit, Sky Chase, Chao gardens and races keep their original frame rate.

Press **Start** to skip a cutscene outside a demo. The screen fades to black while the script finishes, so the story picks up in the right place.

You can also skip any movie in the Japanese GCC build and on PC. The US and European builds let you skip only the opening.

If you hit a [crash screen](ENGINE.md#crash-screen), include a photo of the whole screen and your disc version in the issue.

## Matching progress

`1ST_READ.BIN` stays in memory while the game loads stages, bosses, menus and cutscenes alongside it. Even Sonic’s opening scene in Station Square, `EV0001`, gets its own [binary](TOOLCHAIN.md#images).

The tables count [code bytes](TOOLCHAIN.md#accounting). The matching build also checks every byte of data and linker padding.

<details>
<summary>Japan 1.007</summary>

<!-- progress -->
**100% of the game's code builds from source, byte for byte.**

| | Binaries | Code bytes | C\* | Assembly |
|---|---:|---:|---:|---:|
| Main executable | 1 | 1,090,074 | 95.5% | 4.5% |
| SDK libraries | | 779,826 | 89.4% | 10.6% |
| Stages | 15 | 1,100,478 | 100.0% | 0% |
| Bosses | 11 | 331,606 | 100.0% | 0% |
| Fields and Chao | 12 | 507,358 | 99.9% | 0.1% |
| Events | 204 | 1,947,476 | 100.0% | 0% |
| Menus and system | 4 | 63,640 | 99.9% | 0.1% |
| **All** | **247** | **5,820,458** | **97.7%** | **2.3%** |

*\*SHC's assembly for 14 of the C sources matches once [shckit](https://github.com/reshaped/shckit) patches it ([Patched R10](TOOLCHAIN.md#patched-r10)). [Accounting](TOOLCHAIN.md#accounting) explains the percentages.*

Most of the remaining assembly is handwritten, not compiled from C. Compiler analysis and original symbol names provide [evidence](TAGS.md#assembly) of handwritten origins for much of its instructions and data.
<!-- /progress -->

</details>

<details>
<summary>US 1.005</summary>

<!-- progress us -->
**100% of the game's code builds from source, byte for byte.**

| | Binaries | Code bytes | C\* | Assembly |
|---|---:|---:|---:|---:|
| Main executable | 1 | 1,029,794 | 95.2% | 4.8% |
| SDK libraries | | 673,769 | 88.8% | 11.2% |
| Stages | 15 | 1,051,110 | 100.0% | 0% |
| Bosses | 11 | 315,108 | 100.0% | 0% |
| Fields and Chao | 12 | 486,516 | 99.9% | 0.1% |
| Events | 205 | 2,091,682 | 100.0% | 0% |
| Menus and system | 4 | 81,994 | 99.9% | 0.1% |
| **All** | **248** | **5,729,973** | **97.8%** | **2.2%** |

*\*SHC's assembly for 6 of the C sources matches once [shckit](https://github.com/reshaped/shckit) patches it ([Patched R10](TOOLCHAIN.md#patched-r10)). [Accounting](TOOLCHAIN.md#accounting) explains the percentages.*

Most of the remaining assembly is handwritten, not compiled from C. Compiler analysis and original symbol names provide [evidence](TAGS.md#assembly) of handwritten origins for much of its instructions and data.
<!-- /progress -->

</details>

<details>
<summary>Europe 1.003</summary>

<!-- progress eu -->
**100% of the game's code builds from source, byte for byte.**

| | Binaries | Code bytes | C\* | Assembly |
|---|---:|---:|---:|---:|
| Main executable | 1 | 1,029,602 | 95.2% | 4.8% |
| SDK libraries | | 673,769 | 88.8% | 11.2% |
| Stages | 15 | 1,051,110 | 100.0% | 0% |
| Bosses | 11 | 315,108 | 100.0% | 0% |
| Fields and Chao | 12 | 486,484 | 99.9% | 0.1% |
| Events | 205 | 2,091,682 | 100.0% | 0% |
| Menus and system | 4 | 81,674 | 99.9% | 0.1% |
| **All** | **248** | **5,729,429** | **97.8%** | **2.2%** |

*\*SHC's assembly for 6 of the C sources matches once [shckit](https://github.com/reshaped/shckit) patches it ([Patched R10](TOOLCHAIN.md#patched-r10)). [Accounting](TOOLCHAIN.md#accounting) explains the percentages.*

Most of the remaining assembly is handwritten, not compiled from C. Compiler analysis and original symbol names provide [evidence](TAGS.md#assembly) of handwritten origins for much of its instructions and data.
<!-- /progress -->

</details>

## Guides

| Guide | Inside |
|---|---|
| [Contributing](CONTRIBUTING.md) | How to send a change, with an example from Windy Valley and Red Mountain |
| [Testing](TESTING.md) | What you can check with and without a disc |
| [Matching toolchain](TOOLCHAIN.md) | How to reproduce every byte, down to the padding |
| [GCC build](GCC.md) | [Gameplay fixes](GCC.md#gameplay-fixes), regional differences and how the disc comes together |
| [Engine](ENGINE.md) | Follow a frame from controller to screen |
| [MiSTer port](engine/mister/BUILDING.md) | Its toolchain, the SD card, making a release, how it draws on Pinedra SPEC VR2, and measured speeds |
| [PS2 port](engine/ps2/BUILDING.md) | Its toolchain, `make ps2`, and running it in PCSX2 or on a console |
| [Source tags](TAGS.md) | Assembly, compiler workarounds and bugs in the original game |

<details>
<summary>Source tree</summary>

```text
src/       main executable
sdk/       Katana libraries and C runtime
modules/   stages, bosses, adventure fields, Chao, menus and movie player
events/    story scenes and their shared code
loader/    hand-off to Dream Passport
engine/    game adapter, Dreamcast renderer and PC runtime
config/    image layouts, symbols, compiler settings and disc hashes
offsets/   locations of disc data for the GCC build and PC port
tools/     build tools and compilers
tests/     game, SDK and build tests
```

The build uses [gdi](https://github.com/reshaped/gdi) for disc extraction, [prskit](https://github.com/reshaped/prskit) for PRS compression and [shckit](https://github.com/reshaped/shckit) for SHC assembly.

</details>

## Credits

The MiSTer port stands on these projects:

- [reshaped/sonic-adventure](https://github.com/reshaped/sonic-adventure), the decompilation, its engine and its PC port. Everything here builds on it.
- [Pinedra SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2), the PowerVR2 core, and [Pinedra Collection](https://github.com/pinedra-collection/collection), which brings it and SDL2 to the MiSTer. Neither is included here.
- [gdi](https://github.com/reshaped/gdi) and [prskit](https://github.com/reshaped/prskit), which read your disc on the MiSTer.
- [SaNch0sE/sonic-adventure](https://github.com/SaNch0sE/sonic-adventure), where the native build's support for later regions comes from.
- [MiSTer FPGA](https://github.com/MiSTer-devel).

The original project's acknowledgements:

- [Falco Girgis](https://github.com/gyrovorbis/sh4zam), creator of SH4ZAM, wrote and upstreamed hand-tuned SH-4 assembly for the GCC build, tested and profiled on hardware. Falco supported this project every step of the way.
- [wibo](https://github.com/decompals/wibo), by decompals, runs Hitachi's Windows toolchain on Linux. It makes the matching build possible.
- [decomp.me](https://decomp.me) maintains the [compiler archive](https://github.com/decompme/compilers) that holds the SHC releases this build downloads.
- [sh4_fpu_approx.h](https://gist.github.com/skmp/4bd7b38149fc455978b5104201573236) by Stefanos Kornilios Mitsis Poiitidis for bit-exact SH-4 FPU math.
- [MAME](https://github.com/mamedev/mame)'s AICA emulation by ElSemi, Deunan Knute and R. Belmont for the PC port's sound tables.
- [pl_mpeg](https://github.com/phoboslab/pl_mpeg) by Dominic Szablewski for the MPEG-1 decoder in the PC port's movie player.

## License

The Makefile, `dc.mk`, `config/*/compilers.mk`, `config/gcc.mk`, `config/dreamcast.mk` and the files committed to `.github/`, `engine/`, `tools/` and `tests/` are under the [MIT license](tools/LICENSE), except where a file carries its own notice. This MIT license doesn't cover the rest of the repository.

This project isn't affiliated with or endorsed by SEGA, MiSTer FPGA, Pinedra or the original decompilation project.
