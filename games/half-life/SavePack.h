#pragma once
#include "core/network/Invite.h"
#include <algorithm>
#include <array>
#include <compressapi.h>
#include <string>
#include <vector>

// Half-Life saves: reading them, checking ones that other people made, and packs.
//
// A pack is one route in one file, "GRPACK2": PackHeader, a PackEntry per save,
// then the compressed saves in the same order. Little endian.
namespace ghost::hl
{
using Bytes=std::vector<BYTE>;
using Digest=std::array<BYTE,32>;
constexpr DWORD largestSave=8*1024*1024, maxPackSaves=512;

// Names come from folders and the network, and end up in paths and on screen.
inline bool plainName(const std::string& text,size_t longest)
{
    if (text.empty() || text.size()>longest || text.front()==' ' || text.back()==' ' || text.back()=='.') return false;
    return std::all_of(text.begin(),text.end(),[](char c) { return isalnum(BYTE(c)) || strchr(" -_().+",c); });
}
inline bool mapFileName(const std::string& text)
{
    return !text.empty() && text.size()<32 &&
        std::all_of(text.begin(),text.end(),[](char c) { return isalnum(BYTE(c)) || c=='_' || c=='-'; });
}

struct SavePoint
{
    std::string name, map, time;    // time: how far into the map, as the game saved it
    std::wstring path;              // the save, or the pack it is in
    int number{};                   // 0 for extra saves, which are not part of the order
    uint64_t offset{};              // in a pack
    DWORD packed{}, raw{};          // packed is 0 for a save of its own
    Digest sum{};
};

// The start of a save: where it is, and where the files inside it begin.
struct SaveHead { std::string map, time; size_t files{}, count{}; };
inline bool readHead(const Bytes& b,SaveHead& out)
{
    const auto number=[&](size_t at,size_t size) {
        uint32_t v=0;
        if (at<=b.size() && size<=b.size()-at) memcpy(&v,b.data()+at,size);
        return size_t(v);
    };
    // "JSAV", version, data size, name count, name bytes, names, data
    if (b.size()<28 || memcmp(b.data(),"JSAV",4)) return false;
    const size_t length=number(8,4), names=number(16,4);
    if (names>b.size()-28 || length>b.size()-20-names) return false;
    std::vector<std::string> table;
    for (size_t at=20;at<20+names;)
    {
        const size_t size=strnlen(reinterpret_cast<const char*>(&b[at]),20+names-at);
        table.emplace_back(reinterpret_cast<const char*>(&b[at]),size);
        at+=size+1;
    }
    // A block starts with its name and field count. Each field is size, name, value.
    size_t at=20+names;
    const size_t end=at+length, fields=number(at+4,4);
    at+=8;
    std::string comment;
    bool map=false, text=false, files=false;
    if (fields!=3) return false;
    for (size_t i=0;i<fields;++i)
    {
        if (at>end || end-at<4) return false;
        const size_t size=number(at,2), name=number(at+2,2);
        at+=4;
        if (size>end-at || name>=table.size()) return false;
        const auto* value=reinterpret_cast<const char*>(b.data()+at);
        bool* seen=nullptr;
        if (table[name]=="mapName") { seen=&map; out.map.assign(value,strnlen(value,size)); }
        else if (table[name]=="comment") { seen=&text; comment.assign(value,strnlen(value,size)); }
        else if (table[name]=="mapCount" && size==4) { seen=&files; out.count=number(at,4); }
        if (!seen || *seen) return false;
        *seen=true;
        at+=size;
    }
    out.files=end;                  // the global entities come in between
    std::transform(out.map.begin(),out.map.end(),out.map.begin(),[](char c) { return char(tolower(BYTE(c))); });
    const size_t space=comment.find_last_of(' ');
    out.time=comment.substr(space==std::string::npos ? 0 : space+1);
    if (out.time.size()>8 || out.time.find_first_not_of("0123456789:")!=std::string::npos) out.time.clear();
    return mapFileName(out.map) && out.map.size()<24;
}

// Whether a save from someone else is safe to hand to the game. The game unpacks
// the files inside into its SAVE folder under the names they carry, so a name
// such as "..\..\x.dll" would write anywhere. Allow only level states.
inline bool safeSave(const Bytes& b)
{
    SaveHead head;
    if (b.size()>largestSave || !readHead(b,head) || !head.count || head.count>256) return false;
    size_t at=head.files;
    for (size_t i=0;i<head.count;++i)
    {
        if (b.size()-at<264) return false;
        const auto* field=reinterpret_cast<const char*>(b.data()+at);
        const size_t length=strnlen(field,260);
        if (length==260 || length<5) return false;
        const std::string name(field,length), extension=name.substr(length-4);
        if (!mapFileName(name.substr(0,length-4)) || _strnicmp(extension.c_str(),".HL",3) || !strchr("123",extension[3])) return false;
        int32_t size;
        memcpy(&size,b.data()+at+260,4);
        at+=264;
        if (size<0 || size_t(size)>b.size()-at) return false;
        at+=size_t(size);
    }
    return at==b.size();
}

inline bool digest(const void* data,size_t size,Digest& out)
{
    BYTE sum[32]{};
    const bool ok=lan::invite::sha256(data,size,sum);
    memcpy(out.data(),sum,32);
    return ok;
}
inline uint64_t shortHash(const Digest& sum) { uint64_t hash; memcpy(&hash,sum.data(),8); return hash; }

// Reads part of a file, or all of it when the size is not known.
inline bool readFile(const std::wstring& path,uint64_t offset,DWORD size,Bytes& out)
{
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER all{}, start{};
    DWORD got{};
    start.QuadPart=LONGLONG(offset);
    bool ok=GetFileSizeEx(file,&all) && offset<uint64_t(all.QuadPart);
    if (ok && !size) { ok=all.QuadPart<=largestSave; size=DWORD(all.QuadPart); }
    if (ok && size<=uint64_t(all.QuadPart)-offset && SetFilePointerEx(file,start,nullptr,FILE_BEGIN))
    {
        out.resize(size);
        ok=ReadFile(file,out.data(),size,&got,nullptr) && got==size;
    }
    else ok=false;
    CloseHandle(file);
    return ok;
}
// Never leaves a half-written file under the final name.
inline bool writeFile(const std::wstring& path,const Bytes& data)
{
    const std::wstring part=path+L".part";
    const HANDLE file=CreateFileW(part.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    DWORD done{};
    const bool ok=WriteFile(file,data.data(),DWORD(data.size()),&done,nullptr) && done==data.size();
    CloseHandle(file);
    if (ok && MoveFileExW(part.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(part.c_str());
    return false;
}

// Windows 8 and later. Looked up at run time, so the plugin still loads without it.
class Compression
{
    template<class T> static T find(const char* name)
    {
        static const HMODULE module=LoadLibraryExW(L"cabinet.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        return module ? reinterpret_cast<T>(GetProcAddress(module,name)) : nullptr;
    }
public:
    static bool pack(const Bytes& in,Bytes& out)
    {
        const auto create=find<decltype(&CreateCompressor)>("CreateCompressor");
        const auto run=find<decltype(&Compress)>("Compress");
        const auto close=find<decltype(&CloseCompressor)>("CloseCompressor");
        COMPRESSOR_HANDLE handle{};
        if (!create || !run || !close || !create(COMPRESS_ALGORITHM_LZMS,nullptr,&handle)) return false;
        SIZE_T size=in.size()+in.size()/8+4096;
        out.resize(size);
        const bool ok=run(handle,in.data(),in.size(),out.data(),out.size(),&size)!=0;
        out.resize(ok ? size : 0);
        close(handle);
        return ok;
    }
    static bool unpack(const Bytes& in,Bytes& out)
    {
        const auto create=find<decltype(&CreateDecompressor)>("CreateDecompressor");
        const auto run=find<decltype(&Decompress)>("Decompress");
        const auto close=find<decltype(&CloseDecompressor)>("CloseDecompressor");
        DECOMPRESSOR_HANDLE handle{};
        if (!create || !run || !close || !create(COMPRESS_ALGORITHM_LZMS,nullptr,&handle)) return false;
        SIZE_T size=0;
        run(handle,in.data(),in.size(),nullptr,0,&size);        // asks for the size
        bool ok=size && size<=largestSave;
        if (ok)
        {
            out.resize(size);
            ok=run(handle,in.data(),in.size(),out.data(),out.size(),&size) && size==out.size();
        }
        close(handle);
        return ok;
    }
};

// The save itself, from its own file or from a pack.
inline bool loadSave(const SavePoint& save,Bytes& out)
{
    if (!save.packed) return readFile(save.path,0,0,out);
    Bytes data;
    Digest sum{};
    return readFile(save.path,save.offset,save.packed,data) && Compression::unpack(data,out) && out.size()==save.raw &&
        digest(out.data(),out.size(),sum) && sum==save.sum;
}
inline uint64_t hashSave(const SavePoint& save)
{
    if (save.packed) return shortHash(save.sum);
    Bytes data;
    Digest sum{};
    return readFile(save.path,0,0,data) && digest(data.data(),data.size(),sum) ? shortHash(sum) : 0;
}

#pragma pack(push,1)
struct PackHeader { char magic[8]; DWORD game, count; char route[32]; Digest index; };
struct PackEntry { char name[16], map[24], time[12]; DWORD raw, packed; Digest sum; };
#pragma pack(pop)
static_assert(sizeof(PackHeader)==80 && sizeof(PackEntry)==92);
constexpr char packMagic[8]={'G','R','P','A','C','K','2',0};
constexpr DWORD packGame=1;             // Half-Life, WON

inline int saveNumber(const std::string& name)
{
    const char* digits=name.c_str()+1;
    return name.size()>1 && name[0]=='e' && strspn(digits,"0123456789")==name.size()-1 ? atoi(digits) : 0;
}
// Covers the route and the entries.
inline bool packIndex(const PackHeader& header,const std::vector<PackEntry>& entries,Digest& out)
{
    Bytes data(sizeof(header.route)+entries.size()*sizeof(PackEntry));
    memcpy(data.data(),header.route,sizeof(header.route));
    memcpy(data.data()+sizeof(header.route),entries.data(),entries.size()*sizeof(PackEntry));
    return digest(data.data(),data.size(),out);
}
// Reads the list only. Each save is checked when it is loaded.
inline bool openPack(const std::wstring& path,std::string& route,std::vector<SavePoint>& saves)
{
    Bytes data;
    PackHeader header;
    if (!readFile(path,0,sizeof(header),data)) return false;
    memcpy(&header,data.data(),sizeof(header));
    if (memcmp(header.magic,packMagic,8) || header.game!=packGame || !header.count || header.count>maxPackSaves ||
        !readFile(path,sizeof(header),header.count*DWORD(sizeof(PackEntry)),data)) return false;
    std::vector<PackEntry> entries(header.count);
    memcpy(entries.data(),data.data(),data.size());
    Digest sum{};
    if (!packIndex(header,entries,sum) || sum!=header.index) return false;
    const auto text=[](const auto& field) { return std::string(field,strnlen(field,sizeof(field))); };
    route=text(header.route);
    if (!plainName(route,31)) return false;
    uint64_t at=sizeof(header)+data.size();
    saves.clear();
    for (const auto& e:entries)
    {
        SavePoint s;
        s.name=text(e.name);
        s.map=text(e.map);
        s.time=text(e.time);
        s.path=path;
        s.number=saveNumber(s.name);
        s.offset=at;
        s.packed=e.packed;
        s.raw=e.raw;
        s.sum=e.sum;
        if (!plainName(s.name,15) || !mapFileName(s.map) || s.map.size()>23 || s.time.size()>8 ||
            s.time.find_first_not_of("0123456789:")!=std::string::npos || !e.packed || e.packed>largestSave || e.raw>largestSave) return false;
        at+=e.packed;
        saves.push_back(std::move(s));
    }
    return true;
}
// Returns an empty text, or what went wrong.
inline std::string writePack(const std::wstring& path,const std::string& route,const std::vector<SavePoint>& saves)
{
    if (saves.empty() || saves.size()>maxPackSaves) return "a pack holds 1 to 512 saves";
    PackHeader header{{},packGame,DWORD(saves.size()),{},{}};
    memcpy(header.magic,packMagic,8);
    strncpy_s(header.route,route.c_str(),_TRUNCATE);
    std::vector<PackEntry> entries;
    Bytes body;
    for (const auto& s:saves)
    {
        Bytes raw,packed;
        PackEntry e{};
        if (!loadSave(s,raw) || !safeSave(raw)) return s.name+" is not a usable save";
        if (!Compression::pack(raw,packed) || !digest(raw.data(),raw.size(),e.sum)) return "packs need Windows 8 or later";
        strncpy_s(e.name,s.name.c_str(),_TRUNCATE);
        strncpy_s(e.map,s.map.c_str(),_TRUNCATE);
        strncpy_s(e.time,s.time.c_str(),_TRUNCATE);
        e.raw=DWORD(raw.size());
        e.packed=DWORD(packed.size());
        entries.push_back(e);
        body.insert(body.end(),packed.begin(),packed.end());
    }
    if (!packIndex(header,entries,header.index)) return "no checksum";
    Bytes file(sizeof(header)+entries.size()*sizeof(PackEntry));
    memcpy(file.data(),&header,sizeof(header));
    memcpy(file.data()+sizeof(header),entries.data(),entries.size()*sizeof(PackEntry));
    file.insert(file.end(),body.begin(),body.end());
    return writeFile(path,file) ? "" : "could not write the file";
}
}
