#pragma once
#include "Storage.h"
#include <algorithm>

namespace ghost::share
{
using Bytes=std::vector<BYTE>;
constexpr DWORD chunk=1024,blocked=0xffffffff;
template<class Format>
struct FileOffer
{
    DWORD length{},request{}; // First missing chunk + 1, zero once installed.
    std::array<BYTE,8> id{};
    DWORD native{};
    bool hasReference() const { return length>Format::saveSize+native; }
    DWORD count() const { return (length+chunk-1)/chunk; }
    bool same(const FileOffer& b) const { return length==b.length && native==b.native && id==b.id; }
    bool valid() const
    {
        if (!length) return !request && !native && id==decltype(id){};
        return (!native || Format::nativeSize(native)) && length>=Format::saveSize+native && length<=Format::saveSize+native+Format::maxReplay &&
            (request==blocked || request<=count()) && id!=decltype(id){};
    }
};

template<class Format>
struct Bundle
{
    using Offer=FileOffer<Format>;
    static_assert(sizeof(typename Format::Block)==Format::saveSize);
    static_assert(1ULL*Format::saveSize+Format::maxNative+Format::maxReplay+chunk<=0xffffffffu);
    using Block=typename Format::Block;
    using Reference=typename Format::Reference;
    Offer offer;
    DWORD revision{},received{};
    SaveHash hash{};
    Bytes data,seen;
    Reference replay;
    bool verified{},installed{},failed{},nativeError{};
    bool publish(const Block& save,const Bytes& reference,const Bytes& native={})
    {
        *this={};
        if (native.size()>Format::maxNative || (!native.empty() && !Format::nativeValid(native.data(),DWORD(native.size()))) ||
            !Format::validSave(save) || reference.size()>Format::maxReplay ||
            (!reference.empty() && !replay.decode(reference.data(),DWORD(reference.size())))) return false;
        data.assign(save.begin(),save.end());
        offer.native=DWORD(native.size());
        data.insert(data.end(),native.begin(),native.end());
        data.insert(data.end(),reference.begin(),reference.end());
        offer.length=DWORD(data.size());
        if (!saves::digestBytes(data.data(),offer.length,hash)) return false;
        memcpy(offer.id.data(),hash.data(),offer.id.size());
        return verified=installed=offer.valid();
    }
    void begin(Offer source,DWORD version)
    {
        *this={};
        if (!source.valid() || !source.length || source.request || !version) return;
        data.resize(source.length);
        seen.resize(source.count());
        revision=version;
        offer=source;
        offer.request=1;
    }
    void accept(const SaveHash& digest,DWORD version,DWORD index,const BYTE* payload)
    {
        if (verified || failed || revision!=version || index>=seen.size() || seen[index] ||
            memcmp(offer.id.data(),digest.data(),offer.id.size()) || (received && hash!=digest)) return;
        hash=digest;
        const DWORD offset=index*chunk;
        memcpy(data.data()+offset,payload,(std::min)(chunk,offer.length-offset));
        seen[index]=1;
        ++received;
        while (offer.request<=seen.size() && seen[offer.request-1]) ++offer.request;
        if (received!=seen.size()) return;
        offer.request=blocked;
        SaveHash actual{};
        const DWORD offsetReplay=Format::saveSize+offer.native;
        verified=saves::digestBytes(data.data(),offer.length,actual) && actual==hash &&
            (!offer.native || Format::nativeValid(data.data()+Format::saveSize,offer.native)) &&
            (!offer.hasReference() || replay.decode(data.data()+offsetReplay,offer.length-offsetReplay));
        failed=!verified;
    }
};
}
