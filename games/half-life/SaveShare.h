#pragma once
#include "core/network/Topics.h"
#include "SavePack.h"

// Sends a lobby's save through the relay, which keeps one sealed copy per room.
// The sender asks what is missing and sends that. Receivers do the same in reverse,
// so lost packets and relay restarts repair themselves.
namespace ghost::hl
{
#pragma pack(push,1)
struct ChunkHead { uint64_t file; DWORD size; WORD index, zero; };
struct StoredWire { uint64_t file; DWORD size; BYTE have[128]; };
#pragma pack(pop)
constexpr BYTE storeKind=6, checkKind=7, fetchKind=8, storedKind=6, chunkKind=7;
constexpr DWORD chunkBytes=1024, largestFile=1024*chunkBytes;
static_assert(sizeof(ChunkHead)==16 && sizeof(StoredWire)==140);

inline uint64_t fileTopic(const topics::Keys& keys,uint64_t hash)
{
    char name[32];
    sprintf_s(name,"save %016llx",hash);
    return keys.topic(name);
}

class SaveSender
{
    Bytes sealed;
    uint64_t file{};
    int64_t asked{};
    bool complete{};
public:
    bool refused{};
    void clear() { *this={}; }
    void begin(uint64_t name,Bytes data) { clear(); file=name; sealed=std::move(data); }
    void tick(topics::Client& client,int64_t now)
    {
        if (sealed.empty() || (asked && now-asked<(complete || refused ? 5000 : 200))) return;
        asked=now;
#pragma pack(push,1)
        const struct { uint64_t file; DWORD size; } ask{file,DWORD(sealed.size())};
#pragma pack(pop)
        client.tellRelay(checkKind,ask);
    }
    void hear(topics::Client& client,const BYTE* body,size_t size)
    {
        StoredWire w;
        if (size!=sizeof(w) || sealed.empty()) return;
        memcpy(&w,body,sizeof(w));
        if (w.file!=file) return;
        refused=!w.size;
        if (refused || w.size!=sealed.size()) return;
        complete=true;
        int sent=0;
        for (DWORD i=0;i*chunkBytes<sealed.size();++i)
        {
            if (w.have[i/8]>>(i%8)&1) continue;
            complete=false;
            if (++sent>40) return;
            const DWORD length=(std::min)(chunkBytes,DWORD(sealed.size())-i*chunkBytes);
            const ChunkHead head{file,DWORD(sealed.size()),WORD(i),0};
            Bytes packet(sizeof(head)+length);
            memcpy(packet.data(),&head,sizeof(head));
            memcpy(packet.data()+sizeof(head),sealed.data()+i*chunkBytes,length);
            client.tellRelay(storeKind,packet.data(),packet.size());
        }
    }
};

class SaveReceiver
{
    Bytes data;
    std::vector<bool> have;
    size_t got{}, waiting{};
    uint64_t file{};
    int64_t asked{};
public:
    void clear() { *this={}; }
    void begin(uint64_t name) { clear(); file=name; }
    bool active() const { return file!=0; }
    bool complete() const { return !have.empty() && got==have.size(); }
    int percent() const { return have.empty() ? 0 : int(got*100/have.size()); }
    Bytes take() { Bytes out=std::move(data); clear(); return out; }
    void tick(topics::Client& client,int64_t now)
    {
        // Nothing came at all: the sender may still be busy, so ask calmly.
        if (!file || complete() || (waiting && now-asked<300)) return;
        asked=now;
        Bytes packet(8);
        memcpy(packet.data(),&file,8);
        waiting=0;
        for (size_t i=0;i<(have.empty() ? 1 : have.size()) && waiting<24;++i)
        {
            if (!have.empty() && have[i]) continue;
            const WORD index=WORD(i);
            packet.insert(packet.end(),reinterpret_cast<const BYTE*>(&index),reinterpret_cast<const BYTE*>(&index)+2);
            ++waiting;
        }
        client.tellRelay(fetchKind,packet.data(),packet.size());
    }
    void hear(const BYTE* body,size_t size)
    {
        ChunkHead head;
        if (!file || size<=sizeof(head)) return;
        memcpy(&head,body,sizeof(head));
        if (head.file!=file || !head.size || head.size>largestFile) return;
        if (data.size()!=head.size)
        {
            if (got) return;
            data.assign(head.size,0);
            have.assign((head.size+chunkBytes-1)/chunkBytes,false);
        }
        size-=sizeof(head);
        if (head.index>=have.size() || have[head.index] ||
            size!=(std::min)(chunkBytes,head.size-head.index*chunkBytes)) return;
        memcpy(data.data()+head.index*chunkBytes,body+sizeof(head),size);
        have[head.index]=true;
        ++got;
        if (waiting) --waiting;
    }
};
}
