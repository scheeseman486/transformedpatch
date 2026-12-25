#pragma once
// Something of ours for each of the game's Direct3D objects, found by address.
// Written while loading, maybe on another thread, and read on every bind without a lock: a slot's value is set before its
// address, and slots never move. Writers take turns under a lock of their own.
#include <windows.h>

template <class T, UINT Bits> class Slots {
    static constexpr UINT kCount = 1u << Bits;
    struct Slot { const void* volatile key; T* volatile value; } slots_[kCount];
    static UINT first(const void* key) { return (reinterpret_cast<DWORD>(key) >> 4) * 2654435761u >> (32 - Bits); }

public:
    T* find(const void* key) const {
        if (!key) return nullptr;
        for (UINT i = first(key), n = 0; n < kCount; n++, i = (i + 1) % kCount) {
            const void* at = slots_[i].key;
            if (at == key) return slots_[i].value;
            if (!at) return nullptr;
        }
        return nullptr;
    }
    // A new object can have the address of one the game has thrown away, so call this for those without a value too.
    // False if there is no room.
    bool keep(const void* key, T* value) {
        for (UINT i = first(key), n = 0; n < kCount; n++, i = (i + 1) % kCount) {
            if (slots_[i].key == key) {
                slots_[i].value = value;
                return true;
            }
            if (slots_[i].key) continue;
            if (!value) return true;
            slots_[i].value = value;
            MemoryBarrier();
            slots_[i].key = key;
            return true;
        }
        return !value;
    }
};
