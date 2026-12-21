#pragma once
#include "Storage.h"

namespace ghost::saves
{
constexpr DWORD chunkSize=1024;
template<class Block,bool (*validate)(const Block&)>
struct BlockTransfer
{
    static constexpr DWORD chunks=std::tuple_size_v<Block>/chunkSize;
    static_assert(chunks*chunkSize==std::tuple_size_v<Block> && chunks<256);
    std::unique_ptr<Block> block;
    SaveHash hash{};
    bool received[chunks]{};
    DWORD count{};
    bool verified{}, failed{};

    void begin(SaveHash id)
    {
        *this={};
        hash=id;
        block=std::make_unique<Block>();
    }
    BYTE request() const
    {
        if (!block || verified || failed) return 0;
        for (DWORD i=0;i<chunks;++i) if (!received[i]) return BYTE(i+1);
        return 0;
    }
    void accept(const SaveHash& id,DWORD index,const BYTE* bytes)
    {
        if (!block || verified || failed || id!=hash || index>=chunks || received[index]) return;
        memcpy(block->data()+index*chunkSize,bytes,chunkSize);
        received[index]=true;
        if (++count==chunks)
        {
            SaveHash actual{};
            verified=validate(*block) && digest(*block,actual) && actual==hash;
            failed=!verified;
        }
    }
};
}
