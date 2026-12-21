#pragma once
#include "Pack.h"
#include <filesystem>

namespace ghost::packs
{
// Each entry is provided on demand. Only the index and one bundle stay in memory.
// Reopen and verify the completed file before reporting success.
template<class Format,class GetEntry,class Verify>
void writeArchive(const std::filesystem::path& target,size_t count,GetEntry entry,Verify verify)
{
    using Record=PackRecord<Format>;
    auto error=[](const wchar_t* message,const std::filesystem::path& path) {
        throw std::wstring(message)+L"\n"+path.wstring();
    };
    if (!count || count>maxEntries) error(L"Invalid entry count",target);
    Header header;
    header.count=DWORD(count);
    std::vector<Record> records(count);
    const DWORD length=header.count*sizeof(Record);
    saves::File out;
    out.h=CreateFileW(target.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (out.h==INVALID_HANDLE_VALUE) error(L"Choose a new file in a writable folder.",target);
    auto write=[&](const void* bytes,DWORD size) {
        DWORD written{};
        if (!WriteFile(out.h,bytes,size,&written,nullptr) || written!=size) error(L"Cannot write pack",target);
    };
    try
    {
        write(&header,sizeof(header));
        write(records.data(),length);
        for (size_t i=0;i<count;++i)
        {
            auto& record=records[i];
            auto files=entry(i,record.name);
            record.native=files.offer.native;
            record.reference=files.offer.length-Format::saveSize-record.native;
            record.hash=files.hash;
            if (!files.verified || !record.valid() || files.data.size()!=record.size())
                error(L"Invalid entry",target);
            write(files.data.data(),files.offer.length);
        }
        if (!saves::digestBytes(reinterpret_cast<const BYTE*>(records.data()),length,header.indexHash) ||
            !SetFilePointerEx(out.h,{},nullptr,FILE_BEGIN)) error(L"Cannot finalize pack",target);
        write(&header,sizeof(header));
        write(records.data(),length);
        if (!FlushFileBuffers(out.h)) error(L"Cannot flush pack",target);
        out.close();
        verify();
    }
    catch (...)
    {
        out.close();
        DeleteFileW(target.c_str());
        throw;
    }
}
}
