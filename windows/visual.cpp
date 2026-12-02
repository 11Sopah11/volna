#include "visual.h"
#include <cmath>
#include <array>

bool View::init(){
    if(FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,d2d.put()))||FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(dw.put()))))return false;
    CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_IWICImagingFactory,reinterpret_cast<void**>(wic.put()));return true;
}
bool View::begin(HWND win,UINT dpi,Color bg){
    if(!rt){
        RECT r{};GetClientRect(win,&r);if(r.right<=0||r.bottom<=0)return false;
        if(FAILED(d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,D2D1::PixelFormat(),float(dpi),float(dpi)),
            D2D1::HwndRenderTargetProperties(win,D2D1::SizeU(r.right,r.bottom),D2D1_PRESENT_OPTIONS_IMMEDIATELY),rt.put()))||
            FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0xffffff),solid.put()))){drop();return false;}
    }
    opacity=1.f;rt->BeginDraw();rt->SetTransform(D2D1::Matrix3x2F::Identity());rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);rt->Clear(D2D1::ColorF(bg));return true;
}
void View::resize(RECT r,UINT dpi){if(rt&&r.right>0&&r.bottom>0){if(FAILED(rt->Resize(D2D1::SizeU(r.right,r.bottom))))drop();else rt->SetDpi(float(dpi),float(dpi));}}
void View::end(){if(rt&&FAILED(rt->EndDraw()))drop();}
void View::drop(){coverBrush.reset();cover.reset();sv.reset();hue.reset();solid.reset();rt.reset();lastHue=-1;for(auto& thumb:thumbs){thumb.paint.reset();thumb.bitmap.reset();}}
void View::setArt(const Bytes& data){
    coverBrush.reset();cover.reset();image=decodeCover(wic.get(),data);
    artColor=dominantCoverColor(wic.get(),image.get());
}
void View::clearThumbs(){for(auto& thumb:thumbs){thumb.paint.reset();thumb.bitmap.reset();thumb.src.reset();}}
void View::setThumb(unsigned i,const Bytes& data){if(i>=thumbs.size())return;auto& t=thumbs[i];t.paint.reset();t.bitmap.reset();t.src=decodeCover(wic.get(),data,260);}
bool View::drawThumb(unsigned i,Rect dest,float radius){
    if(i>=thumbs.size())return false;
    auto& t=thumbs[i];if(!t.src)return false;
    if(!t.bitmap){auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);if(FAILED(rt->CreateBitmapFromWicBitmap(t.src.get(),&props,t.bitmap.put())))return false;}
    if(!t.paint&&FAILED(rt->CreateBitmapBrush(t.bitmap.get(),D2D1::BitmapBrushProperties(),t.paint.put())))return false;
    auto s=t.bitmap->GetSize();if(s.width<=0||s.height<=0)return false;
    float scale=std::max(w(dest)/s.width,h(dest)/s.height);
    t.paint->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale)*D2D1::Matrix3x2F::Translation(mx(dest)-s.width*scale*.5f,my(dest)-s.height*scale*.5f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(dest,radius,radius),t.paint.get());return true;
}
bool View::bitmap(){
    if(!image)return false;
    if(!cover){auto pr=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);if(FAILED(rt->CreateBitmapFromWicBitmap(image.get(),&pr,cover.put())))return false;}
    return coverBrush||SUCCEEDED(rt->CreateBitmapBrush(cover.get(),D2D1::BitmapBrushProperties(),coverBrush.put()));
}
void View::drawJacket(Rect dest,float radius,Color edge,Color base){
    constexpr float paperEdge=1.1f;
    const auto inner=inset(dest,paperEdge);
    const float rounding=std::max(0.f,radius-paperEdge);
    round(dest,radius,edge);round(inner,rounding,base);
    if(!bitmap())return;
    const auto s=cover->GetSize();const float scale=std::max(w(dest)/s.width,h(dest)/s.height);
    coverBrush->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale)*D2D1::Matrix3x2F::Translation(mx(dest)-s.width*scale/2,my(dest)-s.height*scale/2));
    rt->FillRoundedRectangle(D2D1::RoundedRect(inner,rounding,rounding),coverBrush.get());
}
void View::roundArt(Pt p,float r,float angle){
    if(!bitmap())return;
    auto s=cover->GetSize();float scale=2*r/std::min(s.width,s.height);
    coverBrush->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale)*D2D1::Matrix3x2F::Translation(p.x-s.width*scale*.5f,p.y-s.height*scale*.5f)*D2D1::Matrix3x2F::Rotation(angle,p));
    rt->FillEllipse(D2D1::Ellipse(p,r,r),coverBrush.get());
}
Com<ID2D1Bitmap> View::pixels(unsigned ww,unsigned hh,const uint32_t* data){Com<ID2D1Bitmap> out;auto p=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);rt->CreateBitmap(D2D1::SizeU(ww,hh),data,ww*4,p,out.put());return out;}
void View::picker(Rect sr,Rect hr,Hsv col){
    int phase=int(col.h*360+.5f)%360;
    if(!sv||phase!=lastHue){constexpr unsigned n=144;std::array<uint32_t,n*n> px;for(unsigned y=0;y<n;y++)for(unsigned x=0;x<n;x++)px[y*n+x]=0xff000000u|rgb({phase/360.f,x/float(n-1),1.f-y/float(n-1)});sv=pixels(n,n,px.data());lastHue=phase;}
    if(!hue){std::array<uint32_t,360> px;for(unsigned i=0;i<px.size();i++)px[i]=0xff000000u|rgb({i/359.f,1,1});hue=pixels(unsigned(px.size()),1,px.data());}
    if(sv)rt->DrawBitmap(sv.get(),sr);
    if(hue)rt->DrawBitmap(hue.get(),hr);
    Pt m=pt(std::clamp(sr.left+w(sr)*col.s,sr.left+1,sr.right-1),std::clamp(sr.bottom-h(sr)*col.v,sr.top+1,sr.bottom-1));ring(m,5.5f,0x141414,2.7f);ring(m,5.5f,0xffffff,1.1f);
    float x=std::clamp(hr.left+w(hr)*col.h,hr.left+2,hr.right-2);auto b=box(x-3,hr.top-2,6,h(hr)+4);border(b,2,0x121212,2.7f);border(b,2,0xffffff,1.15f);
}
ID2D1SolidColorBrush* View::brush(Color c,float a){solid->SetColor(D2D1::ColorF(c,a*opacity));return solid.get();}
void View::rect(Rect r,Color c,float a){if(w(r)>0&&h(r)>0)rt->FillRectangle(r,brush(c,a));}
void View::round(Rect r,float d,Color c,float a){if(w(r)>0&&h(r)>0)rt->FillRoundedRectangle(D2D1::RoundedRect(r,d,d),brush(c,a));}
void View::border(Rect r,float d,Color c,float t){if(w(r)>0&&h(r)>0)rt->DrawRoundedRectangle(D2D1::RoundedRect(r,d,d),brush(c),t);}
void View::line(Pt a,Pt b,Color c,float t){rt->DrawLine(a,b,brush(c),t);}
void View::circle(Pt p,float r,Color c){if(r>0)rt->FillEllipse(D2D1::Ellipse(p,r,r),brush(c));}
void View::ring(Pt p,float r,Color c,float t){if(r>0)rt->DrawEllipse(D2D1::Ellipse(p,r,r),brush(c),t);}
void View::poly(std::initializer_list<Pt> q,Color c){
    if(q.size()<3)return;
    Com<ID2D1PathGeometry> g;Com<ID2D1GeometrySink> s;
    if(FAILED(d2d->CreatePathGeometry(g.put()))||FAILED(g->Open(s.put())))return;
    s->BeginFigure(*q.begin(),D2D1_FIGURE_BEGIN_FILLED);s->AddLines(q.begin()+1,UINT(q.size()-1));s->EndFigure(D2D1_FIGURE_END_CLOSED);
    if(SUCCEEDED(s->Close()))rt->FillGeometry(g.get(),brush(c));
}
IDWriteTextFormat* View::format(int sz,Align align,int weight,bool wrap){
    int key=sz*10000+int(align)*2000+weight*2+int(wrap);auto& q=formats[key];
    if(!q){
        if(FAILED(dw->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT(weight),DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,float(sz),L"ru-RU",q.put())))return nullptr;
        q->SetTextAlignment(align==Align::Center?DWRITE_TEXT_ALIGNMENT_CENTER:align==Align::Right?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_LEADING);
        q->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);q->SetWordWrapping(wrap?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
        Com<IDWriteInlineObject> points;if(SUCCEEDED(dw->CreateEllipsisTrimmingSign(q.get(),points.put()))){DWRITE_TRIMMING opt{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};q->SetTrimming(&opt,points.get());}
    }
    return q.get();
}
float View::textHeight(std::wstring_view s,float width,int size,int weight){
    Com<IDWriteTextLayout> layout;auto* f=format(size,Align::Left,weight,true);
    DWRITE_TEXT_METRICS metrics{};
    return f&&SUCCEEDED(dw->CreateTextLayout(s.data(),UINT(s.size()),f,width,32768.f,layout.put()))&&
        SUCCEEDED(layout->GetMetrics(&metrics))?metrics.height:float(size)*1.35f;
}
void View::text(std::wstring_view text,Rect r,int sz,Color c,Align a,int weight,bool wrap){if(text.empty()||w(r)<1||h(r)<1)return;auto f=format(sz,a,weight,wrap);if(f)rt->DrawText(text.data(),UINT(text.size()),f,r,brush(c),D2D1_DRAW_TEXT_OPTIONS_CLIP);}
void View::clip(Rect r){rt->PushAxisAlignedClip(r,D2D1_ANTIALIAS_MODE_ALIASED);}void View::unclip(){rt->PopAxisAlignedClip();}
void View::icon(Icon id,Pt p,float size,Color c){
    float u=size/16.f;
    auto P=[&](float x,float y){return pt(p.x+u*x,p.y+u*y);};
    auto L=[&](float a,float b,float d,float e){line(P(a,b),P(d,e),c,std::max(1.f,1.35f*u));};
    auto B=[&](float x,float y,float a,float b){return box(p.x+u*x,p.y+u*y,u*a,u*b);};
    auto D=[&](float x,float y,float r){circle(P(x,y),r*u,c);};
    switch(id){
        case Icon::None:break;
        case Icon::Wave:for(int i=-2;i<=2;i++){float a=i==0?6.5f:std::abs(i)==1?4.5f:2.45f;round(B(i*3.3f-.8f,-a,1.6f,2*a),.7f*u,c);}break;
        case Icon::Dir:L(-7,-3,-7,5);L(-7,5,7,5);L(7,5,7,-3);L(7,-3,-1,-3);L(-1,-3,-2.5f,-5);L(-2.5f,-5,-7,-5);L(-7,-5,-7,-3);break;
        case Icon::Download:L(0,-6,0,2);L(-3.5f,-1,0,2.5f);L(0,2.5f,3.5f,-1);L(-6,3,-6,6);L(-6,6,6,6);L(6,6,6,3);break;
        case Icon::Settings:for(int i=0;i<3;i++){float y=i*4.5f-4.5f,x=i==1?2.3f:-2.3f;L(-7,y,x-1.7f,y);L(x+1.7f,y,7,y);ring(P(x,y),1.55f*u,c,1.05f*u);}break;
        case Icon::Close:L(-4,-4,4,4);L(-4,4,4,-4);break;
        case Icon::Back:L(2.75f,-4.6f,-2.2f,0);L(-2.2f,0,2.75f,4.6f);break;
        case Icon::List:for(int i=0;i<3;i++){float y=-4.5f+i*4.5f;D(-5.8f,y,1);L(-2.5f,y,6,y);}break;
        case Icon::Out:L(1,-6,6,-6);L(6,-6,6,-1);L(6,-6,-.5f,.5f);L(-1,-4.5f,-6,-4.5f);L(-6,-4.5f,-6,6);L(-6,6,4.5f,6);L(4.5f,6,4.5f,1);break;
        case Icon::Eye:case Icon::Hide:L(-7,0,-4,-3.5f);L(-4,-3.5f,0,-4.7f);L(0,-4.7f,4,-3.5f);L(4,-3.5f,7,0);L(7,0,4,3.5f);L(4,3.5f,0,4.7f);L(0,4.7f,-4,3.5f);L(-4,3.5f,-7,0);D(0,0,1.7f);if(id==Icon::Hide)L(-6,6,6,-6);break;
        case Icon::Play:poly({P(-4.6f,-6.55f),P(6.6f,0),P(-4.6f,6.55f)},c);break;
        case Icon::Pause:round(B(-5,-6,3.6f,12),.65f*u,c);round(B(1.4f,-6,3.6f,12),.65f*u,c);break;
        case Icon::Prev:poly({P(5,-5.7f),P(-3.6f,0),P(5,5.7f)},c);round(B(-5.8f,-5.9f,1.65f,11.8f),.3f*u,c);break;
        case Icon::Next:poly({P(-5,-5.7f),P(3.6f,0),P(-5,5.7f)},c);round(B(4.1f,-5.9f,1.65f,11.8f),.3f*u,c);break;
        case Icon::Shuffle:L(-6,-4.5f,-3,-4.5f);L(-3,-4.5f,3,4.5f);L(3,4.5f,6,4.5f);L(-6,4.5f,-3,4.5f);L(-3,4.5f,3,-4.5f);L(3,-4.5f,6,-4.5f);L(4.2f,-6.3f,6,-4.5f);L(4.2f,6.3f,6,4.5f);break;
        case Icon::Repeat:L(-6,0,-6,-3.2f);L(-6,-3.2f,5.5f,-3.2f);L(3.1f,-5.6f,5.5f,-3.2f);L(5.5f,-3.2f,3.1f,-.9f);L(6,0,6,3.2f);L(6,3.2f,-5.5f,3.2f);L(-3.1f,5.6f,-5.5f,3.2f);L(-5.5f,3.2f,-3.1f,.9f);break;
        case Icon::Volume:case Icon::Mute:poly({P(-6,-2.4f),P(-3,-2.4f),P(.2f,-5.7f),P(.2f,5.7f),P(-3,2.4f),P(-6,2.4f)},c);if(id==Icon::Mute){L(3,-2.7f,7,2.7f);L(7,-2.7f,3,2.7f);}else{L(2.6f,-3.2f,3.8f,-1.8f);L(3.8f,-1.8f,3.8f,1.8f);L(3.8f,1.8f,2.6f,3.2f);L(5,-4.9f,6.5f,-2.4f);L(6.5f,-2.4f,6.5f,2.4f);L(6.5f,2.4f,5,4.9f);}break;
        case Icon::Note:D(-2.5f,3.2f,2.45f);L(-.55f,2.4f,-.55f,-5.2f);L(-.55f,-5.2f,5.6f,-3.1f);L(5.6f,-3.1f,5.6f,-1.2f);break;
        case Icon::Refresh:{Pt last=P(5,0);for(int i=1;i<=22;i++){float a=i*1.7f*Pi/22;auto end=P(5*std::cos(a),5*std::sin(a));line(last,end,c,1.25f*u);last=end;}L(2.9f,-4,2.4f,-.3f);L(2.9f,-4,-1.2f,-5.7f);break;}
        case Icon::Zoom:case Icon::Restore:for(int i:{-1,1})for(int j:{-1,1}){float a=id==Icon::Zoom?6:2.8f,b=id==Icon::Zoom?2.4f:6.2f;L(i*a,j*a,i*b,j*a);L(i*a,j*a,i*a,j*b);}break;
        case Icon::Yes:L(-5,0,-1.5f,3.5f);L(-1.5f,3.5f,5.5f,-4);break;
        case Icon::Search:ring(P(-1.4f,-1.4f),3.75f*u,c,1.35f*u);L(1.25f,1.25f,5.8f,5.8f);break;
        case Icon::Palette:border(B(-6.5f,-6,13,12),3*u,c,1.25f*u);D(-3,0,1);D(0,-2,1);D(3,0,1);D(0,2.55f,1);break;
        case Icon::Lyrics:
            border(B(-6.3f,-6.f,12.6f,12.f),2.35f*u,c,1.12f*u);
            L(-3.4f,-2.6f,3.4f,-2.6f);L(-3.4f,.25f,3.4f,.25f);L(-3.4f,3.05f,1.35f,3.05f);break;
        case Icon::Trash:
            L(-6.2f,-4.2f,6.2f,-4.2f);L(-2.2f,-6.1f,2.2f,-6.1f);
            L(-4.8f,-2.6f,-3.9f,5.9f);L(-3.9f,5.9f,3.9f,5.9f);L(3.9f,5.9f,4.8f,-2.6f);
            L(-1.55f,-1.1f,-1.25f,3.65f);L(1.55f,-1.1f,1.25f,3.65f);break;
        case Icon::Heart:case Icon::HeartFill:{
            std::initializer_list<Pt> shape{P(0,6),P(-6,-.1f),P(-6.8f,-3.3f),P(-4.7f,-5.7f),P(-2.1f,-5.7f),P(0,-3.6f),P(2.1f,-5.7f),P(4.7f,-5.7f),P(6.8f,-3.3f),P(6,-.1f)};
            if(id==Icon::HeartFill)poly(shape,c);else{auto last=*(shape.end()-1);for(const auto point:shape){line(last,point,c,1.26f*u);last=point;}}break;
        }
        case Icon::Mini:border(B(-7,-5.5f,14,11),1.25f*u,c,1.1f*u);round(B(0,-.5f,5.3f,4.1f),.5f*u,c);break;
        case Icon::Pen:L(-5.7f,5.7f,-4.9f,1.5f);L(-4.9f,1.5f,3.9f,-6);L(3.9f,-6,6,-3.6f);L(6,-3.6f,-2,4.8f);L(-2,4.8f,-5.7f,5.7f);break;
        case Icon::Plus:L(-5,0,5,0);L(0,-5,0,5);break;
        case Icon::Up:case Icon::Down:{const float f=id==Icon::Up?1.f:-1.f;L(-4,2*f,0,-2*f);L(0,-2*f,4,2*f);break;}
        case Icon::Clock:ring(p,5.45f*u,c,1.15f*u);L(0,-3.3f,0,0);L(0,0,2.5f,1.45f);break;
        case Icon::Stack:L(-6,-5,6,-5);L(-6,-1,3,-1);L(-6,3,0,3);L(4,0,4,6);L(1.25f,3.75f,4,6.5f);L(4,6.5f,6.75f,3.75f);break;
        case Icon::Box:border(B(-6,-4.5f,12,10.5f),1.6f*u,c,1.25f*u);L(-7,-4.5f,7,-4.5f);L(-5,-6.5f,5,-6.5f);L(-2,.5f,2,.5f);break;
    }
}
