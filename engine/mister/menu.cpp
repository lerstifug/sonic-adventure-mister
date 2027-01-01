#include "menu.h"

#include <stdint.h>
#include <stdio.h>

#include <atomic>
#include <string>

#include "core.h"

namespace pc {
namespace menu {

namespace {

constexpr uint32_t VERSION = core::CONTROL + 0x58;
constexpr uint32_t HIDDEN = core::CONTROL + 0x60;
constexpr uint32_t HIDDEN_TAG = 0x45444948; /* "HIDE" */
constexpr uint32_t LEVEL = core::CONTROL + 0xc0;
constexpr uint32_t LEVEL_TAG = 0x32525650; /* "PVR2" */
constexpr uint32_t LEVEL_LINES = 22; /* the first with a program's lines */
constexpr uint32_t OPTIONS = core::CONTROL + 0x2010;
constexpr uint32_t PRESSES = core::CONTROL + 0x2018;
/* a character each 8 bytes, with a 0 after the last */
constexpr uint32_t LINES = core::CONTROL + 0x3000;
constexpr uint32_t LINES_MOST = 928;

/* the game's bits of MiSTer's options. HELD says the others hold the
 * player's choices, which the Scripts entry sets as it puts settings.txt's
 * there (card/Scripts/Sonic_Adventure_VR2.sh) */
constexpr uint32_t WIDE = 1U << 25;
constexpr uint32_t LARGE = 1U << 26;
constexpr uint32_t HELD = 1U << 27;
constexpr uint32_t FAST = 1U << 28;
/* the quit line's bit, 62, which flips at each press */
constexpr uint32_t QUIT = 1U << 30;

bool opened = false;
uint32_t options = 0;
uint32_t presses = 0;
int wide = -1;
int fast = -1;
std::atomic<int> large{-1};

/* a line that moves the CRT's picture: 0 and up by step, then the least and
 * up to 0, as the bits' two's complement has them */
std::string moves(const char *head, int step)
{
    std::string line = head;

    for (int i = 0; i < 32; i++) {
        const int at = (i < 16 ? i : i - 32) * step;

        line += (at > 0 ? ",+" : ",") + std::to_string(at);
    }
    return line + ";";
}

/* the menu's text. it takes the place of the core's own, so the core's lines
 * follow the game's, by the same bits. MiSTer counts the items it doesn't draw
 * too, so those stand last */
std::string text()
{
    std::string lines = "O[25],Aspect,4:3,16:9;"
                        "O[26],Resolution,480 lines,540 lines;"
                        "O[28],Frame rate,30 fps,60 fps;"
                        "R[62],Quit game;"
                        "-;"
                        "O[67:66],GPU clock,133 MHz,120 MHz,109 MHz,100 MHz;"
                        "P1,Video;"
                        "P1O[7],Aspect ratio,Original,Full screen;"
                        "P1O[2:1],Analog video,Auto,31 kHz (480p),15 kHz;"
                        "P1O[4:3],15 kHz lines,Auto,Interlaced,Progressive;"
                        "P1O[5],15 kHz refresh,60 Hz,50 Hz;"
                        "P1O[6],VSync follows,HDMI,Analog video;";
    char version[32];

    lines += moves("P1O[12:8],CRT left/right", 2);
    lines += moves("P1O[17:13],CRT up/down", 1);
    lines += "P1O[24:20],CRT visible %";
    for (int i = 100; i >= 80; i--) {
        lines += "," + std::to_string(i);
    }
    lines += ";P1O[19:18],CRT flicker filter,Off,Light,Full;"
             "J,A,B,X,Y,L,R,Select,Start,L2,R2,L3,R3;"
             "jn,A,B,X,Y,L,R,Select,Start;";
    const uint32_t minor = core::load(VERSION);

    snprintf(version, sizeof version, "V,v%u.%u.%u",
             core::load(VERSION + 4) & 0xffffU, minor >> 16, minor & 0xffffU);
    return lines + version;
}

} // namespace

void open()
{
    const uint32_t level = core::load(LEVEL);

    /* an older core leaves the word as the core before had it */
    if (core::load(LEVEL + 4) != LEVEL_TAG || (level & 0xffffU) < LEVEL_LINES ||
        level >> 16 != (core::load(core::CONTROL + 0x14) & 0xffffU)) {
        return;
    }
    const std::string lines = text();

    if (lines.size() >= LINES_MOST) {
        fprintf(stderr, "vr2: the menu's lines are too long\n");
        return;
    }
    for (uint32_t i = 0; i <= lines.size(); i++) {
        core::store(LINES + i * 8, static_cast<uint8_t>(lines.c_str()[i]));
    }
    /* the core takes them at a number that is new and not 0, and the lines it
     * hides stay as they are */
    const uint32_t before =
        core::load(HIDDEN + 4) == HIDDEN_TAG ? core::load(HIDDEN) : 0;
    const uint32_t number = (before >> 16 & 0xffU) % 255 + 1;

    core::store(HIDDEN, number << 16 | (before & 0xffffU));
    core::store(HIDDEN + 4, HIDDEN_TAG);
    options = core::load(OPTIONS);
    presses = core::load(PRESSES + 4);
    opened = true;
    look();
}

void look()
{
    if (!opened) {
        return;
    }
    const uint32_t now = core::load(OPTIONS);
    const uint32_t changed = now ^ options;

    options = now;
    if ((now & HELD) != 0 || (changed & WIDE) != 0) {
        wide = (now & WIDE) != 0 ? 1 : 0;
    }
    if ((now & HELD) != 0 || (changed & LARGE) != 0) {
        large = (now & LARGE) != 0 ? 1 : 0;
    }
    if ((now & HELD) != 0 || (changed & FAST) != 0) {
        fast = (now & FAST) != 0 ? 1 : 0;
    }
}

int aspect()
{
    return wide;
}

int resolution()
{
    return large;
}

int rate()
{
    return fast;
}

bool quit()
{
    return opened && ((core::load(PRESSES + 4) ^ presses) & QUIT) != 0;
}

} // namespace menu
} // namespace pc
