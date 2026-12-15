#include <baizhi/session.hpp>
#include "custom.hpp"
#include "personal.hpp"
#include "../win/game_chat.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
void check(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
struct Sandbox {
    const fs::path dir=fs::temp_directory_path()/(L"baizhi-profile-"+std::to_wstring(GetCurrentProcessId())+
                                                L"-"+std::to_wstring(GetTickCount64()));
    const fs::path current=dir/L"BaiZhi-IMC",old=dir/L"QingIME";
    Sandbox() {
        check(fs::create_directory(dir),"create temporary profile root");
        check(SetEnvironmentVariableW(L"LOCALAPPDATA",dir.c_str())!=0,"private desktop paths");
    }
    ~Sandbox() {
        std::error_code ec;
        for(auto& folder:{old,current}) {
            if(!profiles::directory(folder.wstring())) continue;
            for (auto& it:fs::directory_iterator(folder,ec)) fs::remove(it.path(),ec);
            fs::remove(folder,ec);
        }
        fs::remove(dir,ec);
    }
};

void migration(const wchar_t* lex) {
    Sandbox t;
    {
        Session disabled;
        check(disabled.open(lex,L":disabled:"),"disabled session");
        check(!fs::exists(t.current),"disabled session opened a profile");
    }
    check(fs::create_directory(t.old),"old data folder");
    {
        Modes m;
        m.open((t.old/L"saved").wstring());
        m.set(Modes::HideBar|Modes::NoLearning,Modes::HideBar|Modes::NoLearning);
        m.used(59);
    }
    fs::rename(t.old/L"saved.modes",t.old/L"modes-v1.bin");
    Preferences live;
    live.open((t.old/L"ranking-v1.bin").wstring());
    live.learn("haodi",L"好滴",true);
    {
        Personal p;
        check(p.open((t.old/L"saved").wstring()),"personal store");
        p.count(true);
    }
    fs::rename(t.old/L"saved.intelligence",t.old/L"intelligence-v1.bin");
    std::wstring error;
    check(UserLexicon::save((t.old/L"saved").wstring(),L"bzpub\t白纸发行版\n",error),"save custom phrase");
    fs::rename(t.old/L"saved.words",t.old/L"phrases-v1.bin");
    const auto game=t.old/L"game-chat-v1.txt";
    check(replaceFile(game.wstring(),format::asBytes(L"\ufeffMyGame.exe\r\n")),"game list");
    std::ofstream(t.old/L"unrelated.txt")<<"unrelated";
    std::ofstream(t.old/L"adaptive-v1.bin")<<"truncated";
    std::ofstream(t.old/L"links-v1.bin")<<std::string(12289,'x');
    check(fs::create_directory(t.old/L"habits-v1.bin"),"invalid directory");

    // Two new apps race to open a profile while the old one is still mapped.
    std::array<std::wstring,2> paths;
    std::thread worker([&]{paths[0]=profiles::openDirectory(t.dir.wstring());});
    paths[1]=profiles::openDirectory(t.dir.wstring());
    worker.join();
    check(paths[0]==paths[1] && fs::path(paths[0])==t.current,"atomic migration");
    for(auto& item:fs::directory_iterator(t.dir)) check(item.path()==t.old || item.path()==t.current,"staging leak");
    for(auto name:{"unrelated.txt","adaptive-v1.bin","links-v1.bin","habits-v1.bin"})
        check(!fs::exists(t.current/name),"invalid/unknown old file copied");
    Modes m;
    m.open({});
    check(!m.statusBarVisible() && (m.flags() & Modes::NoLearning) && m.data->recent[0]==59,"settings and emoji copied");
    game_chat::Programs games;
    games.load();
    check(games.contains(L"mygame.exe"),"game program list");
    Personal personal;
    check(personal.open({}) && personal.total(true)==1,"adapter counter");
    Preferences prefs;
    prefs.open({});
    check(prefs.bonus("haodi",L"好滴")==live.bonus("haodi",L"好滴"),"word history");
    Session s;
    check(s.open(lex),"open migrated profile");
    for(char c:std::string_view("bzpub")) s.key(c-'a'+'A',false);
    check(s.candidateText(0)==L"白纸发行版" && s.click(0)==L"白纸发行版","custom phrase lookup");
    s.clearLearning(true);
    check(prefs.bonus("haodi",L"好滴")==0 && personal.total(true)==0,"clear learning");
    check(live.bonus("haodi",L"好滴")>0 && fs::exists(t.old/L"phrases-v1.bin"),"old profile changed");
    fs::remove(t.current/L"game-chat-v1.txt");
    games.load();
    check(games.names.empty(),"resurrected cleared content");
}
void recovery() {
    Sandbox t;
    check(fs::create_directory(t.old),"create legacy folder");
    const auto file=t.old/L"modes-v1.bin";
    std::ofstream(file,std::ios::binary)<<std::string(64,'\0');
    auto held=CreateFileW(file.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(held!=INVALID_HANDLE_VALUE,"lock prior settings");
    check(profiles::openDirectory(t.dir.wstring()).empty() && !fs::exists(t.current),"published partial snapshot");
    CloseHandle(held);
    check(!profiles::openDirectory(t.dir.wstring()).empty() && fs::exists(t.current/L"modes-v1.bin"),"retry after unlock");
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    migration(argv[1]);
    recovery();
    std::cout<<"PASS isolated legacy data, permissions, concurrent first run, reset, private phrase and retry\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
