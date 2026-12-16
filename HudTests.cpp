#include "Hud.h"
#include <cassert>

// Run from build. Exercises the same rasterizer as the Direct3D HUD.
int main()
{
    using namespace ghost;
    static constexpr int w=392,h=1530;
    static DWORD pixels[h][w];
    for (auto& row:pixels)
        for (auto& p:row) p=0x9E835E;
    int offset=0,spans=0,ink=0,right=0,bottom=0;
    auto rect=[&](int x,int y,int width,int height,DWORD color) {
        if (!spans || (x==16 && y==bottom+3 && height>25)) { right=x+width; bottom=y+height; }
        if (x<16 || x+width>right || right>=w || y<15 || y+height>bottom || bottom+offset>=h)
            fprintf(stderr,"Escaped panel x=%d y=%d right=%d bottom=%d offset=%d\n",x,y,right,bottom,offset);
        assert(x>=16 && x+width<=right && right<w && y>=15 && y+height<=bottom && bottom+offset<h);
        assert(++spans<21000);
        for (int j=y;j<y+height;++j)
            for (int i=x;i<x+width;++i)
            {
                auto& p=pixels[offset+j][i];
                DWORD c=0, a=color>>24;
                for (int k=0;k<24;k+=8)
                    c|=((((color>>k)&255)*a+((p>>k)&255)*(255-a))/255)<<k;
                p=c;
            }
        if (height==1) ++ink;
    };
    static Hud hud;
    static Replay replay;
    Sample s{};
    s.health=100;
    auto panel=[&](const char* race,const char* network="P1   DEMO   2 ONLINE   F4 002-005") {
        spans=ink=0;
        hud.drawPanel(replay,47297,s,"MESH",network,race,rect);
        assert(ink>100);
        offset+=bottom;
    };
    panel("RACE  00:47.297  CTRL+F10 RESET");
    panel("F9 UNREADY    8/8 READY  F10 START","P1   HOST   8 ONLINE");
    panel("START IN 3  F9 CANCEL");
    panel(nullptr,nullptr);
    hud.details=true;
    replay.record(0,s);
    panel("RACE  00:47.297  CTRL+F10 RESET");
    offset+=5;
    spans=ink=0;
    SegmentMenu menu;
    menu.update(SegmentMenu::Menu,-1,false,{});
    hud.drawMenu(menu,rect);
    assert(ink>100);
    offset+=bottom;
    spans=ink=0;
    menu.draft={57,93,0,0};
    menu.draft.settings={181,9,1,100,51,0};
    menu.field=3;
    menu.result=saves::Result::Protected;
    hud.drawMenu(menu,rect);
    assert(ink>100);
    offset+=bottom;
    spans=ink=0;
    Board board;
    board.route=Route({2,5,0,0});
    board.add(0,{65200,1,1},false);
    board.add(1,{59910,1,0},false);
    board.add(2,{117821,2,1},false);
    board.add(3,{},true);
    board.rank();
    hud.details=false;
    replay.mode=Replay::Idle;
    hud.drawPanel(replay,47297,s,"MESH","P1   HOST   4 ONLINE   F4 002-005",
        "RACE  02:14.821  CTRL+F10 RESET",rect,&board);
    assert(ink>100);
    BITMAPFILEHEADER f{};
    BITMAPINFOHEADER b{};
    f.bfType=0x4D42;
    f.bfOffBits=sizeof(f)+sizeof(b);
    f.bfSize=f.bfOffBits+sizeof(pixels);
    b.biSize=sizeof(b);
    b.biWidth=w;
    b.biHeight=-h;
    b.biPlanes=1;
    b.biBitCount=32;
    FILE* out{};
    if (fopen_s(&out,"hud-preview.bmp","wb")) return 1;
    fwrite(&f,sizeof(f),1,out);
    fwrite(&b,sizeof(b),1,out);
    fwrite(pixels,sizeof(pixels),1,out);
    const auto rc=fclose(out);
    offset=0;
    spans=ink=0;
    for (int i=4;i<8;++i) board.add(i,{120000,3,1},false);
    hud.details=true;
    strcpy_s(board.diagnostic,"Script: INTRO2    Pass: INTRO_1");
    replay.record(0,s);
    hud.drawPanel(replay,47297,s,"MESH","P1   HOST   8 ONLINE   F4 002-005",
        "RACE  02:14.821  CTRL+F10 RESET",rect,&board);
    assert(ink>100);
    for (const auto& entry:checkpoints)
    {
        spans=ink=0;
        menu.draft={BYTE(entry.number),BYTE(entry.number),BYTE(entry.satchel),0};
        menu.result=saves::Result(entry.number%7);
        hud.drawMenu(menu,rect);
        assert(ink>100);
    }
    return rc;
}
