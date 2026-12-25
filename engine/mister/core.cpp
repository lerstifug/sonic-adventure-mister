#include "core.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>

namespace pc {
namespace core {

namespace {

constexpr uint32_t TAG = 0x32525650; /* "PVR2" */
constexpr uint32_t IDENTITY = CONTROL + 0x10;
constexpr uint32_t CLOCK = CONTROL + 0x88;
constexpr uint32_t CLOCK_TAG = 0x4b4c4343; /* "CCLK" */
constexpr uint32_t EVENTS = CONTROL + 0x2000;
constexpr uint32_t EVENT_RING = CONTROL + 0x2800;
constexpr uint32_t EVENT_SLOTS = 256;
/* the L2 cache's controller, whose sync word drains its store buffer: a
 * barrier alone leaves stores there, where the core can't see them */
constexpr uint32_t CACHE_PAGE = 0xfffef000;
constexpr uint32_t CACHE_SYNC = 0x730;

volatile uint8_t *loads = nullptr; /* each access goes to memory by itself */
uint8_t *stores = nullptr; /* stores gather, or loads where it can't be had */
volatile uint32_t *cache = nullptr;
uint32_t events_read = 0;
std::string failed;
bool tried = false;
/* MiSTer writes the name of the core it loads here, and again some 4 s later */
const char NAME[] = "/tmp/CORENAME";
constexpr time_t NAMED_AGAIN = 8;
char name[64] = "";
time_t named = 0;

bool text(const char *path, char *to, size_t room)
{
    FILE *f = fopen(path, "r");

    if (f == nullptr) {
        return false;
    }
    size_t n = fread(to, 1, room - 1, f);

    fclose(f);
    to[n] = '\0';
    return n != 0;
}

bool set_text(const char *path, const char *words)
{
    FILE *f = fopen(path, "w");

    if (f == nullptr) {
        return false;
    }
    bool good = fputs(words, f) >= 0;

    return fclose(f) == 0 && good;
}

/* /dev/mem gives this memory with no gathering of stores, at a seventh of the
 * speed. the console's framebuffer device lies under it and gathers them. it
 * maps as far as its mode reaches, so for one call its mode reaches here, and
 * the console draws nothing meanwhile */
uint8_t *gathering()
{
    static const char mode[] = "/sys/module/MiSTer_fb/parameters/mode";
    char before[128], asked[128], now[128];
    int screen = ::open("/dev/fb0", O_RDWR | O_CLOEXEC);
    int console = ::open("/dev/tty0", O_RDWR | O_CLOEXEC);
    long drawing = KD_TEXT;
    fb_fix_screeninfo info{};
    void *got = MAP_FAILED;

    if (screen >= 0 && console >= 0 &&
        ioctl(screen, FBIOGET_FSCREENINFO, &info) == 0 &&
        info.smem_start < WINDOW && info.smem_start % 4096 == 0 &&
        ioctl(console, KDGETMODE, &drawing) == 0 &&
        text(mode, before, sizeof before)) {
        const auto start = static_cast<uint32_t>(info.smem_start);
        const uint32_t reach = WINDOW + WINDOW_BYTES - start;

        ioctl(console, KDSETMODE, KD_GRAPHICS);
        snprintf(asked, sizeof asked, "8888 1 640 1 %u", reach);
        if (set_text(mode, asked)) {
            if (ioctl(screen, FBIOGET_FSCREENINFO, &info) == 0 &&
                info.smem_len >= reach) {
                got = mmap(nullptr, WINDOW_BYTES, PROT_READ | PROT_WRITE,
                           MAP_SHARED, screen,
                           static_cast<off_t>(WINDOW - start));
            }
            /* MiSTer may have set a mode of its own meanwhile */
            if (text(mode, now, sizeof now) &&
                strncmp(now, asked, strlen(asked)) == 0) {
                set_text(mode, before);
            }
        }
        ioctl(console, KDSETMODE, drawing);
    }
    if (screen >= 0) {
        close(screen);
    }
    if (console >= 0) {
        close(console);
    }
    return got == MAP_FAILED ? nullptr : static_cast<uint8_t *>(got);
}

bool reach(std::string &why)
{
    int memory = ::open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);

    if (memory < 0) {
        why = "no /dev/mem: the game needs root, as MiSTer's scripts have it";
        return false;
    }
    void *window = mmap64(nullptr, WINDOW_BYTES, PROT_READ | PROT_WRITE,
                          MAP_SHARED, memory, WINDOW);
    void *page = mmap64(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED,
                        memory, CACHE_PAGE);

    close(memory);
    if (window == MAP_FAILED || page == MAP_FAILED) {
        why = "the core's memory can't be mapped";
        return false;
    }
    loads = static_cast<volatile uint8_t *>(window);
    cache = static_cast<volatile uint32_t *>(page);
    if (load(IDENTITY) != TAG) {
        why = "the core that runs is not Pinedra SPEC VR2";
        return false;
    }
    stores = gathering();
    if (stores == nullptr) {
        fprintf(stderr, "vr2: no gathered stores, so pictures cost more\n");
        stores = static_cast<uint8_t *>(window);
    }
    events_read = load(EVENTS);
    struct stat at{};

    if (stat(NAME, &at) == 0 && text(NAME, name, sizeof name)) {
        named = at.st_mtime;
    }
    return true;
}

} // namespace

bool open(std::string &why)
{
    if (!tried) {
        tried = true;
        reach(failed);
    }
    why = failed;
    return failed.empty();
}

uint32_t load(uint32_t address)
{
    return *reinterpret_cast<volatile uint32_t *>(
        const_cast<uint8_t *>(loads + (address - WINDOW)));
}

void store(uint32_t address, uint32_t word)
{
    flush();
    *reinterpret_cast<volatile uint32_t *>(
        const_cast<uint8_t *>(loads + (address - WINDOW))) = word;
}

uint8_t *at(uint32_t address)
{
    return stores + (address - WINDOW);
}

void flush()
{
#ifdef __arm__
    __asm__ volatile("dsb st" ::: "memory");
#endif
    cache[CACHE_SYNC / 4] = 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
}

float clock_mhz()
{
    if (load(CLOCK + 4) != CLOCK_TAG) {
        return 0.0F;
    }
    return static_cast<float>(load(CLOCK) & 0xfffffU) * 50.0F / 65536.0F;
}

bool gone()
{
    struct stat at{};
    char now[sizeof name] = "";

    if (named == 0 || stat(NAME, &at) != 0 || at.st_mtime == named) {
        return false;
    }
    /* the file is empty for a moment as MiSTer writes it */
    return at.st_mtime > named + NAMED_AGAIN ||
           (text(NAME, now, sizeof now) && strcmp(now, name) != 0);
}

void work(Work kind)
{
    cpu_set_t cores;

    CPU_ZERO(&cores);
    CPU_SET(kind == Work::GAME ? 0 : 1, &cores);
    sched_setaffinity(0, sizeof cores, &cores);
    if (kind == Work::DRAW) {
        /* MiSTer's program still gets a tenth of the core, for the pads */
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), -10);
    } else if (kind == Work::SOUND) {
        sched_param first{};

        first.sched_priority = 1;
        sched_setscheduler(0, SCHED_FIFO, &first);
    }
}

bool event(Event &out)
{
    const uint32_t count = load(EVENTS);

    if (count == events_read) {
        return false;
    }
    /* a core loaded anew counts from 0, and the count in memory is the one
     * before's until its first event */
    if (static_cast<int32_t>(count - events_read) < 0) {
        events_read = 0;
    }
    /* the ring keeps the last of them */
    if (count - events_read > EVENT_SLOTS) {
        events_read = count - EVENT_SLOTS;
    }
    uint32_t data = 0, head = 0;

    for (;;) {
        const uint32_t slot = EVENT_RING + events_read % EVENT_SLOTS * 8;

        data = load(slot);
        head = load(slot + 4);
        const auto ahead = static_cast<int16_t>((head >> 16) - events_read);

        if (ahead == 0) {
            break;
        }
        /* its number shows once the entry is in memory. one that went by
         * has a later number */
        if (ahead < 0 || ++events_read == count) {
            return false;
        }
    }
    events_read++;
    out.type = head >> 12 & 15U;
    out.data = data;
    return true;
}

} // namespace core
} // namespace pc
