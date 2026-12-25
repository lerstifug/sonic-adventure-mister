/* window.h over SDL2, as handhelds bring it, with a context of OpenGL ES 3,
 * or under SA_GL1 as Pinedra brings it for the MiSTer, with OpenGL 1.4's.
 * input.cpp's pads come through SDL3/SDL.h here. holding select and start
 * ends the game, as a handheld has no window to close */
#include "window.h"

#include <SDL2/SDL.h>
#include <time.h>
#ifdef SA_GL1
#include <sched.h>
#endif

#include "gles.h"
#include "input.h"
#include "pvr.h"
#include "sa_pc.h"

namespace pc {

struct Window {
    SDL_Window *window;
    SDL_GLContext context;
    Input *input;
    SDL_AudioDeviceID sound;
    SoundRender render;
    void *user;
};

namespace {

uint64_t ticks_ns()
{
    timespec now{};

    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<uint64_t>(now.tv_sec) * 1000000000U +
           static_cast<uint64_t>(now.tv_nsec);
}

/* whether any pad holds select and start */
bool leaves()
{
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        SDL_GameController *pad =
            SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));

        if (pad != nullptr &&
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) &&
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)) {
            return true;
        }
    }
    return false;
}

} // namespace

Window *window_open(const char *title, uint32_t width, uint32_t height,
                    uint32_t flags, const char *settings, const Image *icon,
                    std::string &why)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        why = SDL_GetError();
        return nullptr;
    }
    Input *input = input_open(settings, why);

    if (input == nullptr) {
        SDL_Quit();
        return nullptr;
    }
#ifndef SA_GL1
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    /* with no desktop, the window is the screen */
    const char *driver = SDL_GetCurrentVideoDriver();
    bool whole = (flags & SA_PC_FULLSCREEN) != 0 ||
                 (driver != nullptr && SDL_strcasecmp(driver, "kmsdrm") == 0);
    SDL_Window *made = SDL_CreateWindow(
        title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        static_cast<int>(width), static_cast<int>(height),
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
            (whole ? static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0));

    if (made == nullptr) {
        why = SDL_GetError();
        input_close(input);
        SDL_Quit();
        return nullptr;
    }
    if (icon != nullptr) {
        SDL_Surface *picture = SDL_CreateRGBSurfaceWithFormatFrom(
            const_cast<uint8_t *>(icon->rgba.data()),
            static_cast<int>(icon->width), static_cast<int>(icon->height), 32,
            static_cast<int>(icon->width * 4), SDL_PIXELFORMAT_RGBA32);

        if (picture != nullptr) {
            SDL_SetWindowIcon(made, picture);
            SDL_FreeSurface(picture);
        }
    }
    if (whole) {
        SDL_ShowCursor(SDL_DISABLE);
    }
    return new Window{made, nullptr, input, 0, nullptr, nullptr};
}

void window_close(Window *window)
{
    if (window == nullptr) {
        return;
    }
    window_sound_close(window);
    window_context_end(window);
    input_close(window->input);
    SDL_DestroyWindow(window->window);
    SDL_Quit();
    delete window;
}

bool window_context(Window *window, bool vsync, std::string &why)
{
    window->context = SDL_GL_CreateContext(window->window);
    if (window->context == nullptr) {
        why = std::string("no OpenGL context: ") + SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(window->window, window->context);
    SDL_GL_SetSwapInterval(vsync ? 1 : 0);
    return true;
}

void window_context_end(Window *window)
{
    if (window->context != nullptr) {
        SDL_GL_DeleteContext(window->context);
        window->context = nullptr;
    }
}

void window_swap(Window *window)
{
    SDL_GL_SwapWindow(window->window);
}

void window_alert(const char *title, const char *words)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, words, nullptr);
}

/* Vulkan's, which no raster here asks for */
const char *const *window_extensions(uint32_t &count)
{
    count = 0;
    return nullptr;
}

bool window_surface(Window *, void *, uint64_t &)
{
    return false;
}

void window_size(Window *window, uint32_t &width, uint32_t &height)
{
    int w = 0;
    int h = 0;

    SDL_GL_GetDrawableSize(window->window, &w, &h);
    width = static_cast<uint32_t>(w);
    height = static_cast<uint32_t>(h);
}

bool window_pump(Window *window)
{
    SDL_Event event;
    bool quit = false;

    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            quit = true;
        } else if (event.type == SDL_CONTROLLERDEVICEADDED ||
                   event.type == SDL_CONTROLLERDEVICEREMOVED) {
            input_event(window->input, event);
        } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0 &&
                   (event.key.keysym.sym == SDLK_F11 ||
                    (event.key.keysym.sym == SDLK_RETURN &&
                     (event.key.keysym.mod & KMOD_ALT) != 0))) {
            bool on = (SDL_GetWindowFlags(window->window) &
                       SDL_WINDOW_FULLSCREEN) != 0;

            SDL_SetWindowFullscreen(
                window->window,
                on ? 0 : static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP));
        }
    }
    input_update(window->input, ticks_ns());
    return quit || leaves();
}

sa_result window_pad(Window *window, uint32_t port, sa_pad &pad)
{
    if (window == nullptr) {
        return SA_EMPTY;
    }
    static_assert(sizeof(bool) == sizeof(Uint8), "SDL2's keys read as bool");
    return input_pad(window->input, port,
                     reinterpret_cast<const bool *>(
                         SDL_GetKeyboardState(nullptr)),
                     (SDL_GetModState() & KMOD_ALT) != 0, pad);
}

sa_result window_rumble(Window *window, uint32_t port, uint16_t low,
                        uint16_t high, uint32_t ms, uint32_t fade_ms)
{
    if (window == nullptr) {
        return SA_EMPTY;
    }
    return input_rumble(window->input, port, low, high, ms, fade_ms,
                        ticks_ns());
}

namespace {

constexpr int FRAME_BYTES = 2 * sizeof(int16_t);

/* render what the device's thread asks for, under the host's own rounding,
 * whatever mode that thread holds */
void SDLCALL feed(void *user, Uint8 *out, int bytes)
{
    auto *window = static_cast<Window *>(user);
#ifdef SA_GL1
    /* the game's thread fills the MiSTer's core 0, which this thread would
     * inherit. Pinedra's driver on core 1 has room */
    static bool moved;

    if (!moved) {
        cpu_set_t cores;

        moved = true;
        CPU_ZERO(&cores);
        CPU_SET(1, &cores);
        sched_setaffinity(0, sizeof cores, &cores);
    }
#endif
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
    /* SDL turns these frames into whatever the device takes */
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
