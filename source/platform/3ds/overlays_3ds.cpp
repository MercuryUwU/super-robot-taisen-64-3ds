// Super Robot Taisen 64's overlays, for the 3DS. The game copies each overlay
// in with its own ROM read (resident 8007F704); the desktop host wraps that
// read to tell the runtime which code is now at the address
// (src/host/host.cpp), and so does this file, without the desktop's mods.
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

#include "recomp.h"
#include "funcs.h"
#include "librecomp/overlays.hpp"
#include "recomp_overlays.inl"

extern "C" void load_overlays(uint32_t rom, int32_t ram_addr, uint32_t size);
extern "C" void unload_overlays(int32_t ram_addr, uint32_t size);

namespace {
std::vector<size_t> loaded_sections;
}

void srw64_register_overlays() {
    recomp::overlays::register_overlays({section_table, num_sections, num_sections},
                                        {overlay_sections_by_index, std::size(overlay_sections_by_index)});
}

// At the entrypoint: only the resident section belongs there (the runtime
// copied 1 MiB); the game's own loader brings the overlays.
void srw64_on_init(uint8_t* rdram, recomp_context*) {
    unload_overlays((int32_t)0x80076610, 0x100000);
    load_overlays(0x1000, (int32_t)0x80076610, 0x5AC30);
    loaded_sections = {0};
}

// 8007F704(rom, ram, size): the ROM read. When it copied a whole overlay,
// the overlays it overwrote go and the new one's functions are registered.
extern "C" void resident_func_8007F704(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t rom = ctx->r4, ram = ctx->r5, size = ctx->r6;
    srw64_original_rom_read(rdram, ctx);
    for (size_t index = 1; index < num_sections; ++index) {
        const auto& section = section_table[index];
        if (section.rom_addr != rom || section.size != size || (uint32_t)section.ram_addr != ram) continue;
        for (auto it = loaded_sections.begin(); it != loaded_sections.end();) {
            const auto& old = section_table[*it];
            const uint64_t start = (uint32_t)old.ram_addr, end = start + old.size;
            if ((uint64_t)ram < end && (uint64_t)ram + size > start) {
                unload_overlays(old.ram_addr, old.size);
                it = loaded_sections.erase(it);
            } else {
                ++it;
            }
        }
        load_overlays(rom, (int32_t)ram, size);
        loaded_sections.push_back(index);
        std::fprintf(stderr, "SRW64_OVERLAY rom=%08X ram=%08X size=%08X\n", (unsigned)rom, (unsigned)ram, (unsigned)size);
        return;
    }
}
