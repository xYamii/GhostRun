#pragma once
#include "core/WindowsApi.h"
#include <vector>
#include <algorithm>
#include <cstring>

namespace ghost::share
{
// GRR1 is a timestamped sequence. Validation of each pose belongs to the adapter.
constexpr DWORD maxFrames=36001, magic=0x31525247;
template<class Frame>
struct ReferenceFrames
{
    static constexpr DWORD maxReplay=8+maxFrames*sizeof(Frame);
    std::vector<Frame> frames;
    bool decode(const BYTE* data,DWORD length)
    {
        frames.clear();
        if (length<8 || length>maxReplay) return false;
        DWORD header[2]{};
        memcpy(header,data,8);
        if (header[0]!=magic || header[1]<2 || header[1]>maxFrames ||
            length!=8+header[1]*sizeof(Frame)) return false;
        std::vector<Frame> parsed(header[1]);
        memcpy(parsed.data(),data+8,length-8);
        DWORD last=0;
        for (const auto& f:parsed)
        {
            if (!f.valid() || f.time<last) return false;
            last=f.time;
        }
        if (parsed.front().time || !last) return false;
        frames.swap(parsed);
        return true;
    }
};
}
