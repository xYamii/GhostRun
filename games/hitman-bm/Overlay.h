#pragma once
#include "core/WindowsApi.h"
#include <d3d9.h>
#include <cstdio>
#include <initializer_list>
#include <vector>
#include "core/ui/Font.h"
#include "Model.h"
#include "Telemetry.h"

namespace ghost::bm
{
struct GhostView
{
    Camera camera;
    Pose pose,player;
    Figure ghost,self;                          // without a body: draw the simple figure
    IDirect3DTexture9* (*texture)(unsigned)=GameAssets::texture;
};

// The injection notice. It has no setting to hide it: a recording must always
// show that GhostRun was loaded.
class Overlay
{
    struct Vertex { float x,y,z,w; DWORD color; };
    static constexpr unsigned limit=90000;
    static constexpr DWORD vertexFormat=D3DFVF_XYZRHW|D3DFVF_DIFFUSE;
    Vertex vertices[limit];
    unsigned count{};
    HudFont<40> fonts[27];                      // one per size from 14 to 40

    void rect(int x,int y,int w,int h,DWORD c)
    {
        if (count+6>limit) return;
        const float l=x-.5f,t=y-.5f,r=l+w,b=t+h;
        const Vertex p{l,t,0,1,c},q{r,t,0,1,c},u{r,b,0,1,c},v{l,b,0,1,c};
        for (const auto& vertex:{p,q,u,p,u,v}) vertices[count++]=vertex;
    }

    // The ghost is built as a mask first. Limbs can then overlap without darker
    // patches, and the player's own body can be cut out of it.
    enum : BYTE { Empty,Edge,Body };
    std::vector<BYTE> mask;
    int cell{},columns{},rows{};

    // A rounded limb between two world points. Sizes are in centimetres.
    void limb(const Camera& camera,Vec from,Vec to,float size,float border,BYTE value)
    {
        Vec a=camera.view.in(from),b=camera.view.in(to);
        if (a.z<Camera::nearest && b.z<Camera::nearest) return;
        if (a.z<Camera::nearest) a=b+(a-b)*((b.z-Camera::nearest)/(b.z-a.z));
        if (b.z<Camera::nearest) b=a+(b-a)*((a.z-Camera::nearest)/(a.z-b.z));
        float ax,ay,bx,by;
        camera.project(a,ax,ay);
        camera.project(b,bx,by);
        const float reach=camera.width*4;
        for (float v:{ax,ay,bx,by}) if (!(std::abs(v)<reach)) return;
        auto radius=[&](float z) {
            const float r=camera.pixels(size/2,z);
            return ((r<1 ? 1 : r>camera.height/4 ? camera.height/4 : r)+border)/cell;
        };
        ax/=cell; ay/=cell; bx/=cell; by/=cell;
        const float ra=radius(a.z),rb=radius(b.z),r=ra>rb ? ra : rb;
        const float dx=bx-ax,dy=by-ay,d=dx*dx+dy*dy;
        auto clip=[](float v,int most) { return v<0 ? 0 : v>most ? most : int(v); };
        const int left=clip((ax<bx ? ax : bx)-r,columns),right=clip((ax>bx ? ax : bx)+r+1,columns);
        const int top=clip((ay<by ? ay : by)-r,rows),bottom=clip((ay>by ? ay : by)+r+1,rows);
        const float span=std::sqrt(d);
        for (int y=top;y<bottom;++y)
        {
            // Only the stretch of this row that can touch the limb.
            const float py=y+.5f-ay;
            float low=float(left),high=float(right);
            if (std::abs(dy)>.5f)
            {
                const float middle=ax+dx*py/dy,half=r*span/std::abs(dy)+1;
                if (middle-half>low && middle-half<high) low=middle-half;
                else if (middle-half>=high) low=high;
                if (middle+half<high) high=middle+half>low ? middle+half : low;
            }
            BYTE* row=&mask[size_t(y)*columns];
            for (int x=int(low);x<int(high);++x)
            {
                if (row[x]==value) continue;
                const float px=x+.5f-ax;
                float t=d>.0001f ? (px*dx+py*dy)/d : 0;
                t=t<0 ? 0 : t>1 ? 1 : t;
                const float ex=px-dx*t,ey=py-dy*t,thick=ra+(rb-ra)*t;
                if (ex*ex+ey*ey<=thick*thick) row[x]=value;
            }
        }
    }

    void body(const Camera& camera,const Pose& pose,float scale,float border,BYTE value)
    {
        struct Limb { Joint from,to; float size; };
        static constexpr Limb limbs[]={{Pelvis,Chest,30},{Chest,Neck,24},{Neck,Head,13},
            {Chest,LArm,14},{LArm,LElbow,11},{LElbow,LHand,9},{Chest,RArm,14},{RArm,RElbow,11},{RElbow,RHand,9},
            {Pelvis,LLeg,18},{LLeg,LKnee,16},{LKnee,LAnkle,12},{LAnkle,LToe,9},
            {Pelvis,RLeg,18},{RLeg,RKnee,16},{RKnee,RAnkle,12},{RAnkle,RToe,9}};
        for (const auto& l:limbs) limb(camera,pose.joint(l.from),pose.joint(l.to),l.size*scale,border,value);
        const Vec head=pose.joint(Head),up=head-pose.joint(Neck);
        const float n=length(up);
        limb(camera,head,head+(n>.1f ? up*(10/n) : Vec{0,10,0}),20*scale,border,value);
    }

    // The player stays visible wherever the ghost is. In first person the
    // camera is inside the player's head, so there is nothing to cut out.
    static bool thirdPerson(const GhostView& view)
    {
        return length(view.player.joint(Head)-view.camera.view.position)>60;
    }
    static bool touching(const GhostView& view) { return length(view.pose.origin()-view.player.origin())<150; }

    ModelRenderer renderer;

    // Real model. False if anything is missing, so the figure can be drawn.
    bool character(IDirect3DDevice9* device,const D3DSURFACE_DESC& size,const GhostView& view)
    {
        IDirect3DSurface9* depth{};
        if (!view.ghost.body || !view.self.body || !view.pose.animated || !view.player.animated ||
            FAILED(device->CreateDepthStencilSurface(size.Width,size.Height,D3DFMT_D24S8,size.MultiSampleType,
                size.MultiSampleQuality,TRUE,&depth,nullptr))) return false;
        bool drawn=false;
        if (SUCCEEDED(device->SetDepthStencilSurface(depth)) &&
            SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0,1,0)) && SUCCEEDED(device->BeginScene()))
        {
            drawn=renderer.draw(device,view.camera,view.ghost,view.pose,
                thirdPerson(view) ? &view.self : nullptr,view.player,touching(view) ? 0x60 : 0xC8,view.texture);
            drawn=SUCCEEDED(device->EndScene()) && drawn;
        }
        device->SetTexture(0,nullptr);
        device->SetDepthStencilSurface(nullptr);
        depth->Release();
        const D3DVIEWPORT9 whole{0,0,size.Width,size.Height,0,1};
        device->SetViewport(&whole);
        return drawn;
    }

    void figure(const GhostView& view,int width,int height)
    {
        cell=height/600<1 ? 1 : height/600;
        columns=(width+cell-1)/cell;
        rows=(height+cell-1)/cell;
        mask.assign(size_t(columns)*rows,Empty);
        const float border=height/540.f+1;
        body(view.camera,view.pose,.7f,border,Edge);
        body(view.camera,view.pose,.7f,0,Body);
        if (thirdPerson(view))
            body(view.camera,view.player,1.35f,border,Empty);
        const DWORD fade=touching(view) ? 0x50000000 : 0x98000000;
        for (int y=0;y<rows;++y)
            for (int x=0;x<columns;)
            {
                const BYTE value=mask[size_t(y)*columns+x];
                const int start=x;
                while (x<columns && mask[size_t(y)*columns+x]==value) ++x;
                if (value) rect(start*cell,y*cell,(x-start)*cell,cell,fade|(value==Body ? 0x35D0E8 : 0x08262E));
            }
    }

    void submit(IDirect3DDevice9* device)
    {
        device->SetVertexShader(nullptr);
        device->SetPixelShader(nullptr);
        device->SetTexture(0,nullptr);
        device->SetFVF(vertexFormat);
        const struct { D3DRENDERSTATETYPE name; DWORD value; } states[]={
            {D3DRS_ZENABLE,FALSE},{D3DRS_ZWRITEENABLE,FALSE},{D3DRS_ALPHATESTENABLE,FALSE},
            {D3DRS_ALPHABLENDENABLE,TRUE},{D3DRS_SEPARATEALPHABLENDENABLE,FALSE},
            {D3DRS_BLENDOP,D3DBLENDOP_ADD},{D3DRS_SRCBLEND,D3DBLEND_SRCALPHA},
            {D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA},{D3DRS_CULLMODE,D3DCULL_NONE},
            {D3DRS_FILLMODE,D3DFILL_SOLID},{D3DRS_SHADEMODE,D3DSHADE_FLAT},{D3DRS_FOGENABLE,FALSE},
            {D3DRS_LIGHTING,FALSE},{D3DRS_SPECULARENABLE,FALSE},{D3DRS_STENCILENABLE,FALSE},{D3DRS_SCISSORTESTENABLE,FALSE},
            {D3DRS_CLIPPLANEENABLE,0},{D3DRS_SRGBWRITEENABLE,FALSE},{D3DRS_COLORWRITEENABLE,15}};
        for (const auto& s:states) device->SetRenderState(s.name,s.value);
        const struct { D3DTEXTURESTAGESTATETYPE name; DWORD value; } stages[]={
            {D3DTSS_COLOROP,D3DTOP_SELECTARG1},{D3DTSS_COLORARG1,D3DTA_DIFFUSE},
            {D3DTSS_ALPHAOP,D3DTOP_SELECTARG1},{D3DTSS_ALPHAARG1,D3DTA_DIFFUSE}};
        for (const auto& s:stages) device->SetTextureStageState(0,s.name,s.value);
        device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
        device->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
        device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,count/3,vertices,sizeof(Vertex));
    }

public:
    bool modelDrawn{};                          // the last ghost was the real model

    // Draws on the finished back buffer. Everything created here is released
    // before returning, so the game can reset the device at any time.
    bool draw(IDirect3DSwapChain9* chain,const char* build,const GameState& game,const FrameRate& rate,
        const char* ghostStatus,const GhostView* ghost)
    {
        IDirect3DDevice9* device{};
        IDirect3DSurface9 *back{},*target{},*depth{};
        IDirect3DStateBlock9* saved{};
        D3DSURFACE_DESC size{};
        bool drawn=false;
        if (SUCCEEDED(chain->GetDevice(&device)) &&
            SUCCEEDED(chain->GetBackBuffer(0,D3DBACKBUFFER_TYPE_MONO,&back)) &&
            SUCCEEDED(back->GetDesc(&size)) && SUCCEEDED(device->GetRenderTarget(0,&target)) &&
            SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL,&saved)))
        {
            device->GetDepthStencilSurface(&depth);
            if (SUCCEEDED(device->SetRenderTarget(0,back)))
            {
                device->SetDepthStencilSurface(nullptr);
                count=0;
                modelDrawn=ghost && character(device,size,*ghost);
                if (ghost && !modelDrawn) figure(*ghost,int(size.Width),int(size.Height));
                layout(int(size.Height),build,game,rate,ghostStatus);
                if (SUCCEEDED(device->BeginScene()))
                {
                    submit(device);
                    drawn=SUCCEEDED(device->EndScene());
                }
                device->SetRenderTarget(0,target);
                device->SetDepthStencilSurface(depth);
            }
            saved->Apply();                     // after the target, which resets the viewport
        }
        for (IUnknown* object:{static_cast<IUnknown*>(saved),static_cast<IUnknown*>(depth),
            static_cast<IUnknown*>(target),static_cast<IUnknown*>(back),static_cast<IUnknown*>(device)})
            if (object) object->Release();
        return drawn;
    }

private:
    void layout(int height,const char* build,const GameState& game,const FrameRate& rate,const char* ghostStatus)
    {
        const int size=height/60<14 ? 14 : height/60>32 ? 32 : height/60;
        auto& font=fonts[size-14];
        if (!font.init(size,FW_SEMIBOLD)) return;
        char status[96]{};
        if (game.mission>=0)
            sprintf_s(status,"%s  %02u:%02u.%u  %.0f fps",missions[game.mission].title,
                game.milliseconds/60000,game.milliseconds/1000%60,game.milliseconds/100%10,rate.value);
        else sprintf_s(status,"%.0f fps",rate.value);
        const char* lines[]={"GHOSTRUN INJECTED",build,status,ghostStatus};
        const DWORD colors[]={0xFFFFC400,0xFFE8E8E8,rate.tooFast() ? 0xFFFF6A4D : 0xFFE8E8E8,
            strncmp(ghostStatus,"REC",3) ? 0xFF35D0E8 : 0xFFFF6A4D};
        const int pad=size/2,step=size*4/3;
        int width=0;
        for (const char* line:lines) if (font.width(line)>width) width=font.width(line);
        rect(pad,pad,width+pad*2,step*4+pad,0xC0101010);
        rect(pad,pad,size/5,step*4+pad,colors[0]);
        auto box=[this](int x,int y,int w,int h,DWORD c) { rect(x,y,w,h,c); };
        for (int i=0;i<4;++i) font.draw(pad*2,pad+pad/2+step*i+step/2,lines[i],colors[i],box);
    }
};
}
