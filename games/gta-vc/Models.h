#pragma once
#include "Replay.h"
#include <array>
#include <cstring>
#include <vector>
#include <utility>

namespace ghost
{

struct Transform
{
    Position x,y,z,t;
    Position rotate(Position v) const { return x*v.x + y*v.y + z*v.z; }
    Position point(Position v) const { return rotate(v)+t; }
    Transform compose(const Transform& other) const
    {
        return {rotate(other.x),rotate(other.y),rotate(other.z),point(other.t)};
    }
    bool valid() const
    {
        return bounded(x,5) && bounded(y,5) && bounded(z,5) && bounded(t,100);
    }
};

inline Transform inversePose(const Sample& s)
{
    auto a=s.right, b=s.forward, c=s.up;
    Transform t{{a.x,b.x,c.x},{a.y,b.y,c.y},{a.z,b.z,c.z},{}};
    t.t = t.rotate(s.position)*-1;
    return t;
}

struct RwTransform
{
    Position x; DWORD flags;
    Position y; DWORD pad1;
    Position z; DWORD pad2;
    Position t; DWORD pad3;
    Transform unpack() const { return {x,y,z,t}; }
};
static_assert(sizeof(RwTransform)==64);

struct Face { WORD a,b,c,material; };
struct Influence { float weight[4]; BYTE bone[4]; };
struct Mesh
{
    std::vector<Position> vertices;
    std::vector<Face> faces;
    std::vector<Influence> influences;
    std::vector<Transform> bind;
    WORD model{};
    bool riding{};
};

template<class T>
bool readArray(uintptr_t ptr, std::vector<T>& dst, unsigned count)
{
    if (!count || count > 32768 || ptr < 0x10000 || ptr > UINTPTR_MAX-count*sizeof(T))
        return false;
    dst.resize(count);
    SIZE_T bytes{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(ptr),
        dst.data(),count*sizeof(T),&bytes) && bytes == count*sizeof(T);
}

// All RenderWare references are used only during the current game-thread sample.
// Recorded poses refer to owned meshes and offsets into an owned bone array.
class Models
{
    static constexpr unsigned maxBones = 64;
    static constexpr unsigned chunk = 4096;
    static constexpr unsigned maxChunks = 256;
    std::vector<Mesh> meshes;
    std::vector<std::vector<Transform>> bones;
    struct Key { uintptr_t clump, geometry; WORD model; bool riding; };
    // Players, cars and loaded vehicle models seen this session.
    std::array<Key,128> keys{};

    // RpSkin registers its fields at offsets chosen when the game starts.
    static uintptr_t plugin(uintptr_t offsetAt, uintptr_t object)
    {
        int offset{};
        uintptr_t value{};
        return readAt(offsetAt,0,offset) && offset>0 && offset<4096 &&
            readAt(object,unsigned(offset),value) ? value : 0;
    }
    // Vehicles carry a second, very low detail body for the distance.
    using FrameName = const char* (*)(uintptr_t);
    static const char* gameFrameName(uintptr_t frame)
    {
        return reinterpret_cast<const char*(__cdecl*)(uintptr_t)>(vc::code::frameName)(frame);
    }
    FrameName frameName;
    bool distant(uintptr_t frame) const
    {
        const char* name=frameName(frame);
        return name && strstr(name,"_vlo");
    }

    static bool geometry(Mesh& dst, uintptr_t geo, const Transform* rigid)
    {
        unsigned nv{}, nf{};
        uintptr_t morph{}, verts{}, tris{};
        if (!readAt(geo,16,nf) || !readAt(geo,20,nv) ||
            nv > 16384-dst.vertices.size() || nf > 24576-dst.faces.size() ||
            !readAt(geo,92,morph) || !readAt(morph,20,verts) || !readAt(geo,44,tris))
            return false;
        std::vector<Position> points;
        std::vector<Face> faces;
        if (!readArray(verts,points,nv) || !readArray(tris,faces,nf))
            return false;
        const WORD base = WORD(dst.vertices.size());
        for (auto& f : faces)
        {
            if (f.a>=nv || f.b>=nv || f.c>=nv)
                return false;
            f.a+=base; f.b+=base; f.c+=base;
        }
        for (auto& p : points)
        {
            if (rigid)
                p = rigid->point(p);
            if (!bounded(p,100))
                return false;
        }
        dst.vertices.insert(dst.vertices.end(),points.begin(),points.end());
        dst.faces.insert(dst.faces.end(),faces.begin(),faces.end());
        return true;
    }

    bool skinData(Mesh& m, uintptr_t skin, unsigned count)
    {
        struct Weights { float w[4]; };
        struct Indices { BYTE i[4]; };
        std::vector<Weights> weights;
        std::vector<Indices> indices;
        std::vector<RwTransform> bind;
        const auto n = unsigned(m.vertices.size());
        uintptr_t inverse{}, boneOf{}, weightOf{};
        if (!readAt(skin,0xC,inverse) || !readAt(skin,0x14,boneOf) || !readAt(skin,0x18,weightOf) ||
            !readArray(weightOf,weights,n) || !readArray(boneOf,indices,n) ||
            !readArray(inverse,bind,count))
            return false;
        for (auto& b : bind)
        {
            if (!b.unpack().valid())
                return false;
            m.bind.push_back(b.unpack());
        }
        m.influences.resize(n);
        for (unsigned v=0; v<n; ++v)
        {
            float sum = 0;
            for (int j=0; j<4; ++j)
            {
                float w = weights[v].w[j];
                BYTE i = indices[v].i[j];
                if (w == 0)
                    continue;
                if (!(w>0 && w<=1.01f) || i>=count)
                    return false;
                m.influences[v].weight[j]=w;
                m.influences[v].bone[j]=i;
                sum+=w;
            }
            if (sum<.98f || sum>1.02f)
                return false;
        }
        return true;
    }

    bool captureBones(Sample& s, const Mesh& m, uintptr_t hierarchy)
    {
        uintptr_t matrices{};
        unsigned count{};
        if (!readAt(hierarchy,4,count) || count!=m.bind.size() ||
            !readAt(hierarchy,8,matrices) || matrices<0x10000)
            return false;
        RwTransform world[maxBones];
        SIZE_T bytes{};
        if (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(matrices),
            world,count*sizeof(RwTransform),&bytes) || bytes!=count*sizeof(RwTransform))
            return false;
        Transform pose[maxBones];
        const auto local = inversePose(s);
        for (unsigned i=0; i<count; ++i)
        {
            pose[i]=local.compose(world[i].unpack()).compose(m.bind[i]);
            if (!pose[i].valid())
                return false;
        }
        if (bones.empty() || bones.back().size()+count>chunk)
        {
            if (bones.size()==maxChunks)
                return false;
            std::vector<Transform> page;
            page.reserve(chunk);
            bones.push_back(std::move(page));
        }
        auto& page = bones.back();
        s.palette = unsigned((bones.size()-1)*chunk+page.size());
        page.insert(page.end(),pose,pose+count);
        return true;
    }

    void collect(uintptr_t entity, Sample& s)
    {
        uintptr_t clump{}, link{};
        BYTE type{};
        if (!readAt(entity,vc::clump,clump) || !readAt(clump,0,type) || type!=2 ||
            !readAt(clump,8,link))
            return;
        const auto local = inversePose(s);
        Mesh m;
        m.model=s.model;
        m.riding=s.riding;
        auto find = [&](uintptr_t geo) {
            for (unsigned i=0; i<meshes.size(); ++i)
                if (keys[i].clump==clump && keys[i].model==s.model &&
                    keys[i].riding==s.riding && keys[i].geometry==geo)
                    return i+1;
            return 0u;
        };
        if (s.riding && (s.mesh=find(0))!=0)
            return;
        uintptr_t hierarchy{}, key{};
        unsigned visited=0;
        while (link!=clump+8)
        {
            // RpAtomic::inClumpLink is 64 bytes from the start of the atomic.
            if (++visited>192 || link<0x10040)
                return;
            uintptr_t atomic=link-64, owner{}, geo{}, frame{};
            BYTE flags{};
            if (!readAt(atomic,0,type) || type!=1 || !readAt(atomic,60,owner) ||
                owner!=clump || !readAt(atomic,2,flags) || !readAt(link,0,link))
                return;
            if (!(flags & 4) || !readAt(atomic,24,geo) || !geo)
                continue;
            if (s.riding)
            {
                RwTransform world{};
                if (!readAt(atomic,4,frame) || !readAt(frame,80,world) || distant(frame))
                    continue;
                auto part = local.compose(world.unpack());
                if (part.valid())
                    geometry(m,geo,&part);
                continue;
            }
            // Tommy's skinned body. Ignore the weapon and other props.
            const auto skin=plugin(vc::data::skinGeometry,geo);
            if (!skin || !(hierarchy=plugin(vc::data::skinAtomic,atomic)))
                continue;
            key=geo;
            const auto existing=find(geo);
            if (existing)
            {
                if (captureBones(s,meshes[existing-1],hierarchy))
                    s.mesh=existing;
                return;
            }
            unsigned count{};
            if (!readAt(skin,0,count) || !count || count>maxBones || !geometry(m,geo,nullptr) ||
                !skinData(m,skin,count))
                return;
            break;
        }
        if (m.faces.empty() || meshes.size()>=keys.size() ||
            (!s.riding && !captureBones(s,m,hierarchy)))
            return;
        meshes.push_back(std::move(m));
        keys[meshes.size()-1]={clump,key,s.model,s.riding};
        s.mesh=unsigned(meshes.size());
    }

    // A frame's transform relative to its clump's root, from the modelling
    // matrices. Template clumps are never drawn, so their LTMs are not kept.
    static bool frameChain(uintptr_t frame, uintptr_t root, Transform& out)
    {
        out={{1,0,0},{0,1,0},{0,0,1},{}};
        for (int depth=0;frame && frame!=root;++depth)
        {
            RwTransform local{};
            uintptr_t parent{};
            if (depth>32 || !readAt(frame,16,local) || !readAt(frame,4,parent))
                return false;
            out=local.unpack().compose(out);
            frame=parent;
        }
        return frame==root && out.valid();
    }

    void collectTemplate(uintptr_t clump, WORD model)
    {
        uintptr_t link{}, root{};
        BYTE type{};
        if (!readAt(clump,0,type) || type!=2 || !readAt(clump,4,root) || !readAt(clump,8,link))
            return;
        Mesh m;
        m.model=model;
        m.riding=true;
        unsigned visited=0;
        while (link!=clump+8)
        {
            if (++visited>192 || link<0x10040)
                return;
            uintptr_t atomic=link-64, owner{}, geo{}, frame{};
            BYTE flags{};
            if (!readAt(atomic,0,type) || type!=1 || !readAt(atomic,60,owner) ||
                owner!=clump || !readAt(atomic,2,flags) || !readAt(link,0,link))
                return;
            // Hidden atomics (damaged parts) stay hidden, as on a live car.
            if (!(flags & 4) || !readAt(atomic,24,geo) || !geo || !readAt(atomic,4,frame))
                continue;
            Transform part{};
            if (!distant(frame) && frameChain(frame,root,part))
                geometry(m,geo,&part);
        }
        if (m.faces.empty() || meshes.size()>=keys.size())
            return;
        meshes.push_back(std::move(m));
        keys[meshes.size()-1]={clump,0,model,true};
    }

    const Transform* palette(unsigned index, size_t count) const
    {
        if (index/chunk>=bones.size())
            return nullptr;
        auto& page=bones[index/chunk];
        return index%chunk+count<=page.size() ? page.data()+index%chunk : nullptr;
    }
public:
    explicit Models(FrameName name=gameFrameName) : frameName(name) {}
    // The LAN renderer owns a separate cache. Its palettes last only one frame.
    void beginLiveFrame()
    {
        if (bones.empty()) bones.emplace_back();
        bones.front().clear();
        bones.front().reserve(chunk);
    }
    unsigned findMesh(bool riding, WORD model, unsigned boneCount) const
    {
        for (size_t i=meshes.size();i>0;--i)
        {
            const auto& m=meshes[i-1];
            if (m.riding==riding && m.model==model && m.bind.size()==boneCount)
                return unsigned(i);
        }
        return 0;
    }
    unsigned storePose(const Transform* pose, unsigned count)
    {
        auto& page=bones.front();
        const auto offset=unsigned(page.size());
        if (offset+count>chunk) return UINT32_MAX;
        page.insert(page.end(),pose,pose+count);
        return offset;
    }
    void reset()
    {
        meshes.clear();
        bones.clear();
    }
    void capture(uintptr_t entity, Sample& s) noexcept
    {
        s.mesh=0;
        try { collect(entity,s); }
        catch (...) { s.mesh=0; }
    }
    // Vehicle geometry from a loaded model's own clump, for cars that do not
    // exist in this world. Returns the mesh, or 0.
    unsigned captureModel(uintptr_t clump, WORD model) noexcept
    {
        try
        {
            if (auto found=findMesh(true,model,0)) return found;
            collectTemplate(clump,model);
            return findMesh(true,model,0);
        }
        catch (...) { return 0; }
    }
    const Mesh* resolve(const Sample& s, const Transform*& a, const Transform*& b) const
    {
        if (!s.mesh || s.mesh>meshes.size())
            return nullptr;
        auto& m=meshes[s.mesh-1];
        if (!m.riding)
        {
            a=palette(s.palette,m.bind.size());
            b=s.blend>0 ? palette(s.nextPalette,m.bind.size()) : a;
            if (!a || !b)
                return nullptr;
        }
        return &m;
    }
};

inline Position deform(const Mesh& mesh, size_t v, const Transform* palette)
{
    if (mesh.riding)
        return mesh.vertices[v];
    const auto& skin=mesh.influences[v];
    Position p{};
    for (unsigned j=0; j<4; ++j)
        if (skin.weight[j]>0)
            p=p+palette[skin.bone[j]].point(mesh.vertices[v])*skin.weight[j];
    return p;
}
}
