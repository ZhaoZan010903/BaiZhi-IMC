#pragma once
#include "terms.hpp"
#include "name_chars.hpp"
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
struct Surname {Code code,abbr;Text forms;unsigned cut=0;};
inline constexpr Surname families[]{
    {"ouyang","oy",L"欧阳",2},{"sima","sm",L"司马",2},{"shangguan","sg",L"上官",5},{"zhuge","zg",L"诸葛",3},
    {"murong","mr",L"慕容",2},{"dongfang","df",L"东方",4},{"huangfu","hf",L"皇甫",5},{"situ","st",L"司徒",2},
    {"linghu","lh",L"令狐",4},{"gongsun","gs",L"公孙",4},{"xiahou","xh",L"夏侯",3},{"yuchi","yc",L"尉迟",2},
    {"zhangsun","zs",L"长孙",5},{"nangong","ng",L"南宫",3},{"yuwen","yw",L"宇文",2},{"duanmu","dm",L"端木",4},
    {"dugu","dg",L"独孤",2},{"ximen","xm",L"西门",2},{"huyan","hy",L"呼延",2},{"sikong","sk",L"司空",2},
    {"zhongli","zl",L"钟离",5},{"xuanyuan","xy",L"轩辕",4},{"wenren","wr",L"闻人",3},{"zhang","z",L"张章仉"},
    {"wang","w",L"王汪"},{"li","l",L"李黎厉栗"},{"zhao","z",L"赵"},{"chen","c",L"陈谌"},
    {"liu","l",L"刘柳"},{"yang","y",L"杨阳"},{"huang","h",L"黄"},{"wu","w",L"吴武伍巫邬"},
    {"xu","x",L"徐许胥须"},{"sun","s",L"孙"},{"hu","h",L"胡扈"},{"zhu","z",L"朱祝竺诸"},
    {"gao","g",L"高郜"},{"lin","l",L"林蔺"},{"he","h",L"何贺赫和河"},{"guo","g",L"郭过"},
    {"ma","m",L"马麻"},{"luo","l",L"罗骆"},{"liang","l",L"梁"},{"song","s",L"宋"},
    {"zheng","z",L"郑"},{"xie","x",L"谢解"},{"han","h",L"韩寒"},{"tang","t",L"唐汤"},
    {"feng","f",L"冯封凤"},{"yu","y",L"于余俞虞郁喻禹"},{"dong","d",L"董东"},{"xiao","x",L"肖萧"},
    {"cheng","c",L"程成承"},{"cao","c",L"曹"},{"yuan","y",L"袁原元"},{"deng","d",L"邓"},
    {"fu","f",L"傅付符福"},{"shen","s",L"沈申慎"},{"zeng","z",L"曾"},{"peng","p",L"彭"},
    {"lu","l",L"陆卢路鲁鹿芦"},{"su","s",L"苏宿"},{"jiang","j",L"蒋姜江"},{"cai","c",L"蔡"},
    {"jia","j",L"贾家"},{"ding","d",L"丁"},{"wei","w",L"魏韦卫危"},{"xue","x",L"薛"},
    {"ye","y",L"叶"},{"yan","y",L"阎严颜晏燕闫"},{"pan","p",L"潘"},{"du","d",L"杜堵都"},
    {"xia","x",L"夏"},{"zhong","z",L"钟仲终"},{"tian","t",L"田"},{"ren","r",L"任"},
    {"fan","f",L"范樊凡藩"},{"fang","f",L"方房"},{"shi","s",L"石史施时师"},{"yao","y",L"姚尧"},
    {"tan","t",L"谭谈"},{"liao","l",L"廖"},{"zhou","z",L"周"},{"zou","z",L"邹"},
    {"jin","j",L"金靳晋"},{"xiong","x",L"熊"},{"hao","h",L"郝"},{"bai","b",L"白柏"},
    {"qin","q",L"秦覃钦"},{"qian","q",L"钱"},{"qiu","q",L"邱丘仇秋"},{"yin","y",L"尹殷银印阴"},
    {"gu","g",L"顾古谷辜"},{"meng","m",L"孟蒙"},{"long","l",L"龙隆"},{"duan","d",L"段"},
    {"lei","l",L"雷累"},{"hou","h",L"侯后"},{"lai","l",L"赖来"},{"shan","s",L"单山"},
    {"ou","o",L"欧区"},{"zha","z",L"查"},{"qu","q",L"屈曲瞿渠"},{"mo","m",L"莫墨"},
    {"an","a",L"安"},{"ni","n",L"倪"},{"wen","w",L"文温闻"},{"tao","t",L"陶"},
    {"wan","w",L"万宛"},{"guang","g",L"广光"},{"zhan","z",L"詹战展"},{"mao","m",L"毛茅"},
    {"pei","p",L"裴"},{"gong","g",L"龚宫巩"},{"bao","b",L"包鲍"},{"zhuang","z",L"庄"},
    {"cui","c",L"崔"},{"ning","n",L"宁"},{"kong","k",L"孔"},{"dai","d",L"戴代"},
    {"chang","c",L"常畅"},{"lv","l",L"吕"},{"lan","l",L"蓝兰"},{"mei","m",L"梅枚"},
    {"xin","x",L"辛信"},{"zhai","z",L"翟"},{"ji","j",L"季纪吉姬冀计嵇籍"},{"ke","k",L"柯"},
    {"kang","k",L"康亢"},{"zuo","z",L"左"},{"nie","n",L"聂"},{"pi","p",L"皮"},
    {"shao","s",L"邵韶"},{"ming","m",L"明"},{"piao","p",L"朴"},{"xuan","x",L"宣轩"},
    {"nong","n",L"农"},{"quan","q",L"全权"},{"bu","b",L"卜步"},{"chi","c",L"池迟"},
    {"teng","t",L"滕腾"},{"ju","j",L"鞠居"},{"gan","g",L"甘干"},{"miao","m",L"苗缪"},
    {"zai","z",L"宰"},{"jiu","j",L"久"},{"lou","l",L"娄楼"},{"le","l",L"乐"},
    {"yue","y",L"岳乐越"},{"rong","r",L"荣容"},{"zong","z",L"宗"},{"ge","g",L"葛戈盖"},
    {"kuang","k",L"匡邝况"},{"guan","g",L"关管官"},{"bian","b",L"边卞"},{"dan","d",L"丹但"},
    {"ban","b",L"班"},{"na","n",L"那"},{"ping","p",L"平"},{"pu","p",L"蒲浦普濮"},
    {"huo","h",L"霍火"},{"ku","k",L"库"},{"zhuo","z",L"卓"},{"jie","j",L"揭"},
    {"jing","j",L"景井荆敬经"},{"qi","q",L"齐祁戚亓"},{"diao","d",L"刁"},{"ran","r",L"冉"},
    {"sui","s",L"隋随"},{"ying","y",L"应英"},{"lian","l",L"连廉练"},{"si","s",L"司斯"},
    {"ba","b",L"巴"},{"yi","y",L"易伊衣益宜"},{"tong","t",L"童佟仝"},{"shui","s",L"水"},
    {"shu","s",L"舒束树"},{"kuai","k",L"蒯"},{"nai","n",L"乃"},{"zhen","z",L"甄镇"},
    {"bo","b",L"薄柏"},{"lang","l",L"郎"},{"mai","m",L"麦"},{"zhuan","z",L"专"},
    {"huan","h",L"桓"},{"qiao","q",L"乔桥"},{"fa","f",L"法"},{"sang","s",L"桑"},
    {"chai","c",L"柴"},{"xi","x",L"席奚习西"},{"you","y",L"尤游由"},{"niu","n",L"牛"},
    {"qiang","q",L"强"},{"sha","s",L"沙"},{"xing","x",L"邢幸"},{"xian","x",L"鲜冼"},
    {"tu","t",L"涂屠"},{"mu","m",L"穆牟木母"},{"mou","m",L"牟"},{"fei","f",L"费"},
    {"pang","p",L"庞"},{"hong","h",L"洪弘"},{"dou","d",L"窦豆"},{"sheng","s",L"盛生"},
    {"mi","m",L"米宓"},{"che","c",L"车"},{"hua","h",L"华花滑"},{"weng","w",L"翁"},
    {"leng","l",L"冷"},{"man","m",L"满"},{"xiu","x",L"修"},{"xun","x",L"荀寻"},
    {"da","d",L"达"},{"jiao","j",L"焦"},{"rui","r",L"芮瑞"},{"chao","c",L"晁巢"},
    {"chun","c",L"淳春"},{"hang","h",L"杭"},{"xiang","x",L"向项相香"},{"ling","l",L"凌令"},
    {"chou","c",L"丑"},{"zang","z",L"臧"},{"suo","s",L"索"},{"bei","b",L"贝北"},
};

inline int nameContext(Text prior) {
    for(Text cue:{L"姓名",L"名字是",L"我叫",L"名叫",L"叫做",L"联系人",L"联系人是",L"负责人是",
                  L"收件人",L"申请人",L"同事",L"同学",L"老师",L"请联系",L"请通知",L"转交给",
                  L"交给",L"发给",L"联系",L"通知",L"转给",L"告诉",L"认识",L"我和"})
        if(prior.ends_with(cue))return 2;
    for(Text cue:{L"请问",L"问一下",L"找",L"请",L"让",L"麻烦",L"邀请",L"问问",L"请教"})
        if(prior.ends_with(cue))return 1;
    return 0;
}

struct Name {
    std::wstring word;
    std::string abbr,full;
    float score;
    unsigned shortened;
};

namespace naming {
enum class Position { Single, First, Last };
struct Letter {
    wchar_t ch{};
    Code code{};
    float score{};
    bool brief{};
};

// Position is useful even for an unseen combination. For instance, 小 is
// common at the beginning of a two-character given name but rare at the end.
inline float position(wchar_t ch,Position pos) {
    constexpr Text singles=L"伟芳娜敏静丽强磊军洋勇薇杰娟涛明超秀英霞平华红刚建国文欣峰斌鹏宇艳婷玲雪琪辉";
    constexpr Text first=L"晓小文子梓雨宇佳嘉家思明建志天国伟俊海一玉诗美欣雪若梦书世浩泽清晨雅新永东可向博";
    constexpr Text last=L"明华红伟军杰国平峰龙强博芳丽婷梅霞英亮涛文辉飞怡欣萱轩涵阳航辰宇然远铭恒鸣敏玲晨楠曦瑶";
    auto common=pos==Position::First?first:pos==Position::Last?last:singles;
    auto n=common.find(ch);
    if(n==common.npos)return 0.f;
    return n<12?1.8f:1.1f;
}

// Short patterns share evidence across surnames. There is no rule for a
// whole input, so a different spelling cannot inject a similarly named word.
inline float pair(wchar_t first,wchar_t last) {
    if(first==last && Text(L"婷婷静丽芳晶丹珊文玲洋莹欣欢敏红晓雪伟燕琳明娜慧媛冰倩萌佳").find(first)!=Text::npos)
        return 3.8f;
    struct Pattern {Text starts,ends;};
    static constexpr Pattern groups[]{
        {L"晓小",L"明红芳华军丽伟敏强峰东雨燕霞龙玲莉林亮杰雪梅刚平"},
        {L"建",L"国军华明平新伟民强峰斌辉东成文刚"},
        {L"国",L"强华庆军平栋荣伟明良辉"},
        {L"志",L"强伟远明勇刚鹏辉诚高军成文"},
        {L"文",L"博杰静华斌涛轩婷雅明辉强浩慧君"},
        {L"子梓",L"豪涵轩萱欣怡辰睿皓阳琪恒瑜墨航俊杰铭晨然"},
        {L"思",L"远源雨琪涵宇佳敏睿怡妍悦齐洋颖"},
        {L"佳嘉",L"怡欣琪宁轩豪明慧伟敏丽琦乐俊文美"},
        {L"雨宇",L"辰晨涵航轩欣婷琪泽桐阳彤杰馨晴薇凡"},
        {L"一",L"鸣帆诺凡然航博笑心佳"},
        {L"雪",L"梅琴峰莲莹婷莉华玲晴"},
        {L"天",L"宇明翔佑乐一成阳浩赐"},
        {L"玉",L"兰梅华珍芳英霞琴玲洁林龙凤明"},
        {L"诗",L"涵琪雨婷怡韵雅雯悦"},
        {L"新永",L"华明军辉强生平安胜红伟刚杰"},
        {L"明",L"辉亮俊杰华珠慧月阳轩远宇浩"},
        {L"海",L"燕涛英洋峰军波龙强明玲平东霞华荣"},
        {L"俊",L"杰豪峰伟华明涛宇辉浩鹏"},
        {L"欣",L"怡悦妍然雨彤雅琪月"},
        {L"雅",L"婷静琴雯楠丽琪涵慧洁"},
        {L"梦",L"瑶婷琪洁涵欣雪雅雨"},
        {L"若",L"曦溪雨涵兰琳轩"},
        {L"晨",L"曦阳宇光轩雨"},
        {L"浩",L"然宇轩天洋杰"},
        {L"泽",L"宇林轩铭洋华雨"},
        {L"可",L"欣馨心儿乐"},
        {L"景",L"明辉文天轩"},
        {L"美",L"丽玲华英芳玉霞婷"},
        {L"春",L"华霞梅燕风雨阳晓生"},
        {L"清",L"华明雅峰云"},
        {L"伟",L"东强华杰峰明平"},
        {L"世",L"杰民豪明华伟强龙"}
    };
    for(auto& p:groups)if(p.starts.find(first)!=Text::npos && p.ends.find(last)!=Text::npos)
        return 3.6f;
    return 0;
}

template<class T,size_t N> struct Best {
    std::array<T,N> items{};
    unsigned count{};
    void add(const T& x) {
        if(count==N && items[count-1].score>=x.score)return;
        unsigned i=std::min<unsigned>(count,N-1);
        while(i && items[i-1].score<x.score){items[i]=items[i-1];--i;}
        items[i]=x;
        if(count<N)++count;
    }
    auto begin()const{return items.begin();}
    auto end()const{return items.begin()+count;}
};

inline Best<Letter,12> letters(const Lexicon& lex,Code code,Position pos,bool manual) {
    Best<Letter,12> result;
    if(code.empty() || code.size()>6)return result;
    const bool initial=(code.size()==1 && code.find_first_of("aeo")==Code::npos) ||
        code=="zh" || code=="ch" || code=="sh";
    for(auto& row:readings) {
        if(initial ? !row.code.starts_with(code): row.code!=code)continue;
        for(unsigned n=0;n<row.forms.size();++n) {
            auto ch=row.forms[n];
            float score=5.f+position(ch,pos)-1.05f*n-(initial?3.f:0.f);
            result.add({ch,row.code,score,initial});
        }
        if(!initial)break;
    }
    // Rare characters can be deliberately requested in name mode. Never
    // invent a name out of unrestricted dictionary characters in prose.
    if(manual && !initial && result.count<6) {
        unsigned seen=0;
        lex.visit(format::Full,code,[&](Hit h) {
            if(h.text.size()==1 && han(h.text) && h.count==1) {
                const auto ch=h.text.front();
                if(Text(L"的了和是我在会你不他她们这那有把将被到就都为要去给用还").
                    find(ch)==Text::npos && std::none_of(result.begin(),result.end(),[&](const Letter& x){return x.ch==ch;}))
                    result.add({ch,code,-3.f-float(seen),false});
            }
            return result.count<6 && ++seen<24;
        });
    }
    return result;
}

struct Tail {
    Letter first,last;
    float score;
    unsigned shortened;
};
using Tails=Best<Tail,28>;

inline Tails tails(const Lexicon& lex,Code code,unsigned boundaries,bool manual,bool inSentence) {
    Tails best;
    unsigned complete=0;
    if(!boundaries && code.size()<=6)lex.prefixes(code,complete);
    const bool single=(complete&(1u<<code.size()))!=0;
    for(size_t i=1;i<=std::min<size_t>(6,code.size());++i) {
        if(code.size()-i>6 || (boundaries&~(1u<<i)))continue;
        const auto pairGiven=i<code.size();
        auto a=letters(lex,code.substr(0,i),pairGiven?Position::First:Position::Single,manual);
        if(!pairGiven) {
            for(auto& x:a)if(manual || inSentence || !x.brief)best.add({x,{},x.score,unsigned(x.brief)});
        } else if(a.count) {
            auto b=letters(lex,code.substr(i),Position::Last,manual);
            for(auto& x:a)for(auto& y:b) {
                const unsigned brief=unsigned(x.brief)+unsigned(y.brief);
                if(!manual && !inSentence && brief>1)continue;
                float score=(x.score+y.score)*.72f+pair(x.ch,y.ch)-2.5f-brief;
                if(single)score-=5.f;
                best.add({x,y,score,brief});
            }
        }
    }
    return best;
}
}

// Explicit separators constrain surname and given-name boundaries. Initials
// are opt-in for the family, while the given part can have one short sound
// in a clear name context. Cache tails shared by families with equal width.
inline std::vector<Name> names(const Lexicon& lex,Code raw,bool manual,bool inSentence=false,
                               unsigned alternatives=1) {
    using namespace naming;
    std::vector<Name> out;
    if(raw.size()<2 || raw.size()>24 || raw.back()=='\'' || raw.front()=='\'')return out;
    std::array<char,24> plain{};
    unsigned n=0,breaks=0;
    for(auto c:raw) {
        if(c=='\'') {
            if(breaks&(1u<<n))return out;
            breaks|=1u<<n;
        } else if(c>='a' && c<='z')plain[n++]=c;
        else return out;
    }
    const Code key(plain.data(),n);
    if(!manual && n<4)return out;
    struct Pick {
        Text surname;
        const Surname* family;
        const Tail* tail;
        float score;
        bool brief;
    };
    Best<Pick,64> top;
    std::array<std::wstring_view,8> attested{};
    unsigned known=0;
    if(manual && !breaks)lex.visit(format::Full,key,[&](Hit hit){
        if(hit.weight<12.f)return false;
        if(hit.count>=2 && hit.count<=4)attested[known++]=hit.text;
        return known<attested.size();
    });
    std::array<Tails,11> cache;
    unsigned ready=0;
    unsigned abbreviatedFamilies=0;
    auto consider=[&](const Surname& f,Code start,bool brief) {
        const auto width=unsigned(start.size());
        if(width>=n || width>=cache.size() || n>width+12 || !key.starts_with(start))return;
        auto allowed=f.cut?(1u<<(brief?1:f.cut)):0u;
        if(((1u<<width)-1)&breaks&~allowed)return;
        if(!(ready&(1u<<width))) {
            cache[width]=tails(lex,key.substr(width),(breaks>>width)&~1u,manual,inSentence);
            ready|=1u<<width;
        }
        const auto order=brief?abbreviatedFamilies++:0;
        for(auto& tail:cache[width]) {
            auto base=tail.score+(f.cut?2.f:0.f)-(brief?9.f+1.1f*order:0.f)-6.f*tail.shortened;
            for(unsigned j=0;j<(f.cut?1:f.forms.size());++j) {
                auto surname=f.cut?f.forms:f.forms.substr(j,1);
                float score=base-(j?2.f+.8f*j:0.f);
                if(surname.back()==tail.first.ch && !tail.last.ch)score-=2.f;
                // Only an exact, attested reading gets lexical support.
                if(!brief && !tail.shortened && known)for(unsigned k=0;k<known;++k) {
                    auto word=attested[k];
                    if(word.size()==surname.size()+1+bool(tail.last.ch) && word.starts_with(surname) &&
                       word[surname.size()]==tail.first.ch && (!tail.last.ch || word.back()==tail.last.ch)) {
                        score+=2.4f;
                        break;
                    }
                }
                top.add({surname,&f,&tail,score,brief});
            }
        }
    };
    for(auto& family:families) {
        if(family.code.front()!=key.front())continue;
        consider(family,family.code,false);
        if(!manual)continue;
        consider(family,family.abbr,true);
        if(!family.cut && family.code.size()>2 && family.code[1]=='h')
            consider(family,family.code.substr(0,2),true);
    }
    out.reserve(manual?top.count:std::min(alternatives,top.count));
    for(auto& pick:top) {
        auto& a=*pick.tail;
        auto& f=*pick.family;
        std::wstring word(pick.surname);
        word+=a.first.ch;
        if(a.last.ch)word+=a.last.ch;
        if(std::any_of(out.begin(),out.end(),[&](auto& v){return v.word==word;}))continue;
        std::string abbr(f.abbr),full(f.code);
        full+=a.first.code;
        abbr+=a.first.code.front();
        if(a.last.ch){full+=a.last.code;abbr+=a.last.code.front();}
        out.push_back({std::move(word),std::move(abbr),std::move(full),pick.score,a.shortened+pick.brief});
        if(!manual && out.size()>=alternatives)break;
    }
    return out;
}
}
