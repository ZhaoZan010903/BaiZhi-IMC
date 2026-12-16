#pragma once
#include "terms.hpp"
#include <array>

namespace baizhi::vocabulary {
using Text=std::wstring_view;
using Code=std::string_view;
inline bool latin(Text word) {
    return !word.empty() && ((word[0]>=L'A' && word[0]<=L'Z') || (word[0]>=L'a' && word[0]<=L'z'));
}
inline bool han(Text word) {
    return !word.empty() && std::all_of(word.begin(),word.end(),[](wchar_t c) {return c>=0x3400 && c<=0x9fff;});
}
struct Surname {Code code,abbr;Text forms;};
inline constexpr Surname families[]{
    {"ouyang","oy",L"欧阳"},{"sima","sm",L"司马"},{"shangguan","sg",L"上官"},{"zhuge","zg",L"诸葛"},
    {"murong","mr",L"慕容"},{"dongfang","df",L"东方"},{"huangfu","hf",L"皇甫"},{"situ","st",L"司徒"},
    {"zhang","z",L"张章"},{"wang","w",L"王汪"},{"li","l",L"李黎厉栗"},{"zhao","z",L"赵"},
    {"chen","c",L"陈谌"},{"liu","l",L"刘柳"},{"yang","y",L"杨阳"},{"huang","h",L"黄"},
    {"wu","w",L"吴武伍巫邬"},{"xu","x",L"徐许胥"},{"sun","s",L"孙"},
    {"hu","h",L"胡扈"},{"zhu","z",L"朱祝竺"},{"gao","g",L"高郜"},{"lin","l",L"林蔺"},
    {"he","h",L"何贺赫和"},{"guo","g",L"郭过"},{"ma","m",L"马麻"},{"luo","l",L"罗骆"},
    {"liang","l",L"梁"},{"song","s",L"宋"},{"zheng","z",L"郑"},{"xie","x",L"谢解"},
    {"han","h",L"韩寒"},{"tang","t",L"唐汤"},{"feng","f",L"冯封凤"},{"yu","y",L"于余俞虞郁喻"},
    {"dong","d",L"董东"},{"xiao","x",L"肖萧"},{"cheng","c",L"程成承"},{"cao","c",L"曹"},
    {"yuan","y",L"袁原元"},{"deng","d",L"邓"},{"fu","f",L"傅付符福"},
    {"shen","s",L"沈申慎"},{"zeng","z",L"曾"},{"peng","p",L"彭"},{"lu","l",L"陆卢路鲁鹿芦"},
    {"su","s",L"苏宿"},{"jiang","j",L"蒋姜江"},{"cai","c",L"蔡"},{"jia","j",L"贾"},
    {"ding","d",L"丁"},{"wei","w",L"魏韦卫危"},{"xue","x",L"薛"},{"ye","y",L"叶"},
    {"yan","y",L"阎严颜晏燕闫"},{"pan","p",L"潘"},{"du","d",L"杜堵都"},{"xia","x",L"夏"},
    {"zhong","z",L"钟仲"},{"tian","t",L"田"},{"ren","r",L"任"},{"fan","f",L"范樊凡"},
    {"fang","f",L"方房"},{"shi","s",L"石史施时师"},{"yao","y",L"姚尧"},{"tan","t",L"谭谈"},
    {"liao","l",L"廖"},{"zhou","z",L"周"},{"zou","z",L"邹"},{"jin","j",L"金靳"},
    {"xiong","x",L"熊"},{"hao","h",L"郝"},{"bai","b",L"白柏"},
    {"qin","q",L"秦覃"},{"qian","q",L"钱"},{"qiu","q",L"邱丘仇秋"},{"yin","y",L"尹殷银"},
    {"gu","g",L"顾古谷辜"},{"meng","m",L"孟蒙"},{"long","l",L"龙隆"},{"duan","d",L"段"},
    {"lei","l",L"雷"},{"hou","h",L"侯后"},{"lai","l",L"赖来"},
    {"shan","s",L"单山"},{"ou","o",L"欧区"},{"zha","z",L"查"},{"qu","q",L"屈曲瞿"},
    {"mo","m",L"莫墨"},{"an","a",L"安"},{"ni","n",L"倪"},{"wen","w",L"文温闻"},
    {"tao","t",L"陶"},{"wan","w",L"万"},{"guang","g",L"广光"},
    {"zhan","z",L"詹战展"},{"mao","m",L"毛茅"},{"pei","p",L"裴"},{"gong","g",L"龚宫巩"},
    {"bao","b",L"包鲍"},{"zhuang","z",L"庄"},{"cui","c",L"崔"},{"ning","n",L"宁"},
    {"kong","k",L"孔"},{"dai","d",L"戴代"},{"yu","y",L"禹"},{"chang","c",L"常畅"}
};
inline bool nameContext(Text prior) {
    for(Text cue:{L"请问",L"通知",L"联系",L"找",L"交给",L"我和",L"我叫",L"叫做",L"名字是",L"联系人是",
                  L"负责人是",L"认识",L"问一下",L"请",L"让",L"转给",L"发给",L"告诉",L"同事",L"同学",L"老师"})
        if(prior.ends_with(cue)) return true;
    return false;
}
inline std::wstring given(const Lexicon& lex,Code code) {
    struct Given {Code code;Text word;};
    static constexpr Given common[]{
        {"wei",L"伟威维薇玮炜巍蔚微卫韦"},{"san",L"三"},{"jie",L"杰洁捷婕"},{"lei",L"雷磊蕾"},
        {"fang",L"芳方坊"},{"hao",L"浩豪昊皓灏"},{"jun",L"军俊君骏钧"},{"ming",L"明鸣铭茗"},
        {"han",L"涵翰晗寒菡瀚汉"},{"si",L"思斯司丝"},{"yuan",L"远源媛元圆渊"},
        {"hang",L"航杭行"},{"jia",L"佳嘉家加"},{"tong",L"彤桐童同"},{"ke",L"可珂科柯"},
        {"xuan",L"轩萱璇宣炫"},{"xin",L"欣鑫新心昕馨辛"},{"ze",L"泽则择"},
        {"ning",L"宁凝柠"},{"yan",L"燕妍彦艳岩言颜炎"},{"zhe",L"哲喆者"},
        {"hua",L"华花桦"},{"qi",L"琪琦启奇绮祺"},{"yi",L"一怡艺依毅逸奕"},
        {"yu",L"宇雨玉瑜羽昱煜渝钰"},{"wen",L"文雯闻温"},{"xiao",L"晓小潇笑筱萧"},
        {"nan",L"楠南男"},{"peng",L"鹏澎彭"},{"li",L"丽莉力立利黎理"},{"yang",L"洋阳扬杨"},
        {"zi",L"子梓紫姿"},{"chen",L"晨辰宸臣琛"},{"jing",L"静晶景菁婧京"},{"min",L"敏民珉"},
        {"ting",L"婷庭霆"},{"na",L"娜纳"},{"bo",L"博波伯柏"},
        {"yun",L"云芸韵允"},{"feng",L"峰锋枫丰凤"},{"ran",L"然冉燃"},{"shan",L"珊山善姗"},
        {"qiang",L"强蔷"},{"ying",L"英颖莹迎"},{"rui",L"睿瑞芮蕊"},{"long",L"龙隆"},
        {"hui",L"辉慧晖惠会"},{"hai",L"海"},{"fei",L"飞菲斐"},{"an",L"安岸"},{"lin",L"林琳霖麟"}
    };
    std::wstring out;
    for(auto& x:common) if(x.code==code) {out=x.word;break;}
    if(code.size()==1) for(auto& x:common) if(x.code.starts_with(code)) out+=x.word.front();
    lex.visit(code.size()==1?format::Short:format::Full,code,[&](Hit hit){
        if(hit.text.size()==1 && han(hit.text) && out.find(hit.text)==out.npos) out+=hit.text;
        return out.size()<12;
    });
    return out;
}
struct Name {std::wstring word;std::string abbr;};
inline std::vector<Name> names(const Lexicon& lex,Code raw,bool manual) {
    std::vector<Name> out;
    if(raw.size()<2 || raw.size()>24) return out;
    for(bool initials:{false,true}) for(auto& f:families) {
        const auto key=initials?f.abbr:f.code;
        if(!raw.starts_with(key) || key.size()==raw.size() ||
           (initials && !manual) || (!manual && raw.size()<4)) continue;
        const auto tail=raw.substr(key.size());
        for(size_t step=0;step<tail.size();++step) {
            const size_t split=step?step:tail.size();
            if(split>6 || tail.size()-split>6 || (!manual && split<2)) continue;
            auto a=given(lex,tail.substr(0,split)),b=split==tail.size()?std::wstring{}:given(lex,tail.substr(split));
            if(a.empty() || (split<tail.size() && b.empty())) continue;
            std::string abbr(f.abbr); abbr+=tail.front();if(split<tail.size()) abbr+=tail[split];
            for(unsigned j=0;j<(f.abbr.size()==2?1:f.forms.size());++j) {
                std::wstring surname(f.abbr.size()==2?f.forms:f.forms.substr(j,1));
                // Enumerate diagonals instead of exhausting the first final
                // character before the second one gets a chance.
                unsigned emitted=0,limit=j?6u:24u;
                for(size_t sum=0;sum<a.size()+b.size() && emitted<limit;++sum) {
                    for(size_t right=0;right<=sum && right<std::max<size_t>(1,b.size()) && emitted<limit;++right) {
                        size_t left=sum-right;
                        if(left>=a.size()) continue;
                        std::wstring name=surname+a[left];
                        if(!b.empty()) name+=b[right];
                        out.push_back({std::move(name),abbr});
                        if(out.size()>=(manual?64u:1u)) return out;
                        ++emitted;
                    }
                }
            }
        }
        if(!out.empty() && !initials) return out;
    }
    return out;
}
}
