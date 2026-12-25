#include "gl1.h"

#include <dlfcn.h>

namespace gl1 {

#define GL1_DEFINE(name, gives, takes) gives(*name) takes = nullptr;
GL1_CALLS(GL1_DEFINE)
#undef GL1_DEFINE

static void *library = nullptr;

bool load(std::string &why)
{
    if (library != nullptr) {
        return true;
    }
    library = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (library == nullptr) {
        why = std::string("no OpenGL: ") + dlerror();
        return false;
    }
#define GL1_FIND(name, gives, takes)                                           \
    name = reinterpret_cast<gives(*) takes>(dlsym(library, "gl" #name));       \
    if (name == nullptr) {                                                     \
        why = "libGL.so.1 has no gl" #name;                                    \
        return false;                                                          \
    }
    GL1_CALLS(GL1_FIND)
#undef GL1_FIND
    return true;
}

static void (*pinedra_swap)() = nullptr;

/* EGL's, which the toolchain brings no headers for either */
typedef void *Handle;
constexpr int32_t EGL_NONE = 0x3038;
constexpr int32_t EGL_SURFACE_TYPE = 0x3033;
constexpr int32_t EGL_PBUFFER_BIT = 1;
constexpr int32_t EGL_RENDERABLE_TYPE = 0x3040;
constexpr int32_t EGL_OPENGL_BIT = 8;
constexpr int32_t EGL_RED_SIZE = 0x3024;
constexpr int32_t EGL_GREEN_SIZE = 0x3023;
constexpr int32_t EGL_BLUE_SIZE = 0x3022;
constexpr int32_t EGL_ALPHA_SIZE = 0x3021;
constexpr int32_t EGL_DEPTH_SIZE = 0x3025;
constexpr int32_t EGL_WIDTH = 0x3057;
constexpr int32_t EGL_HEIGHT = 0x3056;
constexpr uint32_t EGL_OPENGL_API = 0x30A2;
constexpr uint32_t EGL_PLATFORM_SURFACELESS = 0x31DD;

static bool by_egl(uint32_t width, uint32_t height, std::string &why)
{
    void *egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL);

    if (egl == nullptr) {
        why = std::string("no Pinedra and no EGL: ") + dlerror();
        return false;
    }
#define EGL1_FIND(gives, name, takes)                                          \
    auto name = reinterpret_cast<gives(*) takes>(dlsym(egl, "egl" #name))
    EGL1_FIND(Handle, GetPlatformDisplay, (uint32_t, void *, const intptr_t *));
    EGL1_FIND(uint32_t, Initialize, (Handle, int32_t *, int32_t *));
    EGL1_FIND(uint32_t, BindAPI, (uint32_t));
    EGL1_FIND(uint32_t, ChooseConfig,
              (Handle, const int32_t *, Handle *, int32_t, int32_t *));
    EGL1_FIND(Handle, CreatePbufferSurface, (Handle, Handle, const int32_t *));
    EGL1_FIND(Handle, CreateContext,
              (Handle, Handle, Handle, const int32_t *));
    EGL1_FIND(uint32_t, MakeCurrent, (Handle, Handle, Handle, Handle));
#undef EGL1_FIND
    const int32_t wants[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                             EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
                             EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                             EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                             EGL_DEPTH_SIZE, 24, EGL_NONE};
    const int32_t size[] = {EGL_WIDTH, static_cast<int32_t>(width), EGL_HEIGHT,
                            static_cast<int32_t>(height), EGL_NONE};
    Handle config = nullptr;
    int32_t count = 0;

    why = "EGL makes no OpenGL context off the screen";
    if (GetPlatformDisplay == nullptr || Initialize == nullptr ||
        BindAPI == nullptr || ChooseConfig == nullptr ||
        CreatePbufferSurface == nullptr || CreateContext == nullptr ||
        MakeCurrent == nullptr) {
        return false;
    }
    Handle display = GetPlatformDisplay(EGL_PLATFORM_SURFACELESS, nullptr,
                                        nullptr);

    if (display == nullptr || !Initialize(display, nullptr, nullptr) ||
        !BindAPI(EGL_OPENGL_API) ||
        !ChooseConfig(display, wants, &config, 1, &count) || count == 0) {
        return false;
    }
    Handle surface = CreatePbufferSurface(display, config, size);
    Handle context = CreateContext(display, config, nullptr, nullptr);

    if (surface == nullptr || context == nullptr ||
        !MakeCurrent(display, surface, surface, context)) {
        return false;
    }
    why.clear();
    return true;
}

bool headless(uint32_t width, uint32_t height, std::string &why)
{
    auto open = reinterpret_cast<int (*)(int, int)>(
        dlsym(library, "pnd_gl_open"));

    if (open == nullptr) {
        return by_egl(width, height, why);
    }
    pinedra_swap = reinterpret_cast<void (*)()>(dlsym(library, "pnd_gl_swap"));
    if (pinedra_swap == nullptr ||
        open(static_cast<int>(width), static_cast<int>(height)) == 0) {
        why = "no Pinedra core is loaded";
        return false;
    }
    return true;
}

void swap()
{
    if (pinedra_swap != nullptr) {
        pinedra_swap();
    }
}

} // namespace gl1
