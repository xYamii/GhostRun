#pragma once
#include "Race.h"
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <iterator>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace ghost
{
// Zero keeps the current game value. Minutes and armour use a one-based
// encoding so midnight and zero armour can be selected explicitly.
struct Conditions
{
    WORD time{};
    BYTE weather{}, follow{}, health{}, armour{};
    WORD reserved{};

    bool valid() const
    {
        return time<=1440 && weather<=20 && follow<=1 && health<=100 &&
            armour<=101 && !reserved;
    }
    bool custom() const { return time || weather || follow || health || armour; }
    bool operator==(const Conditions& b) const
    {
        return time==b.time && weather==b.weather && follow==b.follow &&
            health==b.health && armour==b.armour && reserved==b.reserved;
    }
    void change(int field,int direction,bool fast)
    {
        auto cycle=[&](int value,int maximum,int step) {
            if (!value) return direction>0 ? 1 : maximum;
            const int n=value+direction*step;
            return n<1 || n>maximum ? 0 : n;
        };
        switch (field)
        {
        case 3: time=WORD(cycle(time,1440,fast ? 60 : 1)); break;
        case 4: weather=BYTE(cycle(weather,20,1)); break;
        case 5: follow^=1; break;
        case 6: health=BYTE(cycle(health,100,fast ? 10 : 1)); break;
        case 7: armour=BYTE(cycle(armour,101,fast ? 10 : 1)); break;
        }
    }
    void describe(int field,char (&text)[48]) const
    {
        static constexpr const char* names[]={
            "Original","Extra sunny LA","Sunny LA","Bright smog LA","Smog LA","Cloudy LA",
            "Sunny SF","Extra sunny SF","Cloudy SF","Rain SF","Fog SF","Sunny Vegas",
            "Extra sunny Vegas","Cloudy Vegas","Extra sunny countryside","Sunny countryside",
            "Cloudy countryside","Rain countryside","Extra sunny desert","Sunny desert","Sandstorm"
        };
        strcpy_s(text,"Original");
        if (field==3 && time) sprintf_s(text,"%02d:%02d",(time-1)/60,(time-1)%60);
        if (field==4 && weather<=20) strcpy_s(text,names[weather]);
        if (field==5) strcpy_s(text,follow ? "Follow host" : "Local after GO");
        if (field==6 && health) sprintf_s(text,"%d",int(health));
        if (field==7 && armour) sprintf_s(text,"%d",armour-1);
    }
};
static_assert(sizeof(Conditions)==8);

struct Segment
{
    BYTE first{}, last{}, satchel{}, reserved{};
    Conditions settings{};
    bool valid() const
    {
        if (!settings.valid() || (!first && settings.custom()) || reserved || satchel>1) return false;
        if (!first) return !last && !satchel;
        return first>=2 && last>=first && last<=109;
    }
    bool operator==(const Segment& b) const
    {
        return first==b.first && last==b.last && satchel==b.satchel && settings==b.settings;
    }
};
static_assert(sizeof(Segment)==12);

namespace saves
{
constexpr DWORD size=202752;
using Block=std::array<BYTE,size>;
enum class Result { None, Loaded, Missing, Corrupt, Protected, Failed, Unavailable };

class File
{
public:
    HANDLE h=INVALID_HANDLE_VALUE;
    File()=default;
    File(const File&)=delete;
    ~File() { close(); }
    void close()
    {
        if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
        h=INVALID_HANDLE_VALUE;
    }
    bool read(Block& data) const
    {
        DWORD n{};
        return ReadFile(h,data.data(),size,&n,nullptr) && n==size;
    }
};

inline bool digest(const Block& block, char (&text)[65])
{
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    BYTE result[32]{};
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0 &&
        BCryptHashData(hash,const_cast<BYTE*>(block.data()),size,0)>=0 &&
        BCryptFinishHash(hash,result,sizeof(result),0)>=0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    if (!ok) return false;
    constexpr char hex[]="0123456789abcdef";
    for (unsigned i=0;i<32;++i)
    {
        text[2*i]=hex[result[i]>>4];
        text[2*i+1]=hex[result[i]&15];
    }
    text[64]=0;
    return true;
}

// The only writable destination in gameplay is the local practice slot.
// A pre-existing file must match a complete trusted checkpoint, byte for byte.
inline Result stage(const wchar_t* pack, const wchar_t* slot, Segment segment)
{
    if (!segment.valid() || !segment.first) return Result::Unavailable;
    const auto* cp=lookup(segment.satchel!=0,segment.first);
    if (!cp) return Result::Unavailable;
    File src;
    src.h=CreateFileW(pack,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,nullptr);
    if (src.h==INVALID_HANDLE_VALUE) return Result::Missing;
    auto data=std::make_unique<Block>();
    char hex[65]{};
    LARGE_INTEGER offset{}, length{};
    offset.QuadPart=(cp-checkpoints)*size;
    if (!GetFileSizeEx(src.h,&length) || length.QuadPart!=size*std::size(checkpoints) ||
        !SetFilePointerEx(src.h,offset,nullptr,FILE_BEGIN) || !src.read(*data) ||
        !digest(*data,hex) || strcmp(hex,cp->sha256))
        return Result::Corrupt;
    File existing;
    existing.h=CreateFileW(slot,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    const bool replacing=existing.h!=INVALID_HANDLE_VALUE;
    if (replacing)
    {
        BY_HANDLE_FILE_INFORMATION info{};
        auto old=std::make_unique<Block>();
        if (!GetFileInformationByHandle(existing.h,&info) || info.nNumberOfLinks!=1 ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            info.nFileSizeHigh || info.nFileSizeLow!=size || !existing.read(*old) ||
            !digest(*old,hex))
            return Result::Protected;
        if (!strcmp(hex,cp->sha256)) return Result::Loaded;
        bool known=false;
        for (const auto& entry:checkpoints)
            if (!strcmp(hex,entry.sha256)) known=true;
        if (!known) return Result::Protected;
        // Keep the verified file locked against replacement and concurrent writes.
        // V1 saves have a fixed size, so this never truncates the file.
        auto write=[&](const Block& block) {
            LARGE_INTEGER zero{};
            DWORD n{};
            return SetFilePointerEx(existing.h,zero,nullptr,FILE_BEGIN) &&
                WriteFile(existing.h,block.data(),size,&n,nullptr) && n==size &&
                FlushFileBuffers(existing.h);
        };
        if (write(*data)) return Result::Loaded;
        write(*old);
        return Result::Failed;
    }
    else if (GetLastError()!=ERROR_FILE_NOT_FOUND)
        return Result::Protected;

    wchar_t temp[MAX_PATH]{};
    if (wcslen(slot)+12>=MAX_PATH) return Result::Failed;
    swprintf_s(temp,L"%ls.grtmp",slot);
    File tmp;
    tmp.h=CreateFileW(temp,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (tmp.h==INVALID_HANDLE_VALUE) return Result::Failed;
    DWORD written{};
    bool ok=WriteFile(tmp.h,data->data(),size,&written,nullptr) && written==size &&
        FlushFileBuffers(tmp.h);
    tmp.close();
    if (ok && MoveFileExW(temp,slot,MOVEFILE_WRITE_THROUGH)) return Result::Loaded;
    DeleteFileW(temp);
    return Result::Failed;
}

inline bool matchesCheckpoint(const wchar_t* path,Segment plan)
{
    const auto* cp=lookup(plan.satchel!=0,plan.first);
    if (!cp || !plan.valid()) return false;
    File file;
    file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,nullptr);
    LARGE_INTEGER length{};
    if (file.h==INVALID_HANDLE_VALUE || !GetFileSizeEx(file.h,&length) ||
        length.QuadPart!=size) return false;
    std::unique_ptr<Block> block(new(std::nothrow) Block);
    char hex[65]{};
    return block && file.read(*block) && digest(*block,hex) && !strcmp(hex,cp->sha256);
}

inline bool loadedPractice(const char* path,Segment plan)
{
    const char* name=path;
    for (;*path;++path)
        if (*path=='\\' || *path=='/') name=path+1;
    if (_stricmp(name,"GTASAsf8.b")) return false;
    wchar_t slot[MAX_PATH]{};
    constexpr wchar_t suffix[]=L"\\GTA San Andreas User Files\\GTASAsf8.b";
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,slot)) ||
        wcslen(slot)+std::size(suffix)>MAX_PATH) return false;
    wcscat_s(slot,suffix);
    return matchesCheckpoint(slot,plan);
}

inline Result stageLocal(HMODULE module, Segment plan)
{
    wchar_t pack[MAX_PATH]{},slot[MAX_PATH]{};
    auto n=GetModuleFileNameW(module,pack,MAX_PATH);
    if (!n || n>=MAX_PATH) return Result::Missing;
    auto slash=wcsrchr(pack,L'\\');
    if (!slash || (slash-pack)+20>=MAX_PATH) return Result::Missing;
    wcscpy_s(slash+1,MAX_PATH-(slash+1-pack),L"GhostRunSA.v1");
    constexpr wchar_t suffix[]=L"\\GTA San Andreas User Files\\GTASAsf8.b";
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,slot)) ||
        wcslen(slot)+std::size(suffix)>MAX_PATH) return Result::Failed;
    wcscat_s(slot,suffix);
    return stage(pack,slot,plan);
}
}

struct SegmentMenu
{
    Segment selected{}, draft{2,5,0,0};
    saves::Result result{};
    bool visible{}, guest{}, locked{};
    bool confirmed{};
    int field=1;
    enum Key : unsigned { Menu=64, Up=128, Down=256, Left=512, Right=1024, Apply=2048, Fast=4096 };

    void update(unsigned keys, int slot, bool running, Segment host)
    {
        if (guest!=(slot>0)) { *this={}; guest=slot>0; }
        locked=running;
        if (guest && !(host==selected))
        {
            confirmed=false;
            draft=selected=host;
            result=saves::Result::None;
        }
        if (keys & Menu)
        {
            visible=!visible;
            if (visible)
            {
                draft=guest || selected.first ? selected : Segment{2,5,0,0};
                result=saves::Result::None;
            }
            return;
        }
        if (!visible || guest || locked) return;
        if (keys & Up) field=(field+7)%8;
        if (keys & Down) field=(field+1)%8;
        const int direction=(keys & Right ? 1 : 0)-(keys & Left ? 1 : 0);
        if (!direction) return;
        result=saves::Result::None;
        if (field>=3) draft.settings.change(field,direction,(keys & Fast)!=0);
        else if (!field) draft.satchel^=1;
        else
        {
            auto& value=field==1 ? draft.first : draft.last;
            int next=int(value)+direction*(keys & Fast ? 10 : 1);
            value=BYTE(next<2 ? 2 : next>109 ? 109 : next);
            if (draft.first>draft.last)
            {
                if (field==1) draft.last=draft.first;
                else draft.first=draft.last;
            }
        }
    }

    bool apply(HMODULE module,unsigned keys)
    {
        if (!visible || locked || !(keys&Apply) || (keys&Menu) || !draft.first)
            return false;
        result=saves::stageLocal(module,draft);
        confirmed=result==saves::Result::Loaded;
        if (!confirmed || guest || selected==draft) return false;
        selected=draft;
        return true;
    }
    const char* message() const
    {
        if (locked) return "Reset the race clock to change saves.";
        if (!draft.first) return "Waiting for the host to select a segment.";
        switch (result)
        {
        case saves::Result::Loaded: return "Slot 8 ready. Use GTA's Load Game menu.";
        case saves::Result::Missing: return "GhostRunSA.v1 missing beside the plugin.";
        case saves::Result::Corrupt: return "Save check failed. Rebuild GhostRunSA.v1.";
        case saves::Result::Protected: return "Slot 8 protected. No changes made.";
        case saves::Result::Failed: return "Could not write slot 8. Check the save folder.";
        default: return "Requires an empty slot 8 or a V1 checkpoint.";
        }
    }
};
}
