#pragma once
#include "Publication.h"

namespace ghost::packs
{
// Little endian GRPACK1. The index contains display text, lengths and
// hashes only. Payloads follow in order: save, optional REP, optional GRR.
constexpr DWORD maxEntries=256;
struct Header
{
    char magic[8]="GRPACK1";
    DWORD count{};
    SaveHash indexHash{};
};
struct Record
{
    char name[40]{};
    DWORD native{},reference{};
    SaveHash hash{};
    DWORD size() const { return saves::size+native+reference; }
    bool valid() const
    {
        if (!name[0] || name[sizeof(name)-1] || (native && !share::nativeSize(native)) ||
            (reference && (reference<8+2*sizeof(share::Frame) || reference>share::maxReplay ||
                           (reference-8)%sizeof(share::Frame)))) return false;
        for (char c:name) if (c && (c<32 || c>126 || c=='~')) return false;
        return true;
    }
};
static_assert(sizeof(Header)==44 && sizeof(Record)==80);
inline constexpr wchar_t v1Name[]=L"V1.grpack";

inline bool readBytes(HANDLE h,void* data,DWORD size)
{
    DWORD got{};
    return ReadFile(h,data,size,&got,nullptr) && got==size;
}
struct Reader
{
    saves::File file;
    Header header;
    std::vector<Record> records;
    bool open(const wchar_t* path)
    {
        file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (file.h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.h,&info) ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
            !readBytes(file.h,&header,sizeof(header)) || memcmp(header.magic,"GRPACK1",8) ||
            !header.count || header.count>maxEntries) return false;
        records.resize(header.count);
        const DWORD length=header.count*sizeof(Record);
        SaveHash digest{};
        if (!readBytes(file.h,records.data(),length) ||
            !saves::digestBytes(reinterpret_cast<const BYTE*>(records.data()),length,digest) ||
            digest!=header.indexHash) return false;
        uint64_t expected=sizeof(header)+length;
        for (const auto& entry:records)
        {
            if (!entry.valid()) return false;
            expected+=entry.size();
        }
        return expected==info.nFileSizeLow;
    }
    bool load(DWORD index,share::Publication& output,SaveHash& saveHash) const
    {
        if (index>=records.size()) return false;
        LARGE_INTEGER offset{};
        offset.QuadPart=sizeof(header)+records.size()*sizeof(Record);
        for (DWORD i=0;i<index;++i) offset.QuadPart+=records[i].size();
        const auto& entry=records[index];
        auto save=std::make_unique<saves::Block>();
        share::Bytes native(entry.native),reference(entry.reference);
        share::Publication next;
        if (!SetFilePointerEx(file.h,offset,nullptr,FILE_BEGIN) || !file.read(*save) ||
            (entry.native && !readBytes(file.h,native.data(),entry.native)) ||
            (entry.reference && !readBytes(file.h,reference.data(),entry.reference)) ||
            !next.publish(*save,reference,native) || next.hash!=entry.hash)
            return false;
        if (native.empty() && reference.empty()) saveHash=next.hash;
        else if (!saves::digest(*save,saveHash)) return false;
        output=std::move(next);
        return true;
    }
};

// V1 is a GRPACK1 in catalogue order. Verify every save and attachment
// against our own digests before touching slot 8 or the user's replay.
inline saves::Result prepareV1(const wchar_t* path,const Segment& plan,share::Publication& output,
                              const share::Bytes& reference={})
{
    const auto* selected=lookup(plan.satchel!=0,plan.first);
    if (!selected || plan.source || !plan.valid()) return saves::Result::Unavailable;
    Reader reader;
    if (!reader.open(path))
        return reader.file.h==INVALID_HANDLE_VALUE ? saves::Result::Missing : saves::Result::Corrupt;
    if (reader.records.size()!=std::size(checkpoints)) return saves::Result::Corrupt;
    share::Publication chosen;
    for (DWORD i=0;i<reader.header.count;++i)
    {
        const auto& cp=checkpoints[i];
        const auto* rep=cp.satchel ? nullptr : v1Replay(cp.number);
        const auto& record=reader.records[i];
        if (record.reference || bool(record.native)!=bool(rep)) return saves::Result::Corrupt;
        share::Publication files;
        SaveHash hash{};
        char hex[65]{};
        if (!reader.load(i,files,hash)) return saves::Result::Corrupt;
        saves::hexDigest(hash,hex);
        if (strcmp(hex,cp.sha256)) return saves::Result::Corrupt;
        if (rep)
        {
            if (!saves::digestBytes(files.data.data()+saves::size,record.native,hash))
                return saves::Result::Corrupt;
            saves::hexDigest(hash,hex);
            if (strcmp(hex,rep->sha256)) return saves::Result::Corrupt;
        }
        if (&cp==selected) chosen=std::move(files);
    }
    if (!reference.empty())
    {
        auto save=std::make_unique<saves::Block>();
        memcpy(save->data(),chosen.data.data(),save->size());
        const share::Bytes native(chosen.data.begin()+saves::size,chosen.data.end());
        if (!chosen.publish(*save,reference,native)) return saves::Result::Corrupt;
    }
    output=std::move(chosen);
    return saves::Result::Loaded;
}

inline std::string display(const std::wstring& name)
{
    std::string result;
    for (wchar_t c:name) result+=c>=32 && c<126 ? char(c) : '-';
    return result;
}
inline void append(PackList& list,const std::wstring& path)
{
    Reader reader;
    const auto start=path.find_last_of(L"\\/")+1;
    const auto title=display(path.substr(start,path.find_last_of(L'.')-start));
    if (!reader.open(path.c_str()))
    {
        PackItem item{path,{},maxEntries};
        sprintf_s(item.label,"%.20s (invalid)",title.c_str());
        list.push_back(std::move(item));
        return;
    }
    for (DWORD i=0;i<reader.header.count;++i)
    {
        const auto& entry=reader.records[i];
        PackItem item{path,reader.header.indexHash,i};
        item.native=entry.native!=0;
        item.reference=entry.reference!=0;
        sprintf_s(item.label,"%.10s / %lu %.19s%s%s",title.c_str(),i+1,entry.name,
            item.native ? " +REP" : "",item.reference ? " +GRR" : "");
        list.push_back(std::move(item));
    }
}
// Refresh on opening setup. Keep the prior selection only if the file,
// index and content hashes still match the one the user selected.
inline void refresh(HMODULE self,SegmentMenu& menu)
{
    wchar_t file[MAX_PATH]{};
    const auto length=GetModuleFileNameW(self,file,MAX_PATH);
    auto slash=length && length<MAX_PATH ? wcsrchr(file,L'\\') : nullptr;
    if (!slash) return;
    const std::wstring folder(file,slash+1);
    std::vector<std::wstring> paths;
    WIN32_FIND_DATAW entry{};
    HANDLE search=FindFirstFileW((folder+L"*.grpack").c_str(),&entry);
    if (search!=INVALID_HANDLE_VALUE)
    {
        struct Close { HANDLE h; ~Close() { FindClose(h); } } close{search};
        do
        {
            if (_wcsicmp(entry.cFileName,v1Name) &&
                !(entry.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
                paths.emplace_back(folder+entry.cFileName);
        } while (paths.size()<64 && FindNextFileW(search,&entry));
    }
    std::sort(paths.begin(),paths.end());
    auto next=std::make_shared<PackList>();
    for (const auto& path:paths) append(*next,path);
    auto find=[&](int previous) {
        if (menu.packs && size_t(previous)<menu.packs->size())
        {
            const auto& old=(*menu.packs)[previous];
            for (size_t i=0;i<next->size();++i)
            {
                const auto& item=(*next)[i];
                if (old.path==item.path && old.index==item.index && old.indexHash==item.indexHash) return int(i);
            }
        }
        return -1;
    };
    menu.choice=find(menu.choice);
    menu.selectedChoice=find(menu.selectedChoice);
    menu.packs=std::move(next);
}
inline saves::Result prepare(const PackItem* item,Segment& plan,share::Publication& files)
{
    if (!item) return saves::Result::Missing;
    if (item->index>=maxEntries) return saves::Result::Corrupt;
    Reader reader;
    if (!reader.open(item->path.c_str()) || reader.header.indexHash!=item->indexHash)
        return saves::Result::Missing;
    if (plan.source!=packSource || !plan.valid() || !reader.load(item->index,files,plan.hash))
        return saves::Result::Corrupt;
    return saves::Result::Loaded;
}
}
