#pragma once
#include "lexicon.hpp"

namespace qing {
// Suggestions enter the same pool as ordinary conversions, only while the
// user is typing a compatible prefix. Never read the host's document text.
inline void continuations(const Lexicon& lex,const Habits& habits,std::wstring_view prior,
                          std::string_view raw,std::vector<Candidate>& pool) {
    if (prior.empty() || raw.empty() || raw.size()>30 || raw.find('\'')!=raw.npos) return;
    const unsigned used=unsigned(raw.size());
    habits.continuations(prior,lex.size(),[&](unsigned record,unsigned count) {
        auto word=lex.recover(record);
        auto reading=lex.pronunciation(record,word);
        if (reading.empty() || reading.front()!=raw.front()) return;
        std::string full,shortCode;
        bool first=true;
        for (auto ch:reading) {
            if (ch==L'\'') {first=true; continue;}
            full+=char(ch);
            if (first) shortCode+=char(ch);
            first=false;
        }
        if (!full.starts_with(raw) && !shortCode.starts_with(raw)) return;
        const float score=13.5f + std::min(8u,count)*1.4f;
        pool.push_back({std::wstring(word),used,score,record});
    });
    // Add frequent collocations without changing the offsets of old learned
    // phrases in qing.lex. Keep single-key suggestions behind deliberate picks.
    struct Pair { std::wstring_view before,word; std::string_view full,shortCode; };
    static constexpr Pair pairs[]{
        {L"今天",L"天气","tianqi","tq"}, {L"今天",L"下午","xiawu","xw"},
        {L"明天",L"早上","zaoshang","zs"}, {L"明天",L"见","jian","j"},
        {L"今天天气",L"怎么样","zenmeyang","zmy"}, {L"天气",L"预报","yubao","yb"},
        {L"周末",L"愉快","yukuai","yk"}, {L"生日",L"快乐","kuaile","kl"},
        {L"新年",L"快乐","kuaile","kl"}, {L"新春",L"快乐","kuaile","kl"},
        {L"一路",L"平安","pingan","pa"}, {L"注意",L"安全","anquan","aq"},
        {L"早点",L"休息","xiuxi","xx"}, {L"路上",L"小心","xiaoxin","xx"},
        {L"下班",L"回家","huijia","hj"}, {L"一起",L"吃饭","chifan","cf"},
        {L"到了",L"告诉我","gaosuwo","gsw"}, {L"收到",L"谢谢","xiexie","xx"},
        {L"谢谢",L"大家","dajia","dj"}, {L"感谢",L"支持","zhichi","zc"},
        {L"麻烦",L"帮忙","bangmang","bm"}, {L"请",L"查收","chashou","cs"},
        {L"请",L"稍等","shaodeng","sd"}, {L"请问",L"一下","yixia","yx"},
        {L"你好",L"世界","shijie","sj"}, {L"您好",L"请问","qingwen","qw"},
        {L"北京",L"大学","daxue","dx"}, {L"中国",L"银行","yinhang","yh"},
        {L"交通",L"银行","yinhang","yh"}, {L"招商",L"银行","yinhang","yh"},
        {L"项目",L"进度","jindu","jd"}, {L"会议",L"纪要","jiyao","jy"},
        {L"会议",L"时间","shijian","sj"}, {L"工作",L"安排","anpai","ap"},
        {L"需求",L"评审","pingshen","ps"}, {L"代码",L"评审","pingshen","ps"},
        {L"产品",L"经理","jingli","jl"}, {L"公司",L"地址","dizhi","dz"},
        {L"手机",L"号码","haoma","hm"}, {L"快递",L"单号","danhao","dh"},
        {L"收货",L"地址","dizhi","dz"}, {L"发票",L"抬头","taitou","tt"},
        {L"白纸",L"输入法","shurufa","srf"}, {L"输入法",L"设置","shezhi","sz"},
        {L"拼音",L"输入法","shurufa","srf"}, {L"个人",L"词库","ciku","ck"},
        {L"软件",L"开发","kaifa","kf"}, {L"操作",L"系统","xitong","xt"},
        {L"数据",L"分析","fenxi","fx"}, {L"用户",L"体验","tiyan","ty"},
        {L"网络",L"连接","lianjie","lj"}, {L"下载",L"链接","lianjie","lj"},
        {L"安装",L"完成","wancheng","wc"}, {L"版本",L"更新","gengxin","gx"}
    };
    for (auto& pair:pairs) {
        if (pair.full.front()!=raw.front() || !prior.ends_with(pair.before) ||
            (!pair.full.starts_with(raw) && !pair.shortCode.starts_with(raw))) continue;
        float score=raw.size()==1 ? 13.2f : raw==pair.shortCode || raw==pair.full ? 19.f : 16.f;
        unsigned record=0;
        lex.visit(format::Full,pair.full,[&](Hit hit) {
            if (hit.text!=pair.word) return true;
            record=hit.record;
            return false;
        });
        pool.push_back({std::wstring(pair.word),used,score,record});
    }
}
}
