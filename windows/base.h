#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <functional>

template<class T> class Com {
    T* ptr=nullptr;
public:
    Com()=default;
    ~Com(){reset();}
    Com(const Com&)=delete;Com& operator=(const Com&)=delete;
    Com(Com&& o) noexcept:ptr(std::exchange(o.ptr,nullptr)){}
    Com& operator=(Com&& o) noexcept {if(this!=&o){reset();ptr=std::exchange(o.ptr,nullptr);}return *this;}
    void reset(){if(ptr){ptr->Release();ptr=nullptr;}}
    T* get()const{return ptr;}
    T** put(){reset();return &ptr;}
    T* operator->()const{return ptr;}
    explicit operator bool()const{return ptr!=nullptr;}
};
class Handle {
    HANDLE ptr=nullptr;
public:
    explicit Handle(HANDLE h=nullptr):ptr(h){}
    ~Handle(){reset();}
    Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;
    Handle(Handle&& o) noexcept:ptr(std::exchange(o.ptr,nullptr)){}
    Handle& operator=(Handle&& o) noexcept {if(this!=&o){reset();ptr=std::exchange(o.ptr,nullptr);}return *this;}
    void reset(HANDLE h=nullptr){if(*this)CloseHandle(ptr);ptr=h;}
    HANDLE get()const{return ptr;}
    explicit operator bool()const{return ptr&&ptr!=INVALID_HANDLE_VALUE;}
};
using Bytes=std::vector<uint8_t>;
using Progress=std::function<void(std::wstring,float)>;
std::wstring trim(std::wstring_view s);
std::wstring lower(std::wstring s);
std::string utf8(std::wstring_view s);
std::wstring wide(std::string_view s);
std::wstring knownFolder(const GUID& id);
std::wstring musicFolder();
std::wstring join(std::wstring_view p,std::wstring_view file);
std::wstring leaf(std::wstring_view p);
bool samePath(std::wstring_view one,std::wstring_view two);
bool exists(const std::wstring& p);
bool makeDir(const std::wstring& p);
std::wstring uniqueId();
bool writeBytes(const std::wstring& path,const void* data,size_t len,bool replace=true);
std::string digest(const wchar_t* algo,const void* bytes,size_t size);
Com<IWICBitmapSource> decodeCover(IWICImagingFactory* f,const Bytes& data,UINT maxSide=1024);
Bytes jpegCover1000(const Bytes& data);
