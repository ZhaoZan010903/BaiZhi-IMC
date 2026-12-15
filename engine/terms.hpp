#pragma once
#include "lexicon.hpp"
#include "lookup.hpp"
namespace baizhi {
// Supplement the base dictionary without changing its record offsets. This
// preserves the references to phrases learned with the previous release.
struct Term {const char *full,*initials; const wchar_t* word;};
inline constexpr Term terms[]{
    {"duola","",L"哆啦"},{"duolaameng","dlam",L"哆啦A梦"},{"duolameng","",L"哆啦A梦"},
    {"bzhan","",L"B站"},{"upzhu","",L"UP主"},
    {"ashare","",L"A股"},{"agu","",L"A股"},{"pitu","",L"P图"},
    {"upan","",L"U盘"},{"usbjiekou","",L"USB 接口"},
    {"cyuyan","",L"C语言"},
    {"wifimima","",L"Wi-Fi 密码"},
    {"pptmuban","",L"PPT 模板"},{"pdfwenjian","",L"PDF 文件"},
    {"baizhishurufa","bzsrf",L"白纸输入法"},
    {"quanbanjiao","qbj",L"全半角"},{"zhongyingwenbiaodian","zywbd",L"中英文标点"},
    {"yingwenbiaodian","ywbd",L"英文标点"},{"zhongwenbiaodian","zwbd",L"中文标点"},
    {"yonghuciku","yhck",L"用户词库"},
    {"gerenciku","grck",L"个人词库"},{"zidingyiduanyu","zdydy",L"自定义短语"},
    {"zidingyiciku","zdyck",L"自定义词库"},{"zidongxuexi","zdxx",L"自动学习"},
    {"cikudaoru","ckdr",L"词库导入"},{"cikudaochu","ckdc",L"词库导出"},
    {"biaoqingbao","bqb",L"表情包"},{"biaoqingfuhao","bqfh",L"表情符号"},
    {"yijianfuzhi","yjfz",L"一键复制"},{"shoudaoqinghuifu","sdqhf",L"收到请回复"},
    {"shoudaoxiexie","sdxx",L"收到谢谢"},
    {"wandianhuifu","wdhf",L"晚点回复"},
    {"wozaikaihui","wzkh",L"我在开会"},
    {"dengwoyixia","dwyx",L"等我一下"},{"buzhaoji","bzj",L"不着急"},
    {"yihuierjian","yhej",L"一会儿见"},{"chufale","cfl",L"出发了"},{"yijingdaole","yjdl",L"已经到了"},
    {"shoudaolema","sdlm",L"收到了吗"},
    {"gangmangwan","ggmw",L"刚忙完"},
    {"gongzuoqun","gzq",L"工作群"},{"xiangmuqun","xmq",L"项目群"},
    {"huiyijiyao","hyjy",L"会议纪要"},{"xiangmujindu","xmjd",L"项目进度"},
    {"xuqiupingshen","xqps",L"需求评审"},
    {"daibanshixiang","dbsx",L"待办事项"},
    {"jinzhantongbu","jztb",L"进展同步"},
    {"mingtianzaishuo","mtzs",L"明天再说"},{"shoukuanma","skm",L"收款码"},
    {"kuaididanhao","kddh",L"快递单号"},{"dingdanhao","ddh",L"订单号"},
    {"fapiaotaitou","fptt",L"发票抬头"},
    {"dizhifageiwo","dzfgw",L"地址发给我"},{"beiwanglu","bwl",L"备忘录"},
    {"gaoxingneng","gxn",L"高性能"},
    {"bendibushu","bdbs",L"本地部署"},
    {"yonghutiyan","yhty",L"用户体验"},
    {"xiugailuoji","xglj",L"修改逻辑"},
    {"yuanmafenxi","ymfx",L"源码分析"},{"banbenhuigun","bbhg",L"版本回滚"},
    {"fuwuqidizhi","fwqdz",L"服务器地址"},
    {"yunyuansheng","yys",L"云原生"},{"jiankonggaojing","jkgj",L"监控告警"},
    {"weifuwu","wfw",L"微服务"},
    {"shujukulianjie","sjklj",L"数据库连接"},{"shujufenxi","sjfx",L"数据分析"},
    {"banbenkongzhi","bbkz",L"版本控制"},{"daimapingshen","dmps",L"代码评审"},
    {"yuanmaku","ymk",L"源码库"},{"yuanchengzhuomian","yczm",L"远程桌面"},
    {"youhuaxingneng","yhxn",L"优化性能"},{"qianhouduan","qhd",L"前后端"},
    {"lianghuajiaoyi","lhjy",L"量化交易"},{"lianghuatouzi","lhtz",L"量化投资"},
    {"fengxianguanli","fxgl",L"风险管理"},{"zichanpeizhi","zcpz",L"资产配置"},
    {"genzongwucha","gzwc",L"跟踪误差"},
    {"huicebaogao","hcbg",L"回测报告"},{"jiaoyicelue","jycl",L"交易策略"},
    {"lishishuju","lssj",L"历史数据"},
    {"zuidahuiche","zdhc",L"最大回撤"},
    {"nianhuashouyilv","nhsyl",L"年化收益率"},{"zijinfeilv","zjfl",L"资金费率"},
    {"gupiaoshichang","gpsc",L"股票市场"},{"zhishujijin","zsjj",L"指数基金"},
    {"xiaohongshu","xhs",L"小红书"},{"shipinhao","sph",L"视频号"},
    {"pengyouquan","pyq",L"朋友圈"},{"gongzhonghao","gzh",L"公众号"},
    {"lianjiefageiwo","ljfgw",L"链接发给我"},{"yijiansanlian","yjsl",L"一键三连"},
    {"youyishuoyi","yysy",L"有一说一"},
    {"juejuezi","jjz",L"绝绝子"},{"qingxujiazhi","qxjz",L"情绪价值"},
    {"songchigan","scg",L"松弛感"},
    {"youdiandongxi","yddx",L"有点东西"},
    {"wangluoreci","wlrc",L"网络热词"},
    {"zhuyelianjie","zylj",L"主页链接"},
    {"youdianyisi","ydys",L"有点意思"},
    {"windows","",L"Windows"},{"github","",L"GitHub"},{"gitlab","",L"GitLab"},
    {"python","",L"Python"},{"excel","",L"Excel"},{"powerpoint","",L"PowerPoint"},
    {"wechat","",L"WeChat"},{"iphone","",L"iPhone"},{"macos","",L"macOS"},
    {"javascript","",L"JavaScript"},{"typescript","",L"TypeScript"},{"cpp","",L"C++"},
    {"vscode","",L"VS Code"},{"wifi","",L"Wi-Fi"},{"emoji","",L"Emoji"}
};
inline constexpr LetterIndex<std::size(terms)*2> termIndex([](size_t i) {
    return i%2 ? terms[i/2].initials : terms[i/2].full;
});
inline void supplement(std::string_view key,std::vector<Candidate>& choices,bool english=true) {
    if(key.size()<3) return;
    for(auto i=termIndex.first(key);i;i=termIndex.next[i]) {
        const auto& t=terms[(i-1)/2];
        if(!english && t.word[0]<128) continue;
        bool full=(i%2)!=0;
        if(key!=(full ? t.full : t.initials)) continue;
        if(std::any_of(choices.begin(),choices.end(),[&](auto& c){return c.text==t.word;})) continue;
        size_t n=(!choices.empty() && choices.front().score>21) ? 1 : 0;
        if(!full) n=std::min<size_t>(n+1,choices.size());
        choices.insert(choices.begin()+n,{t.word,unsigned(key.size()),18.5f});
    }
}
}
