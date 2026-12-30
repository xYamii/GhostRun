#pragma once
#include "Models.h"
#include <cstring>
#include <map>
#include <memory>
#include <string>

namespace ghost
{
// Characters a runner can appear as. Index 0 is CJ, drawn from the live
// player. The order is part of the wire format, so only append (31 at most).
struct Character { const char* label; const char* file; };
inline constexpr Character characters[]={
    {"CJ",nullptr}, {"Big Smoke","smoke"}, {"Sweet","sweet"}, {"Ryder","ryder"}, {"Kendl","kendl"},
    {"Cesar","cesar"}, {"OG Loc","ogloc"}, {"Madd Dogg","maddogg"}, {"Catalina","cat"}, {"The Truth","truth"},
    {"Zero","zero"}, {"Woozie","wuzimu"}, {"Mike Toreno","torino"}, {"Tenpenny","tenpen"}, {"Pulaski","pulaski"},
    {"Jizzy","jizzy"}, {"T-Bone","tbone"}, {"Emmet","emmet"}, {"Ken Rosenberg","rose"}, {"Kent Paul","paul"},
    {"Maccer","maccer"}, {"Claude","claude"}, {"Cluckin' Bell","wmybell"}, {"Pizza Stack","wmypizz"},
    {"Elvis","vhmyelv"}, {"Janitor","janitor"}, {"Police","lapd1"}, {"SWAT","swat"}, {"Soldier","army"},
    {"Mechanic","wmymech"}, {"Scientist","wmosci"}, {"Farmer","cwmofr"}
};
inline constexpr int characterCount=int(std::size(characters));
static_assert(characterCount<=32);

// Mesh and skeleton read from the player's own gta3.img. Story characters
// share streaming slots owned by mission scripts, so never request them from
// the game. Every read is bounds checked and nothing is written.
struct CharacterModel
{
    static constexpr unsigned bones=32;
    // HAnim node ids, in the order shared by every GTA SA pedestrian.
    static constexpr WORD ids[bones]={0,1,2,3,4,5,8,6,7,31,32,33,34,35,36,21,22,23,24,25,26,302,301,201,
        41,42,43,44,51,52,53,54};
    // CJ's clothes add five helper bones (303 to 307) to the same skeleton.
    static constexpr BYTE clothed[bones]={0,1,2,3,4,5,7,8,9,10,11,12,13,14,15,18,19,20,21,22,23,17,25,26,
        27,28,29,30,32,33,34,35};
    Mesh mesh;
    BYTE parent[bones]{};
    Transform joint[bones]{};    // bind pose, in mesh space

    static Transform inverse(const Transform& m)
    {
        Transform t{{m.x.x,m.y.x,m.z.x},{m.x.y,m.y.y,m.z.y},{m.x.z,m.y.z,m.z.z},{}};
        t.t=t.rotate(m.t)*-1;
        return t;
    }

    bool parse(const BYTE* data,size_t size,WORD model)
    {
        *this={};
        mesh.model=model;
        bool nodes{},geometry{},skin{};
        return walk(data,size,0,0,nodes,geometry,skin) && nodes && geometry && skin;
    }

    // Skinning matrices for this mesh from the ones sent for CJ. Keep CJ's
    // bone rotations and this skeleton's own proportions.
    bool retarget(const Transform* pose,unsigned count,const Mesh& cj,Transform* out) const
    {
        if ((count!=bones && count!=bones+5) || cj.bind.size()!=count) return false;
        Transform world[bones];
        for (unsigned i=0;i<bones;++i)
        {
            const unsigned from=count==bones ? i : clothed[i];
            world[i]=pose[from].compose(inverse(cj.bind[from]));
            if (i)
            {
                const auto local=inverse(joint[parent[i]]).compose(joint[i]);
                // Chest and belly bones have no animation of their own.
                if (ids[i]==201 || ids[i]==301 || ids[i]==302) world[i]=world[parent[i]].compose(local);
                else world[i].t=world[parent[i]].point(local.t);
            }
            out[i]=world[i].compose(mesh.bind[i]);
            if (!out[i].valid()) return false;
        }
        return true;
    }

private:
    template<class T>
    static bool take(const BYTE*& p,size_t& left,T* out,size_t count)
    {
        if (left/sizeof(T)<count) return false;
        memcpy(out,p,count*sizeof(T));
        p+=count*sizeof(T);
        left-=count*sizeof(T);
        return true;
    }
    static bool skip(const BYTE*& p,size_t& left,size_t count)
    {
        if (left<count) return false;
        p+=count;
        left-=count;
        return true;
    }
    // RenderWare chunks: type, size, version, then the payload.
    bool walk(const BYTE* p,size_t left,DWORD owner,int depth,bool& nodes,bool& geometry,bool& skin)
    {
        while (left>=12)
        {
            DWORD head[3];
            take(p,left,head,3);
            if (!head[0]) return true;    // sector padding
            if (head[1]>left) return false;
            const BYTE* body=p;
            size_t size=head[1];
            bool ok=true;
            switch (head[0])
            {
            case 0x03: case 0x0E: case 0x0F: case 0x10: case 0x1A:
                ok=depth<8 && walk(body,size,head[0],depth+1,nodes,geometry,skin);
                break;
            case 0x01: if (owner==0x0F && !geometry) ok=geometry=readGeometry(body,size); break;
            case 0x116: if (geometry && !skin) ok=skin=readSkin(body,size); break;
            case 0x11E: if (!nodes) ok=readNodes(body,size,nodes); break;
            default: break;
            }
            if (!ok) return false;
            skip(p,left,head[1]);
        }
        return true;
    }
    bool readNodes(const BYTE* p,size_t left,bool& found)
    {
        DWORD head[3];
        if (!take(p,left,head,3)) return false;
        if (!head[2]) return true;    // a plain bone, not the hierarchy
        struct Node { DWORD id,index,flags; } list[bones];
        if (head[2]!=bones || !skip(p,left,8) || !take(p,left,list,bones)) return false;
        BYTE stack[bones]{},current=0;
        int top=0;
        for (unsigned i=0;i<bones;++i)
        {
            if (list[i].id!=ids[i]) return false;
            parent[i]=current;
            if (list[i].flags&2) { if (top==int(bones)) return false; stack[top++]=current; }
            current=BYTE(i);
            if (list[i].flags&1) current=top ? stack[--top] : 0;
        }
        return found=true;
    }
    bool readGeometry(const BYTE* p,size_t left)
    {
        DWORD head[4];
        if (!take(p,left,head,4)) return false;
        const DWORD flags=head[0],faces=head[1],vertices=head[2];
        if ((flags&0x01000000) || !vertices || vertices>16384 || !faces || faces>24576 || !head[3]) return false;
        const DWORD sets=(flags>>16)&255 ? (flags>>16)&255 : (flags&0x80) ? 2 : (flags&4) ? 1 : 0;
        struct Triangle { WORD b,a,material,c; };
        std::vector<Triangle> list(faces);
        DWORD morph[6];    // bounding sphere, has positions, has normals
        mesh.vertices.resize(vertices);
        if (((flags&8) && !skip(p,left,4*size_t(vertices))) || !skip(p,left,8*size_t(sets)*vertices) ||
            !take(p,left,list.data(),faces) || !take(p,left,morph,6) || !morph[4] ||
            !take(p,left,mesh.vertices.data(),vertices)) return false;
        for (const auto& v:mesh.vertices) if (!bounded(v,100)) return false;
        mesh.faces.reserve(faces);
        for (const auto& f:list)
        {
            if (f.a>=vertices || f.b>=vertices || f.c>=vertices) return false;
            mesh.faces.push_back({f.a,f.b,f.c,f.material});
        }
        return true;
    }
    bool readSkin(const BYTE* p,size_t left)
    {
        BYTE head[4];
        const size_t n=mesh.vertices.size();
        std::vector<std::array<BYTE,4>> indices(n);
        std::vector<std::array<float,4>> weights(n);
        RwTransform bind[bones];
        if (!take(p,left,head,4) || head[0]!=bones || !skip(p,left,head[1]) ||
            !take(p,left,indices.data(),n) || !take(p,left,weights.data(),n) || !take(p,left,bind,bones)) return false;
        mesh.influences.resize(n);
        for (size_t v=0;v<n;++v)
            for (int j=0;j<4;++j)
            {
                const float w=weights[v][j];
                if (w==0) continue;
                if (!(w>0 && w<=1.01f) || indices[v][j]>=bones) return false;
                mesh.influences[v].weight[j]=w;
                mesh.influences[v].bone[j]=indices[v][j];
            }
        for (unsigned i=0;i<bones;++i)
        {
            mesh.bind.push_back(bind[i].unpack());
            if (!mesh.bind[i].valid()) return false;
            joint[i]=inverse(mesh.bind[i]);
        }
        return true;
    }
};

// Loads each character once. A missing or unusual model falls back to CJ.
class CharacterStore
{
    struct Entry { DWORD offset,size; };
    std::wstring path;
    bool scanned{};
    std::map<std::string,Entry> files;
    std::unique_ptr<CharacterModel> models[characterCount];
    bool tried[characterCount]{};

    struct File
    {
        HANDLE handle;
        explicit File(const wchar_t* name) : handle(CreateFileW(name,GENERIC_READ,
            FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)) {}
        ~File() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
        File(const File&)=delete;
        File& operator=(const File&)=delete;
        bool read(uint64_t offset,void* out,DWORD size) const
        {
            LARGE_INTEGER at{};
            at.QuadPart=LONGLONG(offset);
            DWORD bytes{};
            return handle!=INVALID_HANDLE_VALUE && SetFilePointerEx(handle,at,nullptr,FILE_BEGIN) &&
                ReadFile(handle,out,size,&bytes,nullptr) && bytes==size;
        }
    };
    static std::wstring gameArchive()
    {
        wchar_t exe[MAX_PATH]{};
        const auto n=GetModuleFileNameW(nullptr,exe,MAX_PATH);
        const auto slash=n && n<MAX_PATH ? wcsrchr(exe,L'\\') : nullptr;
        return slash ? std::wstring(exe,slash+1)+L"models\\gta3.img" : L"";
    }
    void scan(const File& file)
    {
        scanned=true;
        struct { char magic[4]; DWORD count; } head{};
        struct Item { DWORD offset; WORD size,archived; char name[24]; };
        static_assert(sizeof(Item)==32);
        if (!file.read(0,&head,sizeof(head)) || memcmp(head.magic,"VER2",4) || !head.count || head.count>200000) return;
        std::vector<Item> list(head.count);
        if (!file.read(8,list.data(),DWORD(list.size()*sizeof(Item)))) return;
        for (const auto& item:list)
            for (const auto& c:characters)
            {
                char name[25]{};
                if (!c.file) continue;
                sprintf_s(name,"%s.dff",c.file);
                if (!_strnicmp(item.name,name,sizeof(item.name))) files.insert({c.file,{item.offset,item.size}});
            }
    }
public:
    explicit CharacterStore(std::wstring archive={}) : path(std::move(archive)) {}
    const CharacterModel* get(int index) noexcept
    {
        if (index<1 || index>=characterCount) return nullptr;
        if (tried[index]) return models[index].get();
        tried[index]=true;
        try
        {
            if (path.empty()) path=gameArchive();
            const File file(path.c_str());
            if (!scanned) scan(file);
            const auto found=files.find(characters[index].file);
            if (found==files.end() || !found->second.size || found->second.size>2048) return nullptr;
            std::vector<BYTE> data(size_t(found->second.size)*2048);
            auto model=std::make_unique<CharacterModel>();
            if (file.read(uint64_t(found->second.offset)*2048,data.data(),DWORD(data.size())) &&
                model->parse(data.data(),data.size(),modelId(index))) models[index]=std::move(model);
        }
        catch (...) {}
        return models[index].get();
    }
    static WORD modelId(int index) { return WORD(0x8000+index); }
    // Swap a posed CJ for another character. Leaves CJ if anything is missing.
    // The cache must be one that calls beginLiveFrame.
    void dress(Models& cache,Sample& s,int index) noexcept
    {
        const Transform *a{},*b{};
        const auto* cj=s.riding ? nullptr : cache.resolve(s,a,b);
        const auto* model=cj ? get(index) : nullptr;
        if (!model) return;
        try
        {
            constexpr auto count=CharacterModel::bones;
            Transform first[count],second[count];
            const auto from=unsigned(cj->bind.size());
            const bool blended=a!=b;
            if (!model->retarget(a,from,*cj,first) || (blended && !model->retarget(b,from,*cj,second))) return;
            auto mesh=cache.findMesh(false,modelId(index),count);
            if (!mesh) mesh=cache.addPed(model->mesh);    // invalidates cj
            const auto palette=mesh ? cache.storePose(first,count) : UINT32_MAX;
            const auto next=palette!=UINT32_MAX && blended ? cache.storePose(second,count) : palette;
            if (next==UINT32_MAX) return;
            s.mesh=mesh;
            s.palette=palette;
            s.nextPalette=next;
        }
        catch (...) {}
    }
};
}
