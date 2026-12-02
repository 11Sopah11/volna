#pragma once
#include "accent.h"
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <map>
#include <initializer_list>
using Rect=D2D1_RECT_F;
using Pt=D2D1_POINT_2F;
inline Rect box(float x,float y,float w,float h){return {x,y,x+w,y+h};}
inline Pt pt(float x,float y){return {x,y};}
inline float w(Rect r){return r.right-r.left;}inline float h(Rect r){return r.bottom-r.top;}
inline float mx(Rect r){return (r.left+r.right)*.5f;}inline float my(Rect r){return (r.top+r.bottom)*.5f;}
inline Rect inset(Rect r,float n){return {r.left+n,r.top+n,r.right-n,r.bottom-n};}
inline bool over(Rect r,Pt p){return p.x>=r.left&&p.x<r.right&&p.y>=r.top&&p.y<r.bottom;}
constexpr float Pi=3.14159265358979323846f;
enum class Icon { None,Wave,Dir,Download,Settings,Close,Back,Out,Eye,Hide,List,Play,Pause,Prev,Next,Shuffle,Repeat,Volume,Mute,Note,Refresh,Zoom,Restore,Yes,Search,Palette,Box,Clock,Stack,Trash,Lyrics,Heart,HeartFill,Mini,Pen,Plus,Up,Down };
enum class Align{Left,Center,Right};
class View {
    Com<ID2D1Factory> d2d;
    Com<IDWriteFactory> dw;
    Com<IWICImagingFactory> wic;
    Com<ID2D1HwndRenderTarget> rt;
    Com<ID2D1SolidColorBrush> solid;
    Com<IWICBitmapSource> image;
    std::optional<Hsl> artColor;
    struct Thumb{Com<IWICBitmapSource> src;Com<ID2D1Bitmap> bitmap;Com<ID2D1BitmapBrush> paint;};
    std::array<Thumb,20> thumbs;
    Com<ID2D1Bitmap> cover,sv,hue;
    Com<ID2D1BitmapBrush> coverBrush;
    std::map<int,Com<IDWriteTextFormat>> formats;
    int lastHue=-1;
    float opacity=1.f;
    ID2D1SolidColorBrush* brush(Color c,float a=1);
    IDWriteTextFormat* format(int sz,Align align,int weight,bool wrap);
    bool bitmap();
    Com<ID2D1Bitmap> pixels(unsigned w,unsigned h,const uint32_t* data);
public:
    bool init();
    bool begin(HWND win,UINT dpi,Color bg);
    void resize(RECT r,UINT dpi);
    void end();void drop();
    void setArt(const Bytes& img);
    bool hasArt()const{return bool(image);}
    std::optional<Hsl> coverColor()const{return artColor;}
    void clearThumbs();
    void setThumb(unsigned index,const Bytes& data);
    bool drawThumb(unsigned index,Rect r,float radius);
    void drawJacket(Rect dest,float round,Color edge,Color base);
    void roundArt(Pt p,float r,float angle);
    void picker(Rect svRect,Rect hueRect,Hsv c);
    float textHeight(std::wstring_view s,float width,int size,int weight);
    void fade(float value){opacity=value;}
    void text(std::wstring_view s,Rect r,int size,Color c,Align a=Align::Left,int weight=400,bool wrap=false);
    void rect(Rect r,Color c,float opacity=1);
    void round(Rect r,float d,Color c,float opacity=1);
    void line(Pt a,Pt b,Color c,float weight=1);
    void circle(Pt p,float r,Color c);
    void ring(Pt p,float r,Color c,float weight=1);
    void border(Rect r,float d,Color c,float weight=1);
    void poly(std::initializer_list<Pt> q,Color c);
    void icon(Icon id,Pt p,float size,Color c);
    void clip(Rect r);void unclip();
    template<class Draw> void atScale(Pt center,float scale,Draw body){
        if(scale==1.f){body();return;}
        D2D1::Matrix3x2F before;rt->GetTransform(&before);
        rt->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale,center)*before);
        body();rt->SetTransform(before);
    }
};
