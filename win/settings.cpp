#include <baizhi/version.h>
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include "modes.hpp"
#include "game_chat.hpp"
#include "adaptive.hpp"
#include "personal.hpp"
#include "dictionary_launcher.hpp"
#include "paper.hpp"
#include "preview_profile.hpp"
#include "../build/trends-info.hpp"

namespace {
using namespace paper;
using baizhi::Modes;
constexpr int width=818,height=556;
constexpr const wchar_t* titles[]{L"输入方案",L"候选与学习",L"标点与显示",L"快捷键",L"智能输入",L"我的习惯",L"游戏聊天"};
constexpr int pages=int(std::size(titles));
constexpr const wchar_t* notes[]{
    L"选择熟悉的打字方式。切换方案会保留各自的选词习惯。",
    L"只在本机学习确认过的选词。翻页、取消或按 Enter 原样输入都不会训练。",
    L"中英文可以各用一套标点。输入数字时，保留小数点和时间分隔符。",
    L"切换中英文时，白纸仍然是当前输入法。",
    L"推荐位置可调。同音词会按语境排序，右键候选词可以置顶、降权或隐藏。",
    L"只列出短码、英文和手动规则。词语关联和神经网络权重不保存为逐句记录。",
    L"在游戏聊天框中使用中文。游戏接管候选时，由游戏显示选词列表。"
};
enum Action { nav, choose, flip, editor, reset, clearWeights, moveList, removeRule, clearLearning, clearRules,
              addGame, removeGame };
struct Control { RectF area; Action action; unsigned mask,value; };
struct Panel {
    HWND window{};
    Modes modes;
    baizhi::game_chat::Programs games;
    baizhi::Personal memory;
    std::vector<baizhi::Personal::Rule> records;
    unsigned offset{};
    void refreshRecords() {
        records.clear();
        if(!memory && !testing) memory.open({});
        memory.list([&](const auto& r){records.push_back(r);});
        std::sort(records.begin(),records.end(),[](const auto& a,const auto& b){
            if(a.kind!=b.kind) return a.kind<b.kind;
            if(a.key()!=b.key()) return a.key()<b.key();
            return a.count>b.count;
        });
        if(offset>=records.size()) offset=records.empty()?0:unsigned((records.size()-1)/5)*5;
    }
    int page=0,hot=-1,pressed=-1,focus=-1;
    std::vector<Control> controls;
    float scale=1;
    bool testing=false,preview=false;

    void render(Graphics& g) {
        g.Clear(Color::White);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        auto flags=modes.flags();
        controls.clear();
        const Color light(239,245,255),muted(95,114,145),hair(225,232,244);
        const Color active(220,233,255),bg(247,249,253);
        auto fill=[&](RectF r,float radius,Color color) {
            SolidBrush brush(color);
            box(g,r,radius,brush);
        };
        auto add=[&](RectF r,Action action,unsigned mask=0,unsigned value=0) {
            int id=int(controls.size());
            controls.push_back({r,action,mask,value});
            return id;
        };
        auto cue=[&](int id) {
            auto rect=controls[id].area;
            if (id==pressed || id==hot) fill(rect,9,id==pressed ? Color(40,31,89,235) : Color(16,31,89,235));
            if (id==focus) {
                Pen border(blue,1.4f);
                SolidBrush clear(Color(0,0,0,0));
                box(g,rect,9,clear,&border);
            }
        };
        SolidBrush side(Color(244,247,253));
        g.FillRectangle(&side,0,0,198,height);
        auto transform=g.Save();
        g.TranslateTransform(-31.f,13.f);
        g.ScaleTransform(.126f,.126f);
        plane(g);
        g.Restore(transform);
        text(g,L"白纸输入法",73,40,18,ink,true);
        const wchar_t* glyphs[]{L"拼",L"词",L"显",L"键",L"智",L"习",L"游"};
        for (int i=0;i<pages;++i) {
            float y=86+51.f*i;
            RectF rect{15,y,168,44};
            int id=add(rect,nav,0,i);
            bool current=i==page;
            if (current) fill(rect,11,active);
            cue(id);
            Color shade=current?blue:gray;
            fill({30,y+10,24,24},6,current?blue:Color(226,233,245));
            text(g,glyphs[i],42,y+21,14,current?Color(Color::White):shade,true,true);
            text(g,titles[i],67,y+21,15,shade,current);
        }
        int clear=add({18,height-94,159,38},reset);
        cue(clear);
        text(g,L"恢复默认设置",31,height-76,14,gray);
        text(g,preview?L"离线试打   /   " BAIZHI_VERSION_W:L"白纸   /   " BAIZHI_VERSION_W,31,height-34,13,muted);
        text(g,titles[page],230,43,24,ink,true);
        text(g,notes[page],231,79,13,muted);
        auto row=[&](float y,const wchar_t* name,const wchar_t* desc) {
            fill({229,y,557,page==1 ? 46.f : 66.f},11,bg);
            text(g,name,248,y+(page==1 ? 13 : 21),15,ink,true);
            text(g,desc,248,y+(page==1 ? 32 : 45),13,muted);
        };
        auto options=[&](float y,unsigned mask,const wchar_t* a,const wchar_t* b) {
            fill({585,y+13,184,40},10,Color(231,237,247));
            for (int i=0;i<2;++i) {
                bool selected=!!(flags&mask)==bool(i);
                RectF r{588+i*89.f,y+16,89,34};
                int id=add(r,choose,mask,i ? mask : 0);
                if (selected) fill(r,8,Color::White);
                cue(id);
                text(g,i ? b : a,r.X+44,y+32,14,selected?blue:gray,selected,true);
            }
        };
        auto toggle=[&](float y,const wchar_t* name,const wchar_t* desc,unsigned inverted) {
            row(y,name,desc);
            bool model=inverted==Modes::NoAdaptive;
            bool paused=model && (flags&Modes::NoLearning);
            RectF rect=model ? RectF{694,y,92,46} : RectF{229,y,557,page==1 ? 46.f : 66.f};
            if (!paused) cue(add(rect,flip,inverted));
            if(page==1) y-=10;
            bool on=!paused && !(flags&inverted);
            fill({710,y+21,46,25},12.5f,on?blue:paused?Color(215,222,235):Color(166,181,204));
            SolidBrush white(Color::White);
            g.FillEllipse(&white,on?733.f:713.f,y+24,19.f,19.f);
        };
        switch(page) {
        case 0: {
            const wchar_t* names[]{L"全拼",L"小鹤双拼",L"自然码双拼",L"五笔 86"};
            const wchar_t* letters[]{L"nihao",L"nihc",L"nihk",L"wqvb"};
            text(g,L"打出「你好」",231,119,14,ink,true);
            for (int i=0;i<4;++i) {
                bool on=i==int(modes.scheme());
                RectF rect{229+i*141.f,141,134,83};
                int id=add(rect,choose,Modes::Scheme,i<<5);
                fill(rect,12,on?light:bg);
                if (on) {
                    Pen border(blue,1.5f);
                    SolidBrush transparent(Color(0,0,0,0));
                    box(g,rect,12,transparent,&border);
                }
                cue(id);
                text(g,names[i],rect.X+67,165,15,on?blue:ink,true,true);
                text(g,letters[i],rect.X+67,198,18,on?blue:gray,false,true,L"Consolas");
            }
            row(246,L"默认语言",L"输入时，点击「中 / A」可以切换语言。");
            options(246,Modes::StartEnglish,L"中文",L"English");
            row(321,L"输出字形",L"繁体使用 Windows 本地字形转换。");
            options(321,Modes::Traditional,L"简体",L"繁體");
            row(396,L"字符宽度",L"英文字母、数字和空格的宽度。");
            options(396,Modes::Wide,L"半角  Hi",L"全角  Ｈｉ");
            break;
        }
        case 1: {
            toggle(96,L"知我 · 记住选词习惯",L"常选的词往前排。关闭后暂停所有个性化排序，保留已有记录。",Modes::NoLearning);
            toggle(146,L"边打边学",flags&Modes::NoLearning ? L"已暂停。开启「记住选词习惯」后可用。" :
                   L"根据改选、短码与上下文调整推荐顺序。",Modes::NoAdaptive);
            int clearModel=add({580,153,107,32},clearWeights);
            fill(controls[clearModel].area,8,light);
            cue(clearModel);
            text(g,L"重置权重",634,168,13,blue,true,true);
            toggle(196,L"承上 · 根据上文联想",L"选完「邮」或「照」，再打 xiang，优先显示「箱」或「相」。",Modes::NoContext);
            toggle(246,L"成句 · 长句联想",L"全拼和简拼混着打，结合句子里的词推测后半句。",Modes::NoLongSentences);
            toggle(296,L"拾字 · 全拼纠错",L"修正多打、漏打、邻键和颠倒的字母，保留原始按键。",Modes::NoCorrection);
            toggle(346,L"全拼模糊音",L"尝试 z / zh、an / ang、n / l、f / h 等读音。",Modes::NoFuzzy);
            const auto info=std::wstring(L"全拼可用，随版本离线更新。词表日期  ")+trendsReviewed;
            toggle(396,L"本地热梗词库",info.c_str(),Modes::NoTrends);
            row(446,L"个人词库",L"用全拼、简拼或混拼调出自己的短语。");
            int id=add({640,452,124,34},editor);
            fill(controls[id].area,9,light);
            cue(id);
            text(g,L"管理词库  ›",702,468,14,blue,true,true);
            break;
        }
        case 2:
            row(107,L"中文状态下的标点",L"输入句号时，使用「。」或「.」。");
            options(107,Modes::EnglishMarks,L"中文",L"英文");
            row(182,L"英文状态下的标点",L"可以独立使用中文标点。");
            options(182,Modes::ChineseMarks,L"英文",L"中文");
            row(257,L"拼音位置",L"只显示在一个地方，避免重复。");
            options(257,Modes::Inline,L"候选栏",L"编辑框");
            if (preview) row(332,L"悬浮工具栏",L"离线试打使用窗口下方的工具栏，不影响系统版悬浮栏。");
            else toggle(332,L"悬浮工具栏",L"显示中英文、标点、全半角和表情入口。",Modes::HideBar);
            toggle(407,L"候选中的 Emoji",L"dianzan 带出 👍。全拼用 ve 点选、vx 搜索、vy 找颜文字。",Modes::NoEmoji);
            break;
        case 4: {
            constexpr unsigned values[]{Modes::Cautious,0,Modes::Eager};
            constexpr const wchar_t* labels[]{L"保守",L"均衡",L"积极"};
            constexpr const wchar_t* captions[]{L"优先第 3 位",L"优先第 2 位",L"允许高分词排首位"};
            for(unsigned i=0;i<3;i++) {
                bool active=(flags&Modes::Placement)==values[i];
                RectF r{229+i*189.f,106,179,65};
                fill(r,11,active?light:bg);
                int id=add(r,choose,Modes::Placement,values[i]);cue(id);
                text(g,labels[i],r.X+90,126,16,active?blue:ink,true,true);
                text(g,captions[i],r.X+90,150,13,active?blue:muted,false,true);
            }
            auto option=[&](int index,unsigned bit,const wchar_t* name,const wchar_t* desc,bool positive=false) {
                float x=229+284.f*(index%2),y=180+62.f*(index/2);
                RectF r{x,y,273,56};
                fill(r,10,bg);
                bool paused=(bit==Modes::NoNeural && (flags&(Modes::NoContext|Modes::NoAdaptive))) ||
                    (bit==Modes::NoTopics && (flags&(Modes::NoContext|Modes::NoNeural|Modes::NoAdaptive))) ||
                    (bit==Modes::NoDialogue && (flags&Modes::NoContext)) ||
                    (bit==Modes::Continuous && (flags&(Modes::NoContext|Modes::NoDialogue)));
                bool on=!paused && (bool(flags&bit)==positive);
                if(!paused) cue(add(r,flip,bit));
                text(g,name,x+14,y+17,14,ink,true);
                text(g,paused?L"已随上级选项暂停":desc,x+14,y+40,12,muted);
                fill({x+219,y+11,39,21},10.5f,on?blue:Color(166,181,204));
                SolidBrush white(Color::White);
                g.FillEllipse(&white,x+(on?239.f:222.f),y+14,15.f,15.f);
            };
            option(0,Modes::NoNeural,L"神经网络预测",L"分析连续输入，按语境推荐");
            option(1,Modes::NoShortcuts,L"个人短码",L"记住你常用的短码和选字");
            option(2,Modes::NoDialogue,L"续篇 · 跨句预测",L"按输入框隔离，最多参考 500 个字");
            option(3,Modes::Continuous,L"连续联想",L"句末显示建议，点击才上屏",true);
            option(4,Modes::NoNames,L"人名识别",L"识别姓氏和姓名语境");
            option(5,Modes::NoEnglish,L"英文补全",L"按输入的英文前缀补全");
            option(6,Modes::NoTypos,L"个人错键学习",L"参考你反复修正的字母组合");
            option(7,Modes::AutoSpace,L"中英文间加空格",L"连续选中中文、英文时生效",true);
            option(8,Modes::NoTopics,L"会意 · 话题识别",L"结合语境区分同音词和短语");
            fill({513,428,273,56},10,light);
            cue(add({513,428,273,56},nav,0,5));
            text(g,L"管理本机习惯与推荐记录  ›",649,455,14,blue,true,true);
            break;
        }
        case 5: {
            auto button=[&](float x,float y,float w,const wchar_t* title,Action action,unsigned index=0) {
                RectF rect{x,y,w,32};fill(rect,8,light);cue(add(rect,action,0,index));
                text(g,title,x+w/2,y+15,13,blue,true,true);
            };
            const auto info=L"推荐采纳  "+std::to_wstring(memory.total(true))+L" / "+std::to_wstring(memory.total(false))+
                L" 次       个人规则  "+std::to_wstring(records.size())+L" 条";
            fill({229,103,557,46},10,bg);text(g,info,243,126,14,ink,true);
            constexpr const wchar_t* kinds[]{L"",L"短码",L"固定",L"人名",L"隐藏",L"优先",L"降权",L"英文"};
            constexpr const wchar_t* schemes[]{L"全拼",L"小鹤",L"自然码",L"五笔"};
            for(unsigned i=offset;i<records.size() && i<offset+5;i++) {
                const auto& r=records[i];
                float y=159+44.f*(i-offset);
                fill({229,y,557,40},8,bg);
                text(g,kinds[r.kind],242,y+19,13,blue,true);
                text(g,schemes[r.scheme],293,y+19,12,muted);
                auto key=r.key().substr(0,14);
                text(g,std::wstring(key.begin(),key.end()),361,y+19,14,gray,false,false,L"Consolas");
                text(g,r.text().substr(0,11),507,y+19,14,ink,true);
                button(704,y+4,68,L"移除",removeRule,i);
            }
            if(records.empty()) {
                text(g,L"还没有保存的习惯",507,241,18,ink,true,true);
                text(g,L"右键某个候选词，就能把它固定到第一位。",507,275,14,muted,false,true);
            }
            text(g,L"统计按确认选词的次数计算，跳过推荐也计入总数。",231,403,12,muted);
            if(offset) button(626,388,76,L"上一页",moveList,offset-5);
            if(offset+5<records.size()) button(710,388,76,L"下一页",moveList,offset+5);
            button(229,450,142,L"重置自动学习",clearLearning);
            button(381,450,162,L"清空学习和手动规则",clearRules);
            text(g,L"保留个人词库和输入设置",567,465,13,muted);
            break;
        }
        case 6: {
            toggle(104,L"游戏聊天模式",L"组词时按回车选词，再按回车交给游戏。游戏内隐藏悬浮栏。",Modes::NoGameChat);
            fill({229,180,557,65},11,light);
            text(g,L"自动识别",248,200,14,blue,true);
            text(g,L"三角洲行动、魔兽世界、英雄联盟对局客户端，以及接管候选的程序。",248,224,13,ink);
            const auto count=games.names.size();
            const auto title=L"其他游戏   "+std::to_wstring(count)+L" / "+std::to_wstring(games.limit);
            text(g,title,231,274,15,ink,true);
            if(!preview && count<games.limit) {
                RectF rect{660,257,126,36};
                fill(rect,9,light);
                cue(add(rect,addGame));
                text(g,L"＋ 添加游戏",723,274,14,blue,true,true);
            }
            if(!count) {
                fill({229,304,557,134},11,bg);
                text(g,preview?L"试打版仅在预览窗口内生效":L"选择游戏主程序（.exe）",507,349,16,ink,true,true);
                text(g,preview?L"安装后，在系统版设置中添加其他游戏。":L"选游戏实际运行的程序。添加后，请重新打开游戏。",
                     507,383,14,muted,false,true);
            }
            for(unsigned i=0;i<count;++i) {
                float y=301+40.f*i;
                fill({229,y,557,37},8,bg);
                const auto& name=games.names[i];
                Font font(L"Microsoft YaHei UI",14,FontStyleRegular,UnitPixel);
                SolidBrush pen(ink);
                StringFormat style(StringFormat::GenericTypographic());
                style.SetLineAlignment(StringAlignmentCenter);
                style.SetFormatFlags(StringFormatFlagsNoWrap);
                style.SetTrimming(StringTrimmingEllipsisPath);
                g.DrawString(name.data(),INT(name.size()),&font,RectF(246,y,445,36),&style,&pen);
                cue(add({707,y+3,68,31},removeGame,0,i));
                text(g,L"移除",741,y+18,13,blue,true,true);
            }
            text(g,L"只在本机保存程序文件名。能否输入中文取决于游戏对 Windows 文本服务的支持。",231,478,12,muted);
            break;
        }
        default: {
            toggle(107,L"轻按 Shift 切换中英文",L"关闭后仍可点击悬浮栏的「中 / A」。",Modes::NoShift);
            toggle(182,L"时间和日期快捷输入",L"sj 时间、rq 日期、xq 星期、dt 日期时间、ts 时间戳。",Modes::NoQuick);
            struct Shortcut {const wchar_t *name,*keys;};
            constexpr Shortcut shortcuts[]{
                {L"编辑拼音（普通全拼，可直接点拼音行）",L"F2"},
                {L"人名候选（全拼组词中）",L"Ctrl + Shift + N"},
                {L"切换拼音显示位置（组词中）",L"Ctrl + Shift + P"},
                {L"打开表情",L"Ctrl + Shift + E"},
                {L"中英文标点",L"Ctrl + ."},
                {L"全角与半角",L"Shift + 空格"},
                {L"夹入大写字母",L"Shift + A … Z"},
                {L"按原样输入字母（游戏聊天中确认候选）",L"Enter"}
            };
            float y=270;
            for(const auto& shortcut:shortcuts) {
                text(g,shortcut.name,233,y,14,ink);
                fill({609,y-12,172,25},7,bg);
                text(g,shortcut.keys,695,y,14,gray,true,true);
                y+=29;
            }
        }}
        Pen line(hair,1);
        g.DrawLine(&line,230,500,785,500);
        SolidBrush dot(Color(16,157,116));
        g.FillEllipse(&dot,233,524,7,7);
        text(g,preview ? L"仅用于本机试打，设置和学习记录与系统版分开保存。" :
                         page==6 ? L"保存到本机，重新打开游戏后应用程序列表生效。" :
                         L"自动保存到本机，下次开始输入时生效。",250,527,13,muted);
    }

    void changed() { InvalidateRect(window,nullptr,FALSE); }
    void editGames(Action action,unsigned index) {
        if(preview) return;
        auto updated=games;
        if(action==addGame) {
            if(testing) updated.append(L"TestClient.exe");
            else {
                std::vector<wchar_t> path(32768);
                OPENFILENAMEW file{};
                file.lStructSize=sizeof(file);
                file.hwndOwner=window;
                file.lpstrTitle=L"选择实际运行的游戏主程序";
                file.lpstrFilter=L"游戏程序 (*.exe)\0*.exe\0\0";
                file.lpstrFile=path.data();
                file.nMaxFile=DWORD(path.size());
                file.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_HIDEREADONLY;
                if(!GetOpenFileNameW(&file)) return;
                auto name=baizhi::game_chat::basename(path.data());
                if(!updated.append(name)) {
                    const auto message=baizhi::game_chat::builtIn(name) || games.contains(name)
                        ? L"此程序已在游戏列表中，无需再次添加。" : L"无法添加，请选择有效的 .exe 文件。";
                    MessageBoxW(window,message,L"白纸输入法",MB_ICONINFORMATION);
                    return;
                }
            }
        } else if(index<updated.names.size()) updated.names.erase(updated.names.begin()+index);
        else return;
        if(!testing && !updated.save()) {
            MessageBoxW(window,L"游戏列表保存失败，已保留原来的列表。",L"白纸输入法",MB_ICONERROR);
            return;
        }
        games=std::move(updated);
        hot=focus=-1;
    }
    void activate(int id) {
        if (id<0 || size_t(id)>=controls.size()) return;
        auto item=controls[id];
        switch (item.action) {
            case nav: page=item.value; hot=-1; if(page==5) refreshRecords();break;
            case addGame: case removeGame: editGames(item.action,item.value);break;
            case moveList: offset=item.value;refreshRecords();break;
            case removeRule:
                if(!testing && item.value<records.size()) {
                    const auto r=records[item.value];
                    memory.set(r.scheme,r.key(),r.text(),0);
                    refreshRecords();
                }
                break;
            case clearLearning:
            case clearRules:
                if(!testing && MessageBoxW(window,item.action==clearRules?
                    L"清除自动学习、手动固定、姓名和隐藏规则？\n个人词库与设置会保留。此操作无法撤销。":
                    L"清除自动学习、词频、权重、关联与表情记录？\n手动规则和个人词库会保留。此操作无法撤销。",
                    L"白纸输入法",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                    baizhi::Preferences prefs; baizhi::Habits habits; baizhi::AdaptiveRanker adaptive;
                    prefs.open({});habits.open({});adaptive.open({});
                    prefs.clear();habits.clear();adaptive.clear();memory.reset(item.action==clearRules);
                    for(auto& i:modes.data->recent) InterlockedExchange(&i,0);
                    refreshRecords();
                }
                break;
            case choose: modes.set(item.mask,item.value); break;
            case flip:
                if(modes.flip(item.mask) && !testing && (memory || memory.open({})))
                    memory.invalidate();
                break;
            case editor:
                if (!testing && !baizhi::launchDictionary(nullptr))
                    MessageBoxW(window,L"无法打开个人词库，请检查安装文件。",L"白纸输入法",MB_ICONERROR);
                break;
            case clearWeights:
                if (!testing && MessageBoxW(window,L"重置个人排序、跨句记录和神经网络增量权重？\n\n"
                    L"无法撤销。个人词库、手动规则、词频和原有搭配会保留。",
                    L"白纸输入法",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                    baizhi::AdaptiveRanker model;
                    if (model.open({}) && (memory || memory.open({}))) {model.clear();memory.reset(false);}
                    else MessageBoxW(window,L"无法访问学习文件，未重置权重。",L"白纸输入法",MB_ICONERROR);
                }
                break;
            case reset:
                if (testing || MessageBoxW(window,L"恢复默认输入设置？个人词库和选词记录会保留。",
                    L"白纸输入法",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) modes.set(Modes::Known,0);
                break;
        }
        changed();
    }
    int hit(LPARAM l) const {
        for (int i=0;i<int(controls.size());++i)
            if (controls[i].area.Contains(GET_X_LPARAM(l)/scale,GET_Y_LPARAM(l)/scale)) return i;
        return -1;
    }
    void paint() {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(window,&ps);
        RECT r{}; GetClientRect(window,&r);
        if (r.right>0 && r.bottom>0) {
            Bitmap frame(r.right,r.bottom,PixelFormat32bppRGB);
            scale=std::min(r.right/float(width),r.bottom/float(height));
            {Graphics g(&frame);g.ScaleTransform(scale,scale);render(g);}
            Graphics target(dc);target.DrawImage(&frame,0,0,r.right,r.bottom);
        }
        EndPaint(window,&ps);
    }
    LRESULT message(UINT msg,WPARAM w,LPARAM l) {
        switch(msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: paint();return 0;
            case WM_ACTIVATE: if (LOWORD(w)!=WA_INACTIVE) {if(page==5) refreshRecords();changed();} return 0;
            case WM_DPICHANGED: {
                auto r=reinterpret_cast<RECT*>(l);
                SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
                changed(); return 0;
            }
            case WM_MOUSEMOVE: {
                int id=hit(l);
                if (id!=hot) {hot=id;changed();}
                if (id>=0) {
                    TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,window,0};TrackMouseEvent(&t);
                    SetCursor(LoadCursorW(nullptr,IDC_HAND));
                }
                return 0;
            }
            case WM_MOUSELEAVE: hot=-1;changed();return 0;
            case WM_LBUTTONDOWN:
                focus=-1;pressed=hit(l);if (pressed>=0) SetCapture(window); changed();return 0;
            case WM_LBUTTONUP: {
                int old=pressed;pressed=-1;
                if (GetCapture()==window) ReleaseCapture();
                if (old>=0 && old==hit(l)) activate(old);
                changed();return 0;
            }
            case WM_CAPTURECHANGED: pressed=-1; changed();return 0;
            case WM_KEYDOWN:
                if (w==VK_ESCAPE) {DestroyWindow(window);return 0;}
                if ((w==VK_SPACE || w==VK_RETURN) && !(l&(1<<30))) activate(focus);
                if ((w==VK_TAB || w==VK_RIGHT || w==VK_LEFT || w==VK_UP || w==VK_DOWN) && !controls.empty()) {
                    auto n=int(controls.size());
                    bool back=(w==VK_TAB && GetKeyState(VK_SHIFT)<0) || w==VK_LEFT || w==VK_UP;
                    focus=(std::max(back?0:-1,focus)+(back?-1:1)+n)%n;
                    changed();
                }
                return 0;
            case WM_DESTROY: PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window,msg,w,l);
    }
    static LRESULT CALLBACK dispatch(HWND h,UINT msg,WPARAM w,LPARAM l) {
        auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            p->window=h;SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        return p ? p->message(msg,w,l) : DefWindowProcW(h,msg,w,l);
    }
    int smoke(bool preview) {
        const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        for (page=0;page<pages;++page) {
            if(page==6 && !this->preview) {
                editGames(addGame,0);
                if(!games.contains(L"testclient.exe")) return 9;
                editGames(removeGame,0);
                if(!games.names.empty()) return 10;
            }
            for (int dpi:{96,120,144,192}) {
                Bitmap image(width*dpi/96,height*dpi/96,PixelFormat32bppRGB);
                {Graphics g(&image);g.ScaleTransform(dpi/96.f,dpi/96.f);render(g);}
                if (preview) {
                    auto name=L"settings-"+std::to_wstring(page)+L"-"+std::to_wstring(dpi)+L".png";
                    if (image.Save(name.c_str(),&png,nullptr)!=Ok) return 5;
                }
            }
            if (controls.size()<7) return 6;
            for (int j=pages+1;j<int(controls.size());++j) {
                auto c=controls[j];
                if(c.action==nav || c.action==addGame || c.action==removeGame) continue;
                auto flags=modes.flags();
                activate(j);
                const auto expected=c.action==flip ? flags^c.mask : (flags&~c.mask)|c.value;
                if (modes.flags()!=expected) return 7;
            }
            activate(pages);
            if (modes.flags()) return 8;
        }
        return 0;
    }
};

int run(HINSTANCE app,int show,std::wstring_view arg) {
    Panel panel;
    panel.preview=baizhi::previewFlag();
    const auto className=panel.preview ? L"BaiZhi.Input.Preview.090" : L"BaiZhi.Input.Settings.090";
    panel.testing=arg==L"--smoke" || arg==L"--preview";
    if (!panel.testing) {
        if (panel.preview && !baizhi::preparePreview()) return 1;
        if (HWND other=FindWindowW(className,nullptr)) {
            ShowWindow(other,SW_RESTORE); SetForegroundWindow(other); return 0;
        }
        panel.modes.open({});
        if(!panel.preview) panel.games.load();
        if (panel.modes.data==&panel.modes.local) {
            MessageBoxW(nullptr,L"无法保存设置，请检查本机的用户目录权限。",L"白纸输入法",MB_ICONERROR);
            return 1;
        }
    }
    WNDCLASSW type{};
    type.hInstance=app;type.lpszClassName=className;
    type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    type.hIcon=LoadIconW(app,MAKEINTRESOURCEW(101));
    type.lpfnWndProc=Panel::dispatch;
    if (!RegisterClassW(&type)) return 2;
    constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    UINT dpi=GetDpiForSystem();
    float scale=std::min({dpi/96.f,(work.right-work.left-24)/float(width),(work.bottom-work.top-56)/float(height)});
    RECT r{0,0,LONG(width*scale),LONG(height*scale)};
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    int cx=r.right-r.left,cy=r.bottom-r.top;
    auto win=CreateWindowExW(0,className,panel.preview ? L"白纸 " BAIZHI_VERSION_W L" · 试打设置" : L"白纸输入法 · 设置",style,
        (work.left+work.right-cx)/2,(work.top+work.bottom-cy)/2,cx,cy,nullptr,nullptr,app,&panel);
    if (!win) return 3;
    if (panel.testing) {
        int result=panel.smoke(arg==L"--preview");
        DestroyWindow(win);return result;
    }
    ShowWindow(win,show);UpdateWindow(win);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {TranslateMessage(&msg); DispatchMessageW(&msg);}
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR arg,int show) {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 1;
    int result=run(app,show,arg);
    Gdiplus::GdiplusShutdown(token);
    return result;
}
