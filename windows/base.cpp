#include "base.h"
#include <shlobj.h>
#include <bcrypt.h>
#include <ocidl.h>
#include <algorithm>
#include <cwctype>

std::wstring trim(std::wstring_view s){size_t a=s.find_first_not_of(L" \t\r\n"),b=s.find_last_not_of(L" \t\r\n");return a==s.npos?L"":std::wstring(s.substr(a,b-a+1));}
std::wstring lower(std::wstring s){if(!s.empty())CharLowerBuffW(s.data(),DWORD(s.size()));return s;}
std::string utf8(std::wstring_view s){if(s.empty())return {};auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);if(n<=0)return {};std::string r(n,'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),r.data(),n,nullptr,nullptr);return r;}
std::wstring wide(std::string_view s){if(s.empty())return {};auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);if(n<=0)return {};std::wstring r(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),r.data(),n);return r;}
std::wstring knownFolder(const GUID& id){PWSTR p=nullptr;if(FAILED(SHGetKnownFolderPath(id,KF_FLAG_CREATE,nullptr,&p))||!p)return {};std::wstring s=p;CoTaskMemFree(p);return s;}
std::wstring musicFolder(){auto p=knownFolder(FOLDERID_Music);if(!p.empty())return p;wchar_t h[32768];DWORD n=GetEnvironmentVariableW(L"USERPROFILE",h,DWORD(std::size(h)));if(!n||n>=std::size(h))return {};p=join(h,L"Music");return makeDir(p)?p:L"";}
std::wstring join(std::wstring_view p,std::wstring_view f){auto r=std::wstring(p);if(!p.empty()&&p.back()!=L'\\'&&p.back()!=L'/')r+=L'\\';r+=f;return r;}
std::wstring leaf(std::wstring_view s){while(s.size()>3&&(s.back()==L'/'||s.back()==L'\\'))s.remove_suffix(1);auto i=s.find_last_of(L"/\\");return std::wstring(i==s.npos||i+1==s.size()?s:s.substr(i+1));}
bool samePath(std::wstring_view a,std::wstring_view b){while(a.size()>3&&(a.back()==L'/'||a.back()==L'\\'))a.remove_suffix(1);while(b.size()>3&&(b.back()==L'/'||b.back()==L'\\'))b.remove_suffix(1);if(a.empty()||b.empty())return a.empty()&&b.empty();return CompareStringOrdinal(a.data(),int(a.size()),b.data(),int(b.size()),TRUE)==CSTR_EQUAL;}
bool exists(const std::wstring& p){return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
bool makeDir(const std::wstring& p){auto a=GetFileAttributesW(p.c_str());return (a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY))||CreateDirectoryW(p.c_str(),nullptr);}
std::wstring uniqueId(){GUID g{};wchar_t id[40]{};if(FAILED(CoCreateGuid(&g))||!StringFromGUID2(g,id,40))return {};return id;}
bool writeBytes(const std::wstring& p,const void* bytes,size_t n,bool replace){Handle f(CreateFileW(p.c_str(),GENERIC_WRITE,0,nullptr,replace?CREATE_ALWAYS:CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));if(!f||n>0x7fffffffu)return false;DWORD done=0;return WriteFile(f.get(),bytes,DWORD(n),&done,nullptr)&&done==n;}
std::string digest(const wchar_t* algo,const void* bytes,size_t size){
    if(size>0x7fffffffu)return {};
    BCRYPT_ALG_HANDLE a=nullptr;if(BCryptOpenAlgorithmProvider(&a,algo,nullptr,0)<0)return {};
    DWORD n=0,got=0;std::string result;
    if(BCryptGetProperty(a,BCRYPT_HASH_LENGTH,reinterpret_cast<PUCHAR>(&n),sizeof(n),&got,0)>=0&&n<=64){
        uint8_t hash[64];
        if(BCryptHash(a,nullptr,0,const_cast<PUCHAR>(static_cast<const UCHAR*>(bytes)),ULONG(size),hash,n)>=0){
            constexpr char hex[]="0123456789abcdef";result.reserve(n*2);
            for(unsigned i=0;i<n;i++){result+=hex[hash[i]>>4];result+=hex[hash[i]&15];}
        }
    }
    BCryptCloseAlgorithmProvider(a,0);return result;
}
namespace {
Com<IWICBitmapFrameDecode> readFrame(IWICImagingFactory* f,const Bytes& b,GUID* format=nullptr){
    if(!f||b.empty()||b.size()>20u*1024*1024)return {};
    Com<IWICStream> s;Com<IWICBitmapDecoder> d;Com<IWICBitmapFrameDecode> frame;
    if(FAILED(f->CreateStream(s.put()))||FAILED(s->InitializeFromMemory(const_cast<BYTE*>(b.data()),DWORD(b.size())))||FAILED(f->CreateDecoderFromStream(s.get(),nullptr,WICDecodeMetadataCacheOnLoad,d.put()))||FAILED(d->GetFrame(0,frame.put())))return {};
    if(format)d->GetContainerFormat(format);
    return frame;
}
bool dimensions(IWICBitmapSource* o,UINT& w,UINT& h){return o&&SUCCEEDED(o->GetSize(&w,&h))&&w&&h&&w<=16000&&h<=16000&&uint64_t(w)*h<=48u*1024*1024;}
}
Com<IWICBitmapSource> decodeCover(IWICImagingFactory* f,const Bytes& b,UINT maxSide){
    auto image=readFrame(f,b);UINT w=0,h=0;if(!dimensions(image.get(),w,h))return {};
    IWICBitmapSource* src=image.get();Com<IWICBitmapScaler> scaler;UINT m=std::max(w,h);
    if(m>maxSide){if(FAILED(f->CreateBitmapScaler(scaler.put()))||FAILED(scaler->Initialize(src,std::max(1u,w*maxSide/m),std::max(1u,h*maxSide/m),WICBitmapInterpolationModeFant)))return {};src=scaler.get();}
    Com<IWICFormatConverter> cv;Com<IWICBitmap> copy;Com<IWICBitmapSource> out;
    if(FAILED(f->CreateFormatConverter(cv.put()))||FAILED(cv->Initialize(src,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))||FAILED(f->CreateBitmapFromSource(cv.get(),WICBitmapCacheOnLoad,copy.put())))return {};
    copy->QueryInterface(IID_IWICBitmapSource,reinterpret_cast<void**>(out.put()));return out;
}
Bytes jpegCover1000(const Bytes& b){
    Com<IWICImagingFactory> f;if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_IWICImagingFactory,reinterpret_cast<void**>(f.put()))))return {};
    GUID format{};auto image=readFrame(f.get(),b,&format);UINT w=0,h=0;if(!dimensions(image.get(),w,h))return {};
    if(w==1000&&h==1000&&IsEqualGUID(format,GUID_ContainerFormatJpeg))return b;
    IWICBitmapSource* src=image.get();Com<IWICBitmapClipper> crop;Com<IWICBitmapScaler> scale;
    if(w!=h){int d=int(std::min(w,h));WICRect rc{(int(w)-d)/2,(int(h)-d)/2,d,d};if(FAILED(f->CreateBitmapClipper(crop.put()))||FAILED(crop->Initialize(src,&rc)))return {};src=crop.get();}
    if(w!=1000||h!=1000){if(FAILED(f->CreateBitmapScaler(scale.put()))||FAILED(scale->Initialize(src,1000,1000,WICBitmapInterpolationModeFant)))return {};src=scale.get();}
    Com<IWICFormatConverter> cv;if(FAILED(f->CreateFormatConverter(cv.put()))||FAILED(cv->Initialize(src,GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return {};
    Com<IStream> stream;Com<IWICBitmapEncoder> encoder;Com<IWICBitmapFrameEncode> frame;Com<IPropertyBag2> options;
    if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,stream.put()))||FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,encoder.put()))||FAILED(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache))||FAILED(encoder->CreateNewFrame(frame.put(),options.put())))return {};
    if(options){PROPBAG2 key{};key.pstrName=const_cast<wchar_t*>(L"ImageQuality");VARIANT val{};val.vt=VT_R4;val.fltVal=.93f;options->Write(1,&key,&val);}
    WICPixelFormatGUID pf=GUID_WICPixelFormat24bppBGR;
    if(FAILED(frame->Initialize(options.get()))||FAILED(frame->SetSize(1000,1000))||FAILED(frame->SetPixelFormat(&pf))||FAILED(frame->WriteSource(cv.get(),nullptr))||FAILED(frame->Commit())||FAILED(encoder->Commit()))return {};
    STATSTG stat{};HGLOBAL memory=nullptr;
    if(FAILED(stream->Stat(&stat,STATFLAG_NONAME))||!stat.cbSize.QuadPart||stat.cbSize.QuadPart>20u*1024*1024||FAILED(GetHGlobalFromStream(stream.get(),&memory)))return {};
    auto p=static_cast<const uint8_t*>(GlobalLock(memory));if(!p)return {};Bytes out(p,p+size_t(stat.cbSize.QuadPart));GlobalUnlock(memory);return out;
}
