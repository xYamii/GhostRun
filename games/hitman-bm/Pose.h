#pragma once
#include "Address.h"
#include <cmath>
#include <initializer_list>

namespace ghost::bm
{
struct Vec { float x,y,z; };
inline Vec operator+(Vec a,Vec b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec operator-(Vec a,Vec b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec operator*(Vec a,float f) { return {a.x*f,a.y*f,a.z*f}; }
inline float dot(Vec a,Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline float length(Vec a) { return std::sqrt(dot(a,a)); }

// The engine stores its axes in reverse: the first row is the object's Z axis
// and the last row its X axis. Y is up and units are about a centimetre.
struct Transform
{
    Vec z,y,x,position;
    Vec turn(Vec v) const { return x*v.x+y*v.y+z*v.z; }
    Vec out(Vec v) const { return turn(v)+position; }
    Transform operator*(const Transform& child) const
    {
        return {turn(child.z),turn(child.y),turn(child.x),out(child.position)};
    }
    Transform inverse() const
    {
        return {{x.z,y.z,z.z},{x.y,y.y,z.y},{x.x,y.x,z.x},in({})};
    }
    Vec in(Vec v) const { v=v-position; return {dot(v,x),dot(v,y),dot(v,z)}; }
    bool valid() const
    {
        for (const Vec& a:{x,y,z}) if (!(std::abs(dot(a,a)-1)<.05f)) return false;
        return std::abs(dot(x,y))<.05f && std::abs(dot(y,z))<.05f && length(position)<1e6f;
    }
};
static_assert(sizeof(Transform)==48);

// Joints kept for a ghost, in SDK bone IDs.
enum Joint { Pelvis,Chest,Neck,Head,LArm,LElbow,LHand,RArm,RElbow,RHand,
    LLeg,LKnee,LAnkle,LToe,RLeg,RKnee,RAnkle,RToe,jointCount };
inline constexpr BYTE jointBones[jointCount]={0,3,4,5,15,16,17,21,22,23,6,7,8,9,10,11,12,13};

inline constexpr int poseBones=26;              // the body; fingers and face follow it

// A mesh held in a hand or carried on the body.
inline constexpr int maxProps=5;
struct Prop
{
    DWORD mesh{};                               // 0: unused
    DWORD hidden{};                             // bones not shown: upgrades that are not fitted
    Transform place{};                          // in the body's model space
};

struct Pose
{
    Transform root{};                           // model to world
    Transform bones[poseBones]{};               // in model space, by SDK bone ID
    bool animated{};                            // false: bones unreadable, standing figure instead
    DWORD mesh{};                               // handle of the worn model, 0 if unknown
    Prop props[maxProps]{};
    Vec origin() const { return root.position; }
    Vec joint(int j) const { return root.out(bones[jointBones[j]].position); }
};

inline bool pointerAt(uintptr_t at,uintptr_t& value) { return readAt(at,&value,sizeof(value)) && value; }

// Object to world, through every parent.
inline bool worldTransform(uintptr_t geometry,Transform& result)
{
    if (!readAt(geometry,&result,sizeof(result)) || !result.valid()) return false;
    for (int depth=0;depth<16;++depth)
    {
        uintptr_t parent{};
        if (!readAt(geometry+geom::parent,&parent,sizeof(parent))) return false;
        if (!parent) return true;
        Transform t;
        if (!readAt(parent,&t,sizeof(t)) || !t.valid()) return false;
        result=t*result;
        geometry=parent;
    }
    return false;
}

inline bool readBones(uintptr_t player,Pose& pose)
{
    uintptr_t animation{},toId{},toIndex{},bones{};
    BYTE index[poseBones]{};
    if (!pointerAt(player+hitman::model,animation) || !pointerAt(animation+model::indexToId,toId) ||
        !pointerAt(animation+model::idToIndex,toIndex) || !pointerAt(animation+model::bones,bones) ||
        !readAt(toIndex,index,sizeof(index))) return false;
    for (int id=0;id<poseBones;++id)
    {
        WORD back{};
        Transform& bone=pose.bones[id];
        if (index[id]>=model::boneCount || !readAt(toId+index[id]*2,&back,2) || back!=id ||
            !readAt(bones+index[id]*sizeof(bone),&bone,sizeof(bone)) || !bone.valid() ||
            length(bone.position)>400) return false;
    }
    return true;
}

// Tests pass their own copies of the two global pointers.
inline bool readPlayer(Pose& pose,uintptr_t gameDataAt=data::gameData)
{
    uintptr_t gameData{},player{},table{},geometry{};
    if (!pointerAt(gameDataAt,gameData) || !pointerAt(gameData+game::player,player) ||
        !pointerAt(player,table) || table!=data::hitmanTable ||
        !pointerAt(player+hitman::geometry,geometry) || !worldTransform(geometry,pose.root)) return false;
    pose.mesh=0;
    for (int depth=0;depth<3 && geometry && !pose.mesh;++depth)
        if (!readAt(geometry+geom::mesh,&pose.mesh,sizeof(pose.mesh)) ||
            !readAt(geometry+geom::parent,&geometry,sizeof(geometry))) break;
    pose.animated=readBones(player,pose);
    if (!pose.animated)
    {
        static constexpr Vec standing[jointCount]={{0,95,0},{0,135,0},{0,152,0},{0,162,0},
            {-20,145,0},{-24,116,0},{-24,90,4},{20,145,0},{24,116,0},{24,90,4},
            {-10,92,0},{-10,50,2},{-10,9,0},{-10,3,14},{10,92,0},{10,50,2},{10,9,0},{10,3,14}};
        for (auto& bone:pose.bones) bone={{0,0,1},{0,1,0},{1,0,0},{0,95,0}};
        for (int j=0;j<jointCount;++j) pose.bones[jointBones[j]].position=standing[j];
    }
    return true;
}

// Repeats the projection the game builds at 0x488D5A.
struct Camera
{
    Transform view{};
    float left{},top{},width{},height{};        // pixels on the back buffer
    float scaleX{},scaleY{};
    static constexpr float nearest=10;

    bool set(const Transform& t,float fieldOfView,float aspect,const float (&area)[4])
    {
        if (!t.valid() || !(fieldOfView>.05f && fieldOfView<3) || !(area[2]>1 && area[3]>1) ||
            !(aspect>.1f && aspect<10)) return false;
        view=t;
        left=area[0]; top=area[1]; width=area[2]; height=area[3];
        scaleX=1/std::tan(fieldOfView/2);
        scaleY=scaleX*width/height/aspect;
        return true;
    }
    // Takes a point in camera space with z at least `nearest`.
    void project(Vec p,float& x,float& y) const
    {
        x=left+width*(1+scaleX*p.x/p.z)/2;
        y=top+height*(1-scaleY*p.y/p.z)/2;
    }
    float pixels(float size,float z) const { return size*scaleX/z*width/2; }
};

inline bool readCamera(Camera& result,int bufferWidth,int bufferHeight,
    uintptr_t systemAt=data::system,uintptr_t gameDataAt=data::gameData)
{
    uintptr_t system{},gameData{},object{},table{},geometry{};
    int resolution[2]{},area[4]{};
    float fieldOfView{},aspect{};
    DWORD control{};
    Transform view;
    if (!pointerAt(systemAt,system) || !pointerAt(gameDataAt,gameData) ||
        !pointerAt(gameData+game::camera,object) || !pointerAt(object,table) || table!=data::cameraTable ||
        !pointerAt(object+camera::geometry,geometry) || !worldTransform(geometry,view) ||
        !readAt(object+camera::fieldOfView,&fieldOfView,4) || !readAt(object+camera::aspect,&aspect,4) ||
        !readAt(object+camera::control,&control,4) || !readAt(object+camera::area,area,sizeof(area)) ||
        !readAt(system+sys::resolution,resolution,sizeof(resolution))) return false;
    if (control&0x800000) aspect=1;
    if (control&1) return false;                // orthogonal
    if (resolution[0]<=0 || resolution[1]<=0) return false;
    const float sx=float(bufferWidth)/resolution[0],sy=float(bufferHeight)/resolution[1];
    return result.set(view,fieldOfView,aspect,
        {area[0]*sx,area[1]*sy,(area[2]-area[0])*sx,(area[3]-area[1])*sy});
}
}
