#pragma once
#include "Publication.h"
#include "core/packs/Pack.h"

namespace ghost::packs
{
using Record=PackRecord<share::Format>;
using Reader=PackReader<share::Format,share::Publication>;
static_assert(sizeof(Header)==44 && sizeof(Record)==80);
// Script globals start at a fixed offset in every save. Read only the mission
// flags: this picks a default Start, the save itself is verified when used.
inline BYTE firstMission(const Reader& reader,DWORD index)
{
    constexpr DWORD globals=248;
    BYTE data[globals+4*(lastFlag()+1)]{};
    LARGE_INTEGER offset{};
    offset.QuadPart=sizeof(Header)+reader.records.size()*sizeof(Record);
    for (DWORD i=0;i<index;++i) offset.QuadPart+=reader.records[i].size();
    if (!SetFilePointerEx(reader.file.h,offset,nullptr,FILE_BEGIN) || !readBytes(reader.file.h,data,sizeof(data)) ||
        memcmp(data+236,"SCR",4)) return 0;
    for (const auto& mission:missions)
    {
        int passed{};
        memcpy(&passed,data+globals+4*mission.flag,4);
        if (!passed) return mission.checkpoint;
    }
    return 0;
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
        item.first=firstMission(reader,i);
        const int room=28-(item.native ? 5 : 0)-(item.reference ? 5 : 0);
        sprintf_s(item.label,"%.10s / %lu %.*s%s%s",title.c_str(),i+1,room,entry.name,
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
            if (!(entry.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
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
    // Offer the first pack instead of slot 1 until something was chosen.
    if (menu.guest || menu.preset || menu.selected.first || !(menu.draft==Segment::fromSlot(1))) return;
    for (size_t i=0;i<menu.packs->size() && !menu.preset;++i)
        if ((*menu.packs)[i].first)
        {
            menu.selectPack(int(i));
            menu.preset=true;
        }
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
