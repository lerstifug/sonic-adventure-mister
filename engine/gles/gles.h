/* what the OpenGL ES raster asks of its window, past window.h. window.cpp
 * here gives both, over SDL2 */
#ifndef ENGINE_GLES_GLES_H
#define ENGINE_GLES_GLES_H

#include <string>

#include "window.h"

namespace pc {

/* make window's context and take it on this thread. vsync shows each picture
 * at the display's blank. it gives false, with why, where SDL makes none */
bool window_context(Window *window, bool vsync, std::string &why);
void window_context_end(Window *window);
/* show what the context drew */
void window_swap(Window *window);

} // namespace pc

#endif
