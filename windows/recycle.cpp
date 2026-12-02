#include "recycle.h"
#include "media.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <sherrors.h>

namespace {
RecycleStatus identity(const std::wstring& path,BY_HANDLE_FILE_INFORMATION& result){
    Handle file(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if(!file){const auto e=GetLastError();return e==ERROR_FILE_NOT_FOUND||e==ERROR_PATH_NOT_FOUND?RecycleStatus::Missing:RecycleStatus::Failed;}
    if(!GetFileInformationByHandle(file.get(),&result))return RecycleStatus::Failed;
    if(result.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE))return RecycleStatus::Unavailable;
    return RecycleStatus::Moved; // Identity read successfully; no operation has been attempted.
}
RecycleStatus validate(const RecycleSource& source){
    BY_HANDLE_FILE_INFORMATION at{};auto status=identity(source.fullPath,at);
    if(status!=RecycleStatus::Moved)return status;
    const auto& was=source.identity;
    if(at.dwVolumeSerialNumber!=was.dwVolumeSerialNumber||at.nFileIndexHigh!=was.nFileIndexHigh||at.nFileIndexLow!=was.nFileIndexLow||
       at.nFileSizeHigh!=was.nFileSizeHigh||at.nFileSizeLow!=was.nFileSizeLow||
       CompareFileTime(&at.ftCreationTime,&was.ftCreationTime)||CompareFileTime(&at.ftLastWriteTime,&was.ftLastWriteTime))return RecycleStatus::Changed;
    return RecycleStatus::Moved;
}
RecycleStatus shellResult(HRESULT hr){
    switch(hr){
        case COPYENGINE_E_RECYCLE_UNKNOWN_ERROR:case COPYENGINE_E_RECYCLE_FORCE_NUKE:case COPYENGINE_E_RECYCLE_SIZE_TOO_BIG:
        case COPYENGINE_E_RECYCLE_PATH_TOO_LONG:case COPYENGINE_E_RECYCLE_BIN_NOT_FOUND:case E_NOTIMPL:case REGDB_E_CLASSNOTREG:
            return RecycleStatus::Unavailable;
        case COPYENGINE_E_USER_CANCELLED:case COPYENGINE_E_CANCELLED:case HRESULT_FROM_WIN32(ERROR_CANCELLED):case E_ABORT:
            return RecycleStatus::Cancelled;
        case HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND):case HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND):return RecycleStatus::Missing;
        default:return RecycleStatus::Failed;
    }
}

class Guard final : public IFileOperationProgressSink {
    std::atomic<ULONG> refs{1};
    const RecycleSource& source;
public:
    explicit Guard(const RecycleSource& ref):source(ref){}
    std::optional<RecycleStatus> refused;
    bool approved=false,recycled=false;
    HRESULT itemResult=E_UNEXPECTED;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)override{
        if(!out)return E_POINTER;
        *out=nullptr;
        if(!IsEqualIID(id,IID_IUnknown)&&!IsEqualIID(id,IID_IFileOperationProgressSink))return E_NOINTERFACE;
        *out=static_cast<IFileOperationProgressSink*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release()override{auto n=--refs;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE StartOperations()override{return S_OK;}
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD,IShellItem*,LPCWSTR)override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,IShellItem*,LPCWSTR,HRESULT,IShellItem*)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR)override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR)override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD,IShellItem*,LPCWSTR)override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,IShellItem*,LPCWSTR,LPCWSTR,DWORD,HRESULT,IShellItem*)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT,UINT)override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResetTimer()override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PauseTimer()override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResumeTimer()override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags,IShellItem* item)override{
        if(!(flags&TSF_DELETE_RECYCLE_IF_POSSIBLE)){refused=RecycleStatus::Unavailable;return E_ABORT;}
        PWSTR path=nullptr;
        const HRESULT hr=item?item->GetDisplayName(SIGDN_FILESYSPATH,&path):E_INVALIDARG;
        const bool same=SUCCEEDED(hr)&&path&&samePath(path,source.fullPath);CoTaskMemFree(path);
        if(!same){refused=RecycleStatus::Changed;return E_ABORT;}
        auto check=validate(source);if(check!=RecycleStatus::Moved){refused=check;return E_ABORT;}
        approved=true;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,IShellItem*,HRESULT hr,IShellItem* receipt)override{
        itemResult=hr;recycled=approved&&SUCCEEDED(hr)&&receipt;
        return S_OK;
    }
};

#ifdef VOLNA_FIXTURE
// Wine 10 stubs IFileOperation::DeleteItem. Exercise real Shell trash for disposable
// fixtures only. The release deliberately has no legacy (potentially permanent) fallback.
RecycleStatus fixtureWineTrash(HWND owner,const RecycleSource& source){
    if(!GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version"))return RecycleStatus::Unavailable;
    auto check=validate(source);if(check!=RecycleStatus::Moved)return check;
    std::wstring doubleTerminated=source.fullPath;doubleTerminated.push_back(L'\0');
    SHFILEOPSTRUCTW op{};op.hwnd=owner;op.wFunc=FO_DELETE;op.pFrom=doubleTerminated.c_str();
    op.fFlags=FOF_ALLOWUNDO|FOF_WANTNUKEWARNING|FOF_NOCONFIRMATION|FOF_SILENT|FOF_NOERRORUI|FOF_NO_CONNECTED_ELEMENTS;
    const int result=SHFileOperationW(&op);
    if(op.fAnyOperationsAborted)return RecycleStatus::Cancelled;
    return !result&&validate(source)==RecycleStatus::Missing?RecycleStatus::Moved:RecycleStatus::Failed;
}
#endif
}

std::optional<RecycleSource> findRecycleSource(const std::wstring& path,RecycleStatus& failure){
    failure=RecycleStatus::Unavailable;
    if(!audioFile(path))return {};
    const DWORD need=GetFullPathNameW(path.c_str(),0,nullptr,nullptr);
    if(!need||need>=32768)return {};
    RecycleSource source;source.fullPath.resize(need);
    const DWORD n=GetFullPathNameW(path.c_str(),need,source.fullPath.data(),nullptr);
    if(n<4||n>=need)return {};
    source.fullPath.resize(n);
    if(source.fullPath[1]!=L':'||source.fullPath[2]!=L'\\'||source.fullPath.find_first_of(L":*?<>|\r\n",3)!=std::wstring::npos)return {};
    wchar_t volume[MAX_PATH+1]{};
    if(!GetVolumePathNameW(source.fullPath.c_str(),volume,DWORD(std::size(volume)))||GetDriveTypeW(volume)!=DRIVE_FIXED)return {};
    failure=identity(source.fullPath,source.identity);
    return failure==RecycleStatus::Moved?std::optional<RecycleSource>(std::move(source)):std::nullopt;
}

RecycleStatus recycleFile(HWND owner,const RecycleSource& source){
    struct Sta {
        HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
        ~Sta(){if(SUCCEEDED(init))CoUninitialize();}
    } sta;
    if(FAILED(sta.init))return RecycleStatus::Unavailable;
    auto check=validate(source);if(check!=RecycleStatus::Moved)return check;
    Com<IShellItem> item;
    HRESULT hr=SHCreateItemFromParsingName(source.fullPath.c_str(),nullptr,IID_IShellItem,reinterpret_cast<void**>(item.put()));
    if(FAILED(hr))return shellResult(hr);
    SFGAOF attrs=0;
    if(FAILED(item->GetAttributes(SFGAO_FILESYSTEM|SFGAO_FOLDER,&attrs))||!(attrs&SFGAO_FILESYSTEM)||(attrs&SFGAO_FOLDER))return RecycleStatus::Unavailable;
    Com<IFileOperationProgressSink> sink;
    auto* guard=new Guard(source);*sink.put()=guard;
    Com<IFileOperation> op;
    hr=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOperation,reinterpret_cast<void**>(op.put()));
    if(FAILED(hr))return shellResult(hr);
    constexpr DWORD flags=FOF_ALLOWUNDO|FOFX_RECYCLEONDELETE|FOFX_EARLYFAILURE|FOF_NOERRORUI|FOF_SILENT|
        FOF_NOCONFIRMATION|FOF_WANTNUKEWARNING|FOF_NO_CONNECTED_ELEMENTS;
    hr=op->SetOperationFlags(flags);if(FAILED(hr))return shellResult(hr);
    if(owner)op->SetOwnerWindow(owner);
    hr=op->DeleteItem(item.get(),sink.get());
#ifdef VOLNA_FIXTURE
    if(hr==E_NOTIMPL)return fixtureWineTrash(owner,source);
#endif
    if(FAILED(hr))return shellResult(hr);
    hr=op->PerformOperations();
    if(guard->refused)return *guard->refused;
    if(guard->recycled)return RecycleStatus::Moved; // Documented IShellItem receipt into the Bin.
    if(FAILED(hr))return shellResult(hr);
    BOOL aborted=FALSE;
    if(SUCCEEDED(op->GetAnyOperationsAborted(&aborted))&&aborted&&guard->itemResult==E_UNEXPECTED)return RecycleStatus::Cancelled;
    return shellResult(guard->itemResult);
}
