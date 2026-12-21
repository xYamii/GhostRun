#pragma once

namespace ghost
{
using RestoreClothes = void (__cdecl*)(void*, const void*);

// GTA can request a replay player with no clothing packet. In this case
// leave the new player's descriptor intact for GTA's subsequent rebuild.
inline void restoreIfPresent(void* desc, const void* packet, RestoreClothes restore)
{
    if (packet)
        restore(desc, packet);
}
}
