#pragma once
// Which of the engine's own messages a host takes from a guest. The engine (RVA 0x6B32F0) believes every word: message 4 loads a world, 5 connects to any
// address or throws a player out, and it compares no slot and no count with what there is.
#include <cstdint>
#include <cstring>

namespace metro_coop {

inline bool guest_may_send(const uint8_t* p, size_t n, int slot) {  // slot: the sender's
    const auto number = [&](size_t at) { uint32_t v; memcpy(&v, p + at, 4); return v; };
    switch (n ? p[0] : 0xFF) {
        case 0: case 1: return true;  // the state of the world, events
        case 10: {                    // hello: a text that ends with 0, u32 slot
            const size_t text = strnlen((const char*)p + 1, n - 1);
            return n == text + 6 && number(text + 2) == (uint32_t)slot;
        }
        case 11: return n >= 5 && n == 5 + 8ull * number(1);  // settings: u32 count, 8 bytes each
        case 12: return n == 2 && (p[1] & 0x1F) == slot;      // level loaded: slot | flags
    }
    return false;
}

}  // namespace metro_coop
