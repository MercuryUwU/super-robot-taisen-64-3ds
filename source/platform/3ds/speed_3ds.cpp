// Super Robot Taisen 64's fast speeds (GameDesc::on_vi_speed). The game runs one
// logic frame every D_8010F0C8 retraces (2, set once at boot) and counts every
// wait and step in frames, so 1 runs it twice as fast. Its scheduler lets one
// frame go a retrace, so 3x and 4x also need more retraces: the runtime sends
// extra ones between the VI's own, 90 or 120 a second in all. The audio thread
// is kept from hearing those (resident_func_80080A14), or it would make up to
// twice the sound; the music keeps its tempo at every speed.
// Only what the player watches is hurried: fights, the story and the map while
// nothing waits for the player. Menus and the cursor stay normal, as their key
// repeats count frames too. After the desktop port's src/host/game_speed.hpp
// and sched_rate.hpp (dyzz/srw64-recomp).
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "recomp.h"
#include "rt64_3ds.h"
#include "ultramodern/ultramodern.hpp"

extern "C" void srw64_original_retrace(uint8_t* rdram, recomp_context* ctx);     // 80080A14 (generate_cpu.py renames it)

namespace {
constexpr uint32_t kInterval = 0x8010F0C8, kMode = 0x8015DA02, kMapState = 0x80172EB0, kMapSub = 0x80172EB2,
    kPhase = 0x8010F5E8, kScript = 0x8015F950 + 0x97C, kHandler = 0x8015F950 + 0x948 + 0x30;
constexpr uint32_t kChoice = 0x8009FA94, kSortie = 0x800A09D0;     // script commands that ask the player

// RDRAM is kept in host-order words.
uint32_t word(const uint8_t* m, uint32_t a) { uint32_t v; memcpy(&v, m + (a & 0x7FFFFC), 4); return v; }
void put(uint8_t* m, uint32_t a, uint32_t v) { memcpy(m + (a & 0x7FFFFC), &v, 4); }
uint8_t byte(const uint8_t* m, uint32_t a) { return m[(a & 0x7FFFFF) ^ 3]; }
uint16_t half(const uint8_t* m, uint32_t a) { return (uint16_t)(word(m, a) >> ((a & 2) ? 0 : 16)); }

// The map's states that wait for the player: the cursor, the unit menus, the
// move grid, the lists and windows; and the screens before a fight (24, steps
// 1 to 3), which the enemy's phase shows too.
bool player_input(unsigned s) {
    switch (s) {
    case 5: case 6: case 8: case 0xC: case 0xD: case 0x16: case 0x17: case 0x19: case 0x1B: case 0x22: case 0x3A: case 0x3C: return true;
    default: return s >= 0x2E && s <= 0x37;
    }
}
}   // namespace

static std::atomic<bool> extra_on{ false };      // extra retraces are being sent

bool srw64_hurried(const uint8_t* m) {
    switch (byte(m, kMode)) {
    case 2: case 12: case 13: return true;                          // a fight in a stage; the story's world map
    case 3: case 0xB: case 0x11: case 0x16: case 0x22: {            // the tactical map
        if (half(m, kScript) != 0x80) {                             // an event script runs
            const uint32_t h = word(m, kHandler);
            return h != kChoice && h != kSortie;
        }
        const unsigned state = byte(m, kMapState), sub = byte(m, kMapSub);
        if (state == 24 && sub >= 1 && sub <= 3) return false;
        return byte(m, kPhase) != 1 || !player_input(state);
    }
    default: return false;
    }
}

void srw64_on_vi_speed(uint8_t* m, int speed) {
    const uint32_t now = word(m, kInterval);
    const bool ready = now == 1 || now == 2;                        // else the game hasn't set it yet
    const int run = ready && speed > 1 && srw64_hurried(m) ? speed : 1;
    ultramodern::set_extra_retraces(run >= 4 ? 2 : run == 3 ? 1 : 0);
    extra_on.store(run >= 3, std::memory_order_relaxed);
    rt64_3ds::set_hurry(run);
    if (!ready) return;
    const uint32_t want = run > 1 ? 1 : 2;
    if (now != want) put(m, kInterval, want);
}

// The scheduler's retrace handler (osScheduler in r4): it sends the retrace to
// every client in its list (+0x260, nodes {next, queue}). The audio thread's
// node (added by 8007E6D4) leaves the list for a retrace that is not the VI's own.
extern "C" void resident_func_80080A14(uint8_t* m, recomp_context* ctx) {
    constexpr uint32_t kAudioNode = 0x800D2360, kAudioQueue = 0x800D4540;
    const uint32_t list = (uint32_t)ctx->r4 + 0x260;
    static uint32_t heard = 0;
    const uint32_t count = ultramodern::get_retrace_count();
    const bool own = count != heard;
    heard = count;

    uint32_t slot = list;
    for (int i = 0; i < 16 && word(m, slot) != 0 && word(m, slot) != kAudioNode; i++) slot = word(m, slot);
    if (word(m, slot) != kAudioNode) {
        // Its queue is set but it is not in the list: a save state was made
        // while it was out. Back in.
        if (word(m, slot) == 0 && word(m, kAudioNode + 4) == kAudioQueue) {
            put(m, kAudioNode, 0);
            put(m, slot, kAudioNode);
        }
        srw64_original_retrace(m, ctx);
        return;
    }
    // (Without extra ones every retrace is the VI's own; one that came late,
    // with the next already counted, is still heard.)
    if (own || !extra_on.load(std::memory_order_relaxed)) { srw64_original_retrace(m, ctx); return; }
    put(m, slot, word(m, kAudioNode));
    srw64_original_retrace(m, ctx);
    put(m, slot, kAudioNode);
}
