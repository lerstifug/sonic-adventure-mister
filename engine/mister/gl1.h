/* the OpenGL 1.4 the MiSTer's raster calls, by its own names, as the toolchain
 * brings no GL headers. gl1_load finds the calls in libGL.so.1 as it runs:
 * Pinedra's driver on the MiSTer, and the host's elsewhere */
#ifndef ENGINE_MISTER_GL1_H
#define ENGINE_MISTER_GL1_H

#include <stdint.h>

#include <string>

namespace gl1 {

typedef uint32_t Enum;

constexpr Enum ZERO = 0;
constexpr Enum ONE = 1;
constexpr Enum TRIANGLES = 0x0004;
constexpr Enum NEVER = 0x0200; /* then the seven compares, as SA_DEPTH_ */
constexpr Enum SRC_COLOR = 0x0300;
constexpr Enum ONE_MINUS_SRC_COLOR = 0x0301;
constexpr Enum SRC_ALPHA = 0x0302;
constexpr Enum ONE_MINUS_SRC_ALPHA = 0x0303;
constexpr Enum DST_ALPHA = 0x0304;
constexpr Enum ONE_MINUS_DST_ALPHA = 0x0305;
constexpr Enum DST_COLOR = 0x0306;
constexpr Enum ONE_MINUS_DST_COLOR = 0x0307;
constexpr Enum CULL_FACE = 0x0B44;
constexpr Enum FOG = 0x0B60;
constexpr Enum FOG_START = 0x0B63;
constexpr Enum FOG_END = 0x0B64;
constexpr Enum FOG_MODE = 0x0B65;
constexpr Enum FOG_COLOR = 0x0B66;
constexpr Enum DEPTH_TEST = 0x0B71;
constexpr Enum BLEND = 0x0BE2;
constexpr Enum SCISSOR_TEST = 0x0C11;
constexpr Enum PACK_ALIGNMENT = 0x0D05;
constexpr Enum UNPACK_ALIGNMENT = 0x0CF5;
constexpr Enum TEXTURE_2D = 0x0DE1;
constexpr Enum UNSIGNED_BYTE = 0x1401;
constexpr Enum FLOAT = 0x1406;
constexpr Enum TEXTURE = 0x1702;
constexpr Enum MODELVIEW = 0x1700;
constexpr Enum PROJECTION = 0x1701;
constexpr Enum RGB = 0x1907;
constexpr Enum RGBA = 0x1908;
constexpr Enum RENDERER = 0x1F01;
constexpr Enum EXTENSIONS = 0x1F03;
constexpr Enum MODULATE = 0x2100;
constexpr Enum TEXTURE_ENV_MODE = 0x2200;
constexpr Enum TEXTURE_ENV_COLOR = 0x2201;
constexpr Enum TEXTURE_ENV = 0x2300;
constexpr Enum NEAREST = 0x2600;
constexpr Enum LINEAR = 0x2601;
constexpr Enum NEAREST_MIPMAP_NEAREST = 0x2700;
constexpr Enum LINEAR_MIPMAP_NEAREST = 0x2701;
constexpr Enum LINEAR_MIPMAP_LINEAR = 0x2703;
constexpr Enum TEXTURE_MAG_FILTER = 0x2800;
constexpr Enum TEXTURE_MIN_FILTER = 0x2801;
constexpr Enum TEXTURE_WRAP_S = 0x2802;
constexpr Enum TEXTURE_WRAP_T = 0x2803;
constexpr Enum REPEAT = 0x2901;
constexpr Enum REPLACE = 0x1E01;
constexpr Enum ADD = 0x0104;
constexpr Enum COLOR_BUFFER_BIT = 0x4000;
constexpr Enum DEPTH_BUFFER_BIT = 0x0100;
constexpr Enum VERTEX_ARRAY = 0x8074;
constexpr Enum COLOR_ARRAY = 0x8076;
constexpr Enum TEXTURE_COORD_ARRAY = 0x8078;
constexpr Enum CLAMP_TO_EDGE = 0x812F;
constexpr Enum MIRRORED_REPEAT = 0x8370;
constexpr Enum FOG_COORDINATE_SOURCE = 0x8450;
constexpr Enum FOG_COORDINATE = 0x8451;
constexpr Enum FRAGMENT_DEPTH = 0x8452;
constexpr Enum FOG_COORDINATE_ARRAY = 0x8457;
constexpr Enum TEXTURE0 = 0x84C0;
constexpr Enum TEXTURE_FILTER_CONTROL = 0x8500;
constexpr Enum TEXTURE_LOD_BIAS = 0x8501;
constexpr Enum COMBINE = 0x8570;
/* GL_PND_ordered_translucency's: triangles drawn while it is on are drawn far
 * to near as it goes off */
constexpr Enum ORDERED_TRANSLUCENCY = 0x1D100;
constexpr Enum COMBINE_RGB = 0x8571;
constexpr Enum COMBINE_ALPHA = 0x8572;
constexpr Enum CONSTANT = 0x8576;
constexpr Enum PRIMARY_COLOR = 0x8577;
constexpr Enum PREVIOUS = 0x8578;
constexpr Enum SOURCE0_RGB = 0x8580;
constexpr Enum SOURCE1_RGB = 0x8581;
constexpr Enum SOURCE0_ALPHA = 0x8588;
constexpr Enum SOURCE1_ALPHA = 0x8589;

/* each call: its name, what it gives and what it takes */
#define GL1_CALLS(X)                                                           \
    X(ActiveTexture, void, (Enum))                                             \
    X(BindTexture, void, (Enum, uint32_t))                                     \
    X(BlendFunc, void, (Enum, Enum))                                           \
    X(Clear, void, (uint32_t))                                                 \
    X(ClearColor, void, (float, float, float, float))                          \
    X(ClearDepth, void, (double))                                              \
    X(ClientActiveTexture, void, (Enum))                                       \
    X(ColorPointer, void, (int, Enum, int, const void *))                      \
    X(DeleteTextures, void, (int, const uint32_t *))                           \
    X(DepthFunc, void, (Enum))                                                 \
    X(DepthMask, void, (uint8_t))                                              \
    X(DepthRange, void, (double, double))                                      \
    X(Disable, void, (Enum))                                                   \
    X(DisableClientState, void, (Enum))                                        \
    X(DrawArrays, void, (Enum, int, int))                                      \
    X(Enable, void, (Enum))                                                    \
    X(EnableClientState, void, (Enum))                                         \
    X(FogCoordPointer, void, (Enum, int, const void *))                        \
    X(Fogf, void, (Enum, float))                                               \
    X(Fogfv, void, (Enum, const float *))                                      \
    X(Fogi, void, (Enum, int))                                                 \
    X(GenTextures, void, (int, uint32_t *))                                    \
    X(GetError, Enum, ())                                                      \
    X(GetString, const uint8_t *, (Enum))                                      \
    X(LoadMatrixf, void, (const float *))                                      \
    X(MatrixMode, void, (Enum))                                                \
    X(PixelStorei, void, (Enum, int))                                          \
    X(ReadPixels, void, (int, int, int, int, Enum, Enum, void *))              \
    X(Scissor, void, (int, int, int, int))                                     \
    X(TexCoordPointer, void, (int, Enum, int, const void *))                   \
    X(TexEnvf, void, (Enum, Enum, float))                                      \
    X(TexEnvfv, void, (Enum, Enum, const float *))                             \
    X(TexEnvi, void, (Enum, Enum, int))                                        \
    X(TexImage2D, void,                                                        \
      (Enum, int, int, int, int, int, Enum, Enum, const void *))               \
    X(TexParameteri, void, (Enum, Enum, int))                                  \
    X(VertexPointer, void, (int, Enum, int, const void *))                     \
    X(Viewport, void, (int, int, int, int))

#define GL1_DECLARE(name, gives, takes) extern gives(*name) takes;
GL1_CALLS(GL1_DECLARE)
#undef GL1_DECLARE

/* find libGL.so.1 and its calls. it gives false, with why, naming what the
 * library lacks */
bool load(std::string &why);
/* a context of width by height with no window: Pinedra's own, else one of the
 * host's by EGL, off the screen */
bool headless(uint32_t width, uint32_t height, std::string &why);
/* end a headless context's picture */
void swap();

} // namespace gl1

#endif
