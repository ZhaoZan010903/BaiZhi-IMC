#include <qing/session.hpp>
#include "arithmetic.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>

namespace {
using namespace qing;
void require(bool ok,const char* what) { if(!ok) throw std::runtime_error(what); }
void type(Session& s,std::string_view code) {
    for(char c:code) {
        bool sent=false;
        for(unsigned key=0;key<223 && !sent;++key) for(bool shift:{false,true})
            if(printable(key,shift)==c) {
                require(s.wants(key,shift),"key passed through");
                require(s.key(key,shift).empty(),"premature commit");
                sent=true;break;
            }
        require(sent,"unknown test key");
    }
}
void catalogue(Session& s) {
    std::set<std::wstring_view> all,nonFaces;
    size_t total=0,lookups=0;
    for(auto& row:symbols::rows) {
        symbols::names(row.names,[&](std::string_view key) {
            require(key.size()>=2 && key.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==key.npos,"invalid alias");
            if(row.group!=symbols::Faces) {
                if(symbols::lookup(key)!=&row) throw std::runtime_error("duplicate or missing alias "+std::string(key));
                ++lookups;
            }
        });
    }
    for(unsigned i=0;i<symbols::Count;++i) {
        auto words=symbols::section(i);
        require(!words.empty(),"empty group");
        total+=words.size();
        std::string_view codes=symbols::sections[i].codes;
        type(s,codes.substr(0,codes.find(' ')));
        size_t at=0;
        for(;;) {
            const auto& v=s.view();
            require(v.tools && !v.arithmetic && v.items.size()<=5 && !v.items.empty(),"page shape");
            for(auto& item:v.items) {
                require(at<words.size() && item==words[at++] && !item.empty(),"panel/command mismatch");
                require(item.find_first_of(L" \r\n\t")==item.npos,"malformed symbol");
                for(size_t k=0;k<item.size();++k) {
                    if(item[k]>=0xd800 && item[k]<0xdc00) {
                        ++k;require(k<item.size() && item[k]>=0xdc00 && item[k]<0xe000,"high surrogate");
                    } else require(item[k]<0xdc00 || item[k]>=0xe000,"low surrogate");
                }
            }
            if(!v.hasNext) break;
            s.click(-2);
        }
        require(at==words.size() && s.key(VK_SPACE,false)==words[(at-1)/5*5],"last page commit");
        all.insert(words.begin(),words.end());
        if(i!=symbols::Faces) nonFaces.insert(words.begin(),words.end());
    }
    std::printf("PASS %u categories, %zu aliases, %zu entries, %zu unique symbols, %zu faces, %zu Emoji\n",
        symbols::Count,lookups,total,nonFaces.size(),all.size()-nonFaces.size(),std::size(emoji_data::icons));
}
void sessions(Session& s) {
    const auto& v=s.view();
    auto check=[&](std::string_view code,unsigned n,std::wstring_view word){
        s.reset();type(s,code);
        if(n>=v.items.size() || v.items[n]!=word) throw std::runtime_error(std::string(code));
        require(s.key('1'+n,false)==word && !s.composing() && !v.tools && !v.temporary,"selection reset");
    };
    check("yi",3,L"意");type(s,"wai");require(s.click(0)==L"外","context after yi");
    check("yi",4,L"①");check("er",4,L"②");check("shi",4,L"⑩");check("ershi",4,L"⑳");
    check("jiahao",1,L"+");check("chenghao",1,L"×");check("chuhao",1,L"÷");
    check("deerta",0,L"德尔塔");check("deerta",1,L"Δ");check("de'er'ta",2,L"δ");check("vdelta",0,L"Δ");
    check("vjifen",0,L"∫");check("vjiantou",0,L"→");check("vpi",0,L"π");
    check("vjiahao",0,L"+");check("vsheshidu",0,L"℃");check("vjiasudu",0,L"m/s²");
    check("vxheart",0,L"❤️");check("vXsmile",0,L"😊");check("vxdianzan",0,L"👍");
    check("vxiaoku",0,L"😂");check("vxxiaoku",0,L"😂");check("vxiaolian",0,L"😀");
    check("vyxiao",0,L"(^_^)");check("vyku",0,L"(T_T)");check("vytanshou",0,L"¯\\_(ツ)_/¯");
    check("nv",0,L"女");check("lv",0,L"绿");check("vscode",0,L"VS Code");
    s.reset();type(s,"vx");
    require(v.hasNext && !s.wants(VK_TAB,false),"vx page");
    s.key(VK_NEXT,false);require(v.page==1,"next page");
    s.key(VK_BACK,false);require(!v.tools && v.preedit==L"v" && !v.page,"back to v");
    type(s,"yku");require(s.key(VK_RETURN,false)==L"vyku","literal return");
    type(s,"vxdianzan");s.click(-6);s.click(-8);
    require(v.tools && s.key(VK_SPACE,false)==L"👍","return from emoji panel");
    for(unsigned scheme=1;scheme<=3;++scheme) {
        s.click(Session::schemeCommand-int(scheme));type(s,"vx");require(!v.tools,"protected scheme");s.reset();
        s.click(Session::mathCommand);type(s,"4/2");
        require(v.arithmetic && s.click(0)==L"2" && v.scheme==scheme,"explicit math on other layout");
    }
    s.click(Session::schemeCommand);
    s.toggle();require(!s.wants('V',false),"English passthrough");s.toggle();
}
// A symbol, calculation or kaomoji must not become a learned phrase. Emoji
// recency has its own small table, and obeys the learning switch.
void learning(const wchar_t* lex) {
    namespace fs=std::filesystem;
    struct Fixture {
        fs::path dir;
        ~Fixture() {
            std::error_code ec;
            for(auto suffix:{L"",L".modes",L".adaptive",L".links",L".habits",L".intelligence"})
                fs::remove((dir/L"test").wstring()+suffix,ec);
            fs::remove(dir,ec);
        }
    };
    const auto path=fs::temp_directory_path()/(L"baizhi-symbols-"+std::to_wstring(GetCurrentProcessId())+
                                             L"-"+std::to_wstring(GetTickCount64()));
    require(fs::create_directory(path),"new profile directory");
    Fixture cleanup{path};
    const auto file=(path/L"test").wstring();
    Session s;Modes panel;
    require(s.open(lex,file),"writable profile");panel.open(file);
    auto state=[&] {
        std::vector<char> data;
        for(auto suffix:{L"",L".adaptive",L".links",L".habits",L".intelligence"}) {
            std::ifstream in(fs::path(file+suffix),std::ios::binary|std::ios::ate);
            auto size=in.tellg();
            require(size>0,"profile file");
            auto offset=data.size();
            data.resize(offset+size);
            in.seekg(0);in.read(data.data()+offset,size);
            require(bool(in),"read profile");
        }
        return data;
    };
    const auto before=state();
    type(s,"yi");s.click(Session::pinCommand-4);require(s.click(4)==L"①","ordinal unaffected by pin");
    type(s,"v1+2");require(s.click(0)==L"3","calculator");
    type(s,"vyku");require(s.click(0)==L"(T_T)","kaomoji");
    type(s,"vdelta");require(s.click(0)==L"Δ","symbol");
    panel.set(Modes::Known,Modes::NoLearning|Modes::NoEmoji);
    type(s,"vxheart");require(s.click(0)==L"❤️" && !panel.data->recent[0],"private Emoji search");
    panel.set(Modes::Known,0);
    type(s,"vxheart");require(s.click(0)==L"❤️" && panel.data->recent[0],"emoji recency");
    require(before==state(),"temporary commits changed learning files");
    std::puts("PASS unchanged learning files, private Emoji search and recency");
}
void math(Session& s) {
    const auto& v=s.view();
    const struct { const char* code;const wchar_t* expected; } cases[]{
        {"v0",L"⓪"},{"v1",L"①"},{"v12",L"⑫"},{"v20",L"⑳"},{"v21",L"㉑"},
        {"v35",L"㉟"},{"v36",L"㊱"},{"v50",L"㊿"},{"v=12",L"12"},
        {"v(12+3)*2",L"30"},{"v12+3*2",L"18"},{"v0.1+0.2",L"0.3"},{"v-2^2",L"-4"},
        {"v2^3^2",L"512"},{"v2^-2",L"0.25"},{"v(-3)^2",L"9"},{"v80*25%",L"20"},
        {"v.25*8",L"2"},{"v(7-1)/3",L"2"},{"v10-3-2",L"5"},{"v1/3",L"0.333333333333"}
    };
    for(auto& ex:cases) {
        type(s,ex.code);
        require(v.arithmetic && !s.wants(VK_TAB,false) && !v.items.empty(),"math preedit");
        require(s.key(VK_SPACE,false)==ex.expected && !v.arithmetic && v.items.empty(),ex.code);
    }
    for(auto expr:{"v1/0","v1..2","v((1+2)","v2^1001","v(-1)^.5","v2**3","v3+","v0^0","v(1+2)3"}) {
        type(s,expr);
        require(v.items.empty() && s.key(VK_SPACE,false).empty() && s.composing(),"invalid calculation");
        s.key(VK_ESCAPE,false);
    }
    type(s,"v1/0");s.key(VK_BACK,false);type(s,"2");
    require(s.key(VK_OEM_PLUS,false)==L"0.5","repair incomplete expression");
    type(s,"v(12+3)*2");s.key(VK_RIGHT,false);
    require(s.key(VK_SPACE,false)==L"(12+3)×2=30","full equation");
    type(s,"v1+2");require(s.key(VK_RETURN,false)==L"v1+2","literal math");
    type(s,"v");s.key(VK_NUMPAD0+9,false);s.key(VK_DIVIDE,false);s.key(VK_NUMPAD0+3,false);
    require(s.click(0)==L"3","numeric keypad");
    type(s,"v"+std::string(130,'('));
    require(v.preedit.size()==format::maxInput && v.items.empty(),"depth and input bound");
    s.reset();s.click(-13);type(s,"v2+2");
    require(v.inlinePreedit==L"v2+2" && s.click(0)==L"4" && v.inlinePreedit.empty(),"inline host");
    s.click(-13);
}
}
int wmain(int argc,wchar_t** argv) try {
    Session s;
    require(argc==2 && s.open(argv[1],L":disabled:"),"isolated profile");
    catalogue(s);sessions(s);math(s);learning(argv[1]);
    std::puts("PASS symbol/Emoji ordering and commit, scheme isolation, arithmetic and invalid input");
    return 0;
} catch(const std::exception& ex) {std::fprintf(stderr,"FAIL symbols: %s\n",ex.what());return 1;}
