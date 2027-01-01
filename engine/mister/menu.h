/* the game's lines in MiSTer's own menu, the one the home button opens: its
 * aspect, its resolution, its frame rate and a way out. the chord that the
 * other hosts have for two of them does nothing here (engine/sa1/overlay.c).
 * core 0.3.0 was the first to take a program's lines (pinedra-gpu-spec-vr2,
 * doc/CORE.md 6), and an older one shows its own alone. MiSTer keeps the
 * choices under the game's name where the player saves them */
#ifndef ENGINE_MISTER_MENU_H
#define ENGINE_MISTER_MENU_H

namespace pc {
namespace menu {

/* give the core the lines, once it is open */
void open();
/* take what the player chose since the last call */
void look();
/* the line's choice, counted from 0, or -1 where settings.txt still has it */
int aspect();     /* 4:3, 16:9 */
int resolution(); /* 480 lines, 540. any thread may ask */
int rate();       /* 30 fps, 60 */
/* whether the player chose to quit */
bool quit();

} // namespace menu
} // namespace pc

#endif
