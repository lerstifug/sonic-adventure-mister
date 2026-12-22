/* the raster of raster.h over OpenGL ES 3, for handhelds whose GPU has no
 * Vulkan. it has no per-pixel lists: a picture's batches blend in the order
 * they come, so the backend has the scene sort its triangles
 * (SA_PC_BLEND_TRIANGLE). batches of one state are drawn as one where that
 * leaves the picture the same (group).
 *
 * a window's picture is drawn straight to the window, at the size it shows.
 * under readback, and headless, it is drawn off the screen at WIDTH by
 * HEIGHT. off the screen the picture's top row is GL's row 0, so a read
 * needs no turn. RasterOptions' resolution and device go unread.
 *
 * textures of one size share pages, each a texture array, and a corner names
 * its layer. so batches that differ only in their texture can go as one
 * draw. ARM's driver for the Mali-G31 takes longer over each draw the more a
 * picture holds: 0.04 ms at 350 draws, and 0.44 ms at 2000.
 *
 * every GL call is made on a thread of the raster's own, which holds the
 * context: a handheld's driver and its wait for the display take most of a
 * frame, and the game goes on meanwhile. the raster's callers leave it jobs,
 * done in order. a picture counts as retired once its job is done, as its
 * jobs own all they read */
#include "raster.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "gles.h"

/* EGL_MESA_platform_surfaceless's, which old headers lack */
#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

namespace pc {

namespace {

/* draw.vert's work. depth is 1/z: GL's clip space runs from -w to w, where
 * Vulkan's runs from 0, so z is 2 - w. GL ES has no clip distance to clip a
 * batch at the picture's near_z. such a batch gives near over z as its depth,
 * which clips at 1, and its depth range brings that back to 1/z */
const char VERTEX[] = R"(#version 300 es
precision highp float;
layout(std140) uniform Picture {
    vec4 view[3];
    vec4 project;
    vec4 fog_color;
    vec4 fog;
    vec4 table[64];
} picture;
uniform float near;
uniform float turn;
layout(location = 0) in vec3 at;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 base;
layout(location = 3) in vec4 offset;
layout(location = 4) in ivec2 place; // a Corner's code, and the bias by 256
out highp vec2 out_uv;
out mediump vec4 out_base;
out mediump vec4 out_offset;
flat out mediump vec3 out_place; // the layer, the bias and the unit
flat out mediump vec4 out_way; // 1 for each of CODE_TABLE to CODE_ADD
void main()
{
    vec3 view = at;
    vec2 screen;

    int code = place.x;

    if ((code & 1024) == 0) {
        vec4 p = vec4(at, 1.0);
        view = vec3(dot(picture.view[0], p), dot(picture.view[1], p),
                    dot(picture.view[2], p));
        screen = picture.project.xy * view.xy + picture.project.zw * view.z;
    } else {
        screen = at.xy * view.z;
    }
    gl_Position = vec4(screen.x / 320.0 - view.z,
                       (screen.y / 240.0 - view.z) * turn,
                       2.0 * near - view.z, view.z);
    out_uv = uv;
    out_base = base;
    out_offset = offset;
    out_place = vec3(code & 63, float(place.y) / 256.0, code >> 6 & 15);
    out_way = vec4(code >> 11 & 1, code >> 12 & 1, code >> 13 & 1,
                   code >> 14 & 1);
}
)";

/* draw.frag's work. each program holds one way through it, by the names
 * defined ahead of it, so a fragment tests nothing */
const char FRAGMENT[] = R"(
precision mediump float;
#if FOG == 0 || FOG == 3 || MIXED
layout(std140) uniform Picture {
    highp vec4 view[3];
    highp vec4 project;
    highp vec4 fog_color;
    highp vec4 fog;
    highp vec4 table[64];
} picture;
highp float fog_alpha()
{
    highp float z = clamp(gl_FragCoord.w * picture.fog.x, 1.0, 255.9999);
    highp float e = floor(log2(z));
    highp float m = z * 16.0 / exp2(e) - 16.0;
    int index = clamp(int(floor(m) + e * 16.0), 0, 127);
    highp vec4 pair = picture.table[index >> 1];
    highp vec2 entry = (index & 1) == 0 ? pair.xy : pair.zw;
    return mix(entry.x, entry.y, fract(m)) / 255.0;
}
#endif
uniform vec4 fog_color;
#if MIXED
uniform mediump sampler2DArray texel[4];
#define TAKE(i) t = texture(texel[i], vec3(out_uv, out_place.x), out_place.y)
flat in vec4 out_way;
#else
uniform mediump sampler2DArray texel;
#endif
uniform float opaque;
in highp vec2 out_uv;
in vec4 out_base;
in vec4 out_offset;
flat in vec3 out_place;
layout(location = 0) out vec4 color;
#if MIXED
/* what a program of one way does by its defines, by each corner's code. a
 * corner's colors already leave out a decal's base, an offset not taken and
 * a fog not the corner's (Corner) */
void main()
{
    vec4 c = out_base;

    /* a triangle has one unit, so a quad's texels take one branch */
    if (out_place.z < 3.5) {
        vec4 t;

        if (out_place.z < 1.5) {
            if (out_place.z < 0.5) TAKE(0); else TAKE(1);
        } else {
            if (out_place.z < 2.5) TAKE(2); else TAKE(3);
        }
        t.a = max(t.a, out_way.y);
        c = t * out_base;
        c.rgb = min(c.rgb + out_offset.rgb, vec3(1.0));
    }
    c.rgb = mix(c.rgb, fog_color.rgb, out_offset.a);
    if (out_way.x > 0.5) {
        c.rgb = mix(c.rgb, fog_color.rgb, fog_alpha());
    }
    /* GL adds the color and takes 1 - alpha of what lies there */
    color = vec4(c.rgb * mix(1.0, c.a, out_way.z), c.a * (1.0 - out_way.w));
}
#else
void main()
{
    vec4 c = out_base;
#if TEXTURE
    vec4 t;
    t = texture(texel, vec3(out_uv, out_place.x), out_place.y);
    t.a = max(t.a, opaque);
#if DECAL
    c = t;
#else
    c = t * out_base;
#endif
#if OFFSET
    c.rgb = min(c.rgb + out_offset.rgb, vec3(1.0));
#endif
#endif
#if FOG == 0
    c.rgb = mix(c.rgb, fog_color.rgb, fog_alpha());
#elif FOG == 1
    c.rgb = mix(c.rgb, fog_color.rgb, out_offset.a);
#elif FOG == 3
    c = vec4(fog_color.rgb, fog_alpha());
#endif
    color = c;
}
#endif
)";

/* a program for each of the four fog modes, untextured, then for each
 * textured with a decal or not and an offset or not */
constexpr uint32_t SINGLES = 4 * 5;
/* then the one that takes corners of any way, but fog mode 3's, and of several
 * texture units */
constexpr uint32_t MIXED = SINGLES;
constexpr uint32_t PROGRAMS = SINGLES + 1;
uint32_t program_of(uint32_t flags)
{
    uint32_t fog = (flags >> BATCH_FOG_SHIFT) & 3U;
    uint32_t way = 0;

    if (flags & BATCH_TEXTURE) {
        way = 1 + (flags & BATCH_DECAL ? 1U : 0U) +
              (flags & BATCH_OFFSET ? 2U : 0U);
    }
    return way * 4 + fog;
}

struct Program {
    GLuint name = 0;
    GLint near = -1, turn = -1, fog_color = -1, opaque = -1;
    /* what its uniforms hold. no batch sets a value below -99 */
    float held_near = -100, held_opaque = -100;
    uint64_t picture = 0; /* the picture turn and fog_color are for */
};

/* a corner's code: its texture's layer in the low 6 bits, its texture unit in
 * the next 4, then these. the shaders know them by number */
constexpr uint32_t CODE_UNIT_SHIFT = 6;
constexpr uint32_t CODE_SCREEN = 1024; /* it lies on the screen */
constexpr uint32_t CODE_TABLE = 2048;  /* the fog table's fog */
constexpr uint32_t CODE_OPAQUE = 4096; /* its texels' alpha is 1 */
constexpr uint32_t CODE_SCALE = 8192;  /* its color times its alpha */
constexpr uint32_t CODE_ADD = 16384;   /* what lies there stays whole */

/* a corner as the device takes it: the scene's, its code, and the bias a D
 * adjust gives, by 256. in a mixed group its base is white for a decal, and
 * its offset has no color it doesn't add and no alpha but a fog's */
struct Corner {
    Vertex vertex;
    int16_t code, bias;
};

/* the texture units a draw may take: the shader's texel[4]. a corner of none
 * has UNITS for its unit. 8 would save some 30 draws of 75 */
constexpr uint32_t UNITS = 4;

/* an array of textures of one size, each a layer. PAGE_BYTES holds a few
 * dozen of the usual sizes */
constexpr size_t PAGE_BYTES = 4U << 20;
constexpr uint32_t PAGE_LAYERS = 64; /* the shader's, a unit's share */
struct Page {
    GLuint name = 0;
    uint32_t width = 0, height = 0;
    GLsizei levels = 1;
    uint32_t layers = 0;
    std::vector<uint16_t> free; /* its layers no texture has */
};

/* the bias of a sample's D adjust: each level halves the texels, so an adjust
 * adds its log2. an adjust of 0 keeps to the largest level */
int16_t bias_of(uint32_t sample)
{
    uint32_t adjust = (sample & SAMPLE_ADJUST) >> SAMPLE_ADJUST_SHIFT;

    if (adjust == 0) {
        return -15 * 256;
    }
    return static_cast<int16_t>(lrintf(
        256.0F * log2f(static_cast<float>(adjust) /
                       static_cast<float>(ADJUST_ONE))));
}

/* the next level of an image of w by h RGBA texels, each the mean of the 2 by
 * 2 it covers. an odd side's last texel covers itself */
std::vector<uint8_t> halved(const uint8_t *from, uint32_t w, uint32_t h)
{
    uint32_t across = std::max(w / 2, 1U);
    uint32_t down = std::max(h / 2, 1U);
    std::vector<uint8_t> out(static_cast<size_t>(across) * down * 4);

    for (uint32_t y = 0; y < down; y++) {
        const uint8_t *a = from + static_cast<size_t>(y) * 2 * w * 4;
        const uint8_t *b = h > 1 ? a + static_cast<size_t>(w) * 4 : a;
        uint8_t *to = &out[static_cast<size_t>(y) * across * 4];
        uint32_t right = w > 1 ? 4 : 0;

        for (uint32_t x = 0; x < across; x++, a += 8, b += 8, to += 4) {
            for (uint32_t c = 0; c < 4; c++) {
                to[c] = static_cast<uint8_t>(
                    (a[c] + a[c + right] + b[c] + b[c + right] + 2) / 4);
            }
        }
    }
    return out;
}

struct Texture {
    uint32_t page = ~0U;
    uint16_t layer = 0;
};

struct Frame {
    GLsync fence = nullptr;
    GLuint vertices = 0;
    GLuint uniform = 0;
    GLuint pixels = 0; /* the picture's read, under readback */
    GLsizeiptr room = 0; /* the vertices' bytes */
    bool sent = false;
    /* what submit was given */
    PictureUniform picture;
    uint32_t clear = 0;
    std::vector<Vertex> corners;
    std::vector<Batch> batches;
    bool wide = false;
    uint32_t pending = 0; /* its jobs not done, under the raster's lock */
};

/* a PowerVR blend instruction as GL's factor. 2 and 3 take the other one's
 * color, and GL takes its alpha for alpha */
GLenum factor(uint32_t instruction, bool source)
{
    static const GLenum rest[4] = {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                   GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA};

    switch (instruction & 7) {
    case 0:
        return GL_ZERO;
    case 1:
        return GL_ONE;
    case 2:
        return source ? GL_DST_COLOR : GL_SRC_COLOR;
    case 3:
        return source ? GL_ONE_MINUS_DST_COLOR : GL_ONE_MINUS_SRC_COLOR;
    default:
        return rest[(instruction & 7) - 4];
    }
}

GLenum compare(uint32_t mode)
{
    static const GLenum ways[8] = {GL_NEVER,   GL_LESS,     GL_EQUAL,
                                   GL_LEQUAL,  GL_GREATER,  GL_NOTEQUAL,
                                   GL_GEQUAL,  GL_ALWAYS};

    return ways[mode & 7];
}

/* the bits of sample a sampler takes. the D adjust is a corner's bias */
uint32_t sampler_of(uint32_t sample)
{
    uint32_t filter = sample_of(sample & SAMPLE_FILTER, 0);

    return (sample & (SAMPLE_CLAMP_U | SAMPLE_CLAMP_V | SAMPLE_FLIP_U |
                      SAMPLE_FLIP_V)) |
           filter;
}

bool holds(const char *list, const char *name)
{
    size_t length = strlen(name);

    for (const char *at = list; at != nullptr && *at != '\0';) {
        const char *end = strchr(at, ' ');
        size_t here = end != nullptr ? static_cast<size_t>(end - at) : strlen(at);

        if (here == length && memcmp(at, name, length) == 0) {
            return true;
        }
        at = end != nullptr ? end + 1 : nullptr;
    }
    return false;
}

/* the parts of the picture some triangles may touch, a bit for each 32 by 32
 * pixels */
struct Tiles {
    static constexpr uint32_t ACROSS = WIDTH / 32, DOWN = HEIGHT / 32;
    static constexpr uint32_t WORDS = (ACROSS * DOWN + 63) / 64;
    uint64_t bits[WORDS] = {};

    bool any() const
    {
        uint64_t all = 0;

        for (uint64_t b : bits) {
            all |= b;
        }
        return all != 0;
    }
    bool meets(const Tiles &other) const
    {
        uint64_t both = 0;

        for (uint32_t i = 0; i < WORDS; i++) {
            both |= bits[i] & other.bits[i];
        }
        return both != 0;
    }
    void join(const Tiles &other)
    {
        for (uint32_t i = 0; i < WORDS; i++) {
            bits[i] |= other.bits[i];
        }
    }
    /* the pixels from left to right and top to bottom, and one more each
     * way */
    void box(float left, float top, float right, float bottom)
    {
        if (!(right >= -1.0F && bottom >= -1.0F && left <= WIDTH + 1.0F &&
              top <= HEIGHT + 1.0F)) {
            return;
        }
        auto tile = [](float at, uint32_t most) {
            return at <= 0.0F ? 0U
                              : std::min(static_cast<uint32_t>(
                                             std::min(at, 4096.0F)) / 32,
                                         most - 1);
        };
        uint32_t x0 = tile(left - 1.0F, ACROSS);
        uint32_t x1 = tile(right + 1.0F, ACROSS);
        uint32_t y1 = tile(bottom + 1.0F, DOWN);

        for (uint32_t y = tile(top - 1.0F, DOWN); y <= y1; y++) {
            for (uint32_t i = y * ACROSS + x0; i <= y * ACROSS + x1; i++) {
                bits[i / 64] |= 1ULL << (i % 64);
            }
        }
    }
};

/* batches of one state drawn as one, in the order they came. a driver on a
 * handheld's CPU takes tens of microseconds for a draw, and a picture has
 * thousands of batches, most a triangle or two of the blend list */
struct Group {
    State state; /* what every batch of it shares */
    /* its first batch's flags and blend. mixed is set once another's differ */
    uint32_t flags = 0;
    uint8_t src = 0, dst = 0;
    bool mixed = false;
    uint32_t head = 0, tail = 0; /* its first and last batch */
    uint32_t first = 0, count = 0; /* its corners, as sent */
    Tiles tiles; /* the parts of the screen it may touch */
    /* the page and sampler of each texture unit it takes */
    uint32_t units = 0;
    uint32_t page[UNITS], sample[UNITS];

    /* the unit that holds page and sample, made where there is room, or
     * UNITS */
    uint32_t unit(uint32_t of_page, uint32_t of_sample)
    {
        uint32_t i = 0;

        while (i < units && (page[i] != of_page || sample[i] != of_sample)) {
            i++;
        }
        if (i == units && units < UNITS) {
            page[i] = of_page;
            sample[i] = of_sample;
            units++;
        }
        return i;
    }
};
constexpr uint32_t LAST = ~0U;
/* the groups a batch may pass on its way back to its own state's */
constexpr uint32_t PASSED = 256;

bool same(const State &a, const State &b)
{
    return memcmp(&a, &b, sizeof a) == 0;
}

/* an opaque batch the depth test alone settles, whatever order it draws in.
 * only corners of one depth can tell */
bool settled(const State &s)
{
    return s.blend == 0 && s.depth == SA_DEPTH_GEQUAL && s.depth_write != 0;
}

/* a fog the mixed program takes */
bool mixes(uint32_t flags)
{
    return ((flags >> BATCH_FOG_SHIFT) & 3U) != 3U;
}

/* a blend that adds the source, times its alpha or not, to what lies there,
 * times 1 less that alpha or not. one GL blend does them all, by the corner's
 * code */
bool folds(const State &s)
{
    return s.blend != 0 &&
           (s.src == SA_BLEND_ONE || s.src == SA_BLEND_SRC_ALPHA) &&
           (s.dst == SA_BLEND_ONE || s.dst == SA_BLEND_INV_SRC_ALPHA);
}

uint64_t clock_ns()
{
    timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000000000U +
           static_cast<uint64_t>(t.tv_nsec);
}

/* what the pictures since the last report took. SA_GLES_TIMES in the
 * environment asks for them on stderr */
enum Step { WAIT, GROUP, COPY, DRAW, FINISH, SWAP, TEXTURE, STEPS };
constexpr uint32_t REPORT = 300; /* pictures to a report */
constexpr uint32_t FINISHED = 32; /* one in this many waits for the device */
struct Times {
    uint64_t sum[STEPS] = {}, most[STEPS] = {};
    uint64_t batches = 0, groups = 0, corners = 0, slowest = 0, slowest_at = 0;
    uint64_t most_groups = 0, slowest_groups = 0;
    uint32_t pictures = 0, finished = 0, textures = 0;
    /* the draw step alone: its start, then its slowest draw */
    uint64_t setup = 0;
    uint64_t slow_ns = 0, slow_bind_ns = 0;
    uint32_t slow_count = 0, slow_flags = 0;
    uint64_t user_us = 0, system_us = 0;
    uint64_t start = clock_ns(); /* when they began */
    long faults = 0, waits = 0, preempted = 0;

    void add(Step step, uint64_t ns)
    {
        sum[step] += ns;
        most[step] = ns > most[step] ? ns : most[step];
    }
};

} // namespace

struct Raster::Impl {
    Window *window = nullptr;
    bool readback = false;
    bool wide = false; /* the caller's: each picture takes it along */
    bool timing = false;
    /* the thread, its jobs, and what the lock guards with them */
    std::thread thread;
    std::mutex lock;
    std::condition_variable work, done;
    std::deque<std::function<void()>> jobs;
    bool stop = false;
    std::string fault; /* broken, for the callers */
    size_t held = 0; /* the bytes of the images that wait */
    /* the callers' own: the textures' indices */
    uint32_t named = 0;
    std::vector<uint32_t> free_names;
    Times times;
    std::vector<Group> groups;
    std::vector<uint32_t> next; /* the batch after each in its group */
    std::vector<uint8_t> unit; /* and the texture unit each takes there */
    std::unordered_map<uint64_t, uint32_t> settled_groups;
    std::string broken;
    std::string device;
    /* headless */
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    bool current = false; /* a context is this thread's */
    /* off the screen */
    GLuint target = 0, color = 0, depth = 0;
    GLuint array = 0;
    Program programs[PROGRAMS];
    std::vector<Texture> textures;
    std::vector<Page> pages;
    bool drawing = false; /* the device may still read a page */
    std::map<uint32_t, GLuint> samplers;
    std::vector<Frame> frames;
    uint64_t pictures = 0;

    bool headless(std::string &why);
    bool open_display(EGLDisplay to);
    bool build(std::string &why);
    bool make_target(std::string &why);
    GLuint sampler(uint32_t sample);
    void group(const PictureUniform &picture,
               const std::vector<Vertex> &vertices,
               const std::vector<Batch> &batches);
    void report();
    void run();
    void post(std::function<void()> job);
    void call(const std::function<void()> &job);
    void finish();
    void fail(const std::string &why);
    bool start(const RasterOptions &options, std::string &why);
    void texture(uint32_t at, const Image &image);
    void forget(uint32_t at);
    uint32_t page_for(uint32_t width, uint32_t height);
    void draw(Frame &f);
    void region(bool wide_picture, GLint &x, GLint &y, GLsizei &w,
                GLsizei &h) const;
    void end();
};

/* take display, with a context of OpenGL ES 3 that needs no window */
bool Raster::Impl::open_display(EGLDisplay to)
{
    const EGLint asked[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                            EGL_SURFACE_TYPE, 0, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint count = 0;

    if (to == EGL_NO_DISPLAY || !eglInitialize(to, nullptr, nullptr)) {
        return false;
    }
    if (eglBindAPI(EGL_OPENGL_ES_API) &&
        eglChooseConfig(to, asked, &config, 1, &count) && count > 0) {
        context = eglCreateContext(to, config, EGL_NO_CONTEXT, version);
    }
    if (context != EGL_NO_CONTEXT &&
        !holds(eglQueryString(to, EGL_EXTENSIONS),
               "EGL_KHR_surfaceless_context")) {
        surface = eglCreatePbufferSurface(to, config, size);
    }
    if (context == EGL_NO_CONTEXT ||
        !eglMakeCurrent(to, surface, surface, context)) {
        if (context != EGL_NO_CONTEXT) {
            eglDestroyContext(to, context);
        }
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
        eglTerminate(to);
        return false;
    }
    display = to;
    current = true;
    return true;
}

/* a context with no window, on Mesa's display of none alone. ARM's driver
 * has none, and its other ways open the screen's device: on an RK3326 under
 * PAN4ELEC's kernel 4.4, that crashed the kernel's display driver while the
 * menu held the screen, and nothing drew until the handheld restarted. so a
 * handheld draws through its window alone */
bool Raster::Impl::headless(std::string &why)
{
    auto platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    const char *client = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);

    if (platform != nullptr && client != nullptr &&
        holds(client, "EGL_MESA_platform_surfaceless") &&
        open_display(platform(EGL_PLATFORM_SURFACELESS_MESA, nullptr,
                              nullptr))) {
        return true;
    }
    why = "OpenGL ES without a window needs Mesa's driver";
    return false;
}

bool Raster::Impl::build(std::string &why)
{
    auto compile = [&](GLenum kind, const std::string &text) {
        GLuint shader = glCreateShader(kind);
        const char *source = text.c_str();
        GLint took = 0;

        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glGetShaderiv(shader, GL_COMPILE_STATUS, &took);
        if (took == 0) {
            char log[512] = "";

            glGetShaderInfoLog(shader, sizeof log, nullptr, log);
            why = std::string("a shader won't compile: ") + log;
            glDeleteShader(shader);
            shader = 0;
        }
        return shader;
    };
    GLuint vertex = compile(GL_VERTEX_SHADER, VERTEX);

    if (vertex == 0) {
        return false;
    }
    for (uint32_t i = 0; i < PROGRAMS; i++) {
        uint32_t way = i % SINGLES / 4;

        auto define = [](const char *name, uint32_t value) {
            return std::string("#define ") + name + " " +
                   std::to_string(value) + "\n";
        };
        std::string text = "#version 300 es\n" + define("FOG", i % 4) +
                           define("TEXTURE", way != 0) +
                           define("MIXED", i == MIXED) +
                           define("DECAL", way != 0 && ((way - 1) & 1) != 0) +
                           define("OFFSET", way != 0 && ((way - 1) & 2) != 0) +
                           FRAGMENT;
        GLuint fragment = compile(GL_FRAGMENT_SHADER, text);
        Program &p = programs[i];
        GLint took = 0;

        if (fragment == 0) {
            glDeleteShader(vertex);
            return false;
        }
        p.name = glCreateProgram();
        glAttachShader(p.name, vertex);
        glAttachShader(p.name, fragment);
        glLinkProgram(p.name);
        glDeleteShader(fragment);
        glGetProgramiv(p.name, GL_LINK_STATUS, &took);
        if (took == 0) {
            char log[512] = "";

            glGetProgramInfoLog(p.name, sizeof log, nullptr, log);
            why = std::string("a program won't link: ") + log;
            glDeleteShader(vertex);
            return false;
        }
        glUniformBlockBinding(p.name, glGetUniformBlockIndex(p.name, "Picture"),
                              0);
        p.near = glGetUniformLocation(p.name, "near");
        p.turn = glGetUniformLocation(p.name, "turn");
        p.fog_color = glGetUniformLocation(p.name, "fog_color");
        p.opaque = glGetUniformLocation(p.name, "opaque");
        glUseProgram(p.name);
        const GLint units[UNITS] = {0, 1, 2, 3};

        glUniform1iv(glGetUniformLocation(p.name, "texel"),
                     i == MIXED ? static_cast<GLsizei>(UNITS) : 1, units);
    }
    glDeleteShader(vertex);
    return true;
}

bool Raster::Impl::make_target(std::string &why)
{
    glGenFramebuffers(1, &target);
    glGenRenderbuffers(1, &color);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, WIDTH, HEIGHT);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, WIDTH, HEIGHT);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                              GL_RENDERBUFFER, depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        why = "the device won't draw off the screen";
        return false;
    }
    return true;
}

GLuint Raster::Impl::sampler(uint32_t sample)
{
    uint32_t key = sampler_of(sample);
    auto found = samplers.find(key);

    if (found != samplers.end()) {
        return found->second;
    }
    uint32_t filter = key & SAMPLE_FILTER;
    bool point = filter == SA_FILTER_POINT;
    GLuint made = 0;
    auto wrap = [&](uint32_t clamp, uint32_t flip) {
        return key & clamp  ? GL_CLAMP_TO_EDGE
               : key & flip ? GL_MIRRORED_REPEAT
                            : GL_REPEAT;
    };

    glGenSamplers(1, &made);
    glSamplerParameteri(made, GL_TEXTURE_MAG_FILTER,
                        point ? GL_NEAREST : GL_LINEAR);
    glSamplerParameteri(made, GL_TEXTURE_MIN_FILTER,
                        point ? GL_NEAREST_MIPMAP_NEAREST
                        : filter == SA_FILTER_TRILINEAR
                            ? GL_LINEAR_MIPMAP_LINEAR
                            : GL_LINEAR_MIPMAP_NEAREST);
    glSamplerParameteri(made, GL_TEXTURE_WRAP_S,
                        wrap(SAMPLE_CLAMP_U, SAMPLE_FLIP_U));
    glSamplerParameteri(made, GL_TEXTURE_WRAP_T,
                        wrap(SAMPLE_CLAMP_V, SAMPLE_FLIP_V));
    samplers[key] = made;
    return made;
}

/* the parts of the picture count corners' triangles may touch. a triangle
 * that crosses the plane at near_z shows only what lies ahead of it. nearest
 * is set to the least z of a corner */
static Tiles tiles_of(const PictureUniform &picture, const Vertex *corners,
                      uint32_t count, bool screen, float near_z,
                      float &nearest)
{
    Tiles out;

    nearest = 1e9F;
    for (uint32_t t = 0; t + 2 < count; t += 3) {
        float left = 1e9F, top = 1e9F, right = -1e9F, bottom = -1e9F;
        float eye[3][3];
        auto touch = [&](float x, float y) {
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        };
        auto show = [&](float x, float y, float z) {
            touch(picture.project[0] * x / z + picture.project[2],
                  picture.project[1] * y / z + picture.project[3]);
        };

        for (int k = 0; k < 3; k++) {
            const float *p = corners[t + k].at;

            if (screen) {
                /* one nearer than the plane may be clipped, never moved */
                touch(p[0], p[1]);
                nearest = std::min(nearest, p[2]);
                continue;
            }
            for (int j = 0; j < 3; j++) {
                const float *v = &picture.view[j * 4];

                eye[k][j] = v[0] * p[0] + v[1] * p[1] + v[2] * p[2] + v[3];
            }
            nearest = std::min(nearest, eye[k][2]);
            if (eye[k][2] >= near_z) {
                show(eye[k][0], eye[k][1], eye[k][2]);
            }
        }
        for (int k = 0; k < 3 && !screen; k++) {
            const float *a = eye[k];
            const float *b = eye[(k + 1) % 3];

            if ((a[2] >= near_z) != (b[2] >= near_z)) {
                float part = (near_z - a[2]) / (b[2] - a[2]);

                show(a[0] + (b[0] - a[0]) * part, a[1] + (b[1] - a[1]) * part,
                     near_z);
            }
        }
        if (left <= right) {
            out.box(left, top, right, bottom);
        }
    }
    return out;
}

/* gather the batches in groups. a settled batch joins its state's group since
 * the last batch that was not. any other joins an earlier group only past
 * groups it shares no pixel with, so the picture stays the same. a batch
 * wholly off the picture goes undrawn */
void Raster::Impl::group(const PictureUniform &picture,
                         const std::vector<Vertex> &vertices,
                         const std::vector<Batch> &batches)
{
    const float picture_near = std::max(picture.fog[1], 1.0F);
    uint32_t floor = 0; /* the first group a batch may join or pass */
    /* folded blends leave another alpha there, which only these read */
    bool fold = true;

    for (const Batch &b : batches) {
        fold = fold && (b.state.blend == 0 ||
                        ((b.state.src & 7) < SA_BLEND_DST_ALPHA &&
                         (b.state.dst & 7) < SA_BLEND_DST_ALPHA));
    }

    groups.clear();
    settled_groups.clear();
    next.assign(batches.size(), LAST);
    unit.assign(batches.size(), 0);
    for (uint32_t i = 0; i < batches.size(); i++) {
        const Batch &b = batches[i];
        Group made;
        uint32_t into = LAST;
        uint32_t flags = b.state.flags;
        float nearest = 0.0F;

        /* a batch clipped nearer than z = 1 is taken at z = 1 all the same:
         * picture_near is never under it */
        made.tiles = tiles_of(picture, &vertices[b.first], b.count,
                              (flags & BATCH_SCREEN) != 0, 1.0F, nearest);
        if (!made.tiles.any()) {
            continue;
        }
        /* one wholly past the plane BATCH_NEAR clips by needs no clip there */
        if (nearest >= picture_near) {
            flags &= ~BATCH_NEAR;
        }

        /* a state here names its texture's page and its sampler */
        made.state = b.state;
        made.state.flags = flags;
        made.state.texture = LAST;
        if (b.state.flags & BATCH_TEXTURE) {
            made.state.texture = textures[b.state.texture].page;
        }
        made.state.sample = sampler_of(b.state.sample);

        const uint32_t page = made.state.texture;
        const uint32_t sample = made.state.sample;

        if (page != LAST) {
            made.unit(page, sample);
        }
        /* an opaque group keeps to one page and sampler, and to a program of
         * one way. any other takes up to UNITS, by the mixed program */
        if (!settled(b.state) && mixes(flags)) {
            made.state.texture = 0;
            made.state.sample = 0;
            made.state.flags &= BATCH_NEAR;
            if (fold && folds(b.state)) {
                made.state.src = SA_BLEND_ONE;
                made.state.dst = SA_BLEND_INV_SRC_ALPHA;
            }
        }
        made.flags = flags;
        made.src = b.state.src;
        made.dst = b.state.dst;
        if (page == LAST) {
            unit[i] = UNITS;
        }
        made.head = made.tail = i;
        made.count = b.count;
        if (settled(b.state)) {
            uint64_t key[3] = {0, 0, 0};

            static_assert(sizeof(State) <= sizeof key, "a state's key");
            memcpy(key, &made.state, sizeof(State));
            if (!groups.empty() && !settled(groups.back().state)) {
                settled_groups.clear();
            }
            uint64_t mixed = key[0];

            for (int k = 1; k < 3; k++) {
                mixed = (mixed ^ mixed >> 29) * 0x9e3779b97f4a7c15ULL ^ key[k];
            }
            auto found = settled_groups.find(mixed);

            if (found != settled_groups.end() &&
                same(groups[found->second].state, made.state)) {
                into = found->second;
            } else {
                settled_groups[mixed] = static_cast<uint32_t>(groups.size());
            }
            floor = static_cast<uint32_t>(groups.size()) +
                    (into == LAST ? 1U : 0U);
        } else {
            uint32_t passed = 0;

            for (uint32_t g = static_cast<uint32_t>(groups.size());
                 g > floor && passed < PASSED; passed++) {
                Group &at = groups[--g];

                if (same(at.state, made.state)) {
                    uint32_t in = page != LAST ? at.unit(page, sample) : 0;

                    if (in != UNITS) {
                        if (page != LAST) {
                            unit[i] = static_cast<uint8_t>(in);
                        }
                        at.mixed = at.mixed || at.units > 1 ||
                                   at.flags != made.flags ||
                                   at.src != made.src || at.dst != made.dst;
                        into = g;
                        break;
                    }
                }
                if (made.tiles.meets(at.tiles)) {
                    break;
                }
            }
        }
        if (into == LAST) {
            groups.push_back(made);
            continue;
        }
        Group &g = groups[into];

        next[g.tail] = i;
        g.tail = i;
        g.count += b.count;
        g.tiles.join(made.tiles);
    }
    uint32_t first = 0;

    for (Group &g : groups) {
        g.first = first;
        first += g.count;
    }
}

void Raster::Impl::report()
{
    static const char *const names[STEPS] = {
        "wait", "group", "copy", "draw", "finish", "swap", "textures"};
    Times &t = times;

    if (t.pictures == 0) {
        return;
    }
    fprintf(stderr, "gles: %u pictures to %llu in %.2f s, each %llu batches in %llu "
                    "draws, at most %llu, of %llu corners; ms, mean and most:",
            t.pictures, static_cast<unsigned long long>(pictures),
            static_cast<double>(clock_ns() - t.start) / 1e9,
            static_cast<unsigned long long>(t.batches / t.pictures),
            static_cast<unsigned long long>(t.groups / t.pictures),
            static_cast<unsigned long long>(t.most_groups),
            static_cast<unsigned long long>(t.corners / t.pictures));
    for (int i = 0; i < STEPS; i++) {
        uint32_t of = i == FINISH ? t.finished : t.pictures;

        fprintf(stderr, " %s %.2f %.1f", names[i],
                static_cast<double>(t.sum[i]) / (of != 0 ? of : 1) / 1e6,
                static_cast<double>(t.most[i]) / 1e6);
    }
    fprintf(stderr, "; %u textures; slowest picture %llu, %.1f ms, %llu draws\n",
            t.textures, static_cast<unsigned long long>(t.slowest_at),
            static_cast<double>(t.slowest) / 1e6,
            static_cast<unsigned long long>(t.slowest_groups));
    size_t open = 0;

    for (const Page &p : pages) {
        open += p.name != 0;
    }
    fprintf(stderr,
            "gles: a draw step: start %.2f ms, CPU %.2f ms and the kernel's "
            "%.2f, %.1f faults, %.1f waits, %.1f preempted; slowest draw "
            "%.1f ms (%.1f binding), %u corners, flags %x; %zu pages\n",
            static_cast<double>(t.setup) / t.pictures / 1e6,
            static_cast<double>(t.user_us) / t.pictures / 1e3,
            static_cast<double>(t.system_us) / t.pictures / 1e3,
            static_cast<double>(t.faults) / t.pictures,
            static_cast<double>(t.waits) / t.pictures,
            static_cast<double>(t.preempted) / t.pictures,
            static_cast<double>(t.slow_ns) / 1e6,
            static_cast<double>(t.slow_bind_ns) / 1e6, t.slow_count,
            t.slow_flags, open);
    t = Times{};
}

/* the largest centered rectangle of the picture's aspect in the window */
void Raster::Impl::region(bool wide_picture, GLint &x, GLint &y, GLsizei &w,
                          GLsizei &h) const
{
    uint32_t width = 0;
    uint32_t height = 0;

    window_size(window, width, height);
    uint32_t across = wide_picture ? 16 : 4;
    uint32_t down = wide_picture ? 9 : 3;
    bool narrow = width * down <= height * across;
    uint32_t fit_w = narrow ? width : height * across / down;
    uint32_t fit_h = narrow ? width * down / across : height;

    x = static_cast<GLint>((width - fit_w) / 2);
    y = static_cast<GLint>((height - fit_h) / 2);
    w = static_cast<GLsizei>(fit_w);
    h = static_cast<GLsizei>(fit_h);
}

void Raster::Impl::end()
{
    if (current) {
        if (timing) {
            report();
        }
        glFinish();
        for (Frame &f : frames) {
            if (f.fence != nullptr) {
                glDeleteSync(f.fence);
            }
            glDeleteBuffers(1, &f.vertices);
            glDeleteBuffers(1, &f.uniform);
            glDeleteBuffers(1, &f.pixels);
        }
        for (Page &page : pages) {
            glDeleteTextures(1, &page.name);
        }
        for (auto &s : samplers) {
            glDeleteSamplers(1, &s.second);
        }
        for (Program &p : programs) {
            glDeleteProgram(p.name);
        }
        glDeleteVertexArrays(1, &array);
        glDeleteFramebuffers(1, &target);
        glDeleteRenderbuffers(1, &color);
        glDeleteRenderbuffers(1, &depth);
    }
    if (window != nullptr) {
        window_context_end(window);
    }
    if (display != EGL_NO_DISPLAY) {
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface != EGL_NO_SURFACE) {
            eglDestroySurface(display, surface);
        }
        eglDestroyContext(display, context);
        eglTerminate(display);
    }
}

/* the thread's life: each job in turn, until stop with none left */
void Raster::Impl::run()
{
    std::unique_lock<std::mutex> held_lock(lock);

    for (;;) {
        work.wait(held_lock, [this] { return stop || !jobs.empty(); });
        if (jobs.empty()) {
            return;
        }
        std::function<void()> job = std::move(jobs.front());

        jobs.pop_front();
        held_lock.unlock();
        job();
        held_lock.lock();
    }
}

void Raster::Impl::post(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> guard(lock);

        jobs.push_back(std::move(job));
    }
    work.notify_one();
}

/* post job, and wait for its end */
void Raster::Impl::call(const std::function<void()> &job)
{
    bool ended = false;

    post([&] {
        job();
        /* notified under the lock, as the caller's ended goes with it */
        std::lock_guard<std::mutex> guard(lock);

        ended = true;
        done.notify_all();
    });
    std::unique_lock<std::mutex> held_lock(lock);

    done.wait(held_lock, [&] { return ended; });
}

/* end the context on its thread, once its jobs are done, and the thread */
void Raster::Impl::finish()
{
    if (!thread.joinable()) {
        return;
    }
    call([this] { end(); });
    {
        std::lock_guard<std::mutex> guard(lock);

        stop = true;
    }
    work.notify_one();
    thread.join();
}

void Raster::Impl::fail(const std::string &why)
{
    std::lock_guard<std::mutex> guard(lock);

    if (broken.empty()) {
        broken = why;
        fault = why;
    }
}

/* the open raster's end of its thread. play leaves by exit with its engine
 * open, and the driver's own end at exit must not meet a thread that draws */
static std::function<void()> at_exit;

static void leave()
{
    if (at_exit) {
        at_exit();
    }
}

Raster::~Raster()
{
    if (impl_ != nullptr) {
        impl_->finish();
        at_exit = nullptr;
        delete impl_;
    }
}

bool Raster::open(const RasterOptions &options, std::string &why)
{
    if (impl_ != nullptr) {
        why = "the raster is open";
        return false;
    }
    impl_ = new Impl();
    Impl &r = *impl_;
    bool took = false;

    r.thread = std::thread([&r] { r.run(); });
    r.call([&] { took = r.start(options, why); });
    r.named = 1;
    /* the driver is loaded by now, so this runs before its own end */
    static const int registered = atexit(leave);

    (void)registered;
    at_exit = [&r] { r.finish(); };
    return took;
}

bool Raster::Impl::start(const RasterOptions &options, std::string &why)
{
    Impl &r = *this;

    r.readback = options.readback;
    if (options.window != nullptr) {
        if (!window_context(options.window, options.vsync, why)) {
            return false;
        }
        r.window = options.window;
        r.current = true;
    } else if (!r.headless(why)) {
        return false;
    }
    r.device = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    if (r.window != nullptr) {
        GLint bits = 0;

        glGetIntegerv(GL_DEPTH_BITS, &bits);
        fprintf(stderr, "gles: the window's depth has %d bits\n", bits);
    }
    r.timing = getenv("SA_GLES_TIMES") != nullptr;
    if (!r.build(why) ||
        ((r.window == nullptr || r.readback) && !r.make_target(why))) {
        return false;
    }
    glGenVertexArrays(1, &r.array);
    glBindVertexArray(r.array);
    for (GLuint i = 0; i < 5; i++) {
        glEnableVertexAttribArray(i);
    }
    r.frames.resize(options.frames);
    for (Frame &f : r.frames) {
        glGenBuffers(1, &f.vertices);
        glGenBuffers(1, &f.uniform);
        glBindBuffer(GL_UNIFORM_BUFFER, f.uniform);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(PictureUniform), nullptr,
                     GL_DYNAMIC_DRAW);
        if (r.readback) {
            glGenBuffers(1, &f.pixels);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, f.pixels);
            glBufferData(GL_PIXEL_PACK_BUFFER, WIDTH * HEIGHT * 4, nullptr,
                         GL_STREAM_READ);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }
    }
    /* texture 0, white, for the batches without one */
    Image white;

    white.width = 1;
    white.height = 1;
    white.rgba.assign(4, 255);
    r.texture(0, white);
    why = r.broken;
    return r.broken.empty();
}

std::string Raster::device_name() const
{
    return impl_ != nullptr ? impl_->device : "";
}

/* a texture's image waits for the thread, up to this many bytes of them */
constexpr size_t HELD_MOST = 16U << 20;

uint32_t Raster::add_texture(const Image &image, std::string &why)
{
    Impl &r = *impl_;

    if (broken(why)) {
        return 0;
    }
    if (image.width == 0 || image.height == 0) {
        why = "a texture of no size";
        return 0;
    }
    uint32_t at = r.named;
    size_t bytes = image.rgba.size();

    if (!r.free_names.empty()) {
        at = r.free_names.back();
        r.free_names.pop_back();
    } else {
        r.named++;
    }
    {
        std::unique_lock<std::mutex> held_lock(r.lock);

        r.done.wait(held_lock,
                    [&] { return r.held == 0 || r.held + bytes <= HELD_MOST; });
        r.held += bytes;
    }
    r.post([&r, at, bytes, image] {
        r.texture(at, image);
        {
            std::lock_guard<std::mutex> guard(r.lock);

            r.held -= bytes;
        }
        r.done.notify_all();
    });
    return at;
}

/* a page of width by height with a layer free */
uint32_t Raster::Impl::page_for(uint32_t width, uint32_t height)
{
    uint32_t empty = LAST;

    for (uint32_t i = 0; i < pages.size(); i++) {
        const Page &p = pages[i];

        if (p.name == 0) {
            empty = i;
        } else if (p.width == width && p.height == height && !p.free.empty()) {
            return i;
        }
    }
    Page made;
    size_t bytes = static_cast<size_t>(width) * height * 16 / 3;

    made.width = width;
    made.height = height;
    /* as many levels as Vulkan's raster makes: down to a side of 1 */
    while ((width >> made.levels) != 0 && (height >> made.levels) != 0) {
        made.levels++;
    }
    made.layers = static_cast<uint32_t>(
        std::min<size_t>(std::max<size_t>(PAGE_BYTES / bytes, 1), PAGE_LAYERS));
    glGenTextures(1, &made.name);
    glBindTexture(GL_TEXTURE_2D_ARRAY, made.name);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, made.levels, GL_RGBA8,
                   static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                   static_cast<GLsizei>(made.layers));
    for (uint32_t i = made.layers; i-- != 0;) {
        made.free.push_back(static_cast<uint16_t>(i));
    }
    if (empty == LAST) {
        empty = static_cast<uint32_t>(pages.size());
        pages.emplace_back();
    }
    pages[empty] = std::move(made);
    return empty;
}

/* make texture at of image. one the device refuses breaks the raster, as
 * its caller has gone on */
void Raster::Impl::texture(uint32_t at, const Image &image)
{
    uint64_t began = clock_ns();

    while (glGetError() != GL_NO_ERROR) {
    }
    /* a driver copies a whole page for a write to one the device reads, so
     * the first write after a picture waits for it */
    if (drawing) {
        glFinish();
        drawing = false;
    }
    glActiveTexture(GL_TEXTURE0);

    Texture t;

    t.page = page_for(image.width, image.height);
    Page &page = pages[t.page];

    t.layer = page.free.back();
    page.free.pop_back();
    glBindTexture(GL_TEXTURE_2D_ARRAY, page.name);

    std::vector<uint8_t> level;
    const uint8_t *from = image.rgba.data();
    uint32_t w = image.width;
    uint32_t h = image.height;

    for (GLint i = 0; i < page.levels; i++) {
        if (i != 0) {
            level = halved(from, w, h);
            from = level.data();
            w = std::max(w / 2, 1U);
            h = std::max(h / 2, 1U);
        }
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, i, 0, 0, t.layer,
                        static_cast<GLsizei>(w), static_cast<GLsizei>(h), 1,
                        GL_RGBA, GL_UNSIGNED_BYTE, from);
    }
    if (glGetError() != GL_NO_ERROR) {
        fail("the device refuses a texture of " + std::to_string(image.width) +
             " by " + std::to_string(image.height));
        return;
    }
    times.add(TEXTURE, clock_ns() - began);
    times.textures++;
    if (at >= textures.size()) {
        textures.resize(at + 1);
    }
    textures[at] = t;
}

/* give back texture at's layer, and its page with the last one */
void Raster::Impl::forget(uint32_t at)
{
    if (at >= textures.size() || textures[at].page >= pages.size()) {
        return;
    }
    Page &page = pages[textures[at].page];

    page.free.push_back(textures[at].layer);
    if (page.free.size() == page.layers) {
        glDeleteTextures(1, &page.name);
        page = Page{};
    }
    textures[at] = Texture{};
}

/* the pictures sent before this one's job have their draws made, and GL keeps
 * a texture until those end */
void Raster::free_texture(uint32_t texture)
{
    Impl &r = *impl_;

    r.post([&r, texture] { r.forget(texture); });
    r.free_names.push_back(texture);
}

float Raster::reach() const
{
    return 0.0F;
}

bool Raster::submit(uint32_t frame, const PictureUniform &picture,
                    uint32_t clear, const std::vector<Vertex> &vertices,
                    const std::vector<Batch> &batches, bool,
                    std::string &why, const std::vector<float> *)
{
    Impl &r = *impl_;
    Frame &f = r.frames[frame];

    if (broken(why)) {
        return false;
    }
    wait(frame);
    f.picture = picture;
    f.clear = clear;
    f.corners.assign(vertices.begin(), vertices.end());
    f.batches.assign(batches.begin(), batches.end());
    f.wide = r.wide;
    {
        std::lock_guard<std::mutex> guard(r.lock);

        f.pending++;
    }
    r.post([&r, &f] {
        r.draw(f);
        {
            std::lock_guard<std::mutex> guard(r.lock);

            f.pending--;
        }
        r.done.notify_all();
    });
    return true;
}

/* draw frame f's picture and show it, on the thread */
void Raster::Impl::draw(Frame &f)
{
    Impl &r = *this;
    const PictureUniform &picture = f.picture;
    const uint32_t clear = f.clear;
    const std::vector<Vertex> &vertices = f.corners;
    const std::vector<Batch> &batches = f.batches;
    bool direct = r.window != nullptr && !r.readback;
    GLint x = 0;
    GLint y = 0;
    GLsizei w = WIDTH;
    GLsizei h = HEIGHT;
    const float turn = direct ? -1.0F : 1.0F;
    /* z = 1 is nearer than any near_z under it */
    const float near_z = picture.fog[1] > 1.0F ? picture.fog[1] : 1.0F;

    if (!r.broken.empty()) {
        return;
    }
    uint64_t began = clock_ns();
    uint64_t last = began;
    auto took = [&](Step step) {
        uint64_t now = clock_ns();

        r.times.add(step, now - last);
        last = now;
    };

    if (f.fence != nullptr) {
        /* a picture not done in 5 seconds is given up */
        glClientWaitSync(f.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 5000000000ULL);
    }
    took(WAIT);
    r.group(picture, vertices, batches);
    took(GROUP);
    if (f.fence != nullptr) {
        glDeleteSync(f.fence);
        f.fence = nullptr;
    }
    f.sent = false;
    r.pictures++;
    if (r.window != nullptr) {
        r.region(f.wide, x, y, w, h);
    }

    auto bytes = static_cast<GLsizeiptr>(vertices.size() * sizeof(Corner));

    glBindVertexArray(r.array);
    glBindBuffer(GL_ARRAY_BUFFER, f.vertices);
    if (f.room < bytes || f.room == 0) {
        f.room = bytes * 2 + static_cast<GLsizeiptr>(sizeof(Corner));
        glBufferData(GL_ARRAY_BUFFER, f.room, nullptr, GL_STREAM_DRAW);
    }
    if (bytes != 0) {
        void *to = glMapBufferRange(GL_ARRAY_BUFFER, 0, bytes,
                                    GL_MAP_WRITE_BIT |
                                        GL_MAP_INVALIDATE_BUFFER_BIT);

        if (to == nullptr) {
            r.fail("the device won't take a picture's corners");
            return;
        }
        auto *corner = static_cast<Corner *>(to);

        for (const Group &g : r.groups) {
            for (uint32_t i = g.head; i != LAST; i = r.next[i]) {
                const Batch &b = batches[i];
                Corner c;

                const uint32_t flags = b.state.flags;
                const uint32_t fog = (flags >> BATCH_FOG_SHIFT) & 3U;
                uint32_t code = static_cast<uint32_t>(r.unit[i])
                                << CODE_UNIT_SHIFT;
                uint32_t base = 0, offset = ~0U;

                if (flags & BATCH_TEXTURE) {
                    code |= r.textures[b.state.texture].layer;
                }
                code |= flags & BATCH_SCREEN ? CODE_SCREEN : 0;
                if (g.mixed) {
                    code |= fog == 0 ? CODE_TABLE : 0;
                    code |= flags & BATCH_OPAQUE ? CODE_OPAQUE : 0;
                    if (g.state.src != b.state.src ||
                        g.state.dst != b.state.dst) {
                        code |= b.state.src == SA_BLEND_SRC_ALPHA ? CODE_SCALE
                                                                  : 0;
                        code |= b.state.dst == SA_BLEND_ONE ? CODE_ADD : 0;
                    }
                    base = flags & BATCH_DECAL && flags & BATCH_TEXTURE ? ~0U
                                                                        : 0;
                    offset = (flags & BATCH_OFFSET ? 0xffffffU : 0) |
                             (fog == 1 ? 0xff000000U : 0);
                }
                c.code = static_cast<int16_t>(code);
                c.bias = bias_of(b.state.sample);
                for (uint32_t k = 0; k < b.count; k++) {
                    c.vertex = vertices[b.first + k];
                    c.vertex.base |= base;
                    c.vertex.offset &= offset;
                    *corner++ = c;
                }
            }
        }
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }
    auto at = [](size_t offset) { return reinterpret_cast<void *>(offset); };
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Corner),
                          at(offsetof(Corner, vertex) + offsetof(Vertex, at)));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Corner),
                          at(offsetof(Corner, vertex) + offsetof(Vertex, uv)));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Corner),
                          at(offsetof(Corner, vertex) + offsetof(Vertex, base)));
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Corner),
                          at(offsetof(Corner, vertex) + offsetof(Vertex, offset)));
    glVertexAttribIPointer(4, 2, GL_SHORT, sizeof(Corner),
                           at(offsetof(Corner, code)));
    glBindBuffer(GL_UNIFORM_BUFFER, f.uniform);
    glBufferData(GL_UNIFORM_BUFFER, sizeof picture, &picture, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, f.uniform);

    took(COPY);

    rusage before{};

    if (r.timing) {
        getrusage(RUSAGE_THREAD, &before);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, direct ? 0 : r.target);
    glViewport(direct ? x : 0, direct ? y : 0,
               direct ? w : static_cast<GLsizei>(WIDTH),
               direct ? h : static_cast<GLsizei>(HEIGHT));
    glDepthMask(GL_TRUE);
    glClearDepthf(0.0F);
    if (direct && (x != 0 || y != 0)) {
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.0F, 0.0F, 0.0F, 1.0F);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, y, w, h);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
    glClearColor(static_cast<float>((clear >> 16) & 0xff) / 255.0F,
                 static_cast<float>((clear >> 8) & 0xff) / 255.0F,
                 static_cast<float>(clear & 0xff) / 255.0F,
                 static_cast<float>((clear >> 24) & 0xff) / 255.0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glCullFace(GL_BACK);
    /* a turn as the screen shows it: off the screen, rows run the other way */
    glFrontFace(direct ? GL_CCW : GL_CW);
    glActiveTexture(GL_TEXTURE0);

    /* what GL holds of the last batch's state. ~0 is no batch's */
    uint32_t held_page[UNITS], held_sample[UNITS];

    std::fill(held_page, held_page + UNITS, ~0U);
    std::fill(held_sample, held_sample + UNITS, ~0U);
    uint32_t program = ~0U, blend = ~0U,
             depth = ~0U, write = ~0U, cull = ~0U;
    float range = -1.0F;
    uint64_t mark = r.timing ? clock_ns() : 0;

    r.times.setup += r.timing ? mark - last : 0;
    for (const Group &b : r.groups) {
        const State &s = b.state;
        uint32_t index = b.mixed ? MIXED : program_of(b.flags);
        Program &p = r.programs[index];
        float batch_near = b.flags & BATCH_NEAR ? near_z : 1.0F;

        if (index != program) {
            glUseProgram(p.name);
            program = index;
        }
        if (p.picture != r.pictures) {
            glUniform1f(p.turn, turn);
            glUniform4fv(p.fog_color, 1, picture.fog_color);
            p.picture = r.pictures;
        }
        auto hold = [](GLint where, float &held, float value) {
            if (held != value) {
                glUniform1f(where, value);
                held = value;
            }
        };
        hold(p.near, p.held_near, batch_near);
        if (b.flags & BATCH_TEXTURE && !b.mixed) {
            hold(p.opaque, p.held_opaque,
                 b.flags & BATCH_OPAQUE ? 1.0F : 0.0F);
        }
        if (b.units != 0) {
            for (uint32_t i = 0; i < b.units; i++) {
                if (held_page[i] != b.page[i]) {
                    glActiveTexture(GL_TEXTURE0 + i);
                    glBindTexture(GL_TEXTURE_2D_ARRAY,
                                  r.pages[b.page[i]].name);
                    held_page[i] = b.page[i];
                }
                if (held_sample[i] != b.sample[i]) {
                    glBindSampler(i, r.sampler(b.sample[i]));
                    held_sample[i] = b.sample[i];
                }
            }
        }
        if (range != batch_near) {
            glDepthRangef(0.0F, 1.0F / batch_near);
            range = batch_near;
        }
        /* a mixed group's blend is what its corners' codes fold into */
        uint32_t src = b.mixed ? s.src : b.src;
        uint32_t dst = b.mixed ? s.dst : b.dst;
        uint32_t blends = s.blend ? 64U | (src & 7U) | (dst & 7U) << 3 : 0U;

        if (blend != blends) {
            if (blends != 0) {
                glEnable(GL_BLEND);
                glBlendFunc(factor(src, true), factor(dst, false));
            } else {
                glDisable(GL_BLEND);
            }
            blend = blends;
        }
        if (depth != s.depth) {
            glDepthFunc(compare(s.depth));
            depth = s.depth;
        }
        if (write != s.depth_write) {
            glDepthMask(s.depth_write ? GL_TRUE : GL_FALSE);
            write = s.depth_write;
        }
        if (cull != s.cull) {
            if (s.cull) {
                glEnable(GL_CULL_FACE);
            } else {
                glDisable(GL_CULL_FACE);
            }
            cull = s.cull;
        }
        uint64_t bound = r.timing ? clock_ns() : 0;

        glDrawArrays(GL_TRIANGLES, static_cast<GLint>(b.first),
                     static_cast<GLsizei>(b.count));
        if (r.timing) {
            uint64_t now = clock_ns();

            if (now - mark > r.times.slow_ns) {
                r.times.slow_ns = now - mark;
                r.times.slow_bind_ns = bound - mark;
                r.times.slow_count = b.count;
                r.times.slow_flags = b.flags | (s.blend ? 0x10000U : 0U);
            }
            mark = now;
        }
    }
    glDepthRangef(0.0F, 1.0F);
    glDepthMask(GL_TRUE);
    /* nothing reads the depth again, so a tiled GPU need not store it */
    const GLenum off = GL_DEPTH_ATTACHMENT;
    const GLenum on = GL_DEPTH;

    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, direct ? &on : &off);
    if (r.readback) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, f.pixels);
        glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        if (r.window != nullptr) {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glDisable(GL_SCISSOR_TEST);
            glClearColor(0.0F, 0.0F, 0.0F, 1.0F);
            glClear(GL_COLOR_BUFFER_BIT);
            glBlitFramebuffer(0, 0, WIDTH, HEIGHT, x, y + h, x + w, y,
                              GL_COLOR_BUFFER_BIT, GL_LINEAR);
        }
    }
    if (r.timing) {
        rusage after{};
        auto us = [](const timeval &a, const timeval &b) {
            return static_cast<uint64_t>((b.tv_sec - a.tv_sec) * 1000000 +
                                         (b.tv_usec - a.tv_usec));
        };

        getrusage(RUSAGE_THREAD, &after);
        r.times.user_us += us(before.ru_utime, after.ru_utime);
        r.times.system_us += us(before.ru_stime, after.ru_stime);
        r.times.faults += after.ru_minflt + after.ru_majflt -
                          before.ru_minflt - before.ru_majflt;
        r.times.waits += after.ru_nvcsw - before.ru_nvcsw;
        r.times.preempted += after.ru_nivcsw - before.ru_nivcsw;
    }
    took(DRAW);
    /* only a finish tells the device's own time, and costs the CPU its */
    if (r.timing && r.pictures % FINISHED == 0) {
        glFinish();
        took(FINISH);
        r.times.finished++;
    }
    r.drawing = true;
    f.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    f.sent = true;
    if (r.window != nullptr) {
        window_swap(r.window);
    } else {
        glFlush();
    }
    took(SWAP);
    if (last - began > r.times.slowest) {
        r.times.slowest = last - began;
        r.times.slowest_at = r.pictures;
        r.times.slowest_groups = r.groups.size();
    }
    r.times.batches += batches.size();
    r.times.groups += r.groups.size();
    r.times.most_groups =
        std::max<uint64_t>(r.times.most_groups, r.groups.size());
    r.times.corners += vertices.size();
    if (++r.times.pictures == REPORT) {
        if (r.timing) {
            r.report();
        } else {
            r.times = Times{};
        }
    }
    GLenum error = glGetError();

    if (error != GL_NO_ERROR) {
        r.fail("OpenGL ES error " + std::to_string(error) + " in a picture");
    }
}

void Raster::wide(bool on)
{
    impl_->wide = on;
}

bool Raster::broken(std::string &why) const
{
    if (impl_ == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> guard(impl_->lock);

    if (impl_->fault.empty()) {
        return false;
    }
    why = impl_->fault;
    return true;
}

bool Raster::done(uint32_t frame)
{
    std::lock_guard<std::mutex> guard(impl_->lock);

    return impl_->frames[frame].pending == 0;
}

void Raster::wait(uint32_t frame)
{
    Impl &r = *impl_;
    std::unique_lock<std::mutex> held_lock(r.lock);

    r.done.wait(held_lock, [&] { return r.frames[frame].pending == 0; });
}

uint32_t Raster::lost(uint32_t)
{
    return 0;
}

uint32_t Raster::cut(uint32_t)
{
    return 0;
}

/* a Mali-G31's timer query reads a tenth of a millisecond for any picture,
 * so none is asked. report times one picture in FINISHED to its end */
uint64_t Raster::gpu_ns(uint32_t)
{
    return 0;
}

bool Raster::read(uint32_t frame, void *rgba)
{
    Impl &r = *impl_;
    bool took = false;

    if (!r.readback) {
        return false;
    }
    r.call([&] {
        const Frame &f = r.frames[frame];

        if (!f.sent || !r.broken.empty()) {
            return;
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, f.pixels);
        const void *from = glMapBufferRange(
            GL_PIXEL_PACK_BUFFER, 0, WIDTH * HEIGHT * 4, GL_MAP_READ_BIT);

        if (from != nullptr) {
            memcpy(rgba, from, WIDTH * HEIGHT * 4);
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            took = true;
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    });
    return took;
}

} // namespace pc
