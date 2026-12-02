#include "music.h"
#include "net.h"
#include "json.hpp"
#include "miniz.h"
#include <knownfolders.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <cwctype>

namespace {
struct Artifact { const wchar_t* name;const wchar_t* url;const char* sha;size_t size;bool runtime; };
#include "artifacts.inl"
using J=nlohmann::json;
constexpr wchar_t kDir[]=L"yandex-music-3.2.2-r1";
constexpr wchar_t kResolverName[]=L"resolve_track_22.py";
constexpr char kResolver[]=R"py(
import sys
import json
import logging
logging.disable(logging.CRITICAL)
from yandex_music import Client

if len(sys.argv) > 1 and sys.argv[1] == '--check':
    print('VOLNA_LIBRARY_OK')
    raise SystemExit(0)
try:
    job = json.loads(sys.stdin.buffer.read(8192))
    api = job.get('fixture') or 'https://api.music.yandex.net'
    client = Client(job['token'], base_url=api)
    track_id, album = job['id'], job.get('album', '')
    keys = ([f'{track_id}:{album}'] if album.isdecimal() else []) + [track_id]
    plans = []
    for key in keys:
        try:
            available = client.tracks_download_info(key, timeout=10)
        except Exception:
            continue
        for item in available or ():
            rate = str(item.bitrate_in_kbps)
            if (str(item.codec).lower() != 'mp3' or item.preview not in (None, False, '0', 'false')
                    or not rate.isascii() or not rate.isdecimal() or len(rate) > 4):
                continue
            rate = int(rate)
            link = item.download_info_url
            if 8 <= rate <= 640 and isinstance(link, str) and 0 < len(link) <= 12000:
                direct = item.direct and '/get-mp3/' in link
                plans.append(dict(kbps=rate, descriptor='' if direct else link, url=link if direct else ''))
        if any(p['kbps'] == 320 for p in plans):
            break
    # Choices always belong to the requested track ID; never search by title.
    plans.sort(key=lambda p: (abs(p['kbps'] - 320), -p['kbps']))
    unique = {}
    size = 2
    for p in plans:
        address = p['url'] or p['descriptor']
        if address in unique:
            continue
        packed = json.dumps(p, separators=(',', ':'))
        if size + len(packed) + 1 > 60000:
            continue
        unique[address] = packed
        size += len(packed) + 1
        if len(unique) == 8:
            break
    if unique:
        print('[' + ','.join(unique.values()) + ']')
except Exception:
    # Do not log the token, responses containing temporary links, or the user's account information.
    pass
)py";

std::wstring localRoot(){auto p=knownFolder(FOLDERID_LocalAppData);return p.empty()?L"":join(p,L"VolnaPlayer");}
std::wstring installed(){auto p=localRoot();return p.empty()?L"":join(p,kDir);}
bool ready(const std::wstring& p){return !p.empty()&&exists(join(p,L"ready"))&&exists(join(p,L"python.exe"))&&exists(join(p,L"site\\yandex_music\\__init__.py"));}
struct Zip {
    mz_zip_archive zip{};
    bool ready=false;
    explicit Zip(const Bytes& b){ready=mz_zip_reader_init_mem(&zip,b.data(),b.size(),0)!=0;}
    ~Zip(){if(ready)mz_zip_reader_end(&zip);}
};
bool extract(const Bytes& body,const std::wstring& dir,bool runtime,const std::atomic<bool>& stop) {
    Zip archive(body);if(!archive.ready)return false;
    auto& z=archive.zip;
    unsigned count=mz_zip_reader_get_num_files(&z);
    if(!count||count>4200)return false;
    size_t total=0;
    for(unsigned i=0;i<count;i++){
        if(stop)return false;
        mz_zip_archive_file_stat stat{};
        if(!mz_zip_reader_file_stat(&z,i,&stat))return false;
        std::string_view name(stat.m_filename);
        if(stat.m_is_directory)continue;
        if(name.empty()||name.size()>=238||name[0]=='/'||name.find_first_of("\\:< >?*|\"")!=name.npos||stat.m_is_encrypted)return false;
        if(runtime) {
            for(auto skip:{"pythonw.exe","python.cat","python313._pth","_sqlite3.pyd","sqlite3.dll","winsound.pyd","_wmi.pyd","_lzma.pyd","_bz2.pyd"})if(name==skip){name={};break;}
            if(name.empty())continue;
        }
        if(stat.m_uncomp_size>13u*1024*1024||(total+=size_t(stat.m_uncomp_size))>28u*1024*1024)return false;
        auto path=dir;
        auto left=name;
        while(!left.empty()){
            auto at=left.find('/');auto part=left.substr(0,at);
            if(part.empty()||part=="."||part==".."||part.back()=='.'||!std::all_of(part.begin(),part.end(),[](unsigned char c){return c>32&&c<127;}))return false;
            auto p=wide(part);
            path=join(path,p);
            if(at==left.npos)break;
            if(!makeDir(path))return false;
            left.remove_prefix(at+1);
        }
        Bytes bytes(size_t(stat.m_uncomp_size));uint8_t pad=0;
        if(!mz_zip_reader_extract_to_mem(&z,i,bytes.empty()?&pad:bytes.data(),bytes.size(),0))return false;
        if(!writeBytes(path,bytes.empty()?&pad:bytes.data(),bytes.size()))return false;
    }
    return true;
}

std::string runResolver(const std::wstring& dir,std::string_view input,bool check,const std::atomic<bool>& cancel){
    Handle childIn,parentIn,parentOut,childOut;
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE x=nullptr,y=nullptr;
    if(!CreatePipe(&x,&y,&sa,8192))return {};
    childIn.reset(x);parentIn.reset(y);
    if(!CreatePipe(&x,&y,&sa,8192))return {};
    parentOut.reset(x);childOut.reset(y);
    if(!SetHandleInformation(parentIn.get(),HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(parentOut.get(),HANDLE_FLAG_INHERIT,0))return {};
    size_t bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    auto attributes=std::make_unique<uint8_t[]>(bytes);
    auto* list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.get());
    if(!InitializeProcThreadAttributeList(list,1,0,&bytes))return {};
    HANDLE handles[]{childIn.get(),childOut.get()};
    STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.lpAttributeList=list;
    si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;si.StartupInfo.hStdInput=childIn.get();si.StartupInfo.hStdOutput=childOut.get();si.StartupInfo.hStdError=childOut.get();
    PROCESS_INFORMATION pi{};
    auto exe=join(dir,L"python.exe");
    auto command=L"\""+exe+L"\" -I -B -X utf8 \""+join(dir,kResolverName)+L"\""+(check?L" --check":L"");
    BOOL created=UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)&&
        CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,dir.c_str(),&si.StartupInfo,&pi);
    DeleteProcThreadAttributeList(list);
    if(!created)return {};
    Handle process(pi.hProcess),thread(pi.hThread);childIn.reset();childOut.reset();
    if(input.size()>7800){TerminateProcess(process.get(),1);return {};}
    DWORD n=0;
    if(!input.empty()&&(!WriteFile(parentIn.get(),input.data(),DWORD(input.size()),&n,nullptr)||n!=input.size())){TerminateProcess(process.get(),1);return {};}
    parentIn.reset();std::string stdoutText;
    const auto deadline=GetTickCount64()+(check?15000:26000);
    for(;;){
        if(cancel||GetTickCount64()>deadline){TerminateProcess(process.get(),1);return {};}
        char buf[4096];DWORD available=0,read=0;
        if(PeekNamedPipe(parentOut.get(),nullptr,0,nullptr,&available,nullptr)&&available){
            if(!ReadFile(parentOut.get(),buf,std::min(DWORD(sizeof buf),available),&read,nullptr)||stdoutText.size()+read>65536){TerminateProcess(process.get(),1);return {};}
            stdoutText.append(buf,read);continue;
        }
        if(WaitForSingleObject(process.get(),20)==WAIT_OBJECT_0){
            if(PeekNamedPipe(parentOut.get(),nullptr,0,nullptr,&available,nullptr)&&available)continue;
            return stdoutText;
        }
    }
}
}

bool musicLibraryReady(){return ready(installed());}
std::wstring installMusicLibrary(const Progress& notify,const std::atomic<bool>& stop){
    auto root=localRoot();if(root.empty()||!makeDir(root))return L"Не удалось открыть папку компонента в LocalAppData.";
    auto target=join(root,kDir);
    if(ready(target))return {};
    auto scratch=join(root,L"library-"+uniqueId()+L".part");
    if(!makeDir(scratch))return L"Нет доступа на запись в папку библиотеки.";
    struct Cleanup{std::wstring path;~Cleanup(){if(!path.empty()){std::error_code e;std::filesystem::remove_all(std::filesystem::path(path),e);}}} cleanup{scratch};
    auto site=join(scratch,L"site");if(!makeDir(site))return L"Не удалось подготовить папку библиотеки.";
    Net net(stop);
    constexpr size_t artifacts=std::size(kArtifacts);
    for(size_t i=0;i<artifacts;i++){
        const auto& f=kArtifacts[i];
        notify(std::wstring(L"Скачиваю: ")+f.name+L"…",float(i)/artifacts*.87f);
        auto r=net.get(f.url,Host::Packages,f.size);
        if(!r.ok())return explainNet(r,L"Не удалось скачать библиотеку");
        if(stop)return L"Установка отменена.";
        if(r.bytes.size()!=f.size||digest(BCRYPT_SHA256_ALGORITHM,r.bytes.data(),r.bytes.size())!=f.sha)return L"Контрольная сумма пакета не совпала. Библиотека не установлена.";
        if(!extract(r.bytes,f.runtime?scratch:site,f.runtime,stop))return stop?L"Установка отменена.":L"Не удалось распаковать проверенный пакет.";
    }
    const std::string paths="python313.zip\r\n.\r\nsite\r\n";
    if(!writeBytes(join(scratch,L"python313._pth"),paths.data(),paths.size())||!writeBytes(join(scratch,kResolverName),kResolver,sizeof(kResolver)-1))return L"Не удалось подготовить запуск библиотеки.";
    notify(L"Проверяю запуск yandex-music…",.92f);
    if(runResolver(scratch,"",true,stop).find("VOLNA_LIBRARY_OK")==std::string::npos)return stop?L"Установка отменена.":L"Библиотека скачана, но не запустилась. Встроенный загрузчик доступен.";
    if(!writeBytes(join(scratch,L"ready"),"ready",5))return L"Не удалось завершить установку библиотеки.";
    if(MoveFileExW(scratch.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)){cleanup.path.clear();return {};}
    if(ready(target))return {};
    return L"Не удалось завершить установку библиотеки. Встроенный загрузчик доступен.";
}
std::vector<StreamLink> resolveWithLibrary(const CatalogTrack& track,const std::wstring& token,const std::atomic<bool>& stop){
    auto dir=installed();if(!ready(dir))return {};
    auto script=join(dir,kResolverName);
    if(!exists(script)){
        // Reuse any compatible installed library; migrate only the by-ID resolver.
        auto temp=join(dir,L"resolver-"+uniqueId()+L".part");
        const bool written=writeBytes(temp,kResolver,sizeof(kResolver)-1,false)&&MoveFileExW(temp.c_str(),script.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if(!written){DeleteFileW(temp.c_str());return {};}
    }
    J input={{"id",utf8(track.id)},{"album",utf8(track.albumId)},{"token",utf8(token)}};
#ifdef VOLNA_FIXTURE
    input["fixture"]=utf8(MusicApi);
#endif
    auto raw=runResolver(dir,input.dump(),false,stop);if(raw.empty())return {};
    auto j=J::parse(raw,nullptr,false);if(!j.is_array())return {};
    std::vector<StreamLink> links;
    for(const auto& item:j){
        if(!item.is_object())continue;
        auto num=item.find("kbps");
        const unsigned kbps=num==item.end()||!num->is_number_integer()?0:catalog::bitrate(num->dump());
        if(!kbps)continue;
        auto field=[&](const char* k){auto it=item.find(k);return it!=item.end()&&it->is_string()?trim(wide(it->get<std::string>())):std::wstring{};};
        StreamLink out{field("descriptor"),field("url"),kbps};
        if(!allowedUrl(out.descriptor,Host::MusicMedia))out.descriptor.clear();
        if(!allowedUrl(out.url,Host::MusicMedia))out.url.clear();
        if(out)links.push_back(std::move(out));
        if(links.size()==8)break;
    }
    std::stable_sort(links.begin(),links.end(),[](const auto& a,const auto& b){return catalog::closer(a.bitrate,b.bitrate);});
    return links;
}
