#pragma once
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
            require(h.plain && h.plain<=maxBytes && h.compressed && h.compressed<=left);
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
            bytes+=h.compressed; left-=h.compressed;
        }
        require(!left);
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
    if(check && run(payload.path()/L"QingDict.exe",L"--smoke")) return trialFailed;
    return run(payload.path()/L"QingTry.exe",check ? L"--smoke" : L"",!check)==0 ? 0 : trialFailed;
} catch(...) {return damaged;}
inline int install(HWND parent) try {
    auto exe=self();
    SHELLEXECUTEINFOW op{};
    op.cbSize=sizeof(op);
    op.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    op.hwnd=parent;
    op.lpVerb=L"runas";
    op.lpFile=exe.c_str();
    op.lpParameters=L"--install-machine";
    op.nShow=SW_HIDE;
    if(!ShellExecuteExW(&op)) return GetLastError()==ERROR_CANCELLED ? cancelled : unavailable;
    if(!op.hProcess) return unavailable;
    PostMessageW(parent,progress,1,0);
    auto status=waitFor(op.hProcess);
    if(status) return status;
    PostMessageW(parent,progress,2,0);
    return setup(programs()/L"QingIME",false);
} catch(...) {return unavailable;}
}
