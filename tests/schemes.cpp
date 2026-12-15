#include "schemes.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

using namespace baizhi;
namespace fs=std::filesystem;
namespace {
using Results=std::vector<Candidate>;
void check(bool condition,std::string_view reason) {
    if (!condition) throw std::runtime_error(std::string(reason));
}
const Candidate& find(const Results& items,std::wstring_view text,unsigned used) {
    for (auto& c:items) if (c.text==text && c.used==used) return c;
    throw std::runtime_error("missing candidate or wrong consumed byte count");
}
void first(const Results& items,std::wstring_view expected,unsigned used,std::string_view why) {
    check(!items.empty() && items.front().text==expected && items.front().used==used,why);
}
struct Scratch {
    fs::path dir=fs::temp_directory_path()/("baizhi-schemes-"+std::to_string(GetCurrentProcessId())+
                                          "-"+std::to_string(GetTickCount64()));
    Scratch() {check(fs::create_directory(dir),"temporary test folder");}
    ~Scratch() {
        std::error_code ec;
        for (auto file:{"test.bin","test.bin.habits","wubi.lex"}) fs::remove(dir/file,ec);
        fs::remove(dir,ec);
    }
};

void testDouble(const Lexicon& lex,const fs::path& path,const Scratch& tmp) {
    Preferences prefs;
    Habits habits;
    std::wstring reading;
    auto type=[&](std::string_view raw,bool fly=true) {
        auto out=decodeDouble(lex,prefs,habits,raw,{},fly,&reading);
        for (auto& c:out)
            check(c.used && c.used<=raw.size() && !c.corrected && !c.correctedTail,"invalid double candidate");
        return out;
    };
    format::Header h;
    std::ifstream file(path,std::ios::binary);
    check(bool(file.read(reinterpret_cast<char*>(&h),sizeof(h))),"read syllable list");
    for (bool fly:{true,false}) {
        std::set<std::string> sounds;
        for (char a='a';a<='z';++a) for (char b='a';b<='z';++b) {
            auto value=double_pinyin::pair(lex,a,b,fly);
            if (value.empty()) continue;
            sounds.insert(value);
            auto out=type(std::string{a,b},fly);
            check(!out.empty() && out.front().used==2,"nonempty full double syllable");
            for (const auto& c:out) check(c.used==2,"never commit half a pair");
        }
        find(type("lo",fly),L"咯",2); // lo and luo share this key.
        sounds.insert("lo");
        for (unsigned i=0;i<h.syllables;++i)
            check(sounds.contains(h.syllable[i]),std::string("unreachable syllable ")+h.syllable[i]);
        for (auto [keys,full]:std::initializer_list<std::pair<const char*,const char*>>{
            {"aa","a"},{"ai","ai"},{"an","an"},{"ao","ao"},{"ah","ang"},{"ee","e"},
            {"en","en"},{"ei","ei"},{"eg","eng"},{"er","er"},{"oo","o"},{"ou","ou"},
            {"vs","zhong"},{"ui","shi"},{"ii","chi"},{"nv","nv"},{"lv","lv"},{"nt","nve"},
            {"qv","qu"},{"xu","xu"},{"yt","yue"},{"xs","xiong"},{"ss","song"},{"uv","shui"},
            {"jr","juan"},{"jm","jian"},{"jq","jiu" }})
            check(double_pinyin::pair(lex,keys[0],keys[1],fly)==full,keys);
        auto hello=fly ? "nihc" : "nihk";
        auto world=fly ? "uijp" : "uijx";
        std::string both=std::string(hello)+world;
        first(type(hello,fly),L"你好",4,hello);
        check(reading==L"ni'hao","display full syllables");
        first(type(std::string_view(hello).substr(0,3),fly),L"你好",3,"backspace from hello");
        check(reading==L"ni'h","unfinished final");
        first(type("vsgo",fly),L"中国",4,"zhong guo");
        first(type("vsg",fly),L"中国",3,"incomplete final");
        first(type("iifj",fly),L"吃饭",4,"ch initial");
        first(type("xian",fly),L"西安",4,"zero initial after xi");
        first(type("v'g",fly),L"中国",3,"forced initials");
        first(type("n'h",fly),L"你好",3,"apostrophe disambiguation");
        find(type("nh",fly),L"你好",2);
        first(type("nv",fly),L"女",2,"umlaut");
        first(type(fly ? "bdviuurufa" : "blviuurufa",fly),L"白纸输入法",10,"supplemental word");
        auto out=type(both,fly);
        first(out,L"你好世界",8,"whole sentence");
        auto used=find(out,L"你好",4).used;
        first(type(both.substr(used),fly),L"世界",4,"remaining raw code");
        auto marked=std::string(fly ? "ni'hc'" : "ni'hk'")+world;
        out=type(marked,fly);
        first(out,L"你好世界",10,"explicit boundaries");
        find(out,L"你好",6);
        find(out,L"你",3);
        check(reading==L"ni'hao'shi'jie","explicit and implicit splits");
        std::string large;
        for (unsigned i=0;i<format::maxInput/2;++i) large+="vs";
        out=type(large,fly);
        check(!out.empty() && out[0].used<large.size(),"bounded expansion with remainder");
        for (auto& c:out) check(c.used%2==0,"long partial pair");
        check(type(large+"g",fly).empty() && type("a;",fly).empty() && type("",fly).empty(),"bad input");
    }
    first(type("bjdx"),L"北京大学",4,"initials fallback");
    check(reading==L"b'j'd'x","initials reading");
    first(type("uhhd"),L"上海",4,"Flypy ai");
    first(type("uhhl",false),L"上海",4,"Ziranma ai");
    first(type("qk"),L"请",2,"Flypy ing");
    first(type("qy",false),L"请",2,"Ziranma ing");
    auto root=(tmp.dir/"test.bin").wstring();
    auto word=type("ssvuli");
    auto bamboo=find(word,L"松竹",4).record;
    auto li=find(type("li"),L"里",2).record;
    {
        Preferences p;Habits m;
        p.open(root);m.open(root);
        m.remember(scopedCode(1,"ssvuli"),L"松竹里",{bamboo,li},lex.size());
        p.learn(scopedCode(1,"ai"),L"艾",true);
        m.selected(scopedCode(1,"ai"),L"艾",{},true);
    }
    prefs.open(root);habits.open(root);
    first(type("ssvuli"),L"松竹里",6,"phrase survives restart");
    first(type("ssvuli",false),L"送助理",6,"learned phrase isolated");
    first(type("ai"),L"艾",2,"learned homophone");
    first(type("ai",false),L"爱",2,"other layout isolated");
    first(decode(lex,prefs,habits,"ai",{}),L"爱",2,"full Pinyin isolated");
    std::cout<<"PASS double pinyin, both layouts cover "<<h.syllables<<" syllables\n";
}

void testWubi(const fs::path& path,const Scratch& tmp) {
    Wubi86 w;
    w.prepare(path.wstring());
    check(!w.loaded() && w.decode("").empty() && w.decode("!").empty() && !w.loaded(),"lazy mapping");
    constexpr std::wstring_view common=L"工了以在有地一上不是中国同民为这我的要和产发人经主";
    for (unsigned i=0;i<common.size();++i)
        first(w.decode(std::string(1,char('a'+i))),common.substr(i,1),1,"one-key Wubi");
    check(w.loaded(),"loaded on demand");
    w.unload();
    check(!w.loaded(),"release mapping on layout change");
    first(w.decode("wq"),L"你",2,"short key");
    check(w.loaded(),"loaded again on first keystroke");
    first(w.decode("wqi"),L"你",3,"three keys");
    first(w.decode("wqiy"),L"你",4,"single character");
    first(w.decode("wqv"),L"你好",3,"prefix completion");
    auto out=w.decode("wqvb");
    first(out,L"你好",4,"two-character phrase");
    check(out.size()==3 && out[1].text==L"您好" && out[2].text==L"𠛈","weighted candidates and supplementary Han");
    first(w.decode("gggg"),L"王",4,"sort by frequency, not file order");
    first(w.decode("khlg"),L"中国",4,"China");
    first(w.decode("kwwl"),L"中华人民共和国",4,"long phrase");
    first(w.decode("ggtt"),L"五笔",4,"Wubi");
    first(w.decode("ltif"),L"输入法",4,"IME");
    first(w.decode("wqvbkhlg"),L"你好",4,"multi-code partial commit");
    first(w.decode("wq'vb"),L"你",3,"consume code separator");
    first(w.decode("vb"),L"好",2,"continue after separator");
    check(w.decode("zzzz").empty() && w.decode("zzjp").size()==89,"missing and large group");
    check(w.decode(std::string(97,'a')).empty(),"input size limit");
    w.prepare((tmp.dir/"baizhi.lex").wstring());
    check(!w.loaded() && w.decode("a").empty() && !w.loaded(),"missing sidecar");
    {
        std::ofstream corrupt(tmp.dir/"wubi.lex",std::ios::binary);
        corrupt<<"QWB1";
        check(bool(corrupt),"write short header");
    }
    w.prepare((tmp.dir/"baizhi.lex").wstring());
    check(w.decode("wqvb").empty() && !w.loaded(),"short header");
    w.prepare((tmp.dir/"baizhi.lex").wstring()); // Release the bad mapping before changing the fixture.
    {
        using namespace wubi_format;
        std::ofstream corrupt(tmp.dir/"wubi.lex",std::ios::binary);
        Header h{magic,36,1,1};Index index[]{{key("a"),32},{0,36}};
        uint16_t data[]{50,0};
        corrupt.write(reinterpret_cast<const char*>(&h),sizeof(h));
        corrupt.write(reinterpret_cast<const char*>(index),sizeof(index));
        corrupt.write(reinterpret_cast<const char*>(data),sizeof(data));
        check(bool(corrupt),"write damaged record");
    }
    check(w.decode("a").empty() && w.loaded(),"bad record size");
    w.prepare(path.wstring());
    first(w.decode("q"),L"我",1,"reopen clean mapping");
    std::cout<<"PASS Wubi 86, lazy sidecar, short codes, full codes, sequences and bounds\n";
}
}

static int run(const fs::path& path) {
    if (path.empty()) {std::cerr<<"usage: schemes.exe release/baizhi.lex\n";return 2;}
    try {
        Scratch tmp;
        Lexicon lex;
        check(lex.open(path.wstring()),"open Pinyin lexicon");
        testDouble(lex,path,tmp);
        testWubi(path,tmp);
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"FAIL schemes: "<<e.what()<<'\n';
        return 1;
    }
}
int wmain(int argc,wchar_t** argv) {return run(argc==2 ? argv[1] : L"");}
int main(int argc,char** argv) {return run(argc==2 ? argv[1] : "");}
