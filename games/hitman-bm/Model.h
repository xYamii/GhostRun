#pragma once
#include "Pose.h"
#include <d3d9.h>
#include <vector>

namespace ghost::bm
{
// Where mesh and material data comes from: the running game, or level files in
// the tests. Everything is copied and checked. Nothing in the game is changed.
struct Assets
{
    virtual ~Assets()=default;
    virtual bool mesh(DWORD handle,size_t offset,void* out,size_t size) const=0;
    virtual bool material(size_t offset,void* out,size_t size) const=0;
};

class GameAssets : public Assets
{
public:
    static uintptr_t address(DWORD handle)
    {
        if (handle&0x80000000) return handle&0x7FFFFFFF;
        uintptr_t at{};
        return handle && handle<40960 && readAt(data::meshes+handle*4,&at,sizeof(at)) ? at : 0;
    }
    bool mesh(DWORD handle,size_t offset,void* out,size_t size) const override
    {
        const uintptr_t at=address(handle);
        return at && readAt(at+offset,out,size);
    }
    bool material(size_t offset,void* out,size_t size) const override
    {
        uintptr_t dll{},materials{},buffer{};
        return pointerAt(data::render,dll) && pointerAt(dll+render::materials,materials) &&
            pointerAt(materials+4,buffer) && readAt(buffer+offset,out,size);
    }
    // The game's own texture. Only valid for the current frame.
    static IDirect3DTexture9* texture(unsigned id)
    {
        uintptr_t dll{},manager{},table{},object{},methods{},method{};
        if (!id || id>=2048 || !pointerAt(data::render,dll) || !pointerAt(dll+render::textures,manager) ||
            !pointerAt(manager,table) || table!=data::textureTable ||
            !pointerAt(manager+4+id*0x44+0x2C,object) || !pointerAt(object,methods) || !pointerAt(methods,method)) return nullptr;
        MEMORY_BASIC_INFORMATION code{};         // reserved slots hold a marker instead of an object
        if (!VirtualQuery(reinterpret_cast<void*>(method),&code,sizeof(code)) || code.Type!=MEM_IMAGE) return nullptr;
        auto* image=reinterpret_cast<IDirect3DBaseTexture9*>(object);
        return image->GetType()==D3DRTYPE_TEXTURE ? static_cast<IDirect3DTexture9*>(image) : nullptr;
    }
};

// A mesh at full detail: a person, or an item made of rigid parts.
class Model
{
public:
    struct Vertex { Vec place,normal; float weight[4]; BYTE bone[4]; float u,v; };
    struct Part
    {
        std::vector<Vertex> vertices;
        std::vector<WORD> indices;
        unsigned texture{};
        int bone=-1;                            // rigid parts only
        int cutoff=-1;                          // texture alpha up to this is a hole
        bool decal{};                           // lies flat on another part
    };
    std::vector<Part> parts;

    bool load(const Assets& assets,DWORD handle,bool person=true)
    {
        parts.clear(); rest.clear(); parent.clear();
        DWORD head[7]{},properties[2]{},skeleton[20]{};
        if (!assets.mesh(handle,0,head,sizeof(head)) || head[0]>>16!=7 || !head[5] || head[5]>512 ||
            !assets.mesh(handle,32,bounds,sizeof(bounds))) return false;
        if (!person) return objects(assets,head,false);
        if (!(head[3]&1) || !assets.mesh(head[4],0,properties,sizeof(properties)) ||
            !assets.mesh(properties[1],0,skeleton,sizeof(skeleton))) return false;
        const unsigned count=skeleton[0];
        if (count<poseBones || count>200) return false;
        rest.resize(count);
        parent.resize(count);
        if (!assets.mesh(skeleton[2],0,rest.data(),count*sizeof(Transform)) ||
            !assets.mesh(skeleton[8],0,index,sizeof(index))) return false;
        for (unsigned i=0;i<count;++i)
            if (!rest[i].valid() || !assets.mesh(skeleton[1],i*64+12,&parent[i],4) || (i && parent[i]>=i)) return false;
        for (BYTE i:index) if (i>=count) return false;
        return objects(assets,head,true);
    }

    struct Drawn { Vec place; DWORD color,glow; float u,v; };

    // Bones to world for this pose. Fingers and face keep their rest shape.
    void bend(const Pose& pose,std::vector<Transform>& skin) const
    {
        std::vector<Transform> bones(rest.size());
        std::vector<char> known(rest.size());
        for (int id=0;id<poseBones;++id) { bones[index[id]]=pose.bones[id]; known[index[id]]=1; }
        skin.resize(rest.size());
        for (size_t i=0;i<rest.size();++i)
        {
            if (!known[i]) bones[i]=i ? bones[parent[i]]*(rest[parent[i]].inverse()*rest[i]) : rest[0];
            skin[i]=pose.root*(bones[i]*rest[i].inverse());
        }
    }
    static void place(const Part& part,const std::vector<Transform>& skin,Vec light,Vec eye,float swell,DWORD alpha,
        std::vector<Drawn>& out)
    {
        out.resize(part.vertices.size());
        for (size_t i=0;i<out.size();++i)
        {
            const Vertex& v=part.vertices[i];
            Vec at{},normal{};
            for (int b=0;b<4;++b)
                if (v.weight[b]>0)
                {
                    at=at+skin[v.bone[b]].out(v.place)*v.weight[b];
                    normal=normal+skin[v.bone[b]].turn(v.normal)*v.weight[b];
                }
            const float n=length(normal);
            if (n>.01f) normal=normal*(1/n);
            const float shade=.68f+.32f*dot(normal,light);
            // A cyan glow, strongest on the outline, tells the ghost from the
            // real 47 and keeps a black suit visible in the dark.
            const Vec look=eye-at;
            const float d=length(look),rim=d>.01f ? 1-std::abs(dot(normal,look))/d : 0,glow=.10f+.75f*rim*rim*rim;
            const auto level=[](float c) { return DWORD(c>=1 ? 255 : c>0 ? c*255 : 0); };
            const auto color=[&](float value,float red) {
                return level(value*red)<<16|level(value)<<8|level(value);
            };
            out[i]={at+normal*swell,alpha<<24|color(shade,.8f),color(glow,.2f),v.u,v.v};
        }
    }

    bool person() const { return !rest.empty(); }

private:
    Vec bounds[2]{};
    std::vector<Transform> rest;
    std::vector<DWORD> parent;
    BYTE index[poseBones]{};

    bool objects(const Assets& assets,const DWORD (&head)[7],bool person)
    {
        std::vector<DWORD> handles(head[5]);
        if (!assets.mesh(head[6],0,handles.data(),handles.size()*4)) return false;
        int variant=256;
        for (int pass=0;pass<2;++pass)          // find the first variant, then load it
            for (DWORD object:handles)
            {
                BYTE info[64]{};
                if (!assets.mesh(object,0,info,sizeof(info))) return false;
                // Type 8: mesh. Kinds: 0 plain, 2 follows one bone, 3 weighted. Detail bit 1: closest.
                if (info[2]!=8 || info[3] || !(info[14]&1) || (person ? info[12]!=3 : info[12]!=0 && info[12]!=2)) continue;
                if (!pass) { if (info[15]<variant) variant=info[15]; }
                else if (info[15]==variant && !(person ? part(assets,info) : rigid(assets,info))) return false;
            }
        return !parts.empty();
    }

    bool rigid(const Assets& assets,const BYTE (&info)[64])
    {
        struct Raw { Vec place; BYTE normal[4],color[4]; float u,v; DWORD tangents[3]; };
        static_assert(sizeof(Raw)==40);
        DWORD table{},bone{},first{},shape[4]{};
        WORD material{};
        memcpy(&table,info+0x28,4);
        memcpy(&bone,info+0x3C,4);
        memcpy(&material,info+0x12,2);
        Part p;
        p.bone=info[12]==2 && bone<32 ? int(bone) : -1;
        bool seeThrough{};
        if (!look(assets,material,p,seeThrough) || seeThrough) return true;     // laser beams, glows, glass
        if (!assets.mesh(table,0,&first,4) || !assets.mesh(first,0,shape,sizeof(shape)) || shape[0]>20000) return false;
        if (!shape[0]) return true;
        std::vector<Raw> raw(shape[0]);
        if (!assets.mesh(shape[1],0,raw.data(),raw.size()*sizeof(Raw))) return false;
        for (const Raw& r:raw)
        {
            // The mesh knows its own size, so a wrong layout cannot slip through.
            const Vec low=r.place-bounds[0],high=bounds[1]-r.place;
            if (!(low.x>-1 && low.y>-1 && low.z>-1 && high.x>-1 && high.y>-1 && high.z>-1) ||
                !(std::abs(r.u)<1000 && std::abs(r.v)<1000)) return false;
            Vertex v{};
            v.place=r.place;
            v.normal=unpack(r.normal);
            v.weight[0]=1;
            v.u=r.u; v.v=r.v;
            p.vertices.push_back(v);
        }
        return triangles(assets,shape[3],p);
    }

    static Vec unpack(const BYTE (&n)[4])
    {
        const auto sign=[](BYTE b) { return b/127.5f-1; };
        return {sign(n[2]),sign(n[1]),sign(n[0])};
    }

    bool part(const Assets& assets,const BYTE (&info)[64])
    {
        DWORD table{},copies[2]{},first{},shape[4]{};
        memcpy(&table,info+0x28,4);
        memcpy(copies,info+0x38,8);
        WORD material{};
        memcpy(&material,info+0x12,2);
        Part p;
        bool seeThrough{};
        if (!look(assets,material,p,seeThrough)) return true;   // eye gloss and the like
        if (!copies[0] || copies[0]>64 || !assets.mesh(table,0,&first,4) || !assets.mesh(first,0,shape,sizeof(shape)) ||
            !shape[0] || shape[0]>20000) return false;
        // Runs of skeleton bones that this part uses, counted in floats.
        std::vector<DWORD> runs(copies[0]*2);
        std::vector<BYTE> palette;
        if (!assets.mesh(copies[1],0,runs.data(),runs.size()*4)) return false;
        for (size_t r=0;r<runs.size();r+=2)
        {
            if (runs[r]%12 || runs[r+1]%12 || runs[r]>312 || runs[r]/12+runs[r+1]/12>rest.size()) return false;
            for (DWORD b=0;b<runs[r]/12;++b) palette.push_back(BYTE(runs[r+1]/12+b));
        }
        struct Raw { Vec place; float weight[3]; BYTE bone[4],normal[4],color[4]; float u,v; DWORD tangents[2]; };
        static_assert(sizeof(Raw)==52);
        std::vector<Raw> raw(shape[0]);
        if (!assets.mesh(shape[1],0,raw.data(),raw.size()*sizeof(Raw))) return false;
        p.vertices.resize(raw.size());
        for (size_t i=0;i<raw.size();++i)
        {
            const Raw& r=raw[i];
            Vertex& v=p.vertices[i];
            v.place=r.place;
            v.normal=unpack(r.normal);
            v.u=r.u; v.v=r.v;
            for (int b=0;b<3;++b) v.weight[b]=r.weight[b];
            v.weight[3]=1-r.weight[0]-r.weight[1]-r.weight[2];
            if (!(length(v.place)<1000) || !(std::abs(v.u)<1000 && std::abs(v.v)<1000)) return false;
            for (int b=0;b<4;++b)
            {
                if (!(v.weight[b]>-.05f && v.weight[b]<1.05f) || r.bone[b]%3 || r.bone[b]/3u>=palette.size()) return false;
                v.bone[b]=palette[r.bone[b]/3];
            }
        }
        return triangles(assets,shape[3],p);
    }

    // Triangle lists, each with its length in front.
    bool triangles(const Assets& assets,DWORD handle,Part& p)
    {
        WORD lists{};
        if (!assets.mesh(handle,0,&lists,2) || !lists || lists>64) return false;
        for (size_t at=2;lists--;)
        {
            WORD count{};
            if (!assets.mesh(handle,at,&count,2) || count%3 || p.indices.size()+count>60000) return false;
            const size_t before=p.indices.size();
            p.indices.resize(before+count);
            if (count && !assets.mesh(handle,at+2,&p.indices[before],count*2u)) return false;
            at+=2+count*2u;
        }
        for (WORD i:p.indices) if (i>=p.vertices.size()) return false;
        if (!p.indices.empty()) parts.push_back(std::move(p));
        return true;
    }

    struct Property { DWORD name,data,size,type; };
    static constexpr DWORD tag(const char (&t)[5])
    {
        return DWORD(BYTE(t[0]))<<24|DWORD(BYTE(t[1]))<<16|DWORD(BYTE(t[2]))<<8|BYTE(t[3]);
    }
    // Reads the enabled "mapDiffuse" and the blending. False without a texture.
    static bool look(const Assets& assets,unsigned material,Part& part,bool& seeThrough)
    {
        DWORD instances{},instance{},name{};
        Property root{};
        bool found=false;
        if (material>=2048 || !assets.material(4,&instances,4) || !assets.material(instances+material*4,&instance,4) || !instance ||
            !assets.material(instance+28,&name,4) || !assets.material(name,&root,sizeof(root)) || root.size>64) return false;
        for (DWORD i=0;i<root.size;++i)
        {
            Property bind{};
            if (!assets.material(root.data+i*16,&bind,16) || bind.name!=tag("BIND") || bind.size>64) continue;
            for (DWORD j=0;j<bind.size;++j)
            {
                Property map{};
                if (!assets.material(bind.data+j*16,&map,16) || map.size>32) continue;
                if (map.name==tag("RSTA"))
                {
                    bool blend=false,add=false,test=false;
                    DWORD limit{};
                    for (DWORD k=0;k<map.size;++k)
                    {
                        Property p{};
                        if (!assets.material(map.data+k*16,&p,16)) return false;
                        char text[4]{};
                        if (p.name==tag("BMOD")) add=assets.material(p.data,text,4) && !memcmp(text,"ADD",4);
                        if (p.type!=2 || p.size!=1) continue;
                        if (p.name==tag("BENA")) blend=p.data!=0;
                        if (p.name==tag("ATST")) test=p.data!=0;
                        if (p.name==tag("AREF")) limit=p.data&255;
                        if (p.name==tag("ZBIA")) part.decal=p.data!=0;
                    }
                    if (test) part.cutoff=int(limit);
                    seeThrough=blend && (add || !test);
                }
                if (map.name!=tag("TEXT")) continue;
                bool named=false,enabled=false;
                DWORD id{};
                for (DWORD k=0;k<map.size;++k)
                {
                    Property p{};
                    if (!assets.material(map.data+k*16,&p,16)) return false;
                    char text[11]{};
                    if (p.name==tag("NAME")) named=assets.material(p.data,text,sizeof(text)) && !memcmp(text,"mapDiffuse",11);
                    if (p.name==tag("ENAB") && p.size==1) enabled=p.data!=0;
                    if (p.name==tag("TXID") && p.size==1) id=p.data;
                }
                if (named && enabled && id && id<2048 && !found) { part.texture=id; found=true; }
            }
        }
        return found;
    }
};

// A person with everything they carry.
struct Figure { const Model* body{}; const Model* props[maxProps]{}; };

// Draws the ghost over the finished picture with a depth buffer of its own.
// The surface lives for one frame, so the game can always reset the device.
class ModelRenderer
{
    std::vector<Transform> skin;
    struct Placed { const Model::Part* part; std::vector<Model::Drawn> vertices; };
    std::vector<Placed> placed;
    size_t used{};

    static void states(IDirect3DDevice9* device)
    {
        const struct { D3DRENDERSTATETYPE name; DWORD value; } render[]={
            {D3DRS_ZENABLE,D3DZB_TRUE},{D3DRS_ZWRITEENABLE,TRUE},{D3DRS_ZFUNC,D3DCMP_LESSEQUAL},
            {D3DRS_ALPHATESTENABLE,FALSE},{D3DRS_ALPHAFUNC,D3DCMP_GREATER},{D3DRS_ALPHABLENDENABLE,FALSE},{D3DRS_SEPARATEALPHABLENDENABLE,FALSE},
            {D3DRS_BLENDOP,D3DBLENDOP_ADD},{D3DRS_SRCBLEND,D3DBLEND_SRCALPHA},{D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA},
            {D3DRS_CULLMODE,D3DCULL_NONE},{D3DRS_FILLMODE,D3DFILL_SOLID},{D3DRS_SHADEMODE,D3DSHADE_GOURAUD},
            {D3DRS_FOGENABLE,FALSE},{D3DRS_LIGHTING,FALSE},{D3DRS_SPECULARENABLE,TRUE},{D3DRS_SCISSORTESTENABLE,FALSE},{D3DRS_CLIPPING,TRUE},
            {D3DRS_CLIPPLANEENABLE,0},{D3DRS_SRGBWRITEENABLE,FALSE},{D3DRS_COLORWRITEENABLE,0},{D3DRS_DEPTHBIAS,0},
            {D3DRS_SLOPESCALEDEPTHBIAS,0},{D3DRS_VERTEXBLEND,D3DVBF_DISABLE},{D3DRS_INDEXEDVERTEXBLENDENABLE,FALSE},
            {D3DRS_WRAP0,0},{D3DRS_TWOSIDEDSTENCILMODE,FALSE},{D3DRS_STENCILENABLE,TRUE},{D3DRS_STENCILFAIL,D3DSTENCILOP_KEEP},
            {D3DRS_STENCILZFAIL,D3DSTENCILOP_KEEP},{D3DRS_STENCILMASK,0xFF},{D3DRS_STENCILWRITEMASK,0xFF},{D3DRS_STENCILREF,1}};
        for (const auto& s:render) device->SetRenderState(s.name,s.value);
        const struct { D3DTEXTURESTAGESTATETYPE name; DWORD value; } stage[]={
            {D3DTSS_COLOROP,D3DTOP_MODULATE},{D3DTSS_COLORARG1,D3DTA_TEXTURE},{D3DTSS_COLORARG2,D3DTA_DIFFUSE},
            {D3DTSS_ALPHAOP,D3DTOP_SELECTARG1},{D3DTSS_ALPHAARG1,D3DTA_DIFFUSE},{D3DTSS_RESULTARG,D3DTA_CURRENT},
            {D3DTSS_TEXCOORDINDEX,0},{D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE}};
        for (const auto& s:stage) device->SetTextureStageState(0,s.name,s.value);
        device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
        device->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
        const struct { D3DSAMPLERSTATETYPE name; DWORD value; } sampler[]={
            {D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP},{D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP},{D3DSAMP_MINFILTER,D3DTEXF_LINEAR},
            {D3DSAMP_MAGFILTER,D3DTEXF_LINEAR},{D3DSAMP_MIPFILTER,D3DTEXF_LINEAR},{D3DSAMP_MIPMAPLODBIAS,0},
            {D3DSAMP_MAXMIPLEVEL,0},{D3DSAMP_SRGBTEXTURE,FALSE}};
        for (const auto& s:sampler) device->SetSamplerState(0,s.name,s.value);
        device->SetVertexShader(nullptr);
        device->SetPixelShader(nullptr);
        device->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_SPECULAR|D3DFVF_TEX1);
    }
    static void view(IDirect3DDevice9* device,const Camera& camera)
    {
        const Transform& v=camera.view;
        const Vec p=v.in({});
        const D3DMATRIX one{{{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}};
        const D3DMATRIX look{{{v.x.x,v.y.x,v.z.x,0, v.x.y,v.y.y,v.z.y,0, v.x.z,v.y.z,v.z.z,0, p.x,p.y,p.z,1}}};
        constexpr float from=Camera::nearest,to=100000,range=to/(to-from);
        const D3DMATRIX lens{{{camera.scaleX,0,0,0, 0,camera.scaleY,0,0, 0,0,range,1, 0,0,-from*range,0}}};
        device->SetTransform(D3DTS_WORLD,&one);
        device->SetTransform(D3DTS_VIEW,&look);
        device->SetTransform(D3DTS_PROJECTION,&lens);
        const D3DVIEWPORT9 port{DWORD(camera.left),DWORD(camera.top),DWORD(camera.width),DWORD(camera.height),0,1};
        device->SetViewport(&port);
    }
    void place(const Model::Part& part,Vec light,Vec eye,float swell,DWORD alpha)
    {
        if (used==placed.size()) placed.emplace_back();
        placed[used].part=&part;
        Model::place(part,skin,light,eye,swell,alpha,placed[used++].vertices);
    }
    void arrange(const Figure& figure,const Pose& pose,Vec light,Vec eye,float swell,DWORD alpha)
    {
        used=0;
        figure.body->bend(pose,skin);
        for (const auto& part:figure.body->parts) place(part,light,eye,swell,alpha);
        for (int i=0;i<maxProps;++i)
        {
            if (!figure.props[i] || !pose.props[i].mesh) continue;
            skin.assign(1,pose.root*pose.props[i].place);
            for (const auto& part:figure.props[i]->parts)
                if (part.bone<0 || !(pose.props[i].hidden>>part.bone&1)) place(part,light,eye,swell,alpha);
        }
    }
    enum Pass { Outline,Depth,Color };
    template<class Textures>
    bool submit(IDirect3DDevice9* device,const Textures& textures,Pass pass)
    {
        for (size_t i=0;i<used;++i)
        {
            const Model::Part& part=*placed[i].part;
            const auto& indices=part.indices;
            const auto& vertices=placed[i].vertices;
            const bool holes=pass==Depth && part.cutoff>=0;
            IDirect3DTexture9* texture=pass==Color || holes ? textures(part.texture) : nullptr;
            device->SetTexture(0,texture);
            // Without its texture a part is drawn plain instead of black.
            device->SetTextureStageState(0,D3DTSS_COLOROP,texture ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
            // Holes are left out of the depth pass, so the colour pass skips them too.
            device->SetTextureStageState(0,D3DTSS_ALPHAARG1,texture && holes ? D3DTA_TEXTURE : D3DTA_DIFFUSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE,texture && holes);
            device->SetRenderState(D3DRS_ALPHAREF,DWORD(holes ? part.cutoff : 0));
            const float bias=part.decal ? -.00002f : 0;
            device->SetRenderState(D3DRS_DEPTHBIAS,reinterpret_cast<const DWORD&>(bias));
            if (FAILED(device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(vertices.size()),UINT(indices.size()/3),
                indices.data(),D3DFMT_INDEX16,vertices.data(),sizeof(Model::Drawn)))) return false;
        }
        return true;
    }
public:
    // Called inside a scene with a cleared 24/8-bit depth surface bound.
    template<class Textures>
    bool draw(IDirect3DDevice9* device,const Camera& camera,const Figure& figure,const Pose& ghost,
        const Figure* playerFigure,const Pose& player,DWORD alpha,const Textures& textures)
    {
        states(device);
        view(device,camera);
        Vec light=camera.view.z*-.7f+Vec{0,.7f,0};
        light=light*(1/(length(light)>.01f ? length(light) : 1));
        if (playerFigure)                       // mark the player's own pixels
        {
            device->SetRenderState(D3DRS_ZENABLE,D3DZB_FALSE);
            device->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_ALWAYS);
            device->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_REPLACE);
            arrange(*playerFigure,player,light,camera.view.position,1.2f,255);
            if (!submit(device,textures,Outline)) return false;
            device->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);
        }
        device->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_NOTEQUAL);
        device->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_KEEP);
        arrange(figure,ghost,light,camera.view.position,0,alpha);
        // Depth first, then colour once for the nearest surface only.
        if (!submit(device,textures,Depth)) return false;
        device->SetRenderState(D3DRS_ZFUNC,D3DCMP_EQUAL);
        device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        device->SetRenderState(D3DRS_COLORWRITEENABLE,7);
        return submit(device,textures,Color);
    }
};
}
