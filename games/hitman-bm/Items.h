#pragma once
#include "Model.h"
#include <map>
#include <memory>

namespace ghost::bm
{
// Finds what the player holds. The game keeps a list of objects attached to
// bones; an object is a group, and its visible children carry the meshes.
class ItemReader
{
    static constexpr DWORD invisible=0x2E00;    // helper, inactive, hidden or invisible
    struct Attached { DWORD reference,bone; Transform offset; };
    static_assert(sizeof(Attached)==56);

    const Assets& assets;
    uintptr_t objectsAt;

    uintptr_t object(DWORD reference) const
    {
        uintptr_t all{},pool{};
        DWORD shape[4]{};                       // object size, count, first object, reuse counters
        WORD reuse{};
        if (!reference || reference&0x40000000 || !pointerAt(objectsAt,all) || !pointerAt(all+0xC,pool) ||
            !readAt(pool+4,shape,sizeof(shape)) || shape[0]!=0x70 || !shape[1]) return 0;
        const DWORD index=(reference-1)%shape[1];
        return readAt(shape[3]+index*2,&reuse,2) && reuse==(reference-1)/shape[1] ? shape[2]+index*0x70 : 0;
    }
    void collect(uintptr_t at,const Transform& place,Pose& pose,int& count,int depth) const
    {
        DWORD control{},mesh{};
        uintptr_t owner{};
        if (count==maxProps || !readAt(at+geom::control,&control,4) || control&invisible ||
            !readAt(at+geom::mesh,&mesh,4) || !pointerAt(at+geom::object,owner)) return;
        if (mesh)
        {
            DWORD head[4]{},hidden{};
            uintptr_t bones{};
            if (mesh&0x80000000 || !assets.mesh(mesh,0,head,sizeof(head))) return;
            if (head[3]&1 && pointerAt(owner+hitman::attached,bones)) readAt(bones+4,&hidden,4);
            pose.props[count++]={mesh,hidden,place};
            return;
        }
        uintptr_t child{};
        if (depth>=3 || !readAt(owner+0x3C,&child,4)) return;
        for (int n=0;child && n<32;++n)
        {
            uintptr_t parent{};
            WORD next{};
            Transform local;
            if (!readAt(child+geom::parent,&parent,4) || parent!=at || !readAt(child,&local,sizeof(local)) ||
                !readAt(child+geom::next,&next,2)) return;      // not a group after all
            if (local.valid()) collect(child,place*local,pose,count,depth+1);
            child=object(next);
        }
    }
public:
    explicit ItemReader(const Assets& from,uintptr_t objects=data::objects) : assets(from),objectsAt(objects) {}

    // The pose must have been read already. Failing here only loses the items.
    void read(Pose& pose,uintptr_t gameDataAt=data::gameData) const
    {
        uintptr_t gameData{},player{},list{},animation{},bones{};
        DWORD number{},head[7]{},properties[2]{},skeleton[20]{};
        for (auto& p:pose.props) p={};
        if (!pose.animated || !pointerAt(gameDataAt,gameData) || !pointerAt(gameData+game::player,player) ||
            !pointerAt(player+hitman::attached,list) || !readAt(list+0x14,&number,4) || !number || number>12 ||
            !pointerAt(player+hitman::model,animation) || !pointerAt(animation+model::bones,bones) ||
            !assets.mesh(pose.mesh,0,head,sizeof(head)) || !(head[3]&1) ||
            !assets.mesh(head[4],0,properties,sizeof(properties)) ||
            !assets.mesh(properties[1],0,skeleton,sizeof(skeleton))) return;
        int count=0;
        for (DWORD i=0;i<number;++i)
        {
            Attached a{};
            BYTE index{};
            Transform bone,turn;                // turn has no position
            if (!readAt(list+0x18+i*sizeof(a),&a,sizeof(a)) || !a.offset.valid() || a.bone>=70 ||
                !assets.mesh(skeleton[5],a.bone,&index,1) || index>=model::boneCount || index>=skeleton[0] ||
                !readAt(bones+index*sizeof(bone),&bone,sizeof(bone)) || !bone.valid() ||
                !assets.mesh(skeleton[4],index*36u,&turn,36)) continue;
            turn.position={};
            if (!turn.valid()) continue;
            if (const uintptr_t at=object(a.reference)) collect(at,bone*turn.inverse()*a.offset,pose,count,0);
        }
    }
};

// Meshes in use, by handle.
class MeshCache
{
    struct Entry { uintptr_t address{}; Model model; int wait{}; bool ready{}; };
    std::map<DWORD,Entry> entries;
    int mission=-1;
public:
    // Call once per frame, before any figure is dressed: this frees old meshes.
    void begin(int level)
    {
        if (level!=mission || entries.size()>64) entries.clear();
        mission=level;
    }
    const Model* get(DWORD mesh,bool person)
    {
        if (!mesh) return nullptr;
        const uintptr_t at=GameAssets::address(mesh);
        const auto added=entries.try_emplace(mesh);
        Entry& e=added.first->second;
        if (added.second || at!=e.address || (!e.ready && --e.wait<0))
        {
            e.address=at;
            e.ready=e.model.load(GameAssets(),mesh,person);
            e.wait=300;                         // the level may still be loading
        }
        return e.ready ? &e.model : nullptr;
    }
    // False if the body itself cannot be drawn.
    bool dress(Figure& figure,const Pose& pose)
    {
        figure={get(pose.mesh,true)};
        for (int i=0;i<maxProps;++i) figure.props[i]=get(pose.props[i].mesh,false);
        return figure.body!=nullptr;
    }
};
}
