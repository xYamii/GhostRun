#pragma once
#include "Publication.h"
#include <string>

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
template<class Format>
struct PackRecord
{
    char name[40]{};
    DWORD native{},reference{};
    SaveHash hash{};
    DWORD size() const { return Format::saveSize+native+reference; }
    bool valid() const
    {
        if (!name[0] || name[sizeof(name)-1] || (native && !Format::nativeSize(native)) ||
            (reference && (reference<8+2*Format::frameSize || reference>Format::maxReplay ||
                           (reference-8)%Format::frameSize))) return false;
        for (char c:name) if (c && (c<32 || c>126 || c=='~')) return false;
        return true;
    }
};

inline bool readBytes(HANDLE h,void* data,DWORD size)
{
    DWORD got{};
    return ReadFile(h,data,size,&got,nullptr) && got==size;
}
template<class Format,class Publication>
struct PackReader
{
    using Record=PackRecord<Format>;
    static_assert(sizeof(Header)==44 && sizeof(Record)==80);
    saves::File file;
    Header header;
    std::vector<Record> records;
    bool open(const wchar_t* path,const char (&magic)[8]="GRPACK1")
    {
        file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (file.h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.h,&info) ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
            !readBytes(file.h,&header,sizeof(header)) || memcmp(header.magic,magic,8) ||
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
    bool load(DWORD index,Publication& output,SaveHash& saveHash) const
    {
        if (index>=records.size()) return false;
        LARGE_INTEGER offset{};
        offset.QuadPart=sizeof(header)+records.size()*sizeof(Record);
        for (DWORD i=0;i<index;++i) offset.QuadPart+=records[i].size();
        const auto& entry=records[index];
        auto save=std::make_unique<typename Format::Block>();
        share::Bytes native(entry.native),reference(entry.reference);
        Publication next;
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

inline std::string display(const std::wstring& name)
{
    std::string result;
    for (wchar_t c:name) result+=c>=32 && c<126 ? char(c) : '-';
    return result;
}
}
