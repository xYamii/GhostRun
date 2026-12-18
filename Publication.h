#pragma once
#include "Replay.h"
#include "Segment.h"
#include <vector>
#include <algorithm>
#include <string>

namespace ghost::share
{
// Only portable transforms travel. Local mesh IDs, clothing, bone handles,
// process pointers and paths never appear in a reference replay.
struct Frame
{
    DWORD time;
    Position position,right,forward,up;
    WORD model;
    BYTE area,flags;
    bool valid() const
    {
        auto dot=[](Position a,Position b){return a.x*b.x+a.y*b.y+a.z*b.z;};
        auto unit=[&](Position p){return std::abs(dot(p,p)-1.f)<.15f;};
        return time<=86400000 && area<=18 && flags<=3 &&
            ((flags&1) ? model>=400 && model<=611 : !model) &&
            dot(position,position)<400000000.f && unit(right) && unit(forward) && unit(up) &&
            std::abs(dot(right,forward))<.15f && std::abs(dot(right,up))<.15f &&
            std::abs(dot(forward,up))<.15f;
    }
};
static_assert(sizeof(Frame)==56);
constexpr DWORD maxFrames=36001, magic=0x31525247; // GRR1
constexpr DWORD maxReplay=8+maxFrames*sizeof(Frame);
using Bytes=std::vector<BYTE>;
// Native F2/F3 file in GTA San Andreas User Files. Only its contents
// travel. The destination is always derived from the local save folder.
constexpr DWORD nativeBlock=100000, maxNative=8+8*nativeBlock;
inline bool nativeSize(DWORD n)
{
    return n>=8+nativeBlock && n<=maxNative && (n-8)%nativeBlock==0;
}
inline bool nativeValid(const BYTE* data,DWORD n)
{
    return nativeSize(n) && !memcmp(data,"GtaSA29",8);
}
inline bool replayPath(wchar_t (&path)[MAX_PATH])
{
    if (!saves::slotPath(path)) return false;
    auto slash=wcsrchr(path,L'\\');
    return slash && !wcscpy_s(slash+1,MAX_PATH-size_t(slash+1-path),L"replay.rep");
}
inline bool readNative(const wchar_t* path,Bytes& bytes)
{
    bytes.clear();
    saves::File f;
    f.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (f.h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(f.h,&info) || info.nNumberOfLinks!=1 ||
        (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
        !nativeSize(info.nFileSizeLow)) return false;
    bytes.resize(info.nFileSizeLow);
    DWORD n{};
    return ReadFile(f.h,bytes.data(),DWORD(bytes.size()),&n,nullptr) && n==bytes.size() &&
        nativeValid(bytes.data(),n);
}
inline bool writeNew(const wchar_t* path,const BYTE* data,DWORD length)
{
    saves::File f;
    f.h=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f.h==INVALID_HANDLE_VALUE) return false;
    DWORD n{};
    if (WriteFile(f.h,data,length,&n,nullptr) && n==length && FlushFileBuffers(f.h)) return true;
    f.close();
    DeleteFileW(path);
    return false;
}
struct NativeStage
{
    std::wstring target,temp;
    Bytes previous;
    ~NativeStage() { if (!temp.empty()) DeleteFileW(temp.c_str()); }
    bool prepare(const wchar_t* path,const BYTE* bytes,DWORD length)
    {
        if (!path || !nativeValid(bytes,length) || !readNative(path,previous)) return false;
        if (previous.size()==length && !memcmp(previous.data(),bytes,length)) return true;
        target=path;
        if (!previous.empty())
        {
            SaveHash digest{};
            if (!saves::digestBytes(previous.data(),DWORD(previous.size()),digest)) return false;
            wchar_t suffix[40]{};
            swprintf_s(suffix,L".%02x%02x%02x%02x%02x%02x%02x%02x.grbak",
                digest[0],digest[1],digest[2],digest[3],digest[4],digest[5],digest[6],digest[7]);
            const auto backup=target+suffix;
            if (!writeNew(backup.c_str(),previous.data(),DWORD(previous.size())))
            {
                Bytes saved;
                if (!readNative(backup.c_str(),saved) || saved!=previous) return false;
            }
        }
        auto candidate=target+L".grtmp";
        if (!writeNew(candidate.c_str(),bytes,length)) return false;
        temp.swap(candidate);
        return true;
    }
    bool commit()
    {
        if (temp.empty()) return true;
        Bytes current;
        if (!readNative(target.c_str(),current) || current!=previous ||
            !MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH |
                (previous.empty() ? 0 : MOVEFILE_REPLACE_EXISTING))) return false;
        temp.clear();
        return true;
    }
};
struct Reference
{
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
    bool pose(DWORD elapsed,BYTE area,Sample& out) const
    {
        if (frames.empty() || elapsed>frames.back().time) return false;
        auto next=std::upper_bound(frames.begin(),frames.end(),elapsed,
            [](DWORD time,const Frame& f){return time<f.time;});
        const Frame& a=*(next-1);
        if (a.area!=area || (!(a.flags&2) && elapsed-a.time>200)) return false;
        out={};
        out.riding=(a.flags&1)!=0;
        out.model=a.model;
        out.area=area;
        out.position=a.position; out.right=a.right; out.forward=a.forward; out.up=a.up;
        if (next!=frames.end() && !(a.flags&2) && next->flags==a.flags &&
            next->model==a.model && next->area==area && next->time-a.time<=200)
        {
            const float f=float(elapsed-a.time)/float(next->time-a.time);
            auto d=next->position+a.position*-1.f;
            if (d.x*d.x+d.y*d.y+d.z*d.z<100.f)
            {
                out.position=a.position+d*f;
                out.right=a.right*(1-f)+next->right*f;
                out.forward=a.forward*(1-f)+next->forward*f;
                out.up=a.up*(1-f)+next->up*f;
            }
        }
        return true;
    }
};
inline bool encode(const Replay& replay,Bytes& bytes)
{
    bytes.assign(8,0);
    DWORD header[2]{magic,0};
    if (!replay.exportFrames([&](DWORD t,const Sample& s,bool hold) {
        Frame f{t,s.position,s.right,s.forward,s.up,WORD(s.riding ? s.model : 0),s.area,BYTE(s.riding+2*hold)};
        if (!f.valid() || ++header[1]>maxFrames) return false;
        const auto n=bytes.size();
        bytes.resize(n+sizeof(f));
        memcpy(bytes.data()+n,&f,sizeof(f));
        return true;
    })) return false;
    memcpy(bytes.data(),header,8);
    Reference check;
    return check.decode(bytes.data(),DWORD(bytes.size()));
}
inline bool save(const wchar_t* path,const Replay& replay)
{
    Bytes bytes;
    if (!encode(replay,bytes)) return false;
    saves::File file;
    file.h=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file.h==INVALID_HANDLE_VALUE) return false;
    DWORD n{};
    return WriteFile(file.h,bytes.data(),DWORD(bytes.size()),&n,nullptr) && n==bytes.size() && FlushFileBuffers(file.h);
}
inline bool read(const wchar_t* path,Bytes& bytes)
{
    saves::File file;
    file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    if (file.h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.h,&info) ||
        (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
        info.nFileSizeLow<8 || info.nFileSizeLow>maxReplay) return false;
    bytes.resize(info.nFileSizeLow);
    DWORD n{};
    Reference check;
    return ReadFile(file.h,bytes.data(),DWORD(bytes.size()),&n,nullptr) && n==bytes.size() &&
        check.decode(bytes.data(),n);
}

constexpr DWORD chunk=1024,blocked=0xffffffff;
struct Offer
{
    DWORD length{},request{}; // First missing chunk + 1, zero once installed.
    std::array<BYTE,8> id{};
    DWORD native{};
    bool hasReference() const { return length>saves::size+native; }
    DWORD count() const { return (length+chunk-1)/chunk; }
    bool same(const Offer& b) const { return length==b.length && native==b.native && id==b.id; }
    bool valid() const
    {
        if (!length) return !request && !native && id==decltype(id){};
        return (!native || nativeSize(native)) && length>=saves::size+native && length<=saves::size+native+maxReplay &&
            (request==blocked || request<=count()) && id!=decltype(id){};
    }
};
struct Publication
{
    Offer offer;
    DWORD revision{},received{};
    SaveHash hash{};
    Bytes data,seen;
    Reference replay;
    bool verified{},installed{},failed{},nativeError{};
    bool publish(const saves::Block& save,const Bytes& reference,const Bytes& native={})
    {
        *this={};
        if (native.size()>maxNative || (!native.empty() && !nativeValid(native.data(),DWORD(native.size()))) ||
            !saves::validSave(save) || reference.size()>maxReplay ||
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
        const DWORD offsetReplay=saves::size+offer.native;
        verified=saves::digestBytes(data.data(),offer.length,actual) && actual==hash &&
            (!offer.native || nativeValid(data.data()+saves::size,offer.native)) &&
            (!offer.hasReference() || replay.decode(data.data()+offsetReplay,offer.length-offsetReplay));
        failed=!verified;
    }
    saves::Result install(const wchar_t* path,const Segment& plan,const wchar_t* nativePath=nullptr)
    {
        if (!verified || !plan.valid() || !plan.first) return saves::Result::Unavailable;
        auto save=std::make_unique<saves::Block>();
        memcpy(save->data(),data.data(),save->size());
        char hex[65]{};
        const auto* cp=lookup(plan.satchel!=0,plan.first);
        auto result=saves::Result::Corrupt;
        NativeStage stage;
        if (saves::validSave(*save) && (plan.source || (cp && saves::digest(*save,hex) && !strcmp(hex,cp->sha256))))
        {
            if (offer.native && !stage.prepare(nativePath,data.data()+saves::size,offer.native))
            {
                failed=nativeError=true;
                return saves::Result::Failed;
            }
            result=saves::commit(path,*save,plan.source ? &plan.hash : nullptr);
            if (result==saves::Result::Loaded && !stage.commit())
            {
                nativeError=true;
                result=saves::Result::Failed;
            }
        }
        installed=result==saves::Result::Loaded;
        failed=!installed;
        if (installed) offer.request=0;
        return result;
    }
};
}
