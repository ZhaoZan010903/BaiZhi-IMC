#pragma once
#include "../../include/baizhi/version.h"
#include "bundle.hpp"
#include <shlobj.h>
#include <shellapi.h>
#include <string>

namespace paper {
constexpr UINT progress=WM_APP+41, finished=WM_APP+42;
constexpr int damaged=20, unavailable=21, cancelled=22, trialFailed=23;
inline fs::path programs() {
    PWSTR native=nullptr;
    require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles,0,nullptr,&native)));
    fs::path path(native);
    CoTaskMemFree(native);
    return path;
}
inline fs::path self() {
    wchar_t path[32768]{};
    auto n=GetModuleFileNameW(nullptr,path,std::size(path));
    require(n>0 && n<std::size(path));
    return path;
}
inline std::wstring quoted(const fs::path& file) {return L"\""+file.wstring()+L"\"";}
inline int waitFor(HANDLE process) {
    DWORD result=1;
    if(WaitForSingleObject(process,INFINITE)==WAIT_OBJECT_0) GetExitCodeProcess(process,&result);
    CloseHandle(process);
    return int(result);
}
inline int run(const fs::path& exe,std::wstring args,bool window=false) {
    auto command=quoted(exe)+L" "+args;
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,
            window ? 0 : CREATE_NO_WINDOW,nullptr,exe.parent_path().c_str(),&startup,&process));
    CloseHandle(process.hThread);
    return waitFor(process.hProcess);
}
inline int setup(const fs::path& dir,bool worker) {
    wchar_t sys[MAX_PATH]{};
    auto n=GetSystemDirectoryW(sys,MAX_PATH);
    require(n && n<MAX_PATH);
    return run(fs::path(sys)/L"WindowsPowerShell\\v1.0\\powershell.exe",
         L"-NoLogo -NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File "+
         quoted(dir/L"Setup.ps1")+L" -Action Install "+(worker ? L"-Worker" : L"-UserOnly"));
}

// The same parser drives extraction and the read-only repair check. No file
// path or command is ever taken from the packed resource.
template<class F> void visitBundle(F visit) {
    auto res=FindResourceW(nullptr,MAKEINTRESOURCEW(resourceId),RT_RCDATA);
    require(res!=nullptr);
    auto bytes=static_cast<const unsigned char*>(LockResource(LoadResource(nullptr,res)));
    size_t left=SizeofResource(nullptr,res);
    require(bytes!=nullptr);
    for(size_t i=0;i<std::size(files);++i) {
        require(left>=sizeof(Header));
        Header h{};
        memcpy(&h,bytes,sizeof(h));
        bytes+=sizeof(h); left-=sizeof(h);
        require(h.plain && h.plain<=files[i].limit && h.compressed &&
                h.compressed<=files[i].limit && h.compressed<=left);
        visit(i,h,bytes);
        bytes+=h.compressed; left-=h.compressed;
    }
    require(!left);
}

inline bool currentCopy(const fs::path& dir) try {
    wchar_t version[32]{};
    DWORD n=sizeof(version);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\BaiZhi-IMC",
        L"DisplayVersion",RRF_RT_REG_SZ,nullptr,version,&n)!=ERROR_SUCCESS ||
        std::wstring_view(version)!=BAIZHI_VERSION_W) return false;
    // A missing capability needs the elevated repair path even when all
    // installed file hashes match (e.g. an interrupted category registration).
    constexpr auto category=L"Software\\Microsoft\\CTF\\TIP\\{9DA19392-EF8A-4C09-AABB-F9A3EBCF55DA}"
        L"\\Category\\Item\\{9DA19392-EF8A-4C09-AABB-F9A3EBCF55DA}\\{49D2F9CF-1F5E-11D7-A6D3-00065B84435C}";
    for (auto view:{KEY_WOW64_32KEY,KEY_WOW64_64KEY}) {
        HKEY key{};
        if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,category,0,KEY_READ|view,&key)!=ERROR_SUCCESS) return false;
        RegCloseKey(key);
        constexpr auto server=L"Software\\Classes\\CLSID\\{9DA19392-EF8A-4C09-AABB-F9A3EBCF55DA}\\InprocServer32";
        wchar_t path[32768]{};
        DWORD bytes=sizeof(path);
        auto flag=view==KEY_WOW64_32KEY ? RRF_SUBKEY_WOW6432KEY:RRF_SUBKEY_WOW6464KEY;
        const auto expected=(view==KEY_WOW64_32KEY ? dir/L"x86":dir)/L"BaiZhi-IMC.dll";
        if(RegGetValueW(HKEY_LOCAL_MACHINE,server,nullptr,RRF_RT_REG_SZ|flag,nullptr,path,&bytes)!=ERROR_SUCCESS ||
           _wcsicmp(path,expected.c_str())) return false;
    }
    auto plain=[](const fs::path& path,bool folder=false) {
        const DWORD a=GetFileAttributesW(path.c_str());
        return a!=INVALID_FILE_ATTRIBUTES && !(a&FILE_ATTRIBUTE_REPARSE_POINT)
            && bool(a&FILE_ATTRIBUTE_DIRECTORY)==folder;
    };
    if(!plain(dir,true) || !plain(dir/L"x86",true) || !plain(dir/L".baizhi-imc-files")) return false;
    visitBundle([&](size_t i,const Header& h,const unsigned char*){
        const std::wstring_view name(files[i].path);
        if(name==L"BaiZhi-IMC-Try.exe") return;
        auto verify=[&](const fs::path& file) {
            require(plain(file) && fs::file_size(file)==h.plain);
            auto data=readFile(file,files[i].limit);
            require(sha256(data)==h.sha256);
        };
        verify(dir/name);
        if(name==L"baizhi.lex" || name==L"wubi.lex") verify(dir/L"x86"/name);
    });
    return true;
} catch(...) {return false;}

// The elevated process always expands its own resources into a fresh directory
// under native Program Files. It never executes files from the user's temp dir.
class Stage {
    fs::path root;
    bool created[std::size(files)]{};
    bool subdir=false;
    static void save(const fs::path& dest,Bytes& data,bool& created) {
        HANDLE file=CreateFileW(dest.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(file!=INVALID_HANDLE_VALUE);
        created=true;
        DWORD count{};
        bool ok=WriteFile(file,data.data(),DWORD(data.size()),&count,nullptr) && count==data.size();
        CloseHandle(file);
        require(ok);
    }
public:
    Stage(const Stage&)=delete;
    Stage& operator=(const Stage&)=delete;
    explicit Stage(bool machine) {
        GUID guid{};
        wchar_t id[42]{};
        require(SUCCEEDED(CoCreateGuid(&guid)) && StringFromGUID2(guid,id,42)>0);
        root=(machine ? programs() : fs::temp_directory_path())/(std::wstring(L"BaiZhi-")+id);
        require(CreateDirectoryW(root.c_str(),nullptr));
    }
    ~Stage() {
        for(size_t i=0;i<std::size(files);++i) if(created[i]) DeleteFileW((root/files[i].path).c_str());
        if(subdir) RemoveDirectoryW((root/L"x86").c_str());
        RemoveDirectoryW(root.c_str());
    }
    const fs::path& path() const { return root; }
    void unpack(bool trialOnly) {
        if(!trialOnly) {
            require(CreateDirectoryW((root/L"x86").c_str(),nullptr));
            subdir=true;
        }
        visitBundle([&](size_t i,const Header& h,const unsigned char* bytes) {
            if(!trialOnly || files[i].trial) {
                Bytes data(h.plain);
                DECOMPRESSOR_HANDLE codec{};
                require(CreateDecompressor(COMPRESS_ALGORITHM_LZMS,nullptr,&codec));
                size_t n=0;
                bool ok=Decompress(codec,const_cast<unsigned char*>(bytes),h.compressed,data.data(),data.size(),&n);
                CloseDecompressor(codec);
                require(ok && n==data.size() && sha256(data)==h.sha256);
                save(root/files[i].path,data,created[i]);
            }
        });
    }
};
inline int machine() try {
    if(!IsUserAnAdmin()) return 4;
    Stage payload(true);
    payload.unpack(false);
    return setup(payload.path(),true);
} catch(...) {return damaged;}
inline int tryIt(bool check) try {
    Stage payload(false);
    payload.unpack(!check);
    if(check && (run(payload.path()/L"BaiZhi-IMC-Dict.exe",L"--smoke") ||
                 run(payload.path()/L"BaiZhi-IMC-Settings.exe",L"--smoke"))) return trialFailed;
    return run(payload.path()/L"BaiZhi-IMC-Try.exe",check ? L"--smoke" : L"",!check)==0 ? 0 : trialFailed;
} catch(...) {return damaged;}
inline int requestMachine(HWND parent) {
    if(IsUserAnAdmin()) {
        PostMessageW(parent,progress,1,0);
        return machine();
    }
    PostMessageW(parent,progress,3,0);
    auto exe=self();
    SHELLEXECUTEINFOW op{};
    op.cbSize=sizeof(op);
    op.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
    op.hwnd=parent;
    op.lpVerb=L"runas";
    op.lpFile=exe.c_str();
    op.lpParameters=L"--install-machine";
    op.nShow=SW_HIDE;
    if(!ShellExecuteExW(&op)) return GetLastError()==ERROR_CANCELLED ? cancelled : unavailable;
    if(!op.hProcess) return unavailable;
    PostMessageW(parent,progress,1,0);
    return waitFor(op.hProcess);
}
inline int install(HWND parent) try {
    // Keep the interactive process at its original privilege level. Only
    // the machine phase asks Windows for elevation, once per installation.
    const auto dir=programs()/L"BaiZhi-IMC";
    if(!currentCopy(dir)) {
        if(int status=requestMachine(parent)) return status;
    }
    PostMessageW(parent,progress,2,0);
    return setup(dir,false);
} catch(...) {return unavailable;}
}
