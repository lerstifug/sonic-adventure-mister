/* window.h for the VR2 core, whose picture is the screen. Pinedra's SDL2 opens
 * its sound there and nothing else, so the keyboard and the pads come from the
 * core's own ring of events (core.h). each pad goes to SDL as a virtual one,
 * and input.cpp binds it as any other. holding select and start ends the
 * game, and so does its line in MiSTer's menu (menu.h) */
#include "window.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#include "core.h"
#include "input.h"
#include "menu.h"
#include "raster.h"
#include "sa_pc.h"

/* the game's 16:9 and 60 fps toggles, which a program without the game lacks */
extern "C" void sa1_wide_set(int on) __attribute__((weak));
extern "C" void sa1_fast_set(int on) __attribute__((weak));

namespace pc {

namespace {

/* the core's events: MiSTer's keyboard, then two types a pad */
constexpr uint32_t EVENT_KEY = 1;
constexpr uint32_t EVENT_PADS = 3;
constexpr uint32_t PADS = 6;
/* a key's word: a set 2 code, then whether E0 came before and it is down */
constexpr uint32_t KEY_CODES = 512;
constexpr uint32_t KEY_DOWN = 512;
/* a pad's buttons, from bit 0 */
enum PadBit : uint32_t {
    RIGHT = 1U << 0,
    LEFT = 1U << 1,
    DOWN = 1U << 2,
    UP = 1U << 3,
    SELECT = 1U << 10,
    START = 1U << 11,
    TRIGGER_L = 1U << 12,
    TRIGGER_R = 1U << 13
};
/* MiSTer presses the d-pad too once a stick is this far */
constexpr int STICK_PRESSES = 32;

/* how long select and start stay down to end the game */
constexpr uint64_t LEAVES_NS = 700000000;
/* a look for another core each this many reads of the pads, a third of a
 * second */
constexpr uint32_t PUMPS_A_LOOK = 20;

constexpr int FRAME_BYTES = 2 * sizeof(int16_t);

/* set 2's codes, those after E0 from 256, as SDL names the keys */
struct Key {
    uint16_t code;
    SDL_Scancode key;
};
const Key KEYS[] = {
    {0x1c, SDL_SCANCODE_A},         {0x32, SDL_SCANCODE_B},
    {0x21, SDL_SCANCODE_C},         {0x23, SDL_SCANCODE_D},
    {0x24, SDL_SCANCODE_E},         {0x2b, SDL_SCANCODE_F},
    {0x34, SDL_SCANCODE_G},         {0x33, SDL_SCANCODE_H},
    {0x43, SDL_SCANCODE_I},         {0x3b, SDL_SCANCODE_J},
    {0x42, SDL_SCANCODE_K},         {0x4b, SDL_SCANCODE_L},
    {0x3a, SDL_SCANCODE_M},         {0x31, SDL_SCANCODE_N},
    {0x44, SDL_SCANCODE_O},         {0x4d, SDL_SCANCODE_P},
    {0x15, SDL_SCANCODE_Q},         {0x2d, SDL_SCANCODE_R},
    {0x1b, SDL_SCANCODE_S},         {0x2c, SDL_SCANCODE_T},
    {0x3c, SDL_SCANCODE_U},         {0x2a, SDL_SCANCODE_V},
    {0x1d, SDL_SCANCODE_W},         {0x22, SDL_SCANCODE_X},
    {0x35, SDL_SCANCODE_Y},         {0x1a, SDL_SCANCODE_Z},
    {0x16, SDL_SCANCODE_1},         {0x1e, SDL_SCANCODE_2},
    {0x26, SDL_SCANCODE_3},         {0x25, SDL_SCANCODE_4},
    {0x2e, SDL_SCANCODE_5},         {0x36, SDL_SCANCODE_6},
    {0x3d, SDL_SCANCODE_7},         {0x3e, SDL_SCANCODE_8},
    {0x46, SDL_SCANCODE_9},         {0x45, SDL_SCANCODE_0},
    {0x5a, SDL_SCANCODE_RETURN},    {0x76, SDL_SCANCODE_ESCAPE},
    {0x66, SDL_SCANCODE_BACKSPACE}, {0x0d, SDL_SCANCODE_TAB},
    {0x29, SDL_SCANCODE_SPACE},     {0x4e, SDL_SCANCODE_MINUS},
    {0x55, SDL_SCANCODE_EQUALS},    {0x54, SDL_SCANCODE_LEFTBRACKET},
    {0x5b, SDL_SCANCODE_RIGHTBRACKET}, {0x5d, SDL_SCANCODE_BACKSLASH},
    {0x4c, SDL_SCANCODE_SEMICOLON}, {0x52, SDL_SCANCODE_APOSTROPHE},
    {0x0e, SDL_SCANCODE_GRAVE},     {0x41, SDL_SCANCODE_COMMA},
    {0x49, SDL_SCANCODE_PERIOD},    {0x4a, SDL_SCANCODE_SLASH},
    {0x58, SDL_SCANCODE_CAPSLOCK},  {0x05, SDL_SCANCODE_F1},
    {0x06, SDL_SCANCODE_F2},        {0x04, SDL_SCANCODE_F3},
    {0x0c, SDL_SCANCODE_F4},        {0x03, SDL_SCANCODE_F5},
    {0x0b, SDL_SCANCODE_F6},        {0x83, SDL_SCANCODE_F7},
    {0x0a, SDL_SCANCODE_F8},        {0x01, SDL_SCANCODE_F9},
    {0x09, SDL_SCANCODE_F10},       {0x78, SDL_SCANCODE_F11},
    {0x07, SDL_SCANCODE_F12},       {0x14, SDL_SCANCODE_LCTRL},
    {0x12, SDL_SCANCODE_LSHIFT},    {0x11, SDL_SCANCODE_LALT},
    {0x59, SDL_SCANCODE_RSHIFT},    {0x114, SDL_SCANCODE_RCTRL},
    {0x111, SDL_SCANCODE_RALT},     {0x175, SDL_SCANCODE_UP},
    {0x172, SDL_SCANCODE_DOWN},     {0x16b, SDL_SCANCODE_LEFT},
    {0x174, SDL_SCANCODE_RIGHT},    {0x170, SDL_SCANCODE_INSERT},
    {0x171, SDL_SCANCODE_DELETE},   {0x16c, SDL_SCANCODE_HOME},
    {0x169, SDL_SCANCODE_END},      {0x17d, SDL_SCANCODE_PAGEUP},
    {0x17a, SDL_SCANCODE_PAGEDOWN}, {0x70, SDL_SCANCODE_KP_0},
    {0x69, SDL_SCANCODE_KP_1},      {0x72, SDL_SCANCODE_KP_2},
    {0x7a, SDL_SCANCODE_KP_3},      {0x6b, SDL_SCANCODE_KP_4},
    {0x73, SDL_SCANCODE_KP_5},      {0x74, SDL_SCANCODE_KP_6},
    {0x6c, SDL_SCANCODE_KP_7},      {0x75, SDL_SCANCODE_KP_8},
    {0x7d, SDL_SCANCODE_KP_9},      {0x79, SDL_SCANCODE_KP_PLUS},
    {0x7b, SDL_SCANCODE_KP_MINUS},  {0x15a, SDL_SCANCODE_KP_ENTER},
};

/* a pad's button bits after the d-pad's, in order */
const SDL_GameControllerButton BUTTONS[] = {
    SDL_CONTROLLER_BUTTON_A,           SDL_CONTROLLER_BUTTON_B,
    SDL_CONTROLLER_BUTTON_X,           SDL_CONTROLLER_BUTTON_Y,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    SDL_CONTROLLER_BUTTON_BACK,        SDL_CONTROLLER_BUTTON_START,
};

struct Pad {
    SDL_Joystick *joystick = nullptr;
    uint32_t buttons = 0;
    int stick[4] = {0, 0, 0, 0}; /* the left's x and y, then the right's */
};

uint64_t ticks_ns()
{
    timespec now{};

    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<uint64_t>(now.tv_sec) * 1000000000U +
           static_cast<uint64_t>(now.tv_nsec);
}

} // namespace

struct Window {
    Input *input = nullptr;
    bool keys[SDL_NUM_SCANCODES] = {};
    SDL_Scancode named[KEY_CODES] = {};
    Pad pads[PADS];
    SDL_AudioDeviceID sound = 0;
    SoundRender render = nullptr;
    void *user = nullptr;
    uint32_t pumps = 0;
    uint64_t leaving = 0; /* since when select and start are down, or 0 */
    int aspect = -1; /* the menu's choices that the game last took */
    int rate = -1;
};

namespace {

/* pass SDL what MiSTer says pad n holds. a pad comes to SDL once it speaks */
void pass(Pad &pad)
{
    if (pad.joystick == nullptr) {
        int at = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                           SDL_CONTROLLER_AXIS_MAX,
                                           SDL_CONTROLLER_BUTTON_MAX, 0);

        pad.joystick = at >= 0 ? SDL_JoystickOpen(at) : nullptr;
        if (pad.joystick == nullptr) {
            return;
        }
        /* a trigger's axis lets go at its least */
        SDL_JoystickSetVirtualAxis(pad.joystick,
                                   SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        SDL_JoystickSetVirtualAxis(pad.joystick,
                                   SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    }
    auto button = [&pad](SDL_GameControllerButton to, bool on) {
        SDL_JoystickSetVirtualButton(pad.joystick, to, on ? 1 : 0);
    };
    auto axis = [&pad](SDL_GameControllerAxis to, int value) {
        SDL_JoystickSetVirtualAxis(pad.joystick, to,
                                   static_cast<Sint16>(value));
    };
    const uint32_t on = pad.buttons;

    for (uint32_t i = 0; i < sizeof BUTTONS / sizeof *BUTTONS; i++) {
        button(BUTTONS[i], (on >> (4 + i) & 1U) != 0);
    }
    /* a direction the stick points in is the stick's */
    button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
           (on & RIGHT) != 0 && pad.stick[0] <= STICK_PRESSES);
    button(SDL_CONTROLLER_BUTTON_DPAD_LEFT,
           (on & LEFT) != 0 && pad.stick[0] >= -STICK_PRESSES);
    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN,
           (on & DOWN) != 0 && pad.stick[1] <= STICK_PRESSES);
    button(SDL_CONTROLLER_BUTTON_DPAD_UP,
           (on & UP) != 0 && pad.stick[1] >= -STICK_PRESSES);
    static const SDL_GameControllerAxis sticks[4] = {
        SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
        SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY};

    for (int i = 0; i < 4; i++) {
        axis(sticks[i], pad.stick[i] * 32767 / 127);
    }
    axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, on & TRIGGER_L ? 32767 : -32768);
    axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, on & TRIGGER_R ? 32767 : -32768);
}

/* take the core's events. it gives true once a pad has held select and start
 * for long enough */
bool take(Window &window)
{
    core::Event e{};
    bool moved[PADS] = {};
    bool leaves = false;

    while (core::event(e)) {
        if (e.type == EVENT_KEY) {
            const SDL_Scancode key = window.named[e.data % KEY_CODES];

            window.keys[key] =
                key != SDL_SCANCODE_UNKNOWN && (e.data & KEY_DOWN) != 0;
            continue;
        }
        if (e.type < EVENT_PADS || e.type >= EVENT_PADS + 2 * PADS) {
            continue;
        }
        const uint32_t n = (e.type - EVENT_PADS) / 2;
        Pad &pad = window.pads[n];
        auto part = [&e](int i) {
            return static_cast<int>(static_cast<int8_t>(e.data >> (8 * i)));
        };

        moved[n] = true;
        if ((e.type - EVENT_PADS) % 2 == 0) {
            pad.buttons = e.data;
        } else if (n == 0) {
            for (int i = 0; i < 4; i++) {
                pad.stick[i] = part(i);
            }
        } else {
            /* a later pad gives one stick an event */
            const int s = e.data >> 16 & 1U ? 2 : 0;

            pad.stick[s] = part(0);
            pad.stick[s + 1] = part(1);
        }
    }
    for (uint32_t i = 0; i < PADS; i++) {
        if (moved[i]) {
            pass(window.pads[i]);
        }
        leaves = leaves || (window.pads[i].buttons & (SELECT | START)) ==
                               (SELECT | START);
    }
    if (!leaves) {
        window.leaving = 0;
        return false;
    }
    if (window.leaving == 0) {
        window.leaving = ticks_ns();
    }
    return ticks_ns() - window.leaving >= LEAVES_NS;
}

/* render what the device's thread asks for, under the host's own rounding,
 * whatever mode that thread holds */
void SDLCALL feed(void *user, Uint8 *out, int bytes)
{
    auto *window = static_cast<Window *>(user);
    static bool placed;

    if (!placed) {
        placed = true;
        core::work(core::Work::SOUND);
    }
#if defined(__aarch64__)
    uint64_t mode = 0;

    __asm__ volatile("mrs %0, fpcr" : "=r"(mode));
    __asm__ volatile("msr fpcr, xzr");
#elif defined(__arm__)
    uint32_t mode = 0;

    __asm__ volatile("vmrs %0, fpscr" : "=r"(mode));
    __asm__ volatile("vmsr fpscr, %0" : : "r"(0));
#endif
    window->render(window->user, reinterpret_cast<int16_t *>(out),
                   static_cast<uint32_t>(bytes / FRAME_BYTES));
#if defined(__aarch64__)
    __asm__ volatile("msr fpcr, %0" : : "r"(mode));
#elif defined(__arm__)
    __asm__ volatile("vmsr fpscr, %0" : : "r"(mode));
#endif
}

} // namespace

Window *window_open(const char *, uint32_t, uint32_t, uint32_t,
                    const char *settings, const Image *, std::string &why)
{
    if (!core::open(why)) {
        return nullptr;
    }
    /* SDL has no window here to have the pads' attention */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) {
        why = SDL_GetError();
        return nullptr;
    }
    Input *input = input_open(settings, why);

    if (input == nullptr) {
        SDL_Quit();
        return nullptr;
    }
    menu::open();
    core::work(core::Work::GAME);
    auto *window = new Window();

    window->input = input;
    for (const Key &k : KEYS) {
        window->named[k.code] = k.key;
    }
    return window;
}

void window_close(Window *window)
{
    if (window == nullptr) {
        return;
    }
    window_sound_close(window);
    input_close(window->input);
    for (Pad &pad : window->pads) {
        if (pad.joystick != nullptr) {
            SDL_JoystickClose(pad.joystick);
        }
    }
    SDL_Quit();
    delete window;
}

void window_alert(const char *title, const char *words)
{
    fprintf(stderr, "%s: %s\n", title, words);
}

const char *const *window_extensions(uint32_t &count)
{
    count = 0;
    return nullptr;
}

bool window_surface(Window *, void *, uint64_t &)
{
    return false;
}

void window_size(Window *, uint32_t &width, uint32_t &height)
{
    width = WIDTH;
    height = HEIGHT;
}

bool window_pump(Window *window)
{
    SDL_Event event;

    /* the player loaded another core: its memory is no longer the game's. the
     * launcher knows this status and leaves that core be */
    if (++window->pumps % PUMPS_A_LOOK == 0 && core::gone()) {
        _exit(75);
    }
    bool quit = take(*window);

    /* a choice goes to the game as it is made */
    menu::look();
    if (menu::aspect() != window->aspect && sa1_wide_set != nullptr) {
        window->aspect = menu::aspect();
        sa1_wide_set(window->aspect);
    }
    if (menu::rate() != window->rate && sa1_fast_set != nullptr) {
        window->rate = menu::rate();
        sa1_fast_set(window->rate);
    }
    quit = menu::quit() || quit;

    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            quit = true;
        } else if (event.type == SDL_CONTROLLERDEVICEADDED &&
                   !SDL_JoystickIsVirtual(event.cdevice.which)) {
            /* a pad that SDL found by itself comes from the core too */
            continue;
        } else if (event.type == SDL_CONTROLLERDEVICEADDED ||
                   event.type == SDL_CONTROLLERDEVICEREMOVED) {
            input_event(window->input, event);
        }
    }
    input_update(window->input, ticks_ns());
    return quit;
}

sa_result window_pad(Window *window, uint32_t port, sa_pad &pad)
{
    if (window == nullptr) {
        return SA_EMPTY;
    }
    return input_pad(window->input, port, window->keys, false, pad);
}

/* MiSTer passes a pad no shaking */
sa_result window_rumble(Window *, uint32_t, uint16_t, uint16_t, uint32_t,
                        uint32_t)
{
    return SA_EMPTY;
}

bool window_sound_open(Window *window, SoundRender render, void *user,
                       std::string &why)
{
    SDL_AudioSpec want{};

    if (window == nullptr || SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        why = window == nullptr ? "no window" : SDL_GetError();
        return false;
    }
    window->render = render;
    window->user = user;
    want.freq = SA_PC_SOUND_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = feed;
    want.userdata = window;
    window->sound = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (window->sound == 0) {
        why = SDL_GetError();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_PauseAudioDevice(window->sound, 0);
    return true;
}

void window_sound_close(Window *window)
{
    if (window == nullptr || window->sound == 0) {
        return;
    }
    SDL_CloseAudioDevice(window->sound);
    window->sound = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

} // namespace pc
