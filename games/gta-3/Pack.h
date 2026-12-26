#pragma once
#include "core/packs/Pack.h"

namespace ghost::iii
{
struct Format
{
    static constexpr DWORD stock=0x4364, toughened=0x4A74;
    static constexpr DWORD saveSize=198*1024, maxNative=0, frameSize=1, maxReplay=0;
    using Block=std::array<BYTE,saveSize>;
    struct Reference { bool decode(const BYTE*,DWORD) { return false; } };
    static bool nativeSize(DWORD) { return false; }
    static bool nativeValid(const BYTE*,DWORD) { return false; }
    static DWORD word(const BYTE* p)
    {
        DWORD n{};
        memcpy(&n,p,sizeof(n));
        return n;
    }
    // GenericGameStorage writes 20 game blocks, then padding blocks up to
    // 201728 payload bytes. The checksum includes each block length.
    static DWORD length(const BYTE* data)
    {
        const DWORD script=word(data+204);
        if ((script!=stock && script!=toughened) || word(data+68)!=201729 ||
            memcmp(data+196,"SCR\0",4) || word(data+192)+192!=word(data) ||
            word(data+200)+200!=word(data) || word(data)<script+208 ||
            memcmp(data+208,"\x02\0\x01",3) || word(data+211)!=script) return 0;
        DWORD offset=0,total=0;
        for (int i=0;i<23 && total<201728;++i)
        {
            const DWORD size=word(data+offset);
            if (!size || size%4 || size>55000 || size>201728-total) return 0;
            total+=size;
            offset+=size+4;
        }
        if (total!=201728 || (offset!=201816 && offset!=201820)) return 0;
        DWORD sum=0;
        for (DWORD i=0;i<offset;++i) sum+=data[i];
        if (word(data+offset)!=sum) return 0;
        for (DWORD i=offset+4;i<saveSize;++i) if (data[i]) return 0;
        return offset+4;
    }
    static bool validSave(const Block& save) { return length(save.data())!=0; }
};

using Publication=share::Bundle<Format>;
using Reader=packs::PackReader<Format,Publication>;

// Use the game's own DefaultPCSaveFileName. Never replace an occupied slot.
inline int stage(const char* prefix,const Publication& entry,DWORD script)
{
    const auto* data=entry.data.data();
    if (!entry.verified || entry.data.size()!=Format::saveSize || Format::word(data+204)!=script)
        return 0;
    const DWORD size=Format::length(data);
    const auto n=strnlen(prefix,MAX_PATH);
    if (!size || n<7 || n+4>MAX_PATH || _stricmp(prefix+n-7,"\\GTA3sf")) return 0;
    int empty=0;
    for (int slot=8;slot>0;--slot)
    {
        char path[MAX_PATH]{};
        sprintf_s(path,"%s%d.b",prefix,slot);
        saves::File file;
        file.h=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file.h==INVALID_HANDLE_VALUE)
        {
            if (!empty && GetLastError()==ERROR_FILE_NOT_FOUND) empty=slot;
            continue;
        }
        LARGE_INTEGER bytes{};
        if (!GetFileSizeEx(file.h,&bytes) || bytes.QuadPart!=size) continue;
        share::Bytes existing(size);
        if (packs::readBytes(file.h,existing.data(),size) && !memcmp(existing.data(),data,size))
            return slot;
    }
    if (!empty) return 0;
    char path[MAX_PATH]{};
    sprintf_s(path,"%s%d.b",prefix,empty);
    saves::File file;
    file.h=CreateFileA(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file.h==INVALID_HANDLE_VALUE) return 0;
    DWORD written{};
    if (WriteFile(file.h,data,size,&written,nullptr) && written==size && FlushFileBuffers(file.h))
        return empty;
    file.close();
    DeleteFileA(path);
    return 0;
}
}
