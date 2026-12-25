/* the raster of raster.h over OpenGL 1.4's fixed functions, for Pinedra's GPU
 * on the MiSTer. any host's OpenGL draws it too, so its pictures are held to
 * the Vulkan raster's on a PC. the batches that blend do so in the order they
 * come, as the scene sorts them. Pinedra's driver can order triangles itself
 * (GL_PND_ordered_translucency), at far more than the scene's sort costs.
 *
 * a pixel of the PowerVR is texel * base + offset, then fog. OpenGL 1.4 has
 * the texel, the base and the fog. the offset goes:
 * - by the second texture unit where a batch's offsets are of one tint or two,
 *   brighter and darker, as one or two lights' highlights are. the unit's
 *   texture has a row for each tint, from black to its brightest, and a
 *   corner's coordinates pick from it
 * - by a second draw that adds it, where they are not
 *
 * the fog table goes as OpenGL's linear fog where the table is one, which
 * Ninja's njGenerateFogTable3 makes it, else by a fog coordinate a corner.
 * Pinedra's driver takes a draw with fog coordinates its slow way.
 *
 * Pinedra's driver runs on a thread of its own, on the ARM's other core, and
 * copies what a call gives it. so the raster calls it from the game's thread,
 * and a picture counts as retired once it is given */
#include "raster.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <unordered_map>

#include "../gles/gles.h"
#include "gl1.h"

namespace pc {

namespace {

constexpr uint32_t LAST = ~0U;
/* the ramp texture's rows. a picture starts it anew once few are left */
constexpr uint32_t TINTS = 128;
constexpr uint32_t TINTS_LEFT = 32;

/* a corner whose batch can't go as the scene gave it. fog is 1 less the
 * fog's share where the batch takes fog coordinates */
struct Corner {
    float at[3];
    float uv[2];
    uint32_t base;
    float ramp[2];
    float fog;
};

struct Texture {
    uint32_t name = 0;
    bool levels = false;
    uint32_t sample = LAST; /* what its parameters hold */
};

struct Frame {
    std::vector<uint8_t> pixels; /* the picture, under readback */
    bool sent = false;
};

/* how a run's corners take their offset */
enum Offset : uint8_t {
    NO_OFFSET,
    RAMP, /* by the second unit */
    OVER, /* by a second draw, which this run is */
};

/* the fogs a run may ask OpenGL for */
enum Fog : uint8_t {
    NO_FOG,
    LINEAR_FOG, /* the table's, by view z */
    CORNER_FOG, /* by a coordinate a corner */
};

/* batches in a row that OpenGL draws under one state */
struct Run {
    State state;
    Fog fog = NO_FOG;
    Offset offset = NO_OFFSET;
    bool own = false; /* its corners lie in corners, else in the scene's */
    uint32_t first = 0;
    uint32_t count = 0;
    uint32_t next = LAST; /* the group's next */
    uint32_t tail = LAST; /* the group's last, at its first */
};

/* a PowerVR blend instruction as GL's factor. 2 and 3 take the other one's
 * color, and GL takes its alpha for alpha */
gl1::Enum factor(uint32_t instruction, bool source)
{
    static const gl1::Enum rest[4] = {
        gl1::SRC_ALPHA, gl1::ONE_MINUS_SRC_ALPHA, gl1::DST_ALPHA,
        gl1::ONE_MINUS_DST_ALPHA};

    switch (instruction & 7) {
    case 0:
        return gl1::ZERO;
    case 1:
        return gl1::ONE;
    case 2:
        return source ? gl1::DST_COLOR : gl1::SRC_COLOR;
    case 3:
        return source ? gl1::ONE_MINUS_DST_COLOR : gl1::ONE_MINUS_SRC_COLOR;
    default:
        return rest[(instruction & 7) - 4];
    }
}

/* the bias on the mipmap's level that a D adjust gives: the PowerVR
 * multiplies the texels a pixel spans by it. an adjust of 0 keeps to the
 * largest level */
float bias_of(uint32_t sample)
{
    uint32_t adjust = (sample & SAMPLE_ADJUST) >> SAMPLE_ADJUST_SHIFT;

    return adjust == 0 ? -15.0F
                       : log2f(static_cast<float>(adjust) /
                               static_cast<float>(ADJUST_ONE));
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

/* an opaque batch the depth test alone settles, whatever order it draws in.
 * only corners of one depth can tell */
bool settled(const State &s)
{
    return s.blend == 0 && s.depth == SA_DEPTH_GEQUAL && s.depth_write != 0;
}

uint32_t fog_mode(uint32_t flags)
{
    return (flags >> BATCH_FOG_SHIFT) & 3U;
}

/* the fog table's share of fog at view z: 1/z times the density, held to 1
 * to 256, picks an entry by its exponent and top four bits, and the rest
 * moves from the entry's high byte to its low */
float table_fog(const PictureUniform &picture, float z)
{
    float w = std::min(std::max(picture.fog[0] / z, 1.0F), 255.9999F);
    int exponent = 0;
    float part = frexpf(w, &exponent) * 32.0F - 16.0F;
    int step = std::min(static_cast<int>(part), 15);
    const float *entry = &picture.table[((exponent - 1) * 16 + step) * 2];

    return (entry[0] + (entry[1] - entry[0]) *
                           (part - static_cast<float>(step))) / 255.0F;
}

} // namespace

struct Raster::Impl {
    Window *window = nullptr;
    bool readback = false;
    bool vsync = true;
    bool wide = false;
    std::string broken;
    std::string device;
    std::vector<Frame> frames;
    std::vector<Texture> textures;
    std::vector<uint32_t> free;
    uint32_t ramp = 0;
    /* the ramp's pairs of tints by their first row, and whether its texture
     * holds them all */
    std::unordered_map<uint64_t, uint32_t> tints;
    std::vector<uint8_t> ramps;
    bool ramps_held = false;
    const std::vector<uint32_t> *given = nullptr; /* the scene's indices */
    /* the picture's vertices as own runs draw them, at the same indices, then
     * copies for OVER runs. it keeps its room, and holds stale corners where
     * no own run draws */
    std::vector<Corner> corners;
    std::vector<uint32_t> extra; /* OVER runs' indices, after the scene's */
    /* the batch each vertex was last listed for, and one batch's vertices */
    std::vector<uint32_t> listed;
    std::vector<uint32_t> points;
    uint32_t batches = 0, used = 0;
    /* a batch's offsets, each once or a few times, by a hash: a mesh's come
     * from few palette entries, and telling a tint divides, which the ARM
     * does slowly. batch is the one that a slot holds an offset of */
    static constexpr uint32_t SHADES = 256;
    struct Shade {
        uint32_t color = 0;
        uint32_t batch = 0;
        bool second = false;
    } shades[SHADES];
    std::vector<uint32_t> colors;
    std::vector<Run> runs;
    std::vector<Run> over; /* opaque runs' second draws, not yet added */
    std::vector<uint32_t> groups; /* each group's first run */
    std::unordered_map<uint64_t, uint32_t> opaque;
    /* the last table a line was fitted to, and the line */
    float fitted[4 + 256] = {};
    bool line = false, line_none = false;
    float line_start = 0.0F, line_end = 1.0F;

    void fit(const PictureUniform &picture);
    void take(const PictureUniform &picture, const Vertex *vertices,
              const Batch &batch);
    void add(const Run &run);
    uint32_t tint_of(const Vertex *vertices, uint32_t pair[2]);
    void sampled(uint32_t index, uint32_t sample);
    void draw(const PictureUniform &picture, const Vertex *vertices);
};

/* the straight line the fog table makes over view z, if it makes one: its
 * start and end as OpenGL's linear fog takes them */
void Raster::Impl::fit(const PictureUniform &picture)
{
    constexpr int ENTRIES = 128;
    constexpr float MOST_OFF = 0.03F;
    double n = 0, sz = 0, sa = 0, szz = 0, sza = 0;
    float before = 1e9F, after = 0.0F; /* the last with none, the first full */
    bool any = false;

    if (memcmp(fitted, picture.fog, sizeof picture.fog) == 0 &&
        memcmp(fitted + 4, picture.table, sizeof picture.table) == 0) {
        return;
    }
    memcpy(fitted, picture.fog, sizeof picture.fog);
    memcpy(fitted + 4, picture.table, sizeof picture.table);
    auto entry_z = [&](int i) {
        return picture.fog[0] /
               ldexpf(1.0F + static_cast<float>(i % 16) / 16.0F, i / 16);
    };

    for (int i = 0; i < ENTRIES; i++) {
        float a = picture.table[i * 2] / 255.0F;
        float z = entry_z(i);

        any = any || a > 0.0F;
        if (a <= 0.004F) {
            before = std::min(before, 1e9F);
            after = after == 0.0F ? z : after;
        } else if (a >= 0.996F) {
            before = z;
        } else {
            n++;
            sz += z;
            sa += a;
            szz += static_cast<double>(z) * z;
            sza += static_cast<double>(z) * a;
        }
    }
    line_none = !any;
    line = !any;
    if (!any) {
        return;
    }
    double spread = n * szz - sz * sz;

    if (n >= 2 && spread > 0) {
        double slope = (n * sza - sz * sa) / spread;
        double rest = (sa - slope * sz) / n;

        if (slope > 0) {
            line_start = static_cast<float>(-rest / slope);
            line_end = static_cast<float>((1.0 - rest) / slope);
            line = true;
        }
    } else if (after > 0.0F && before < 1e9F && before > after) {
        line_start = after;
        line_end = before;
        line = true;
    }
    for (int i = 0; i < ENTRIES && line; i++) {
        float a = (entry_z(i) - line_start) / (line_end - line_start);

        a = std::min(std::max(a, 0.0F), 1.0F);
        line = fabsf(a - picture.table[i * 2] / 255.0F) <= MOST_OFF;
    }
}

/* put run in the picture: an opaque one with those of its state since the
 * last that blends, and any other after all before it */
void Raster::Impl::add(const Run &run)
{
    bool free_order = settled(run.state) && run.offset != OVER;
    uint32_t into = LAST;
    uint64_t key = 0;

    if (free_order) {
        uint64_t words[3] = {0, 0, 0};

        static_assert(sizeof(State) <= sizeof words, "a state's key");
        memcpy(words, &run.state, sizeof(State));
        key = static_cast<uint64_t>(run.fog) | run.offset * 4U |
              (run.own ? 16U : 0U);
        for (uint64_t word : words) {
            key = (key ^ key >> 29) * 0x9e3779b97f4a7c15ULL ^ word;
        }
        auto found = opaque.find(key);

        into = found != opaque.end() ? found->second : LAST;
    } else {
        opaque.clear();
        into = groups.empty() ? LAST : groups.back();
    }
    if (into != LAST) {
        const Run &head = runs[into];

        if (memcmp(&head.state, &run.state, sizeof(State)) != 0 ||
            head.fog != run.fog || head.offset != run.offset ||
            head.own != run.own) {
            into = LAST;
        }
    }
    auto at = static_cast<uint32_t>(runs.size());

    if (into == LAST) {
        groups.push_back(at);
        if (free_order) {
            opaque[key] = at;
        }
        runs.push_back(run);
        runs[at].next = LAST;
        runs[at].tail = at;
        return;
    }
    Run &last = runs[runs[into].tail];

    if (last.first + last.count == run.first) {
        last.count += run.count;
        return;
    }
    last.next = at;
    runs[into].tail = at;
    runs.push_back(run);
    runs[at].next = LAST;
}

namespace {

/* a color's most of red, green and blue */
uint32_t most_of(uint32_t c)
{
    return std::max(std::max(c & 255, c >> 8 & 255), c >> 16 & 255);
}

/* the color of c's tint at its brightest. near tints come out as one */
uint32_t tint_at(uint32_t c)
{
    const uint32_t most = most_of(c);
    uint32_t tint = 0;

    for (int k = 0; k < 24; k += 8) {
        uint32_t part = (c >> k & 255) * 255 / most;

        tint |= std::min((part + 2) / 4 * 4, 255U) << k;
    }
    return tint;
}

/* how far tint, as bright as c, lies from c */
int off_tint(uint32_t c, uint32_t tint)
{
    const uint32_t most = most_of(c);
    int off = 0;

    for (int k = 0; k < 24; k += 8) {
        off = std::max(off, abs(static_cast<int>((tint >> k & 255) * most / 255) -
                                static_cast<int>(c >> k & 255)));
    }
    return off;
}

} // namespace

/* the first of the ramp's two rows for the points' offsets, or LAST where
 * they are of more tints, or no rows are left. two lights give a batch two
 * tints. they lie in rows side by side, so a triangle between them blends one
 * into the other. pair gets the two */
uint32_t Raster::Impl::tint_of(const Vertex *vertices, uint32_t pair[2])
{
    constexpr int MOST_OFF = 6;

    colors.clear();
    for (uint32_t i : points) {
        const uint32_t c = vertices[i].offset & 0xffffffU;
        Shade &s = shades[c * 0x9e3779b1U >> 24];

        if (c != 0 && (s.color != c || s.batch != batches)) {
            s.color = c;
            s.batch = batches;
            colors.push_back(c);
        }
    }
    pair[0] = pair[1] = 0;
    for (int row = 0; row < 2; row++) {
        uint32_t best = 0;

        for (uint32_t c : colors) {
            if (most_of(c) > most_of(best) &&
                (row == 0 || off_tint(c, pair[0]) > MOST_OFF)) {
                best = c;
            }
        }
        pair[row] = best != 0 ? tint_at(best) : pair[0];
        if (best == 0) {
            break;
        }
    }
    if (pair[0] > pair[1]) {
        std::swap(pair[0], pair[1]);
    }
    for (uint32_t c : colors) {
        Shade &s = shades[c * 0x9e3779b1U >> 24];

        s.color = c;
        s.second = false;
        if (pair[1] != pair[0]) {
            const int off = off_tint(c, pair[0]);
            const int off_second = off_tint(c, pair[1]);

            if (off > MOST_OFF && off_second > MOST_OFF) {
                return LAST;
            }
            s.second = off_second < off;
        }
    }
    const uint64_t key = static_cast<uint64_t>(pair[1]) << 32 | pair[0];
    auto found = tints.find(key);

    if (found != tints.end()) {
        return found->second;
    }
    auto first = static_cast<uint32_t>(tints.size() * 2);

    if (first == TINTS) {
        return LAST;
    }
    tints[key] = first;
    ramps_held = false;
    for (uint32_t row = 0; row < 2; row++) {
        uint8_t *to = &ramps[static_cast<size_t>(first + row) * 256 * 3];

        for (uint32_t x = 0; x < 256; x++) {
            for (int k = 0; k < 24; k += 8) {
                *to++ = static_cast<uint8_t>(
                    ((pair[row] >> k & 255) * x + 127) / 255);
            }
        }
    }
    return first;
}

/* the runs that draw batch, whose corners are copied where OpenGL can't take
 * them as they lie */
void Raster::Impl::take(const PictureUniform &picture, const Vertex *vertices,
                        const Batch &batch)
{
    const uint32_t *at = &(*given)[batch.first];
    const uint32_t flags = batch.state.flags;
    const uint32_t mode = fog_mode(flags);
    const bool screen = (flags & BATCH_SCREEN) != 0;
    const bool textured = (flags & BATCH_TEXTURE) != 0;
    Run run;
    uint32_t any = 0, tint = LAST;
    uint32_t pair[2] = {0, 0};

    if (batch.count == 0) {
        return;
    }
    run.state = batch.state;
    run.count = batch.count;
    /* the state holds only what a draw's own OpenGL state follows */
    run.state.flags &= BATCH_TEXTURE | BATCH_DECAL | BATCH_OPAQUE |
                       BATCH_SCREEN | BATCH_NEAR;
    if ((textured && (flags & BATCH_OFFSET)) || mode == SA_FOG_VERTEX) {
        for (uint32_t i = 0; i < batch.count; i++) {
            any |= vertices[at[i]].offset;
        }
    }
    if (mode == SA_FOG_TABLE && !line_none) {
        run.fog = line ? LINEAR_FOG : CORNER_FOG;
    } else if (mode == SA_FOG_VERTEX && (any >> 24) != 0) {
        run.fog = CORNER_FOG;
    }
    const bool offset =
        textured && (flags & BATCH_OFFSET) && (any & 0xffffffU) != 0;
    const bool filled = mode == SA_FOG_TABLE2; /* the fog's color alone */

    if (offset || screen || filled || run.fog == CORNER_FOG) {
        points.clear();
        batches++;
        for (uint32_t i = 0; i < batch.count; i++) {
            if (listed[at[i]] != batches) {
                listed[at[i]] = batches;
                points.push_back(at[i]);
            }
        }
    }
    if (offset && !filled) {
        tint = tint_of(vertices, pair);
        run.offset = tint != LAST ? RAMP : NO_OFFSET;
    }
    if (filled) {
        run.state.flags &= ~(BATCH_TEXTURE | BATCH_DECAL | BATCH_OPAQUE);
    }
    const bool twice = offset && !filled && tint == LAST;

    run.own = screen || run.offset == RAMP || run.fog == CORNER_FOG || filled;
    run.first = batch.first;
    if (!run.own) {
        add(run);
        if (!twice) {
            return;
        }
    }
    uint32_t fill = 0;

    for (int i = 0; i < 3; i++) {
        fill |= static_cast<uint32_t>(picture.fog_color[i] * 255.0F + 0.5F)
                << (8 * i);
    }
    bool blacks = false;
    const float rows[2] = {
        (static_cast<float>(tint) + 0.5F) / static_cast<float>(TINTS),
        (static_cast<float>(tint) + 1.5F) / static_cast<float>(TINTS)};

    for (uint32_t i : points) {
        const Vertex &v = vertices[i];
        Corner &c = corners[i];
        float z = v.at[2];

        memcpy(c.at, v.at, sizeof c.at);
        if (screen) {
            c.at[0] *= z;
            c.at[1] *= z;
        } else if (run.fog == CORNER_FOG || filled) {
            const float *row = &picture.view[8];

            z = row[0] * v.at[0] + row[1] * v.at[1] + row[2] * v.at[2] + row[3];
        }
        c.uv[0] = v.uv[0];
        c.uv[1] = v.uv[1];
        c.base = v.base;
        if (run.offset == RAMP) {
            const uint32_t color = v.offset & 0xffffffU;
            const Shade &s = shades[color * 0x9e3779b1U >> 24];
            const bool second =
                pair[0] != pair[1] && color != 0 &&
                (s.color == color ? s.second
                                  : off_tint(color, pair[1]) <
                                        off_tint(color, pair[0]));

            blacks = blacks || color == 0;
            c.ramp[0] =
                (static_cast<float>(most_of(v.offset)) + 0.5F) * (1.0F / 256);
            c.ramp[1] = second ? rows[1] : rows[0];
        }
        c.fog = 0.0F;
        if (mode == SA_FOG_VERTEX) {
            c.fog = static_cast<float>(v.offset >> 24) / 255.0F;
        } else if (run.fog == CORNER_FOG || filled) {
            c.fog = z > 0.0F ? table_fog(picture, z) : 0.0F;
        }
        if (filled) {
            c.base = fill | static_cast<uint32_t>(c.fog * 255.0F + 0.5F) << 24;
        }
    }
    /* a black corner is of any tint, so it takes one of its triangles' */
    for (uint32_t i = 0; blacks && pair[0] != pair[1] && i < batch.count;
         i += 3) {
        for (uint32_t k = i; k < i + 3; k++) {
            if ((vertices[at[k]].offset & 0xffffffU) != 0) {
                for (uint32_t j = i; j < i + 3; j++) {
                    if ((vertices[at[j]].offset & 0xffffffU) == 0) {
                        corners[at[j]].ramp[1] = corners[at[k]].ramp[1];
                    }
                }
                break;
            }
        }
    }
    if (run.own) {
        add(run);
    }
    if (!twice) {
        return;
    }
    /* the offset over it, times what the blend times the color by */
    const uint32_t first = used;

    used += static_cast<uint32_t>(points.size());
    if (corners.size() < used) {
        corners.resize(used);
    }
    for (uint32_t i = 0; i < points.size(); i++) {
        const Vertex &v = vertices[points[i]];
        Corner &c = corners[first + i];

        c = corners[points[i]];
        c.base = (v.offset & 0xffffffU) | (v.base & 0xff000000U);
        listed[points[i]] = first + i; /* till the next batch lists it */
    }
    run.first = static_cast<uint32_t>(given->size() + extra.size());
    for (uint32_t i = 0; i < batch.count; i++) {
        extra.push_back(listed[at[i]]);
    }
    for (uint32_t i : points) {
        listed[i] = 0;
    }
    run.own = true;
    run.offset = OVER;
    const bool opaque_under = settled(run.state);

    if (run.state.blend == 0) {
        run.state.blend = 1;
        run.state.src = SA_BLEND_ONE;
        run.state.flags &= ~(BATCH_TEXTURE | BATCH_DECAL | BATCH_OPAQUE);
        run.state.texture = 0;
        run.state.sample = 0;
    }
    run.state.dst = SA_BLEND_ONE;
    run.state.depth_write = 0;
    if (opaque_under) {
        over.push_back(run);
    } else {
        add(run);
    }
}

/* set the bound texture's own parameters as sample asks */
void Raster::Impl::sampled(uint32_t index, uint32_t sample)
{
    Texture &t = textures[index];
    const uint32_t key = sample & (SAMPLE_FILTER | SAMPLE_CLAMP_U |
                                   SAMPLE_CLAMP_V | SAMPLE_FLIP_U |
                                   SAMPLE_FLIP_V);

    if (t.sample == key) {
        return;
    }
    t.sample = key;
    const uint32_t filter = key & SAMPLE_FILTER;
    const bool point = filter == SA_FILTER_POINT;
    auto wrap = [&](uint32_t clamp, uint32_t flip) {
        return static_cast<int>(key & clamp  ? gl1::CLAMP_TO_EDGE
                                : key & flip ? gl1::MIRRORED_REPEAT
                                             : gl1::REPEAT);
    };
    gl1::Enum smaller = point ? gl1::NEAREST : gl1::LINEAR;

    if (t.levels) {
        smaller = point                          ? gl1::NEAREST_MIPMAP_NEAREST
                  : filter == SA_FILTER_TRILINEAR ? gl1::LINEAR_MIPMAP_LINEAR
                                                  : gl1::LINEAR_MIPMAP_NEAREST;
    }
    gl1::TexParameteri(gl1::TEXTURE_2D, gl1::TEXTURE_MAG_FILTER,
                       static_cast<int>(point ? gl1::NEAREST : gl1::LINEAR));
    gl1::TexParameteri(gl1::TEXTURE_2D, gl1::TEXTURE_MIN_FILTER,
                       static_cast<int>(smaller));
    gl1::TexParameteri(gl1::TEXTURE_2D, gl1::TEXTURE_WRAP_S,
                       wrap(SAMPLE_CLAMP_U, SAMPLE_FLIP_U));
    gl1::TexParameteri(gl1::TEXTURE_2D, gl1::TEXTURE_WRAP_T,
                       wrap(SAMPLE_CLAMP_V, SAMPLE_FLIP_V));
}

namespace {

void enable(gl1::Enum what, bool on)
{
    if (on) {
        gl1::Enable(what);
    } else {
        gl1::Disable(what);
    }
}

void enable_array(gl1::Enum what, bool on)
{
    if (on) {
        gl1::EnableClientState(what);
    } else {
        gl1::DisableClientState(what);
    }
}

void environment(gl1::Enum name, gl1::Enum value)
{
    gl1::TexEnvi(gl1::TEXTURE_ENV, name, static_cast<int>(value));
}

/* the first unit's color and alpha from the texel and the corner. over is a
 * second draw, whose corner's color is the offset */
void shade(uint32_t flags, bool over)
{
    const bool decal = (flags & BATCH_DECAL) != 0;
    const bool solid = (flags & BATCH_OPAQUE) != 0;

    if (!decal && !solid && !over) {
        environment(gl1::TEXTURE_ENV_MODE, gl1::MODULATE);
        return;
    }
    environment(gl1::TEXTURE_ENV_MODE, gl1::COMBINE);
    environment(gl1::COMBINE_RGB,
                decal || over ? gl1::REPLACE : gl1::MODULATE);
    environment(gl1::SOURCE0_RGB,
                over ? gl1::PRIMARY_COLOR : gl1::TEXTURE);
    environment(gl1::SOURCE1_RGB, gl1::PRIMARY_COLOR);
    environment(gl1::COMBINE_ALPHA,
                decal || solid ? gl1::REPLACE : gl1::MODULATE);
    environment(gl1::SOURCE0_ALPHA, !solid  ? gl1::TEXTURE
                                    : decal ? gl1::CONSTANT
                                            : gl1::PRIMARY_COLOR);
    environment(gl1::SOURCE1_ALPHA, gl1::PRIMARY_COLOR);
}

/* the projection: view space to OpenGL's clip space, for depths of 1/z from
 * 0 to 1/near, where near clips. under screen a corner is a pixel times its
 * z, and its z */
void project(const PictureUniform &picture, bool screen, float near_z)
{
    const float fx = screen ? 1.0F : picture.project[0];
    const float fy = screen ? 1.0F : picture.project[1];
    const float cx = screen ? 0.0F : picture.project[2];
    const float cy = screen ? 0.0F : picture.project[3];
    const float half_w = static_cast<float>(WIDTH) / 2.0F;
    const float half_h = static_cast<float>(HEIGHT) / 2.0F;
    const float m[16] = {
        fx / half_w,        0.0F,               0.0F,          0.0F,
        0.0F,               -fy / half_h,       0.0F,          0.0F,
        cx / half_w - 1.0F, 1.0F - cy / half_h, -1.0F,         1.0F,
        0.0F,               0.0F,               2.0F * near_z, 0.0F,
    };
    static const float same[16] = {1, 0, 0, 0, 0, 1, 0, 0,
                                   0, 0, 1, 0, 0, 0, 0, 1};
    float view[16] = {};

    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 4; column++) {
            view[column * 4 + row] = picture.view[row * 4 + column];
        }
    }
    view[15] = 1.0F;
    gl1::MatrixMode(gl1::PROJECTION);
    gl1::LoadMatrixf(m);
    gl1::MatrixMode(gl1::MODELVIEW);
    gl1::LoadMatrixf(screen ? same : view);
}

} // namespace

void Raster::Impl::draw(const PictureUniform &picture, const Vertex *vertices)
{
    static const float black[4] = {0.0F, 0.0F, 0.0F, 1.0F};
    /* z = 1 is nearer than any near_z under it */
    const float near_z = picture.fog[1] > 1.0F ? picture.fog[1] : 1.0F;
    /* what OpenGL holds of the last run's state. ~0 is no run's */
    uint32_t place = LAST, blend = LAST, depth = LAST, write = LAST,
             cull = LAST, fog = LAST, dark = LAST, ramped = LAST,
             textured = LAST, shaded = LAST, name = LAST, bias = LAST,
             own = LAST;

    for (uint32_t group : groups) {
        const Run &b = runs[group];
        const State &s = b.state;
        const uint32_t places = s.flags & (BATCH_SCREEN | BATCH_NEAR);
        const uint32_t blends =
            s.blend ? 64U | (s.src & 7U) | (s.dst & 7U) << 3 : 0U;
        const uint32_t texture = s.flags & BATCH_TEXTURE;

        if (place != places) {
            const float clip = places & BATCH_NEAR ? near_z : 1.0F;

            project(picture, (places & BATCH_SCREEN) != 0, clip);
            gl1::DepthRange(0.0, 1.0 / static_cast<double>(clip));
            place = places;
        }
        if (blend != blends) {
            enable(gl1::BLEND, blends != 0);
            if (blends != 0) {
                gl1::BlendFunc(factor(s.src, true), factor(s.dst, false));
            }
            blend = blends;
        }
        if (depth != s.depth) {
            gl1::DepthFunc(gl1::NEVER + (s.depth & 7U));
            depth = s.depth;
        }
        if (write != s.depth_write) {
            gl1::DepthMask(s.depth_write ? 1 : 0);
            write = s.depth_write;
        }
        if (cull != s.cull) {
            enable(gl1::CULL_FACE, s.cull != 0);
            cull = s.cull;
        }
        if (fog != b.fog) {
            enable(gl1::FOG, b.fog != NO_FOG);
            enable_array(gl1::FOG_COORDINATE_ARRAY, b.fog == CORNER_FOG);
            if (b.fog != NO_FOG) {
                const bool corner = b.fog == CORNER_FOG;

                gl1::Fogi(gl1::FOG_COORDINATE_SOURCE,
                          static_cast<int>(corner ? gl1::FOG_COORDINATE
                                                  : gl1::FRAGMENT_DEPTH));
                gl1::Fogf(gl1::FOG_START, corner ? 0.0F : line_start);
                gl1::Fogf(gl1::FOG_END, corner ? 1.0F : line_end);
            }
            fog = b.fog;
        }
        /* fog takes from an offset over its run, and adds nothing */
        if (b.fog != NO_FOG && dark != (b.offset == OVER ? 1U : 0U)) {
            dark = b.offset == OVER ? 1U : 0U;
            gl1::Fogfv(gl1::FOG_COLOR, dark ? black : picture.fog_color);
        }
        if (textured != texture) {
            enable(gl1::TEXTURE_2D, texture != 0);
            textured = texture;
        }
        if (texture != 0) {
            const uint32_t shades = (s.flags & (BATCH_DECAL | BATCH_OPAQUE)) |
                                    (b.offset == OVER ? 1U << 31 : 0U);
            const uint32_t adjust = s.sample & SAMPLE_ADJUST;

            if (shaded != shades) {
                shade(s.flags, b.offset == OVER);
                shaded = shades;
            }
            if (name != s.texture) {
                gl1::BindTexture(gl1::TEXTURE_2D, textures[s.texture].name);
                name = s.texture;
            }
            sampled(s.texture, s.sample);
            if (bias != adjust) {
                gl1::TexEnvf(gl1::TEXTURE_FILTER_CONTROL,
                             gl1::TEXTURE_LOD_BIAS, bias_of(s.sample));
                bias = adjust;
            }
        }
        if (own != (b.own ? 1U : 0U)) {
            own = b.own ? 1U : 0U;
            if (b.own) {
                const Corner *c = corners.data();

                gl1::VertexPointer(3, gl1::FLOAT, sizeof(Corner), c->at);
                gl1::TexCoordPointer(2, gl1::FLOAT, sizeof(Corner), c->uv);
                gl1::ColorPointer(4, gl1::UNSIGNED_BYTE, sizeof(Corner),
                                  &c->base);
                gl1::FogCoordPointer(gl1::FLOAT, sizeof(Corner), &c->fog);
            } else {
                gl1::VertexPointer(3, gl1::FLOAT, sizeof(Vertex), vertices->at);
                gl1::TexCoordPointer(2, gl1::FLOAT, sizeof(Vertex),
                                     vertices->uv);
                gl1::ColorPointer(4, gl1::UNSIGNED_BYTE, sizeof(Vertex),
                                  &vertices->base);
            }
        }
        if (ramped != (b.offset == RAMP ? 1U : 0U)) {
            ramped = b.offset == RAMP ? 1U : 0U;
            gl1::ActiveTexture(gl1::TEXTURE0 + 1);
            enable(gl1::TEXTURE_2D, ramped != 0);
            gl1::ActiveTexture(gl1::TEXTURE0);
            gl1::ClientActiveTexture(gl1::TEXTURE0 + 1);
            enable_array(gl1::TEXTURE_COORD_ARRAY, ramped != 0);
            if (ramped != 0) {
                gl1::TexCoordPointer(2, gl1::FLOAT, sizeof(Corner),
                                     corners.data()->ramp);
            }
            gl1::ClientActiveTexture(gl1::TEXTURE0);
        }
        for (uint32_t i = group; i != LAST; i = runs[i].next) {
            const auto &r = runs[i];
            const uint32_t *from =
                r.first < given->size()
                    ? given->data() + r.first
                    : extra.data() + (r.first - given->size());

            gl1::DrawElements(gl1::TRIANGLES, static_cast<int>(r.count),
                              gl1::UNSIGNED_INT, from);
        }
    }
    /* the arrays end with the picture, so no later call reads them */
    if (ramped == 1) {
        gl1::ActiveTexture(gl1::TEXTURE0 + 1);
        gl1::Disable(gl1::TEXTURE_2D);
        gl1::ActiveTexture(gl1::TEXTURE0);
        gl1::ClientActiveTexture(gl1::TEXTURE0 + 1);
        gl1::DisableClientState(gl1::TEXTURE_COORD_ARRAY);
        gl1::ClientActiveTexture(gl1::TEXTURE0);
    }
    gl1::DisableClientState(gl1::FOG_COORDINATE_ARRAY);
    gl1::Disable(gl1::FOG);
    gl1::DepthMask(1);
    gl1::DepthRange(0.0, 1.0);
}

Raster::~Raster()
{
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
    r.window = options.window;
    r.frames.resize(options.frames);
    if (!gl1::load(why)) {
        return false;
    }
    if (r.window != nullptr ? !window_context(r.window, options.vsync, why)
                            : !gl1::headless(WIDTH, HEIGHT, why)) {
        return false;
    }
    r.device = reinterpret_cast<const char *>(gl1::GetString(gl1::RENDERER));
    gl1::PixelStorei(gl1::UNPACK_ALIGNMENT, 1);
    gl1::PixelStorei(gl1::PACK_ALIGNMENT, 1);
    gl1::Fogi(gl1::FOG_MODE, static_cast<int>(gl1::LINEAR));
    gl1::EnableClientState(gl1::VERTEX_ARRAY);
    gl1::EnableClientState(gl1::COLOR_ARRAY);
    gl1::EnableClientState(gl1::TEXTURE_COORD_ARRAY);
    /* texture 0, white, for the batches without one */
    Image white;

    white.width = 1;
    white.height = 1;
    white.rgba.assign(4, 255);
    r.textures.emplace_back();
    r.free.push_back(0);
    add_texture(white, why);

    /* the offsets' ramps, and the second unit that adds them */
    const float solid[4] = {0.0F, 0.0F, 0.0F, 1.0F};

    r.ramps.assign(static_cast<size_t>(TINTS) * 256 * 3, 0);
    gl1::TexEnvfv(gl1::TEXTURE_ENV, gl1::TEXTURE_ENV_COLOR, solid);
    gl1::ActiveTexture(gl1::TEXTURE0 + 1);
    gl1::GenTextures(1, &r.ramp);
    gl1::BindTexture(gl1::TEXTURE_2D, r.ramp);
    for (gl1::Enum way : {gl1::TEXTURE_MIN_FILTER, gl1::TEXTURE_MAG_FILTER}) {
        gl1::TexParameteri(gl1::TEXTURE_2D, way, static_cast<int>(gl1::LINEAR));
    }
    for (gl1::Enum way : {gl1::TEXTURE_WRAP_S, gl1::TEXTURE_WRAP_T}) {
        gl1::TexParameteri(gl1::TEXTURE_2D, way,
                           static_cast<int>(gl1::CLAMP_TO_EDGE));
    }
    environment(gl1::TEXTURE_ENV_MODE, gl1::COMBINE);
    environment(gl1::COMBINE_RGB, gl1::ADD);
    environment(gl1::SOURCE0_RGB, gl1::PREVIOUS);
    environment(gl1::SOURCE1_RGB, gl1::TEXTURE);
    environment(gl1::COMBINE_ALPHA, gl1::REPLACE);
    environment(gl1::SOURCE0_ALPHA, gl1::PREVIOUS);
    gl1::ActiveTexture(gl1::TEXTURE0);
    return why.empty();
}

std::string Raster::device_name() const
{
    return impl_ != nullptr ? impl_->device : "";
}

uint32_t Raster::add_texture(const Image &image, std::string &why)
{
    Impl &r = *impl_;
    Texture made;
    uint32_t w = image.width, h = image.height;

    if (broken(why)) {
        return 0;
    }
    if (w == 0 || h == 0) {
        why = "a texture of no size";
        return 0;
    }
    auto at = static_cast<uint32_t>(r.textures.size());

    if (!r.free.empty()) {
        at = r.free.back();
        r.free.pop_back();
    } else {
        r.textures.emplace_back();
    }
    gl1::GenTextures(1, &made.name);
    gl1::BindTexture(gl1::TEXTURE_2D, made.name);
    /* smaller levels, but for a movie's picture, a new texture each time that
     * never shows smaller. its sides are no powers of two */
    made.levels = (w > 1 || h > 1) && (w & (w - 1)) == 0 && (h & (h - 1)) == 0;
    r.textures[at] = made;
    r.sampled(at, sample_of(SA_FILTER_BILINEAR, ADJUST_ONE));
    std::vector<uint8_t> level;
    const uint8_t *from = image.rgba.data();

    for (int i = 0;; i++) {
        gl1::TexImage2D(gl1::TEXTURE_2D, i, static_cast<int>(gl1::RGBA),
                        static_cast<int>(w), static_cast<int>(h), 0, gl1::RGBA,
                        gl1::UNSIGNED_BYTE, from);
        if (!made.levels || (w == 1 && h == 1)) {
            break;
        }
        level = halved(from, w, h);
        from = level.data();
        w = std::max(w / 2, 1U);
        h = std::max(h / 2, 1U);
    }
    return at;
}

void Raster::free_texture(uint32_t texture)
{
    Impl &r = *impl_;

    if (texture == 0 || texture >= r.textures.size()) {
        return;
    }
    gl1::DeleteTextures(1, &r.textures[texture].name);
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
                    const std::vector<Batch> &batches, bool,
                    std::string &why,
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
    r.used = static_cast<uint32_t>(vertices.size());
    if (r.corners.size() < r.used) {
        r.corners.resize(r.used);
    }
    if (r.listed.size() < r.used) {
        r.listed.resize(r.used);
    }
    r.extra.clear();
    r.runs.clear();
    r.groups.clear();
    r.opaque.clear();
    r.over.clear();
    r.fit(picture);
    if (r.tints.size() * 2 > TINTS - TINTS_LEFT) {
        r.tints.clear();
    }
    auto add_over = [&r] {
        for (const Run &run : r.over) {
            r.add(run);
        }
        r.over.clear();
    };

    for (const Batch &b : batches) {
        if (!settled(b.state)) {
            add_over();
        }
        r.take(picture, vertices.data(), b);
    }
    add_over();
    if (!r.ramps_held) {
        gl1::ActiveTexture(gl1::TEXTURE0 + 1);
        gl1::TexImage2D(gl1::TEXTURE_2D, 0, static_cast<int>(gl1::RGB), 256,
                        TINTS, 0, gl1::RGB, gl1::UNSIGNED_BYTE, r.ramps.data());
        gl1::ActiveTexture(gl1::TEXTURE0);
        r.ramps_held = true;
    }

    uint32_t width = WIDTH, height = HEIGHT;

    if (r.window != nullptr) {
        window_size(r.window, width, height);
    }
    /* the largest centered rectangle of the picture's shape */
    uint32_t across = r.wide ? 16 : 4, down = r.wide ? 9 : 3;
    uint32_t w = std::min(width, height * across / down);
    uint32_t h = std::min(height, width * down / across);

    if (r.window == nullptr) {
        w = width;
        h = height;
    }
    auto part = [clear](uint32_t shift) {
        return static_cast<float>(clear >> shift & 255) / 255.0F;
    };

    gl1::DepthMask(1);
    gl1::ClearDepth(0.0);
    gl1::Disable(gl1::SCISSOR_TEST);
    if (w != width || h != height) {
        gl1::ClearColor(0.0F, 0.0F, 0.0F, 1.0F);
        gl1::Clear(gl1::COLOR_BUFFER_BIT);
        gl1::Enable(gl1::SCISSOR_TEST);
        gl1::Scissor(static_cast<int>((width - w) / 2),
                     static_cast<int>((height - h) / 2), static_cast<int>(w),
                     static_cast<int>(h));
    }
    gl1::Viewport(static_cast<int>((width - w) / 2),
                  static_cast<int>((height - h) / 2), static_cast<int>(w),
                  static_cast<int>(h));
    gl1::ClearColor(part(16), part(8), part(0), part(24));
    gl1::Clear(gl1::COLOR_BUFFER_BIT | gl1::DEPTH_BUFFER_BIT);
    gl1::Enable(gl1::DEPTH_TEST);
    r.draw(picture, vertices.data());

    Frame &f = r.frames[frame];

    f.sent = true;
    if (r.readback && width == WIDTH && height == HEIGHT) {
        std::vector<uint8_t> up(WIDTH * HEIGHT * 4);

        gl1::ReadPixels(0, 0, WIDTH, HEIGHT, gl1::RGBA, gl1::UNSIGNED_BYTE,
                        up.data());
        f.pixels.resize(up.size());
        for (uint32_t y = 0; y < HEIGHT; y++) {
            memcpy(&f.pixels[y * WIDTH * 4],
                   &up[(HEIGHT - 1 - y) * WIDTH * 4], WIDTH * 4);
        }
        /* asked only here, as Pinedra's driver waits to answer */
        gl1::Enum error = gl1::GetError();

        if (error != 0) {
            r.broken = "OpenGL error " + std::to_string(error) + " in a picture";
            why = r.broken;
            return false;
        }
    }
    if (r.window != nullptr) {
        window_swap(r.window);
    } else {
        gl1::swap();
    }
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

bool Raster::done(uint32_t)
{
    return true;
}

void Raster::wait(uint32_t)
{
}

uint32_t Raster::lost(uint32_t)
{
    return 0;
}

uint32_t Raster::cut(uint32_t)
{
    return 0;
}

uint64_t Raster::gpu_ns(uint32_t)
{
    return 0;
}

bool Raster::read(uint32_t frame, void *rgba)
{
    const Frame &f = impl_->frames[frame];

    if (!impl_->readback || !f.sent || f.pixels.empty() ||
        !impl_->broken.empty()) {
        return false;
    }
    memcpy(rgba, f.pixels.data(), f.pixels.size());
    return true;
}

} // namespace pc
