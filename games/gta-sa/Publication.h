#pragma once
#include "Replay.h"
#include "Segment.h"
#include <vector>
#include <algorithm>
#include <string>
#include "core/packs/Stage.h"
#include "games/gta-common/Reference.h"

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
        auto unit=[](Position p){return std::abs(dot(p,p)-1.f)<.15f;};
        return time<=86400000 && area<=18 && flags<=3 &&
            ((flags&1) ? model>=400 && model<=611 : !model) &&
            dot(position,position)<400000000.f && unit(right) && unit(forward) && unit(up) &&
            std::abs(dot(right,forward))<.15f && std::abs(dot(right,up))<.15f &&
            std::abs(dot(forward,up))<.15f;
    }
};
static_assert(sizeof(Frame)==56);
constexpr DWORD maxReplay=8+maxFrames*sizeof(Frame);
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
using NativeStage=FileStage<nativeValid,readNative>;
using Reference=VehicleReference<Frame>;
inline bool encode(const Replay& replay,Bytes& bytes)
{
    return encodeVehicleReplay<Frame>(replay,bytes);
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

struct Format
{
    using Block=saves::Block;
    using Reference=share::Reference;
    static constexpr DWORD saveSize=saves::size, maxNative=share::maxNative, maxReplay=share::maxReplay;
    static constexpr auto nativeSize=share::nativeSize;
    static constexpr auto nativeValid=share::nativeValid;
    static constexpr auto validSave=saves::validSave;
    static constexpr DWORD frameSize=sizeof(Frame);
};
using Offer=FileOffer<Format>;
struct Publication : Bundle<Format>
{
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
