#pragma once
#include "lexicon.hpp"

namespace baizhi::sentence {
constexpr int limit=24;

// These final particles can attach to a whole expression without a
// separate corpus entry for every combination, e.g. 可以 + 呀 / 啦.
inline bool particle(std::wstring_view word) {
    // A bare a/o is also a common unfinished final or doubled key.
    return word.size()==1 && std::wstring_view(L"呀啦呢吗嘛吧哟呗哇哈哒").find(word[0])!=word.npos;
}

// A boundary stores three distinct last words. Predecessors point only into
// finalized earlier rows. All text views refer to the dictionary or literals.
struct Join {
    const Join* prev{};
    std::wstring_view word;
    float score{};
};
struct Endings {
    Join path[3]{};
    unsigned count=0;
    void offer(Join item) {
        unsigned pos=count;
        if (pos==std::size(path) && path[pos-1].score>=item.score) return;
        for (unsigned j=0;j<count;++j) if (path[j].word==item.word) {
            if (path[j].score>=item.score) return;
            pos=j;
            break;
        }
        if (pos==count && count<std::size(path)) ++count;
        while (pos && path[pos-1].score<item.score) {
            if (pos<std::size(path)) path[pos]=path[pos-1];
            --pos;
        }
        if (pos<std::size(path)) path[pos]=item;
    }
};
inline std::wstring materialize(const Join& last) {
    const Join* parts[limit]{};
    int n=0;
    size_t length=0;
    for (auto* hit=&last;hit->prev;hit=hit->prev) {
        if (n>=limit) return {};
        parts[n++]=hit;
        length+=hit->word.size();
    }
    std::wstring text;
    text.reserve(length);
    while (n) text+=parts[--n]->word;
    return text;
}

// Compact collocations disambiguate common homophones and abbreviations.
// A rule applies at any matching word boundary, not just at sentence end.
inline float relation(std::wstring_view left,std::wstring_view right) {
    if (left.empty() || right.empty()) return 0;
    auto after=[&](std::initializer_list<std::wstring_view> suffixes) {
        for (auto end:suffixes) if (left.ends_with(end)) return true;
        return false;
    };
    switch (right.front()) {
    case L'开':
        if (right.starts_with(L"开会") && after({L"线上",L"线下",L"一起",L"点",L"去",L"会议室",L"公司",L"下午",L"准备"})) return 6;
        if (right.starts_with(L"开户") && after({L"银行",L"证券",L"基金",L"股票",L"办理"})) return 7;
        if (right.starts_with(L"开发") && after({L"软件",L"产品",L"程序",L"前端",L"后端"})) return 5;
        break;
    case L'发':
        if (right.starts_with(L"发给") && after({L"纪要",L"文件",L"链接",L"照片",L"地址",L"资料",L"消息",L"报告",L"截图",L"方案",L"文档",L"位置",L"邮件",L"表格",L"代码"})) return 7;
        break;
    case L'去':
        if (after({L"一起",L"想",L"要",L"准备",L"时候"})) return 4;
        break;
    case L'吃':
        if (right.starts_with(L"吃饭") && after({L"去",L"一起",L"下班",L"回家",L"出来",L"晚上",L"中午"})) return 8;
        if (right.starts_with(L"吃") && after({L"一起",L"想",L"咱们"})) return 3;
        break;
    case L'冰':
        if (right.starts_with(L"冰淇淋") && after({L"吃",L"买",L"想要",L"一个"})) return 6;
        break;
    case L'看':
        if (right.starts_with(L"看电影") && after({L"一起",L"想",L"去",L"打算",L"晚上"})) return 5;
        break;
    case L'电':
        if (right.starts_with(L"电影") && after({L"看",L"这部",L"那部",L"一部"})) return 6;
        break;
    case L'前':
        if (right==L"前" && after({L"上班",L"开会",L"下班",L"出发",L"睡觉",L"放假",L"点"})) return 5;
        break;
    case L'吧':
        if (after({L"电影",L"散步",L"饭",L"回家",L"去",L"东西",L"再说",L"休息",L"聊",L"玩",L"试试"})) return 7;
        break;
    case L'不':
        if (right.starts_with(L"不去") && after({L"就",L"还是",L"今天",L"明天",L"可能",L"暂时"})) return 8;
        if (after({L"就",L"我",L"能"})) return 4;
        break;
    case L'了':
        if (after({L"门",L"到",L"去",L"完",L"班",L"好",L"收到",L"看见",L"到家",L"明白"})) return 5;
        break;
    case L'知':
        if (after({L"想",L"想要",L"希望",L"已经",L"应该",L"不"}) && right.starts_with(L"知道")) return 7;
        break;
    case L'直':
        if (left.ends_with(L"想") && right.starts_with(L"直到")) return -7;
        break;
    case L'帮':
        if (right.starts_with(L"帮助") && after({L"你的",L"您的",L"需要",L"提供"})) return 6;
        break;
    case L'纪':
        if (right.starts_with(L"纪要") && left.ends_with(L"会议")) return 7;
        break;
    case L'进':
        if (right.starts_with(L"进度") && after({L"工作",L"开发",L"项目",L"目前"})) return 6;
        break;
    case L'联':
        if (right.starts_with(L"联系") && after({L"保持",L"随时",L"及时",L"直接"})) return 6;
        break;
    case L'链':
        if (right.starts_with(L"链接") && after({L"下载",L"分享",L"发送",L"网页",L"这个"})) return 5;
        break;
    case L'回':
        if (right.starts_with(L"回家") && after({L"下班",L"一起",L"早点",L"准备",L"晚上"})) return 6;
        if (right.starts_with(L"回复") && after({L"稍后",L"尽快",L"及时",L"记得"})) return 6;
        break;
    case L'怎':
        if (right.starts_with(L"怎么样") && after({L"天气",L"感觉",L"最近",L"效果"})) return 6;
        break;
    case L'天':
        if (right.starts_with(L"天气") && after({L"今天",L"明天",L"后天",L"查询"})) return 5;
        break;
    case L'设':
        if (right.starts_with(L"设置") && after({L"系统",L"输入法",L"打开"})) return 5;
        break;
    case L'安':
        if (right.starts_with(L"安全") && after({L"注意",L"网络",L"数据",L"信息"})) return 6;
        if (right.starts_with(L"安排") && after({L"工作",L"时间",L"行程",L"统一"})) return 5;
        break;
    case L'分':
        if (right.starts_with(L"分析") && after({L"数据",L"问题",L"原因",L"需求"})) return 6;
        break;
    case L'见':
        if (right.starts_with(L"见面") && after({L"一起",L"晚上",L"明天",L"时候",L"点"})) return 5;
        break;
    }
    return 0;
}

// Expand a tail only after the user has started typing its spelling. No
// passive post-commit prompt, no completion across an explicit separator.
struct Completion { std::wstring_view word; std::string_view pinyin, initials; };
inline constexpr Completion endings[] {
    {L"开会","kaihui","kh"},{L"开户","kaihu","kh"},{L"开发","kaifa","kf"},
    {L"发给我","fageiwo","fgw"},{L"吃饭吧","chifanba","cfb"},{L"不去了","buqule","bql"},
    {L"冰淇淋","bingqilin","bql"},{L"纪要","jiyao","jy"},{L"进度","jindu","jd"},
    {L"联系","lianxi","lx"},{L"链接","lianjie","lj"},{L"回家","huijia","hj"},
    {L"回复","huifu","hf"},{L"怎么样","zenmeyang","zmy"},{L"天气","tianqi","tq"},
    {L"设置","shezhi","sz"},{L"安全","anquan","aq"},{L"安排","anpai","ap"},
    {L"分析","fenxi","fx"},{L"见面","jianmian","jm"},{L"帮助","bangzhu","bz"},
    {L"电影","dianying","dy"},{L"看电影","kandianying","kdy"},{L"吧","ba","b"}
};
inline std::wstring_view complete(std::wstring_view left,std::string_view last) {
    if (left.empty() || last.empty() || last.size()>10) return {};
    for (auto& term:endings) {
        if (term.pinyin.front()!=last.front()) continue;
        if (!term.pinyin.starts_with(last) && !term.initials.starts_with(last)) continue;
        if (relation(left,term.word)>=5.f) return term.word;
    }
    return {};
}
}
