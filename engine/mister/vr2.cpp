/* the raster of raster.h for Pinedra SPEC VR2, the MiSTer core that is a
 * PowerVR2. a picture goes to it as the Dreamcast's went to its own chip: the
 * tile accelerator's parameters, a block of registers and the textures as the
 * chip reads them. so the core sorts what blends for each pixel, and does the
 * fog and the offset colors, as the game expects. what is left here is the
 * SH-4's part: a corner's place on the screen, and strips.
 *
 * it takes no more of a picture than the scene's indices and vertices, on the
 * thread that calls. nothing in the core's memory changes under a picture the
 * core has yet to draw */
#include "raster.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#include "core.h"
#include "menu.h"

namespace pc {

namespace {

/* where things lie in the core's memory (doc/CORE.md 5) */
constexpr uint32_t SHOWN[] = {0x30000000, 0x30800000, 0x33800000, 0x3f800000};
constexpr uint32_t SCREENS = 4;
constexpr uint32_t RING = 0x31800000;
constexpr uint32_t LISTS = 0x32000000;
constexpr uint32_t LISTS_BYTES = 0x600000;
constexpr uint32_t ROOMS = 3; /* the pictures whose lists lie there */
constexpr uint32_t TEXTURES = 0x35000000;
constexpr uint32_t TEXTURES_BYTES = 0x1000000;
constexpr uint32_t BINS = 0x28000000;
constexpr uint32_t BINS_BYTES = 0x8000000;
/* the control block's words */
constexpr uint32_t STATUS = core::CONTROL + 0x08;
constexpr uint32_t FLAGS = core::CONTROL + 0x1c;
constexpr uint32_t RING_AT = core::CONTROL + 0x20;
constexpr uint32_t BINS_AT = core::CONTROL + 0x28;
constexpr uint32_t TAIL = core::CONTROL + 0x30;
constexpr uint32_t HEAD = core::CONTROL + 0x38;
constexpr uint32_t FENCE = core::CONTROL + 0x1000;
/* a picture's packets fill a block of the ring, so none crosses its end */
constexpr uint32_t BLOCK = 16;
constexpr uint32_t RING_WORDS = 1024;
/* a picture's size in pixels, by whether it is large and whether 16:9. they are
 * square, and MiSTer shows a picture by its size, so the player's screen takes
 * each shape whole. a large one doubled fills 1080 lines */
constexpr uint32_t ACROSS[2][2] = {{WIDTH, 854}, {720, 960}};
constexpr uint32_t DOWN[2] = {HEIGHT, 540};
/* a row starts at a multiple of the 256 bytes the scaler reads at a time */
constexpr uint32_t STRIDE = 960 * 4;
static_assert(STRIDE % 256 == 0, "a picture's rows");
constexpr uint64_t PATIENCE_NS = 3000000000U;

/* in a room, after the parameters: the registers and the frame's descriptor */
constexpr uint32_t REGISTERS_BYTES = 0x2000;
constexpr uint32_t REGISTERS_IN = LISTS_BYTES - 0x4000;
constexpr uint32_t FRAME_IN = LISTS_BYTES - 0x1000;
constexpr uint32_t PACKETS = REGISTERS_IN / 32;

/* the textures' first bytes hold a background plane for each room */
constexpr uint32_t PLANES_BYTES = 4096;
constexpr float BACK_DEPTH = 1e-7F;

/* a parameter of the tile accelerator's. a longer one is two */
struct Packet {
    uint32_t w[8];
};

constexpr uint32_t PARA_POLYGON = 4U << 29;
constexpr uint32_t PARA_VERTEX = 7U << 29;
constexpr uint32_t STRIP_END = 1U << 28;
constexpr uint32_t LIST_BLEND = 2U << 24;
constexpr uint32_t TEXTURED = 1U << 3;
constexpr uint32_t OFFSET_COLOR = 1U << 2;
constexpr uint32_t GOURAUD = 1U << 1;
constexpr uint32_t FOG_NONE = 2;

/* a texture as the chip reads it. a picture whose sides are no powers of two
 * lies in a larger one, and scale takes its coordinates there */
struct Texture {
    uint32_t at = 0; /* from TEXTURES */
    uint32_t bytes = 0;
    uint32_t control = 0; /* the TCW */
    uint32_t size = 0;    /* the TSP's bits */
    float scale[2] = {1.0F, 1.0F};
};

struct Room {
    uint32_t at, bytes;
};

struct Leaving {
    Room room;
    uint32_t picture; /* the last that may read it */
};

/* a corner on the screen. z is its depth in the view */
struct Spot {
    float x, y, w, z;
};

/* a corner to clip, in the view, with its colors apart */
struct Cut {
    float x, y, z, u, v;
    float color[8];
};

uint32_t bits(float f)
{
    uint32_t u;

    memcpy(&u, &f, sizeof u);
    return u;
}

/* RGBA in memory to the chip's ARGB word */
inline uint32_t argb(uint32_t c)
{
    return (c & 0xff00ff00U) | (c & 0xffU) << 16 | (c >> 16 & 0xffU);
}

uint64_t now_ns()
{
    timespec t{};

    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000000000U +
           static_cast<uint64_t>(t.tv_nsec);
}

uint32_t log2_of(uint32_t side)
{
    uint32_t n = 0;

    while (1U << n < side) {
        n++;
    }
    return n;
}

bool power(uint32_t side)
{
    return (side & (side - 1)) == 0;
}

/* the bits of v with a zero before each */
uint32_t spread(uint32_t v)
{
    uint32_t out = 0;

    for (uint32_t i = 0; i < 10; i++) {
        out |= (v >> i & 1U) << (2 * i);
    }
    return out;
}

/* the chip's 16-bit texels, by the number its TCW gives them */
enum Format : uint32_t { ARGB1555 = 0, RGB565 = 1, ARGB4444 = 2 };

uint16_t texel(const uint8_t *p, Format format)
{
    const uint32_t r = p[0], g = p[1], b = p[2], a = p[3];

    switch (format) {
    case ARGB1555:
        return static_cast<uint16_t>(a >> 7 << 15 | r >> 3 << 10 |
                                     g >> 3 << 5 | b >> 3);
    case RGB565:
        return static_cast<uint16_t>(r >> 3 << 11 | g >> 2 << 5 | b >> 3);
    default:
        return static_cast<uint16_t>(a >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 |
                                     b >> 4);
    }
}

/* w by h texels in the chip's order: its squares of the shorter side one
 * after another, each by the bits of x and y in turn */
void twiddle(const uint8_t *rgba, uint32_t w, uint32_t h, Format format,
             uint16_t *out)
{
    const uint32_t side = std::min(w, h);
    uint32_t across[1024];

    for (uint32_t x = 0; x < w; x++) {
        across[x] = (spread(x % side) << 1) + x / side * side * side;
    }
    for (uint32_t y = 0; y < h; y++) {
        uint16_t *row = out + spread(y % side) + y / side * side * side;

        for (uint32_t x = 0; x < w; x++, rgba += 4) {
            row[across[x]] = texel(rgba, format);
        }
    }
}

/* the next smaller level of a square of side by side texels */
void halve(std::vector<uint8_t> &rgba, uint32_t side)
{
    const uint8_t *from = rgba.data();
    uint8_t *to = rgba.data();
    const size_t row = static_cast<size_t>(side) * 4;

    for (uint32_t y = 0; y < side; y += 2, from += row) {
        for (uint32_t x = 0; x < side; x += 2, from += 8, to += 4) {
            for (int c = 0; c < 4; c++) {
                to[c] = static_cast<uint8_t>((from[c] + from[c + 4] +
                                              from[row + c] +
                                              from[row + c + 4] + 2) /
                                             4);
            }
        }
    }
}

} // namespace

struct Raster::Impl {
    std::string broken;
    std::string device;
    bool readback = false;
    bool wide = false; /* the caller's: each picture takes it along */
    bool large = false;
    uint32_t across = WIDTH; /* the picture's pixels in a row, */
    uint32_t down = HEIGHT;  /* its rows, */
    float stretch = 1.0F;    /* and both for each of WIDTH's and HEIGHT's */
    float rise = 1.0F;
    uint32_t shown[SCREENS] = {}; /* those of each screen's picture */
    uint32_t rows[SCREENS] = {};
    std::vector<uint32_t> frames; /* the picture each frame last held, or 0 */
    std::vector<Texture> textures;
    std::vector<uint32_t> free;
    std::vector<Room> holes; /* of the textures' memory, by address */
    std::vector<Leaving> leaving;
    const std::vector<uint32_t> *given = nullptr;
    std::vector<Spot> spots;
    std::vector<uint16_t> texels;
    std::vector<uint8_t> level;
    uint32_t picture = 0; /* the last sent. a fence gives those drawn */
    uint32_t epoch = 0;
    uint32_t tail = 0;
    uint32_t drawn_ = 0;
    bool full_said = false;
    bool settled = false; /* the thread that draws is on its core */
    /* the parameters on their way: the core's memory takes them in order, and
     * a strip's last corner is only known by the next */
    static constexpr uint32_t HELD = 256;
    Packet held[HELD + 8];
    uint32_t count = 0;
    Packet *last = nullptr; /* the strip's last corner, in held */
    uint8_t *to = nullptr;
    uint32_t left = 0; /* packets the room still takes */

    uint32_t drawn();
    bool wait_for(uint32_t picture, std::string &why);
    void collect();
    bool take(uint32_t bytes, uint32_t &at);
    void give(Room room);
    Packet &next();
    void send();
    void place(const PictureUniform &p, const Vertex *v, uint32_t n);
    uint32_t header(const State &s);
    void corner(const Vertex &v, const Spot &s, const float *scale,
                uint32_t offset_mask);
    void clip(const PictureUniform &p, const Vertex *const v[3], bool screen,
              float near_z, const float *scale, uint32_t offset_mask);
    void batch(const PictureUniform &p, const Vertex *vertices,
               const Batch &b);
    void registers(const PictureUniform &p, uint32_t clear, uint32_t room);

    /* with SA_VR2_TIMES=N in the environment, what N pictures took, in the
     * log */
    struct {
        uint32_t every = 0, n = 0;
        uint64_t waited = 0, placed = 0, written = 0, most = 0, cycles = 0;
        uint64_t bytes = 0, states = 0, vertices = 0, began = 0;
        uint64_t slept = 0, waits = 0, behind = 0;
    } times;
    uint32_t held_bytes() const
    {
        uint32_t left_over = 0;

        for (const Room &h : holes) {
            left_over += h.bytes;
        }
        return TEXTURES_BYTES - left_over;
    }
    void report(uint64_t waited, uint64_t placed, uint64_t written,
                uint32_t bytes, size_t states, size_t vertices);
};

/* the last picture the core has drawn */
uint32_t Raster::Impl::drawn()
{
    if (drawn_ != picture) {
        drawn_ = core::load(FENCE);
    }
    return drawn_;
}

bool Raster::Impl::wait_for(uint32_t wanted, std::string &why)
{
    const uint64_t began = now_ns();

    if (static_cast<int32_t>(drawn() - wanted) >= 0) {
        return true;
    }
    if (times.every != 0) {
        times.behind += picture - drawn();
        times.waits++;
    }
    while (static_cast<int32_t>(drawn() - wanted) < 0) {
        const timespec nap{0, 200000};

        if (now_ns() - began > PATIENCE_NS) {
            char words[160];

            snprintf(words, sizeof words,
                     "the core did not end picture %u: flags %x, head %u of "
                     "%u",
                     wanted, core::load(FLAGS), core::load(HEAD), tail);
            broken = words;
            why = broken;
            return false;
        }
        nanosleep(&nap, nullptr);
    }
    times.slept += now_ns() - began;
    return true;
}

/* end the textures that wait for pictures drawn since */
void Raster::Impl::collect()
{
    if (leaving.empty()) {
        return;
    }
    const uint32_t done = drawn();
    size_t kept = 0;

    for (const Leaving &l : leaving) {
        if (static_cast<int32_t>(done - l.picture) >= 0) {
            give(l.room);
        } else {
            leaving[kept++] = l;
        }
    }
    leaving.resize(kept);
}

/* the smallest hole that takes bytes, so the large ones stay whole */
bool Raster::Impl::take(uint32_t bytes, uint32_t &at)
{
    size_t best = holes.size();

    for (size_t i = 0; i < holes.size(); i++) {
        if (holes[i].bytes >= bytes &&
            (best == holes.size() || holes[i].bytes < holes[best].bytes)) {
            best = i;
        }
    }
    if (best == holes.size()) {
        return false;
    }
    at = holes[best].at;
    holes[best].at += bytes;
    holes[best].bytes -= bytes;
    if (holes[best].bytes == 0) {
        holes.erase(holes.begin() + static_cast<std::ptrdiff_t>(best));
    }
    return true;
}

void Raster::Impl::give(Room room)
{
    auto after = std::lower_bound(
        holes.begin(), holes.end(), room,
        [](const Room &a, const Room &b) { return a.at < b.at; });

    after = holes.insert(after, room);
    auto next_one = after + 1;

    if (next_one != holes.end() && after->at + after->bytes == next_one->at) {
        after->bytes += next_one->bytes;
        holes.erase(next_one);
    }
    if (after != holes.begin()) {
        auto before = after - 1;

        if (before->at + before->bytes == after->at) {
            before->bytes += after->bytes;
            holes.erase(after);
        }
    }
}

/* the next parameter to fill */
inline Packet &Raster::Impl::next()
{
    if (count >= HELD) {
        send();
    }
    return held[count++];
}

/* put what is held in the core's memory, but for a strip's last corner */
void Raster::Impl::send()
{
    const uint32_t keep = last != nullptr ? 1 : 0;
    uint32_t n = count - keep;

    if (n > left) {
        if (!full_said) {
            fprintf(stderr, "vr2: a picture passes %u parameters\n", PACKETS);
            full_said = true;
        }
        n = left;
    }
    memcpy(to, held, n * sizeof(Packet));
    to += n * sizeof(Packet);
    left -= n;
    if (keep != 0) {
        held[0] = held[count - 1];
        last = &held[0];
    }
    count = keep;
}

/* each vertex on the screen by the picture's own view. a batch that lies on
 * the screen already is placed by batch() */
void Raster::Impl::place(const PictureUniform &p, const Vertex *v, uint32_t n)
{
    float m[12];

    for (int j = 0; j < 4; j++) {
        m[j] = (p.project[0] * p.view[j] + p.project[2] * p.view[8 + j]) *
               stretch;
        m[4 + j] =
            (p.project[1] * p.view[4 + j] + p.project[3] * p.view[8 + j]) *
            rise;
        m[8 + j] = p.view[8 + j];
    }
    if (spots.size() < n) {
        spots.resize(n);
    }
    Spot *s = spots.data();

    uint32_t i = 0;

#ifdef __ARM_NEON
    /* four corners at once. an estimate twice made better is a reciprocal to
     * its last bit or two */
    for (; i + 4 <= n; i += 4) {
        const float *a = v[i].at;
        constexpr size_t next_one = sizeof(Vertex) / sizeof(float);

        __builtin_prefetch(a + 64);
        __builtin_prefetch(a + 72);
        __builtin_prefetch(a + 80);
        __builtin_prefetch(a + 88);
        /* x, y, z and a word past them */
        const float32x4x2_t t0 =
            vtrnq_f32(vld1q_f32(a), vld1q_f32(a + next_one));
        const float32x4x2_t t1 =
            vtrnq_f32(vld1q_f32(a + 2 * next_one), vld1q_f32(a + 3 * next_one));
        const float32x4_t x =
            vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t y =
            vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t z =
            vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        auto row = [&](const float *r) {
            float32x4_t sum = vmlaq_n_f32(vdupq_n_f32(r[3]), x, r[0]);

            sum = vmlaq_n_f32(sum, y, r[1]);
            return vmlaq_n_f32(sum, z, r[2]);
        };
        float32x4x4_t out;
        const float32x4_t depth = row(m + 8);
        float32x4_t w = vrecpeq_f32(depth);

        w = vmulq_f32(w, vrecpsq_f32(depth, w));
        w = vmulq_f32(w, vrecpsq_f32(depth, w));
        out.val[0] = vmulq_f32(row(m), w);
        out.val[1] = vmulq_f32(row(m + 4), w);
        out.val[2] = w;
        out.val[3] = depth;
        vst4q_f32(&s[i].x, out);
    }
#endif
    for (; i < n; i++) {
        const float *a = v[i].at;
        const float z = m[8] * a[0] + m[9] * a[1] + m[10] * a[2] + m[11];
        const float w = 1.0F / z;

        s[i].x = (m[0] * a[0] + m[1] * a[1] + m[2] * a[2] + m[3]) * w;
        s[i].y = (m[4] * a[0] + m[5] * a[1] + m[6] * a[2] + m[7]) * w;
        s[i].w = w;
        s[i].z = z;
    }
}

/* s as the chip's polygon parameter. it gives the mask of a corner's offset
 * color that the chip adds */
uint32_t Raster::Impl::header(const State &s)
{
    const bool textured = (s.flags & BATCH_TEXTURE) != 0;
    uint32_t fog = s.flags >> BATCH_FOG_SHIFT & 3U;
    bool offset = textured && (s.flags & BATCH_OFFSET) != 0;

    /* the core draws no fog by vertices, which corner() mixes in */
    if (fog == SA_FOG_VERTEX) {
        fog = FOG_NONE;
        offset = textured;
    }
    if (last != nullptr) {
        last = nullptr; /* its strip ended with its batch */
    }
    Packet &h = next();

    h = Packet{};
    h.w[0] = PARA_POLYGON | (s.blend ? LIST_BLEND : 0) |
             (textured ? TEXTURED : 0) | (offset ? OFFSET_COLOR : 0) | GOURAUD;
    h.w[1] = static_cast<uint32_t>(s.depth & 7U) << 29 |
             (s.cull ? 3U : 0U) << 27 | (s.depth_write ? 0U : 1U) << 26 |
             (textured ? 1U : 0U) << 25 | (offset ? 1U : 0U) << 24 | 1U << 23;
    /* bit 20 keeps the corners' alpha */
    h.w[2] = static_cast<uint32_t>(s.src & 7U) << 29 |
             static_cast<uint32_t>(s.dst & 7U) << 26 | fog << 22 | 1U << 20;
    if (textured) {
        const Texture &t = textures[s.texture];
        const uint32_t filter =
            std::min(s.sample & SAMPLE_FILTER,
                     static_cast<uint32_t>(SA_FILTER_TRILINEAR));

        h.w[2] |= (s.flags & BATCH_OPAQUE ? 1U : 0U) << 19 |
                  (s.sample & SAMPLE_FLIP_U ? 1U : 0U) << 18 |
                  (s.sample & SAMPLE_FLIP_V ? 1U : 0U) << 17 |
                  (s.sample & SAMPLE_CLAMP_U ? 1U : 0U) << 16 |
                  (s.sample & SAMPLE_CLAMP_V ? 1U : 0U) << 15 | filter << 13 |
                  (s.sample & SAMPLE_ADJUST) >> SAMPLE_ADJUST_SHIFT << 8 |
                  (s.flags & BATCH_DECAL ? 0U : 3U) << 6 | t.size;
        h.w[3] = t.control;
    }
    return offset ? ~0U : 0U;
}

inline void Raster::Impl::corner(const Vertex &v, const Spot &s,
                                 const float *scale, uint32_t offset_mask)
{
    Packet &p = next();

    p.w[0] = PARA_VERTEX;
    memcpy(&p.w[1], &s, 12);
    if (scale == nullptr) {
        memcpy(&p.w[4], v.uv, 8);
    } else {
        p.w[4] = bits(v.uv[0] * scale[0]);
        p.w[5] = bits(v.uv[1] * scale[1]);
    }
    p.w[6] = argb(v.base);
    p.w[7] = argb(v.offset) & offset_mask;
    last = &p;
}

/* the part of a triangle past near_z */
void Raster::Impl::clip(const PictureUniform &p, const Vertex *const v[3],
                        bool screen, float near_z, const float *scale,
                        uint32_t offset_mask)
{
    Cut in[3], out[4];
    int n = 0;

    for (int i = 0; i < 3; i++) {
        const float *a = v[i]->at;
        Cut &c = in[i];

        /* the pixel times its depth, which a cut moves along a line */
        if (screen) {
            c.z = a[2];
            c.x = a[0] * stretch * c.z;
            c.y = a[1] * rise * c.z;
        } else {
            float eye[3];

            for (int j = 0; j < 3; j++) {
                const float *row = &p.view[j * 4];

                eye[j] = row[0] * a[0] + row[1] * a[1] + row[2] * a[2] + row[3];
            }
            c.z = eye[2];
            c.x = (p.project[0] * eye[0] + p.project[2] * c.z) * stretch;
            c.y = (p.project[1] * eye[1] + p.project[3] * c.z) * rise;
        }
        c.u = v[i]->uv[0] * (scale != nullptr ? scale[0] : 1.0F);
        c.v = v[i]->uv[1] * (scale != nullptr ? scale[1] : 1.0F);
        const uint32_t words[2] = {argb(v[i]->base),
                                   argb(v[i]->offset) & offset_mask};

        for (int k = 0; k < 8; k++) {
            c.color[k] =
                static_cast<float>(words[k / 4] >> (k % 4 * 8) & 0xffU);
        }
    }
    for (int i = 0; i < 3; i++) {
        const Cut &a = in[i], &b = in[(i + 1) % 3];
        const bool stays = a.z >= near_z, comes = b.z >= near_z;

        if (stays) {
            out[n++] = a;
        }
        if (stays != comes) {
            const float t = (near_z - a.z) / (b.z - a.z);
            float from[13], to_[13];

            static_assert(sizeof(Cut) == sizeof from, "a cut's floats");
            memcpy(from, &a, sizeof from);
            memcpy(to_, &b, sizeof to_);
            for (int k = 0; k < 13; k++) {
                from[k] += (to_[k] - from[k]) * t;
            }
            memcpy(&out[n], from, sizeof from);
            out[n++].z = near_z;
        }
    }
    if (n < 3) {
        return;
    }
    /* its corners in a strip's order, the fourth between the first two */
    static const int order[2][4] = {{0, 1, 2, 0}, {0, 1, 3, 2}};

    for (int i = 0; i < n; i++) {
        const Cut &c = out[order[n - 3][i]];
        const float w = 1.0F / c.z;
        uint32_t words[2] = {0, 0};
        Packet &q = next();

        for (int k = 0; k < 8; k++) {
            words[k / 4] |= static_cast<uint32_t>(c.color[k] + 0.5F)
                            << (k % 4 * 8);
        }
        q.w[0] = PARA_VERTEX | (i == n - 1 ? STRIP_END : 0);
        q.w[1] = bits(c.x * w);
        q.w[2] = bits(c.y * w);
        q.w[3] = bits(w);
        q.w[4] = bits(c.u);
        q.w[5] = bits(c.v);
        q.w[6] = words[0];
        q.w[7] = words[1];
    }
}

/* a batch's triangles as strips. two in a row that share an edge, the second
 * turning on from it, go on in one, as the disc's own strips came apart */
void Raster::Impl::batch(const PictureUniform &p, const Vertex *vertices,
                         const Batch &b)
{
    const State &s = b.state;
    const bool screen = (s.flags & BATCH_SCREEN) != 0;
    const bool vertex_fog =
        (s.flags >> BATCH_FOG_SHIFT & 3U) == SA_FOG_VERTEX;
    const float near_z =
        s.flags & BATCH_NEAR && p.fog[1] > 1.0F ? p.fog[1] : 1.0F;
    const uint32_t *at = given->data() + b.first;
    const uint32_t *end = at + b.count;
    const uint32_t offset_mask = header(s);
    const Texture &t = textures[s.flags & BATCH_TEXTURE ? s.texture : 0];
    const float *scale =
        t.scale[0] != 1.0F || t.scale[1] != 1.0F ? t.scale : nullptr;
    constexpr uint32_t NONE = ~0U;
    uint32_t before = NONE, latest = NONE; /* the strip's last two */
    bool odd = false;
    Vertex fogged[3];

    if (screen) {
        for (const uint32_t *i = at; i != end; i++) {
            const float *a = vertices[*i].at;

            spots[*i] =
                Spot{a[0] * stretch, a[1] * rise, 1.0F / a[2], a[2]};
        }
    }
    for (; at != end; at += 3) {
        const uint32_t e[3] = {at[0], at[1], at[2]};
        const Spot &x = spots[e[0]], &y = spots[e[1]], &z = spots[e[2]];
        const bool nearer =
            !(x.z >= near_z && y.z >= near_z && z.z >= near_z);

        if (nearer || vertex_fog) {
            const Vertex *v[3] = {&vertices[e[0]], &vertices[e[1]],
                                  &vertices[e[2]]};

            if (last != nullptr) {
                last->w[0] |= STRIP_END;
                last = nullptr;
            }
            before = latest = NONE;
            if (nearer && x.z < near_z && y.z < near_z && z.z < near_z) {
                continue;
            }
            /* a color c under f of fog color g is c (1 - f) + g f, which a
             * base times 1 - f and an offset of g f give */
            for (int i = 0; i < 3 && vertex_fog; i++) {
                const uint32_t f = v[i]->offset >> 24;
                auto *base = reinterpret_cast<uint8_t *>(&fogged[i].base);
                auto *offset = reinterpret_cast<uint8_t *>(&fogged[i].offset);

                fogged[i] = *v[i];
                for (int c = 0; c < 3; c++) {
                    const auto g =
                        static_cast<uint32_t>(p.fog_color[c] * 255.0F + 0.5F);
                    const uint32_t color =
                        s.flags & BATCH_OFFSET ? offset[c] : 0U;
                    uint32_t in = (color * (255 - f) + g * f + 127) / 255;

                    base[c] = static_cast<uint8_t>(
                        (base[c] * (255 - f) + 127) / 255);
                    if (offset_mask != 0) {
                        offset[c] = static_cast<uint8_t>(in);
                    } else {
                        base[c] = static_cast<uint8_t>(
                            std::min(base[c] + in, 255U));
                    }
                }
                v[i] = &fogged[i];
            }
            clip(p, v, screen, near_z, scale, offset_mask);
            continue;
        }
        const auto w = static_cast<float>(across);
        const auto h = static_cast<float>(down);

        if ((x.x < 0.0F && y.x < 0.0F && z.x < 0.0F) ||
            (x.y < 0.0F && y.y < 0.0F && z.y < 0.0F) ||
            (x.x > w && y.x > w && z.x > w) ||
            (x.y > h && y.y > h && z.y > h)) {
            continue;
        }
        if (last != nullptr) {
            /* a strip's odd triangles turn the other way */
            const uint32_t first = odd ? latest : before;
            const uint32_t second = odd ? before : latest;
            uint32_t add = NONE;

            if (e[0] == first && e[1] == second) {
                add = e[2];
            } else if (e[1] == first && e[2] == second) {
                add = e[0];
            } else if (e[2] == first && e[0] == second) {
                add = e[1];
            }
            if (add != NONE) {
                corner(vertices[add], spots[add], scale, offset_mask);
                before = latest;
                latest = add;
                odd = !odd;
                continue;
            }
            last->w[0] |= STRIP_END;
            last = nullptr;
        }
        for (uint32_t i : e) {
            corner(vertices[i], spots[i], scale, offset_mask);
        }
        before = e[1];
        latest = e[2];
        odd = true;
    }
    if (last != nullptr) {
        last->w[0] |= STRIP_END;
        last = nullptr;
    }
}

/* the registers the core reads, by their places in the chip, and the plane
 * under the picture. room is the picture's, for its own plane */
void Raster::Impl::registers(const PictureUniform &p, uint32_t clear,
                             uint32_t room)
{
    static uint32_t block[REGISTERS_BYTES / 4];
    auto channel = [&p](int i) {
        return static_cast<uint32_t>(p.fog_color[i] * 255.0F + 0.5F);
    };
    const uint32_t plane = room * 16; /* in words, ISP_BACKGND_T's */

    block[0x088 / 4] = bits(BACK_DEPTH);
    block[0x08c / 4] = 1U << 24 | plane << 3;
    block[0x0b0 / 4] = channel(0) << 16 | channel(1) << 8 | channel(2);
    block[0x0b8 / 4] = 0;
    if (p.fog[0] > 0.0F) {
        int exponent = 0;
        const float part = frexpf(p.fog[0], &exponent);

        block[0x0b8 / 4] =
            std::min(static_cast<uint32_t>(part * 256.0F + 0.5F), 255U) << 8 |
            (static_cast<uint32_t>(exponent - 1) & 0xffU);
    }
    for (uint32_t i = 0; i < 128; i++) {
        block[0x200 / 4 + i] = static_cast<uint32_t>(p.table[2 * i]) << 8 |
                               static_cast<uint32_t>(p.table[2 * i + 1]);
    }
    memcpy(core::at(LISTS + room * LISTS_BYTES + REGISTERS_IN), block,
           sizeof block);

    /* its polygon: three corners of one color, each x, y, 1/z and color */
    const uint32_t color = clear | 0xff000000U;
    const uint32_t words[15] = {
        0,           1U << 20 | FOG_NONE << 22 | 1U << 29, 0, 0, 0,
        bits(BACK_DEPTH), color, bits(static_cast<float>(across)), 0,
        bits(BACK_DEPTH), color, 0, bits(static_cast<float>(down)),
        bits(BACK_DEPTH), color};

    for (uint32_t i = 0; i < 15; i++) {
        /* the chip reads it by its other path, whose words lie two apart */
        memcpy(core::at(TEXTURES + (plane + i) * 8), &words[i], 4);
    }
}

void Raster::Impl::report(uint64_t waited, uint64_t placed, uint64_t written,
                          uint32_t bytes, size_t states, size_t count_of)
{
    auto &t = times;

    if (t.every == 0) {
        return;
    }
    t.waited += waited;
    t.placed += placed;
    t.written += written;
    t.most = std::max(t.most, placed + written);
    t.cycles += core::load(STATUS + 4);
    t.bytes += bytes;
    t.states += states;
    t.vertices += count_of;
    if (++t.n < t.every) {
        return;
    }
    const uint64_t now = now_ns();
    const double n = t.n, mhz = static_cast<double>(core::clock_mhz());

    fprintf(stderr,
            "vr2: %u pictures, %.1f ms each: place %.2f, write %.2f, at most "
            "%.2f together, wait %.2f, the core's drawing %.2f ms; %.0f "
            "vertices, %.0f batches, %.0f KB; %u waits of %.2f ms, for %.1f "
            "pictures; %.1f MB of textures\n",
            t.n, static_cast<double>(now - t.began) / n / 1e6,
            static_cast<double>(t.placed) / n / 1e6,
            static_cast<double>(t.written) / n / 1e6,
            static_cast<double>(t.most) / 1e6,
            static_cast<double>(t.waited) / n / 1e6,
            static_cast<double>(t.cycles) / n / (mhz > 0 ? mhz : 100) / 1e3,
            static_cast<double>(t.vertices) / n,
            static_cast<double>(t.states) / n,
            static_cast<double>(t.bytes) / n / 1024,
            static_cast<uint32_t>(t.waits),
            static_cast<double>(t.slept) / 1e6 /
                static_cast<double>(std::max<uint64_t>(t.waits, 1)),
            static_cast<double>(t.behind) /
                static_cast<double>(std::max<uint64_t>(t.waits, 1)),
            static_cast<double>(held_bytes()) / (1 << 20));
    const uint32_t every = t.every;

    t = {};
    t.every = every;
    t.began = now;
}

Raster::~Raster()
{
    if (impl_ != nullptr && impl_->broken.empty() && impl_->picture != 0) {
        std::string why;

        impl_->wait_for(impl_->picture, why);
    }
    delete impl_;
}

bool Raster::open(const RasterOptions &options, std::string &why)
{
    if (impl_ != nullptr) {
        why = "the raster is open";
        return false;
    }
    impl_ = new Impl();
    Impl &r = *impl_;

    r.readback = options.readback;
    r.large = options.resolution > 1;
    r.frames.resize(options.frames, 0);
    if (!core::open(why)) {
        return false;
    }
    char words[80];

    snprintf(words, sizeof words, "Pinedra SPEC VR2 at %.0f MHz",
             static_cast<double>(core::clock_mhz()));
    r.device = words;
    r.holes.push_back(Room{PLANES_BYTES, TEXTURES_BYTES - PLANES_BYTES});

    const char *every = getenv("SA_VR2_TIMES");

    r.times.every = every != nullptr
                        ? static_cast<uint32_t>(strtoul(every, nullptr, 10))
                        : 0;
    r.times.began = now_ns();
    /* a new session: the core starts the ring over once it sees the epoch */
    core::store(FENCE, 0);
    core::store(RING_AT, RING);
    core::store(RING_AT + 4, RING_WORDS);
    core::store(BINS_AT, BINS);
    core::store(BINS_AT + 4, BINS_BYTES);
    /* the screen shows each picture in turn, none in another's place */
    core::store(TAIL + 4, (core::load(TAIL + 4) & ~1U) |
                              (options.vsync && options.window ? 1U : 0U));
    r.epoch = (core::load(TAIL) >> 20) % 0xfffU + 1;
    core::store(TAIL, r.epoch << 20);
    const uint64_t began = now_ns();

    while (core::load(HEAD + 4) != r.epoch) {
        const timespec nap{0, 200000};

        if (now_ns() - began > PATIENCE_NS) {
            why = "the core takes no session: load it again";
            r.broken = why;
            return false;
        }
        nanosleep(&nap, nullptr);
    }
    /* texture 0, white, for the batches without one */
    Image white;

    white.width = 8;
    white.height = 8;
    white.rgba.assign(8 * 8 * 4, 255);
    r.textures.emplace_back();
    r.free.push_back(0);
    add_texture(white, why);
    return why.empty();
}

std::string Raster::device_name() const
{
    return impl_ != nullptr ? impl_->device : "";
}

uint32_t Raster::add_texture(const Image &image, std::string &why)
{
    Impl &r = *impl_;
    constexpr uint32_t LEAST = 8, MOST = 1024;
    uint32_t w = image.width, h = image.height;
    const uint8_t *rgba = image.rgba.data();

    if (broken(why)) {
        return 0;
    }
    if (w == 0 || h == 0 || w > MOST || h > MOST) {
        why = "a texture of a size the core has none for";
        return 0;
    }
    /* what alpha it holds picks its texels */
    bool clear = false, partly = false;

    for (size_t i = 3; i < image.rgba.size() && !partly; i += 4) {
        clear = clear || rgba[i] == 0;
        partly = rgba[i] != 0 && rgba[i] != 255;
    }
    const Format format = partly ? ARGB4444 : clear ? ARGB1555 : RGB565;
    Texture made;
    const bool rows = !power(w) || !power(h);

    if (!rows && (w < LEAST || h < LEAST)) {
        /* the chip's least side is 8, so each texel goes over again */
        const uint32_t across = std::max(LEAST / w, 1U);
        const uint32_t down = std::max(LEAST / h, 1U);

        r.level.resize(static_cast<size_t>(w) * across * h * down * 4);
        uint8_t *to = r.level.data();

        for (uint32_t y = 0; y < h * down; y++) {
            for (uint32_t x = 0; x < w * across; x++, to += 4) {
                memcpy(to, rgba + (y / down * w + x / across) * 4, 4);
            }
        }
        rgba = r.level.data();
        w *= across;
        h *= down;
    }
    const uint32_t wide = 1U << log2_of(std::max(w, LEAST));
    const uint32_t high = 1U << log2_of(std::max(h, LEAST));

    if (rows) {
        /* a movie's picture, by rows in a larger texture. the texel past an
         * edge repeats it, for the filter */
        const uint32_t down = std::min(h + 1, high);

        r.texels.assign(static_cast<size_t>(wide) * down, 0);
        for (uint32_t y = 0; y < down; y++) {
            uint16_t *to = &r.texels[static_cast<size_t>(y) * wide];

            if (y == h) {
                memcpy(to, to - wide, wide * sizeof *to);
                break;
            }
            for (uint32_t x = 0; x < w; x++, rgba += 4) {
                to[x] = texel(rgba, format);
            }
            if (w < wide) {
                to[w] = to[w - 1];
            }
        }
        made.control = 1U << 26;
        made.scale[0] = static_cast<float>(w) / static_cast<float>(wide);
        made.scale[1] = static_cast<float>(h) / static_cast<float>(high);
    } else if (w == h) {
        /* the smaller levels lie before the largest, from 1 by 1 */
        uint32_t at = 3;

        for (uint32_t side = 1; side < w; side *= 2) {
            at += side * side;
        }
        r.texels.assign(at + static_cast<size_t>(w) * h, 0);
        twiddle(rgba, w, h, format, &r.texels[at]);
        if (rgba != r.level.data()) {
            r.level.assign(rgba, rgba + static_cast<size_t>(w) * h * 4);
        }
        for (uint32_t side = w; side > 1; side /= 2) {
            halve(r.level, side);
            at -= side / 2 * (side / 2);
            twiddle(r.level.data(), side / 2, side / 2, format, &r.texels[at]);
        }
        made.control = 1U << 31;
    } else {
        r.texels.resize(static_cast<size_t>(w) * h);
        twiddle(rgba, w, h, format, r.texels.data());
    }
    /* whole lines of the core's memory */
    r.texels.resize((r.texels.size() + 31) & ~size_t{31});
    made.bytes = static_cast<uint32_t>(r.texels.size() * 2);
    r.collect();
    /* what the pictures on their way still hold may be what is missing */
    while (!r.take(made.bytes, made.at)) {
        if (r.leaving.empty()) {
            why = "the core's 16 MB of textures are full";
            return 0;
        }
        if (!r.wait_for(r.leaving.front().picture, why)) {
            return 0;
        }
        r.collect();
    }
    memcpy(core::at(TEXTURES + made.at), r.texels.data(), made.bytes);
    made.control |= static_cast<uint32_t>(format) << 27 | made.at >> 3;
    made.size = (log2_of(wide) - 3) << 3 | (log2_of(high) - 3);

    auto index = static_cast<uint32_t>(r.textures.size());

    if (!r.free.empty()) {
        index = r.free.back();
        r.free.pop_back();
    } else {
        r.textures.emplace_back();
    }
    r.textures[index] = made;
    return index;
}

void Raster::free_texture(uint32_t texture)
{
    Impl &r = *impl_;

    if (texture == 0 || texture >= r.textures.size()) {
        return;
    }
    const Texture &t = r.textures[texture];

    r.leaving.push_back(Leaving{Room{t.at, t.bytes}, r.picture});
    r.textures[texture] = Texture{};
    r.free.push_back(texture);
}

float Raster::reach() const
{
    return 0.0F;
}

void Raster::indices(const std::vector<uint32_t> &list)
{
    impl_->given = &list;
}

bool Raster::submit(uint32_t frame, const PictureUniform &picture,
                    uint32_t clear, const std::vector<Vertex> &vertices,
                    const std::vector<Batch> &batches, bool, std::string &why,
                    const std::vector<float> *)
{
    Impl &r = *impl_;

    if (broken(why)) {
        return false;
    }
    if (r.given == nullptr) {
        why = "the raster has no indices";
        return false;
    }
    const uint32_t number = r.picture + 1;
    const uint32_t room = number % ROOMS;
    const uint64_t began = now_ns();

    /* a drawer's thread goes to the second core. the game's own stays */
    if (!r.settled) {
        r.settled = true;
        if (syscall(SYS_gettid) != getpid()) {
            core::work(core::Work::DRAW);
        }
    }

    /* the picture that last had the room is drawn, and at most two wait */
    if (number > ROOMS - 1 && !r.wait_for(number - (ROOMS - 1), why)) {
        return false;
    }
    r.collect();
    const uint32_t at = LISTS + room * LISTS_BYTES;

    r.to = core::at(at);
    r.left = PACKETS - 2; /* but for the lists' ends */
    r.count = 0;
    r.last = nullptr;
    const uint64_t waited = now_ns();

    /* the player may choose another in MiSTer's menu as the game runs */
    if (menu::resolution() >= 0) {
        r.large = menu::resolution() > 0;
    }
    r.across = ACROSS[r.large][r.wide];
    r.down = DOWN[r.large];
    r.rise = static_cast<float>(r.down) / static_cast<float>(HEIGHT);
    r.stretch = static_cast<float>(r.across) / static_cast<float>(WIDTH);
    r.shown[number % SCREENS] = r.across;
    r.rows[number % SCREENS] = r.down;
    r.place(picture, vertices.data(), static_cast<uint32_t>(vertices.size()));
    const uint64_t placed = now_ns();

    for (uint8_t blend = 0; blend < 2; blend++) {
        bool any = false;

        for (const Batch &b : batches) {
            if (b.state.blend == blend && b.count != 0) {
                r.batch(picture, vertices.data(), b);
                any = true;
            }
        }
        if (any) {
            r.send();
            r.left++;
            r.next() = Packet{};
            r.send();
        }
    }
    const auto bytes = static_cast<uint32_t>(r.to - core::at(at));

    r.registers(picture, clear, room);
    /* the field word's bit 3: 16 MB of textures */
    const uint32_t described[8] = {
        at, bytes, at + REGISTERS_IN, TEXTURES, 0, 0, 1U << 3, 0};

    memcpy(core::at(at + FRAME_IN), described, sizeof described);

    const uint32_t packets[BLOCK] = {
        7U << 24, SHOWN[number % SCREENS], r.across | r.down << 16, STRIDE,
        9U << 24, at + FRAME_IN,
        4U << 24,
        5U << 24, FENCE, number,
    };

    memcpy(core::at(RING + r.tail * 4), packets, sizeof packets);
    r.tail = (r.tail + BLOCK) % RING_WORDS;
    core::store(TAIL, r.epoch << 20 | r.tail);
    r.picture = number;
    r.frames[frame] = number;
    r.report(waited - began, placed - waited, now_ns() - placed, bytes,
             batches.size(), vertices.size());
    return true;
}

void Raster::wide(bool on)
{
    impl_->wide = on;
}

bool Raster::broken(std::string &why) const
{
    if (impl_ == nullptr || impl_->broken.empty()) {
        return false;
    }
    why = impl_->broken;
    return true;
}

bool Raster::done(uint32_t frame)
{
    Impl &r = *impl_;

    return !r.broken.empty() ||
           static_cast<int32_t>(r.drawn() - r.frames[frame]) >= 0;
}

void Raster::wait(uint32_t frame)
{
    std::string why;

    if (impl_->broken.empty()) {
        impl_->wait_for(impl_->frames[frame], why);
    }
}

uint32_t Raster::lost(uint32_t)
{
    return 0;
}

uint32_t Raster::cut(uint32_t)
{
    return 0;
}

/* the last picture's time in the core's renderer */
uint64_t Raster::gpu_ns(uint32_t)
{
    const float mhz = core::clock_mhz();

    return mhz > 0.0F ? static_cast<uint64_t>(
                            static_cast<float>(core::load(STATUS + 4)) *
                            1000.0F / mhz)
                      : 0;
}

bool Raster::read(uint32_t frame, void *rgba)
{
    Impl &r = *impl_;
    const uint32_t number = r.frames[frame];
    std::string why;

    /* a later picture may lie where this one did */
    if (!r.readback || number == 0 || r.picture - number >= SCREENS ||
        !r.broken.empty() || !r.wait_for(number, why)) {
        return false;
    }
    const uint32_t across = r.shown[number % SCREENS];
    std::vector<uint32_t> row(across);
    auto *to = static_cast<uint8_t *>(rgba);

    for (uint32_t y = 0; y < HEIGHT; y++) {
        memcpy(row.data(),
               core::at(SHOWN[number % SCREENS] +
                        y * r.rows[number % SCREENS] / HEIGHT * STRIDE),
               static_cast<size_t>(across) * 4);
        for (uint32_t x = 0; x < WIDTH; x++, to += 4) {
            const uint32_t c = argb(row[x * across / WIDTH]) | 0xff000000U;

            memcpy(to, &c, 4);
        }
    }
    return true;
}

} // namespace pc
