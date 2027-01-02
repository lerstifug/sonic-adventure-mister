<div align="center">
  <img src="logo.svg" alt="Sonic Adventure" width="180">
  <h1>sonic adventure for MiSTer</h1>
  <p align="center">
    <em>Sonic Adventure</em> running natively on the MiSTer FPGA, drawn by a PowerVR2 core
    <br />
    <a href="#on-the-mister">On the MiSTer</a> · <a href="#your-disc">Your disc</a> · <a href="#install">Install</a> · <a href="../engine/mister/BUILDING.md">Build guide</a> · <a href="#credits">Credits</a>
  </p>
  <p align="center">
    <img src="https://img.shields.io/badge/platform-MiSTer%20FPGA-orange" alt="Platform: MiSTer FPGA">
    <img src="https://img.shields.io/badge/picture-640x480%20at%2030%20fps-brightgreen" alt="640x480 at 30 fps">
    <img src="https://img.shields.io/badge/disc-Japan%20%7C%20US-informational" alt="Discs: Japan | US">
    <a href="#license"><img src="https://img.shields.io/badge/tools%20%26%20engine-MIT-blue" alt="Tools &amp; engine: MIT"></a>
  </p>
</div>

**This is the home of the MiSTer version of *Sonic Adventure*.** Its releases, issues and guides here are all for the [MiSTer FPGA](https://github.com/MiSTer-devel). It isn't a Dreamcast core and emulates no SH-4: the game's own C code is compiled for the MiSTer's ARM processor, and the FPGA draws the picture through [Pinedra SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2), a core that takes the Dreamcast graphics chip's commands.

It's a separate project from [reshaped/sonic-adventure](https://github.com/reshaped/sonic-adventure), the complete matching decompilation that it's built on. For the Dreamcast and PC versions, go there.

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

It mostly holds 30 fps. The later stages on the Egg Carrier push the limits. An earlier build ran 51 acts, bosses, towns and minigames for about 20 seconds each without a crash. The longest session so far, with the US disc, was around half of Sonic's story. It hasn't been fully played through as of yet.

**Known limits**

- 60 fps is out of reach: in a test of Emerald Coast, it averaged in the 40s-50s.
- Sound effects aren't quite finished: now and then a wrong one plays, or one doesn't play at all.
- The Japanese version has had less testing on the MiSTer than the US one, and hasn't been run there since the latest changes.
- The European disc doesn't work here yet.

### Your disc

These are the two discs that work, by their Redump names. No other release does, including the US 1.004, *Sonic Adventure International* and the European disc. These will be tested later, but as of now this is a test release.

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
- **One game in Pinedra Collection that uses the SPEC VR2 core**, such as Crazy Taxi. That puts the core on your MiSTer. Version 0.3.0 or later adds the game's settings to MiSTer's menu and fixes a freezing bug, so that version is recommended as the minimum.
- **Your own disc**, [Japan 1.007 or US 1.005](#your-disc), as a `.gdi` or `.cue` with its `.bin` tracks.
- **2.6 GB free** on the SD card. You can get nearly half of it back after the first start.

Then, with a [release](https://github.com/lerstifug/sonic-adventure-mister/releases):

1. Unzip it, and copy `Scripts` and `games` to the SD card's root.
2. Copy your disc's tracks and its `.gdi` or `.cue` to `games/sonicadventure/disc/`.
3. Pick **Sonic_Adventure_VR2** in MiSTer's Scripts menu. The first time, it unpacks your disc and makes the game from it, which takes about 10 minutes. If a file is missing or the disc is another release, it says so and stops.
4. Once the game has started, you can delete the disc's tracks from `disc/`. Keep everything else there. An improved script will come later.

To update, copy the new release over the old one, but leave out `settings.txt` to keep yours. The game is made again at the next start, and your saves stay. Nothing is added to MiSTer's startup.

**Why it's made on your MiSTer:** the finished game holds models, animations and stages from the disc, so it can't be handed out. A release has only a patch, with this port's compiled code and the places in your disc's files to take the rest from.

**Something wrong?** [Open an issue here](https://github.com/lerstifug/sonic-adventure-mister/issues) with the stage, your disc's version and `games/sonicadventure/log-vr2.txt` from the SD card.

You can also [build it yourself](../engine/mister/BUILDING.md) on Linux or WSL2. Copy what is in `build/mister-card/jp/`, or `us/`, to the SD card's root. It needs Pinedra Collection too.

### Playing

| Control | Does |
|---|---|
| Left stick or D-pad | Moves the player and the menus |
| Right stick | Looks around in first person while you stand still, rebound *in code* from the d-pad, to allow for non-analog controllers. |
| Face buttons | A, B, X and Y, as on the Dreamcast |
| L and R | Turn the camera |
| Start | Pauses |
| Select + Start, held | Quits to MiSTer's menu |

### Settings

With core 0.3.0 or later, MiSTer's own menu has these lines while the game runs:

| Line | Does |
|---|---|
| Aspect | 4:3, or 16:9, which shows a third more of the world to the sides |
| Resolution | 480 lines, or 540, which double exactly to 1080p and look sharper on HDMI. 480 fits a CRT best |
| Frame rate | 30 fps, or 60, which most places are too heavy for |
| Quit game | Ends the game and goes back to MiSTer's menu. Does not save on exit, so ensure you have saved before quitting. |

A change shows at once. Pick **Save settings** in the same menu to keep it for the next start.

The Dreamcast looked around by the D-pad. Here the right stick does everything the D-pad did besides menus: it also switches the camera in Twinkle Circuit and zooms in the Chao gardens. It never moves the player or a menu, as it was rebound to look for the right stick rather than d-pad, to allow for digital control while retaining functionality.

The title, menus and movies stay 4:3, with black bars. The shortcuts that other builds have for these, **L + R** with the D-pad, do nothing here.

An older core shows none of these lines. There, set `aspect 16:9`, `resolution 2` or `fps 60` in `games/sonicadventure/settings.txt` on the SD card. The menu takes its first choices from that file too, and after that the menu's own count.

The Japanese and US games keep separate progress, even on the same memory card file. To change discs, empty `disc/`, delete `save/textures.txt`, and put the other disc's tracks there. The next start makes that game.

## Building and the source

The [build guide](../engine/mister/BUILDING.md) covers the toolchain, the SD card's files, making a release, how the game draws on Pinedra SPEC VR2, and measured speeds. The MiSTer's own code is in [`engine/mister/`](../engine/mister).

Everything else in the source is shared with the decompilation. [Its guide](../README.md) covers the game's code, the Dreamcast and PC builds, and testing.

## Credits

The MiSTer version is built on:

- [reshaped/sonic-adventure](https://github.com/reshaped/sonic-adventure), the decompilation, its engine and its PC port. Everything here builds on it.
- [Pinedra SPEC VR2](https://github.com/pinedra-collection/pinedra-gpu-spec-vr2), the PowerVR2 core, and [Pinedra Collection](https://github.com/pinedra-collection/collection), which brings it and SDL2 to the MiSTer. Neither is included here.
- [gdi](https://github.com/reshaped/gdi) and [prskit](https://github.com/reshaped/prskit), which read your disc on the MiSTer.
- [SaNch0sE/sonic-adventure](https://github.com/SaNch0sE/sonic-adventure), where the native build's support for later regions comes from.
- [MiSTer FPGA](https://github.com/MiSTer-devel).

The decompilation's own acknowledgements are in [its guide](../README.md#acknowledgements).

## License

The Makefile, `dc.mk`, `config/*/compilers.mk`, `config/gcc.mk`, `config/dreamcast.mk` and the files committed to `.github/`, `engine/`, `tools/` and `tests/` are under the [MIT license](../tools/LICENSE), except where a file carries its own notice. This MIT license doesn't cover the rest of the repository.

This project isn't affiliated with or endorsed by SEGA, MiSTer FPGA, Pinedra or the original decompilation project.
