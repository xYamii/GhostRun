#pragma once
#include "Publication.h"
#include "core/packs/Pack.h"

namespace ghost::packs
{
using Record=PackRecord<share::Format>;
using Reader=PackReader<share::Format,share::Publication>;
static_assert(sizeof(Header)==44 && sizeof(Record)==80);
inline constexpr wchar_t v1Name[]=L"V1.grpack";

inline constexpr wchar_t sideName[]=L"SideMissions.grpack";
inline constexpr const wchar_t* builtinName(int number)
{
    return sideMission(number) ? sideName : v1Name;
}
inline int builtinFirst(const wchar_t* filename)
{
    if (!_wcsicmp(filename,v1Name)) return 2;
    if (!_wcsicmp(filename,sideName)) return firstSide;
    return 0;
}

// Each built-in pack is in catalogue order. Verify every save and attachment
// against our own digests before touching slot 8 or the user's replay.
inline saves::Result prepareBuiltin(const wchar_t* path,const Segment& plan,share::Publication& output,
                              const share::Bytes& reference={})
{
    const auto* selected=lookup(plan.satchel!=0,plan.first);
    if (!selected || plan.source || !plan.valid()) return saves::Result::Unavailable;
    Reader reader;
    if (!reader.open(path))
        return reader.file.h==INVALID_HANDLE_VALUE ? saves::Result::Missing : saves::Result::Corrupt;
    const int first=packFirst(plan.first);
    if (reader.records.size()!=size_t(packCount(first))) return saves::Result::Corrupt;
    share::Publication chosen;
    for (DWORD i=0;i<reader.header.count;++i)
    {
        const auto& cp=checkpoints[first-2+i];
        const auto* rep=v1Replay(cp.number);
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
    const auto* start=plan.schoolStart();
    if (!reference.empty() || (start && start->sha256))
    {
        auto save=std::make_unique<saves::Block>();
        memcpy(save->data(),chosen.data.data(),save->size());
        if (start && start->sha256)
        {
            // These offsets apply only to the verified N.O.E. save above.
            // Change the title, CJ and streaming camera on the outgoing copy.
            auto* data=save->data();
            memset(data+9,0,100);
            memcpy(data+9,start->name,strlen(start->name));
            memcpy(data+55095+4+0x10,start->player,sizeof(start->player));
            memcpy(data+5+0x70,start->camera,sizeof(start->camera));
            DWORD sum{};
            for (DWORD i=0;i<saves::size-4;++i) sum+=data[i];
            memcpy(data+saves::size-4,&sum,sizeof(sum));
            char hex[65]{};
            if (!saves::digest(*save,hex) || strcmp(hex,start->sha256)) return saves::Result::Corrupt;
        }
        const share::Bytes native(chosen.data.begin()+saves::size,chosen.data.end());
        if (!chosen.publish(*save,reference,native)) return saves::Result::Corrupt;
    }
    output=std::move(chosen);
    return saves::Result::Loaded;
}

// Only automatically share verified practice starts. In particular, the
// NMG replacement used the same entry names as the original race saves.
inline Practice practiceEntryType(const Record& entry)
{
    char hex[65]{};
    saves::hexDigest(entry.hash,hex);
    if (entry.hash==raceStartHash) return Practice::Race;
    if (!strcmp(hex,"07a885c1a206bda9a16f19682286fa38fe41e6d158d5b8790ac018bee56e85cd")) return Practice::Chiliad;
    if (!strcmp(hex,"41c7bdaf4a23e5e263f8de4c5af703c234c319fbc98ad80b46ddd2d75996020c") ||
        !strcmp(hex,"b7408d2e7ac03188b4eb14d7ffe229476639f07e6147f114a9beae6cf31bde0d")) return Practice::BMX;
    if (!strcmp(hex,"1583e923d0461dbb386bf794fb8cca81745572bbf4e9232c756246cb74d641a2") ||
        !strcmp(hex,"a82c6c8c809d8cdec0d37b5a3c39569bb6c6c736207cdf8e0549439dd7518ff8")) return Practice::NRG;
    return Practice::None;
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
        if (!_wcsicmp(path.c_str()+start,L"RaceStarts.grpack"))
            item.practice=practiceEntryType(entry);
        item.native=entry.native!=0;
        item.reference=entry.reference!=0;
        sprintf_s(item.label,"%.10s / %lu %.19s%s%s",title.c_str(),i+1,
            item.practice==Practice::Race ? "Street and air" : entry.name,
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
            if (!builtinFirst(entry.cFileName) &&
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
    menu.savedChoice=find(menu.savedChoice);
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
