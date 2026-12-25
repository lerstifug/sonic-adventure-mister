/* Pinedra SPEC VR2, the MiSTer core that takes the PowerVR2's own commands, as
 * a program beside it reaches it. it shares the top half of the memory with
 * the ARM, and all it takes and gives lies there: a control block it polls, a
 * ring of packets, and what the packets name. an address here is one of that
 * memory. the core's documents name each word (pinedra-gpu-spec-vr2,
 * doc/CORE.md 5 and 6, doc/SPEC_VR2.md 2) */
#ifndef ENGINE_MISTER_CORE_H
#define ENGINE_MISTER_CORE_H

#include <stddef.h>
#include <stdint.h>

#include <string>

namespace pc {
namespace core {

constexpr uint32_t WINDOW = 0x30000000;
constexpr uint32_t WINDOW_BYTES = 0x10000000;
constexpr uint32_t CONTROL = 0x31000000;

/* reach the core. it gives false, with why, where another core or none runs.
 * a second call gives what the first did */
bool open(std::string &why);
/* a word the core writes, or a control word, as memory holds it now */
uint32_t load(uint32_t address);
/* a control word, in memory once the call returns, after all stored before */
void store(uint32_t address, uint32_t word);
/* where to write at address. the stores gather on their way, so they go in
 * order and are never read back. flush puts them in memory */
uint8_t *at(uint32_t address);
void flush();
/* the core's clock in MHz as it measures it, 0 where it has not yet */
float clock_mhz();

/* whether MiSTer has loaded another core since, or this one anew. the memory
 * is that core's then */
bool gone();

/* the ARM's two cores. the game has the first alone. MiSTer's own program
 * never sleeps on the second, so what runs there goes ahead of it. each call
 * places the thread that makes it */
enum class Work { GAME, DRAW, SOUND };
void work(Work kind);

/* what MiSTer passes the core of its keyboard and pads. a type is
 * doc/CORE.md 6's: 1 a key, 3 pad 1's buttons, 4 its sticks */
struct Event {
    uint32_t type;
    uint32_t data;
};
/* the next event since the last call, or false where none came */
bool event(Event &out);

} // namespace core
} // namespace pc

#endif
