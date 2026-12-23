#pragma once
#include "core/packs/Transfer.h"
#include "Story.h"
#include "core/WindowsApi.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <iterator>
#include <string>
#include <vector>
#include <initializer_list>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace ghost
{
// Zero keeps the value from the save. Armour uses a one-based encoding so
// zero armour can be selected explicitly.
struct Conditions
{
    BYTE health{}, armour{}, reserved[6]{};

    bool valid() const
    {
        for (auto b:reserved) if (b) return false;
        return health<=100 && armour<=101;
    }
    bool custom() const { return health || armour; }
    bool operator==(const Conditions& b) const { return !memcmp(this,&b,sizeof(b)); }
    void change(bool armourRow,int direction,bool fast)
    {
        auto& value=armourRow ? armour : health;
        const int maximum=armourRow ? 101 : 100;
        if (!value) { value=BYTE(direction>0 ? 1 : maximum); return; }
        const int n=value+direction*(fast ? 10 : 1);
        value=BYTE(n<1 || n>maximum ? 0 : n);
    }
    void describe(bool armourRow,char (&text)[48]) const
    {
        const int value=armourRow ? armour-1 : health;
        if (armourRow ? armour!=0 : health!=0) sprintf_s(text,"%d",value);
        else strcpy_s(text,"Original");
    }
};
static_assert(sizeof(Conditions)==8);

// Only this marker and the selected save's hash travel in a Segment.
// Pack filenames and entry numbers are local to the person choosing them.
constexpr BYTE packSource=255;
struct Segment
{
    // Positions in the mission list. A fresh segment starts a New Game
    // instead of loading a save, so it always begins at the first mission.
    BYTE first{}, last{}, fresh{}, source{};
    Conditions settings{};
    SaveHash hash{};
    StoryOrder order{};
    // Keep the wire state the same size as the other games' states.
    BYTE reserved[56]{};

    bool newGame() const { return fresh!=0; }
    static Segment startOver(BYTE last=anyPercentEnd) { return Segment{1,last,1}; }
    static Segment fromSlot(BYTE slot) { return Segment{1,anyPercentEnd,0,slot}; }
    StoryOrder story() const { return order.count ? order : StoryOrder::range(first,last); }
    bool valid() const
    {
        for (auto b:reserved) if (b) return false;
        if (!settings.valid() || !order.valid() || fresh>1 || (source>7 && source!=packSource) ||
            (!source && hash!=SaveHash{})) return false;
        if (!first) return !last && !fresh && !source && !order.count && !settings.custom();
        if (!storyMission(first) || !storyMission(last) || last<first) return false;
        return fresh ? first==1 && !source && !settings.custom() : source!=0;
    }
    bool operator==(const Segment& b) const { return !memcmp(this,&b,sizeof(b)); }
};
static_assert(sizeof(Segment)==158);

namespace saves
{
// Vice City writes 201,828 bytes. Room transfers use whole kilobytes, so the
// block carries zero padding that is never written to disk.
constexpr DWORD fileSize=201828, size=202752;
using Block=std::array<BYTE,size>;

inline bool validSave(const Block& data)
{
    DWORD total{},stored{};
    for (DWORD i=0;i<fileSize-4;++i) total+=data[i];
    memcpy(&stored,data.data()+fileSize-4,4);
    if (total!=stored || memcmp(data.data()+236,"SCR",4)) return false;
    for (DWORD i=fileSize;i<size;++i) if (data[i]) return false;
    return true;
}
inline bool readBlock(HANDLE h,Block& data)
{
    data.fill(0);
    DWORD n{};
    return ReadFile(h,data.data(),fileSize,&n,nullptr) && n==fileSize;
}

inline bool readSource(const wchar_t* path,Block& block,SaveHash& hash)
{
    File file;
    file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    return file.h!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(file.h,&info) &&
        !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && !info.nFileSizeHigh &&
        info.nFileSizeLow==fileSize && readBlock(file.h,block) && validSave(block) && digest(block,hash);
}

// Check the exact file before leaving the current game. GenericLoad verifies
// the bytes GTA actually consumed again, including padding.
inline bool matchesSlot(const wchar_t* path,const Segment& plan)
{
    if (!plan.first || !plan.valid() || plan.newGame()) return false;
    auto data=std::unique_ptr<Block>(new(std::nothrow) Block);
    SaveHash hash{};
    if (!data || !readSource(path,*data,hash)) return false;
    return plan.hash==hash;
}

// Slot 8 belongs to GhostRun: a shared save always replaces it. Whatever was
// there is copied beside it first, one file per distinct save.
inline Result commit(const wchar_t* slot,const Block& data,const SaveHash& expected)
{
    SaveHash hash{};
    if (!digest(data,hash) || expected!=hash || !validSave(data)) return Result::Corrupt;
    wchar_t backup[MAX_PATH]{};
    if (wcslen(slot)+24>=MAX_PATH) return Result::Failed;
    File existing;
    existing.h=CreateFileW(slot,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (existing.h!=INVALID_HANDLE_VALUE)
    {
        BY_HANDLE_FILE_INFORMATION info{};
        // Writing through a link would change a file somewhere else.
        if (!GetFileInformationByHandle(existing.h,&info) || info.nNumberOfLinks!=1 ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))
            return Result::Protected;
        if (!info.nFileSizeHigh && info.nFileSizeLow==fileSize)
        {
            auto old=std::make_unique<Block>();
            char hex[65]{};
            SaveHash oldHash{};
            if (!readBlock(existing.h,*old) || !digest(*old,oldHash) || !digest(*old,hex)) return Result::Failed;
            if (oldHash==hash) return Result::Loaded;
            swprintf_s(backup,L"%ls.%.16hs.grbak",slot,hex);
            File copy;
            copy.h=CreateFileW(backup,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if (copy.h==INVALID_HANDLE_VALUE)
            {
                if (GetLastError()!=ERROR_FILE_EXISTS) return Result::Failed;
                // Backed up before. Compare bytes: a damaged save counts too.
                File kept;
                auto check=std::make_unique<Block>();
                kept.h=CreateFileW(backup,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
                LARGE_INTEGER length{};
                if (kept.h==INVALID_HANDLE_VALUE || !GetFileSizeEx(kept.h,&length) || length.QuadPart!=fileSize ||
                    !readBlock(kept.h,*check) || *check!=*old) return Result::Failed;
            }
            else
            {
                DWORD n{};
                if (!WriteFile(copy.h,old->data(),fileSize,&n,nullptr) || n!=fileSize || !FlushFileBuffers(copy.h))
                {
                    copy.close();
                    DeleteFileW(backup);
                    return Result::Failed;
                }
            }
            auto write=[&](const Block& block) {
                DWORD n{};
                return SetFilePointerEx(existing.h,{},nullptr,FILE_BEGIN) &&
                    WriteFile(existing.h,block.data(),fileSize,&n,nullptr) && n==fileSize &&
                    FlushFileBuffers(existing.h);
            };
            if (write(data)) return Result::Loaded;
            write(*old);
            return Result::Failed;
        }
        // Not a save of this version. Move the whole file aside.
        existing.close();
        swprintf_s(backup,L"%ls.%.8lx%.8lx.grbak",slot,info.ftLastWriteTime.dwHighDateTime,
            info.ftLastWriteTime.dwLowDateTime);
        if (!MoveFileExW(slot,backup,MOVEFILE_WRITE_THROUGH)) return Result::Failed;
    }
    else if (GetLastError()!=ERROR_FILE_NOT_FOUND) return Result::Protected;
    wchar_t temp[MAX_PATH]{};
    swprintf_s(temp,L"%ls.grtmp",slot);
    File tmp;
    tmp.h=CreateFileW(temp,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (tmp.h==INVALID_HANDLE_VALUE) return Result::Failed;
    DWORD written{};
    const bool ok=WriteFile(tmp.h,data.data(),fileSize,&written,nullptr) && written==fileSize &&
        FlushFileBuffers(tmp.h);
    tmp.close();
    if (ok && MoveFileExW(temp,slot,MOVEFILE_WRITE_THROUGH)) return Result::Loaded;
    DeleteFileW(temp);
    return Result::Failed;
}

inline bool practiceSlot(const char* path)
{
    const char* name=path;
    for (;*path;++path)
        if (*path=='\\' || *path=='/') name=path+1;
    return !_stricmp(name,"GTAVCsf8.b");
}

// GenericLoad reads slot 8 through many small calls. Hold the file open
// against writers across the whole load instead: the bytes hashed here are
// then the bytes the game reads.
class LoadCheck
{
    File file;
    std::unique_ptr<Block> data;
public:
    void begin(const char* path)
    {
        file.close();
        data.reset();
        if (!practiceSlot(path)) return;
        file.h=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (file.h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.h,&info) ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
            info.nFileSizeLow!=fileSize) { file.close(); return; }
        data.reset(new(std::nothrow) Block);
        if (data && !readBlock(file.h,*data)) data.reset();
    }
    bool active() const { return bool(data); }
    bool finish(bool ok,const Segment& plan)
    {
        const auto block=std::move(data);
        file.close();
        SaveHash hash{};
        return ok && block && plan.first && plan.valid() && plan.source &&
            validSave(*block) && digest(*block,hash) && hash==plan.hash;
    }
};

using Transfer=BlockTransfer<Block,validSave>;
constexpr DWORD chunks=Transfer::chunks;

inline Result stageCustom(const wchar_t* slot,Segment& plan,bool guest,Transfer& transfer)
{
    if (!plan.valid() || !plan.source || plan.source==packSource) return Result::Unavailable;
    if (guest)
    {
        if (!transfer.verified || !transfer.block || transfer.hash!=plan.hash) return Result::Unavailable;
        return commit(slot,*transfer.block,plan.hash);
    }
    wchar_t source[MAX_PATH]{};
    const auto length=wcslen(slot);
    if (length<3 || length>=MAX_PATH || wcscmp(slot+length-3,L"8.b")) return Result::Unavailable;
    wcscpy_s(source,slot);
    source[length-3]=wchar_t(L'0'+plan.source);
    Transfer snapshot;
    snapshot.block=std::make_unique<Block>();
    if (!readSource(source,*snapshot.block,snapshot.hash)) return Result::Corrupt;
    const auto result=commit(slot,*snapshot.block,snapshot.hash);
    if (result==Result::Loaded)
    {
        plan.hash=snapshot.hash;
        snapshot.verified=true;
        transfer=std::move(snapshot);
    }
    return result;
}

inline bool slotPath(wchar_t (&slot)[MAX_PATH])
{
    constexpr wchar_t suffix[]=L"\\GTA Vice City User Files\\GTAVCsf8.b";
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,slot)) ||
        wcslen(slot)+std::size(suffix)>MAX_PATH) return false;
    wcscat_s(slot,suffix);
    return true;
}
inline Result stageLocal(Segment& plan,bool guest,Transfer& transfer)
{
    wchar_t slot[MAX_PATH]{};
    return slotPath(slot) ? stageCustom(slot,plan,guest,transfer) : Result::Failed;
}
}

struct PackItem
{
    std::wstring path;
    SaveHash indexHash{};
    DWORD index{};
    char label[48]{};
    bool native{},reference{};
    BYTE first{};           // first mission the save has not passed, 0 unknown
};
using PackList=std::vector<PackItem>;

struct SegmentMenu
{
    Segment selected{}, draft=Segment::fromSlot(1);
    std::shared_ptr<const PackList> packs;
    int choice=-1,selectedChoice=-1;
    const PackItem* packed() const
    {
        return draft.source==packSource && packs && size_t(choice)<packs->size() ? &(*packs)[choice] : nullptr;
    }
    const char* packLabel() const
    {
        const auto* item=packed();
        return guest ? "Host pack" : item ? item->label : "Pack missing or changed";
    }
    saves::Result result{};
    bool visible{}, guest{}, locked{}, online{}, mismatch{};
    bool confirmed{}, editingOrder{};
    bool preset{};          // the first pack was already offered as the default
    // A guest asked for the host's save: write slot 8 once it arrives.
    bool autoApply{};
    int step{};
    // Rows top to bottom.
    enum Field { sourceField, startField, finishField, orderField, healthField, armourField, fields };
    int field=sourceField;
    int downloaded=-1;
    enum Key : unsigned { Menu=64, Up=128, Down=256, Left=512, Right=1024, Apply=2048, Fast=4096, Ctrl=8192,
        Insert=16384, Order=32768, Remove=65536 };

    bool hasOrder() const { return draft.first!=0; }
    bool hidden(int f) const { return draft.newGame() && (f==healthField || f==armourField); }
    // Rows shown but not selectable in the current draft.
    bool skipped(int f) const
    {
        return hidden(f) || (f==startField && draft.newGame()) || (f==finishField && draft.order.count) ||
            (f==orderField && !hasOrder());
    }

    void setCheckpoint(int target,int number)
    {
        if (guest || locked || (target!=startField && target!=finishField) || skipped(target)) return;
        const BYTE id=BYTE(std::clamp(number,1,int(missionCount)));
        if (target==startField)
        {
            draft.first=id;
            if (draft.last<id) draft.last=id;
            matchPack();
        }
        else { draft.last=id; if (draft.first>id) draft.first=draft.newGame() ? 1 : id; }
        result=saves::Result::None;
    }

    // Selecting a packed save starts at the first mission it has not passed.
    void selectPack(int index)
    {
        choice=index;
        draft.hash={};
        draft.source=packSource;
        draft.fresh=0;
        const auto* item=packed();
        if (!item || !item->first) return;
        draft.first=item->first;
        if (draft.last<draft.first) draft.last=draft.first;
    }
    // Changing Start moves to the latest save of the same pack that has not
    // passed that mission yet. A chosen variant for that mission stays.
    void matchPack()
    {
        const auto* item=packed();
        if (!item) return;
        const auto& list=*packs;
        int best=-1;
        for (size_t i=0;i<list.size();++i)
            if (list[i].path==item->path && list[i].first && list[i].first<=draft.first &&
                (best<0 || list[i].first>list[best].first)) best=int(i);
        if (best<0 || list[best].first==item->first) return;
        choice=best;
        draft.hash={};
    }

    const char* orderWarning() const
    {
        const auto& list=draft.order;
        if (!list.count) return nullptr;
        for (int i=1;i<list.count;++i)
            if (list.ids[i]<list.ids[i-1])
                return "Changed order. Check story prerequisites.";
        return "Check that the save allows this mission order.";
    }

    void updateOrder(unsigned keys,int move,int direction)
    {
        auto list=draft.story();
        const bool edit=!guest && !locked;
        if (edit && (keys&Remove) && (keys&Ctrl))
        {
            draft.order={};
            step=0;
        }
        else if (edit && (keys&Remove) && list.count>1)
        {
            for (int i=step;i+1<list.count;++i) list.ids[i]=list.ids[i+1];
            list.ids[--list.count]=0;
            if (step==list.count) --step;
            draft.order=list;
        }
        else if (edit && (keys&Insert) && list.count<missionCount)
        {
            const auto next=list.choice(list.count ? list.ids[step] : draft.first,1,1);
            if (list.count) ++step;
            for (int i=list.count;i>step;--i) list.ids[i]=list.ids[i-1];
            list.ids[step]=next;
            ++list.count;
            draft.order=list;
        }
        else if (move && list.count)
        {
            const int jump=keys&Fast && !(keys&Ctrl) ? 10 : 1;
            const int dest=std::clamp(step+move*jump,0,int(list.count)-1);
            if (!edit || !(keys&Ctrl) || step==dest) { step=dest; return; }
            std::swap(list.ids[step],list.ids[dest]);
            draft.order=list;
            step=dest;
        }
        else if (edit && direction && list.count && list.count<missionCount)
        {
            list.ids[step]=list.choice(list.ids[step],direction,keys&Fast ? 10 : 1);
            draft.order=list;
        }
        else return;
        result=saves::Result::None;
    }

    // Packs, New Game, then slots 1 to 7.
    void changeSource(int direction,bool fast)
    {
        const int count=packs ? int(packs->size()) : 0;
        int position=draft.source==packSource ? (choice>=0 ? -1-choice : 0) : draft.source;
        position+=direction;
        if (position < -count) position=7;
        if (position>7) position=-count;
        if (position<0 && fast && draft.source==packSource)
            position=std::clamp(position+9*direction,-count,-1);
        choice=position<0 ? -1-position : -1;
        draft.hash={};
        draft.source=position<0 ? packSource : BYTE(position);
        draft.fresh=BYTE(position==0);
        if (position<0) selectPack(choice);
        if (draft.fresh) { draft.first=1; draft.settings={}; }
    }

    void update(unsigned keys,int slot,bool running,Segment host)
    {
        if (guest!=(slot>0)) { *this={}; guest=slot>0; }
        online=slot>=0;
        locked=running;
        if (guest && !(host==selected))
        {
            editingOrder=confirmed=autoApply=false;
            step=0;
            downloaded=-1;
            draft=selected=host;
            if (hidden(field)) field=sourceField;
            result=saves::Result::None;
        }
        if (keys & Menu)
        {
            editingOrder=false;
            visible=!visible;
            if (visible)
            {
                draft=guest || selected.first ? selected : Segment::fromSlot(1);
                preset=false;
                if (hidden(field)) field=sourceField;
                choice=selectedChoice;
                result=saves::Result::None;
            }
            return;
        }
        if (!visible) return;
        if ((keys&Order) && hasOrder())
        {
            editingOrder=!editingOrder;
            if (!editingOrder) field=orderField;
            step=0;
            return;
        }
        const int move=(keys & Down ? 1 : 0)-(keys & Up ? 1 : 0);
        const int direction=(keys & Right ? 1 : 0)-(keys & Left ? 1 : 0);
        if (editingOrder) { updateOrder(keys,move,direction); return; }
        // Guests and locked menus can still move, to review rows and the order.
        if (move)
            for (int n=0;n<fields;++n)
            {
                field=(field+move+fields)%fields;
                if (!skipped(field)) break;
            }
        if (guest || locked) return;
        if (field==orderField && (keys&Remove) && draft.order.count)
        {
            draft.order={};
            result=saves::Result::None;
            return;
        }
        if (!direction || field==orderField || skipped(field)) return;
        const bool fast=(keys&Fast)!=0;
        result=saves::Result::None;
        if (field==sourceField) changeSource(direction,fast);
        else if (field>=healthField) draft.settings.change(field==armourField,direction,fast);
        else setCheckpoint(field,(field==startField ? draft.first : draft.last)+direction*(fast ? 10 : 1));
    }

    // Download progress of the host's save: -1 none, -2 failed, else percent.
    void track(const saves::Transfer& transfer)
    {
        downloaded=guest && draft.source && transfer.block && transfer.hash==draft.hash ?
            (transfer.failed ? -2 : int(transfer.count*100/saves::chunks)) : -1;
        if (downloaded==-2) autoApply=false;
    }
    // Apply comes from Enter in the setup page; prepare from the main menu,
    // which uses the current selection. A guest's first press downloads
    // the host's save and slot 8 is written as soon as it is verified.
    bool apply(unsigned keys,saves::Transfer& transfer,bool prepare=false)
    {
        track(transfer);
        if (prepare && !visible) { draft=selected; choice=selectedChoice; }
        const bool pressed=prepare || (visible && !editingOrder && (keys&Apply) &&
            !(keys&(Menu|Order|Left|Right)));
        const bool arrived=autoApply && downloaded==100;
        if ((!pressed && !arrived) || locked || mismatch || !draft.first || !draft.source || draft.source==packSource)
            return false;
        if (guest && downloaded!=100)
        {
            result=saves::Result::None;
            if (downloaded<0) { transfer.begin(draft.hash); downloaded=0; }
            autoApply=true;
            return false;
        }
        autoApply=false;
        if (online && !guest && !(keys&Ctrl)) return false;
        result=saves::stageLocal(draft,guest,transfer);
        confirmed=result==saves::Result::Loaded;
        if (!confirmed || guest || selected==draft) return false;
        selected=draft;
        selectedChoice=choice;
        return true;
    }
    const char* message() const
    {
        if (mismatch) return "Route mismatch. Match the host's GhostRun build.";
        if (locked) return "Stop the race to change saves.";
        if (!draft.first) return "Waiting for the host to select a segment.";
        if (draft.newGame()) return !online ? "Create a lobby for a solo New Game run." :
            confirmed && selected==draft ? "New Game ready. Return to the lobby." :
            "The opening cutscene counts. Skips are allowed.";
        switch (result)
        {
        case saves::Result::Loaded: return "Slot 8 ready. Use the Load Game menu.";
        case saves::Result::Missing: return "Pack changed. Reopen setup and select again.";
        case saves::Result::Unavailable: return "Save unavailable. Check the segment and retry.";
        case saves::Result::Corrupt: return draft.source==packSource ? "Invalid pack entry. Rebuild the pack." :
            "Check the selected save and its checksum.";
        case saves::Result::Protected: return "Slot 8 is locked or read-only. Check the file.";
        case saves::Result::ReplayFailed: return "Cannot replace replay.rep. Check file and retry.";
        case saves::Result::Failed: return "Could not write slot 8. Check the save folder.";
        default:
            if (guest) return downloaded==-2 ? "Check failed. Enter to retry." :
                "Only accept saves from a trusted host.";
            return "The selected source slot stays unchanged.";
        }
    }
};
}
