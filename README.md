<p align="center">
  <img width="100%" src="docs/baizhi.svg" alt="白纸输入法，Windows 离线拼音、双拼和五笔。输入 shouduao，多打的 u 被划掉，按空格得到「收到」。">
</p>

<p align="center">
  <strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.7.1/BaiZhi-IMC-0.7.1-Setup.exe">Windows 正式版 · 0.7.1</a></strong>
  　·　<strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.7.1-android.1/BaiZhi-IMC-Android-0.7.1.apk">Android 首测版 · 下载 APK</a></strong>
</p>

<p align="center">
  <a href="docs/guide.md">Windows 指南</a>
  　·　<a href="android/README.md">Android 指南</a>
  　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases">更新说明</a>
  　·　<a href="docs/verification.md">Windows 性能实测</a>
  　·　<a href="LICENSE">MIT 许可</a>
</p>

**白纸是一款离线中文输入法。** Windows 10 / 11 x64 和 Android 共用一套 C++ 选词引擎。用全拼、简拼、小鹤双拼、自然码双拼或五笔 86 都能打字。敲错了有纠错，常选的词会慢慢往前排。装好就能用，不用注册账号。

手机上打「你好」，26 键敲 `nihao`，九键按 `64426`，也可以用手写。点纸飞机就能换布局。[Android 首测版](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.7.1-android.1)支持 Android 8.0 及以上。[看三种键盘的截图和安装步骤](android/README.md)。

做白纸，最开始是因为我想关掉一个提示。

我打了两个字「收到」，按下空格，底下又冒出一排词，问我要不要按 Tab 继续写。可我这句话一共就两个字啊。

所以在白纸里，**选完词，候选栏就收起来**。Tab 留给你切输入框、缩进代码。广告、皮肤商店、AI 助手和语音输入也都省了。

## 0.8.0 · 单打 l，先给我「了」

新档案单打 `l`，按 2 选「了」。下一次再敲 `l`，就能直接按空格。完整拼音 `lai` 仍然优先给「来」。想永久固定某个编码，Windows 右键候选，Android 长按候选。

先打「开会。」再输入 `jd`。原来的第一候选还在，第二个位置给「记得准时参加」。平时经常一起说的两段话，白纸会逐渐学起来。默认上屏后收起候选。需要在句末直接看到推荐，可开启「连续联想」。

![开会后输入 jd，在第二位推荐记得准时参加](docs/dialogue-080.png)

在中文全拼下，输入 `gith` 可选 GitHub。拼人名时按 Ctrl + Shift + N，手机上点「人名」。试试 `zhangwei` 选「张薇」，再打 `zw`。

<p><img src="docs/english-080.png" width="48%" alt="中文模式下的 GitHub 补全">　<img src="docs/names-080.png" width="48%" alt="张伟、张威、张维、张薇等姓名候选"></p>

Windows 和 Android 共用一套 C11 神经网络、C++ 解码器和词库。两个平台的界面分目录维护，代码沿用同一个主分支。个人学习数据保留在各自的设备上。

[智能输入与本机学习](docs/intelligence.md) · [Windows 试打](docs/preview.md) · [Android 构建与并行试用](android/README.md) · [0.8.0 实测](docs/verification-080.md)

### 「邮」后面是「箱」，「照」后面是「相」

先用 `yi` 选「意」，接着敲 `w` 就能看到「外」。继续打到 `wai`，首选仍是「外」。如果你平时单打 `wai` 更常选「歪」，也可以试试这组对照。

<p><img src="docs/context-080.png" width="48%" alt="先选意，再打 wai，首选外">　<img src="docs/context-typo-080.png" width="48%" alt="把 wai 打成 wsi，候选栏标出错键，首选仍是外"></p>

| 已经上屏 | 接着输入 | 新档案的首选 |
| --- | --- | --- |
| 邮 | `xiang` 或错按成 `xiamg` | 箱 |
| 照 | `xiang` | 相 |
| 计 | `suanji` 或 `sj` | 算机，合起来就是「计算机」 |
| 中华 | `rmghg` | 人民共和国 |

**边打边学**会把全拼和简拼的选择联系起来。比如用 `huifu` 改选「恢复」，再打 `hf` 也能受益。还可以分开选「系统」「需要」「恢复」和「消息」「需要」「回复」，下次打到「需要」时，白纸会参考前面说的是系统还是消息。

右键悬浮栏、候选栏或试打窗口，可以直接选输入方案和拼音位置。菜单会标出当前选项，方案旁边的例子都是「你好」的打法。

<p><img src="docs/menu-072.png" width="240" alt="悬浮栏右键菜单，当前使用全拼，拼音在候选栏显示">　<img src="docs/scheme-072.png" width="240" alt="输入方案子菜单，四种输入方案及你好示例"></p>

本节介绍当前源码里的功能。页首 Windows 下载仍指向 0.7.1 正式版。[用独立档案试打 0.8.0](docs/preview.md) · [学习设置和本机数据](docs/guide.md#自动记住打字习惯)

## 同样是 `kh`，去银行「开会」？

先敲 `yinhang`，按空格选「银行」。等你接着敲 `kh`，排第一的是「开户」。换成「线上」再敲 `kh`，这回才是「开会」。

也可以一口气打完。比如约朋友吃饭，`jtwswmyqqcfb` 就能打出「今天晚上我们一起去吃饭吧」。遇到更长的句子，可以前面打全拼，最后几个字只敲首字母。

![试打窗口里混用全拼和简拼，首选为「如果明天下雨我们就改成线上开会」](docs/preview-071-sentence.png)

## `hbl` 是「回报率」，还是「夯爆了」？

第一次打，白纸先给「回报率」，「夯爆了」紧跟在后面。如果你更常用第二个，选它就好。白纸会记住你的选择。打全拼 `hangbaole`，第一次就能直接按空格。

| 想说的话 | 试试这样敲 |
| --- | --- |
| 爱你老己 | `ainilaoji` 或 `anlj` |
| 吃瓜吃懵了 | `chiguachimengle` 或 `cgcml` |
| 中式DNA觉醒 | `zhongshidnajuexing` 或 `zsdnajx`，不用切英文 |
| 穿了和穿搭是两回事 | `clhcdslhs` |

**0.7.1 正式版**把词表更新到了 2026 年 12 月 13 日，收录 [346 条网络用语和聊天短句](data/trends.md)。以后跟着版本更新，打字时不用联网。长句联想和热梗词库都在全拼方案下生效，可以在[候选与学习](docs/learning.png)里分别关掉。

## 打「哆啦A梦」，中间那个 A 怎么办？

在中文模式打 `duola`，看到「哆啦」，按住 <kbd>Shift</kbd> 敲一下 <kbd>A</kbd>。这时候输入框里已经是「哆啦A」了。松开手继续打 `meng`，按空格收尾。下一个字照样可以打中文。

知道这个词怎么拼，也可以一口气输入 `duolaameng`。如果接下来要写一段英文，轻按一下 <kbd>Shift</kbd> 就行，写完再按一下切回来。整个过程都留在白纸里。

## 你习惯怎么打「你好」？

右键悬浮栏、候选栏或试打窗口，点 **输入设置…**。第一排就能选输入方案，下面是默认语言、简繁体和全半角。换方案也不用清空选词记录。

![输入设置。全拼 nihao、小鹤 nihc、自然码 nihk、五笔 wqvb，都能打出你好](docs/settings.png)

五笔有 13 万多条字词，短码和连打都能用。试试 `wqvbkhlg`，选出「你好」之后还剩 `khlg`，再选一次就是「中国」。[五笔码表和例子](data/wubi/README.md)

## 一句话，打到一半可以偷懒

比如「我想去北京」。前半句已经敲完了 `woxiang`，后面三个字懒得打全，直接接上 `qbj` 就行。整句只敲首字母 `wxqbj` 也能出来。三种打法用的是同一个输入框，随时换，不用开关。

![全拼 woxiangqubeijing、混拼 woxiangqbj、简拼 wxqbj，首选都是我想去北京](docs/mixed.svg)

拼音上面的撇号会跟着你选的词走。打 `fangan`，第一项是「方案」`fang'an`。按一下 <kbd>→</kbd> 移到「反感」，撇号也往左挪了一格，变成 `fan'gan`。想自己指定分法，可以直接打 `xi'an` 选「西安」。

## 手比脑子快的时候

`shouduao`，这串拼音就是我想做纠错的原因。多按了一个 `u`，发现时后面的 `ao` 也打完了。白纸把那个 `u` 划掉，「收到」照样排第一。

| 多敲一个 `u` | 漏了一个 `i` | `ao` 按成了 `oa` |
| :---: | :---: | :---: |
| ![shouduao 纠正为收到](docs/candidate-shouduao.png) | ![beijng 补上 i 得到北京](docs/candidate-beijng.png) | ![nihoa 调换字母得到你好](docs/candidate-nihoa.png) |

红线划掉多余或按错的字母，蓝色标出补回来的部分。猜对了按 <kbd>空格</kbd>，猜错了可以换个候选。要打的就是那串字母？按 <kbd>Enter</kbd> 原样填进输入框。退格也按你实际敲过的顺序删。

## 我打的是「松竹里」，怎么成了「送助理」？

这例子是实测时碰到的。第一次敲 `songzhuli`，白纸还真把「送助理」排在第一。

这时先别清空重打。在同一串拼音里，按 <kbd>4</kbd> 选「松竹」，剩下的 `li` 按空格选「里」。**下次再打，第一项就是「松竹里」了。** 关掉应用再打开也记得。

![逐段学词演示。第一次分两次选出松竹和里，下次直接选松竹里](docs/learn.svg)

同音词也会看前文。比如你在「我的」后面选过「师姐」，单独打 `shijie` 时又选回「世界」。下次单打可以是「世界」，接在「我的」后面，只敲一个 `s` 就有机会看见「师姐」。

也可以试试先打「生日」，按空格。候选栏收起来了。等你敲下 `k`，才会看到「快乐」。如果想暂停学习，打开[候选与学习](docs/learning.png)，关掉「记住选词习惯」。原来的记录会留着。

- **平时照常打字就能学。** 只记确认过的选择。翻一页看看、按 Esc 取消，都不算。
- **固定短语可以自己加。** 点候选栏的「…」打开个人词库，写一行 `dz 松竹里北门`，以后打 `dz` 就能选。也支持批量导入 UTF-8 的 TXT、TSV 文件。

<details>
<summary>它在电脑里记了些什么？</summary>

0.8.0 的基础网络参数与自动学习文件合计约 **27.64 MB**，采用固定容量。Windows 学习记录在 `%LOCALAPPDATA%\QingIME`。其中包含计数、词库索引、上下文指纹、权重，以及可读的短码、词语和手动规则。手工短语单独保存。文件没有加密，卸载时会保留，请别把密码和验证码存进个人词库。

目录名沿用了旧版清简拼音，方便升级时接着用原来的数据。[查看详细说明](docs/guide.md#自动记住打字习惯)

</details>

## 打两个字母，填上现在的时间

写工作记录时，敲 `sj`，通常按 <kbd>2</kbd> 就是当前时分，按 <kbd>5</kbd> 可以精确到秒。第一项还给「时间」这个词。下面用下班打卡举个例子。

![sj 的候选栏。按 2 输入 18:32，按 5 输入 18:32:07，实际使用时读取电脑当前时间](docs/clock.svg)

| 想输入什么 | 怎么打 |
| --- | --- |
| 今天的日期、星期 | `rq`、`xq` |
| 明天几月几号、周几 | `mingtian`，也可以试试 `zuotian`、`houtian` |
| 日期加时间、Unix 秒级时间戳 | `dt`、`sjc` |
| 只想要「收到」里的一个字 | 高亮「收到」，按 <kbd>[</kbd> 取「收」，按 <kbd>]</kbd> 取「到」 |
| 👍 或 😂 | 打 `dianzan` 或 `xiaoku`，也能按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> 用拼音或英文搜表情 |

## 聊天框和候选栏，拼音只显示一份

默认把拼音放在候选栏里，选好词之前聊天框里的内容保持原样。习惯盯着光标打字的话，组字时按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>P</kbd> 就能换到右图的样子。白纸会记住上次的选择。

| 默认，拼音在候选栏 | 拼音在编辑框 |
| :---: | :---: |
| ![聊天框为空，候选栏显示带删除线的拼音](docs/shouduao-candidate.png) | ![编辑框显示修正后的拼音，候选栏收成一行](docs/shouduao-inline.png) |

<p align="center"><img src="docs/status-cn.png" width="295" alt="中文悬浮栏">　<img src="docs/status-en.png" width="295" alt="英文悬浮栏"></p>

轻按 <kbd>Shift</kbd> 切换中英文，任务栏图标也跟着在「中」和「A」之间切换。<kbd>Ctrl</kbd> + <kbd>.</kbd> 切换中英文标点，<kbd>Shift</kbd> + <kbd>空格</kbd> 切换全角和半角。拖着纸飞机可以移动悬浮栏，嫌挡地方就右键隐藏。

## Windows 上可以先试打，再决定装不装

<img align="right" src="docs/installer.png" width="44%" alt="白纸输入法安装器，立即安装和先试打两个入口">

**[下载白纸输入法 0.7.1](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.7.1/BaiZhi-IMC-0.7.1-Setup.exe)** · Windows 10 / 11 x64

1. 打开 EXE，点「先试打」。点击窗口上方的示例就能看到候选，无需管理员权限。
2. 点「立即安装」或「立即升级」，确认 Windows 管理员授权。原来的默认输入法会保留。
3. 按 <kbd>Win</kbd> + <kbd>空格</kbd>，选择「白纸输入法」。

从 0.7.0 或 0.7.1 升级会保留个人词库、设置和选词习惯。之前下载过免安装预览版的朋友，请单独安装正式版，试打记录不会自动导入。已打开的程序可能需要完全退出再重开。卸载入口在 Windows「已安装的应用」里。

<br clear="all">

> Windows 安装包尚未进行代码签名。请从[发布页](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.7.1)下载，页面附有 SHA-256 校验值。

## Windows 上的速度和内存怎么样？

拼音词库有 58 万多条读音记录，按需映射到内存。五笔词库在第一次输入五笔时加载，切换回拼音就释放。输入服务随应用加载，不用一直开着试打窗口，也没有单独常驻的后台进程。

| 0.7.1 本机实测 | 每键耗时中位数 | 每键耗时 P95 |
| --- | ---: | ---: |
| 64 位引擎，预热后每轮 18,900 次按键 | 9.4 微秒 | 22.3 微秒 |
| 64 位 Windows 输入服务，含候选窗调用，每轮 120 次按键 | 0.306 毫秒 | 0.761 毫秒 |

结果取五轮测试的中位数。第二项在隔离测试文档中直接加载正式版 DLL，测试进程的私有提交量比加载前多约 1.1 MiB，包含测试文档和窗口的开销。具体数字会随机器和应用变化。[查看首键耗时、工作集和测试方法](docs/verification.md)

<details>
<summary>自己编译一份</summary>

在当前源码目录打开 Windows PowerShell，运行以下命令构建 0.8.0。脚本会下载并校验指定版本的 LLVM-MinGW，构建和测试不会自动安装输入法。

```powershell
.\Build.ps1 -FetchCompiler -Test -Installer
```

安装包位于 `release\BaiZhi-IMC-0.8.0-Setup.exe`。只想在独立档案中试打，可改用 `.\Build.ps1 -FetchCompiler -Test -Preview`。[本地试打说明](docs/preview.md)

[拼音解码](engine/decode.cpp) · [组字与纠错](engine/session.cpp) · [在线排序](engine/adaptive.hpp) · [前文匹配](engine/context.hpp) · [本机学习](engine/habits.hpp) · [Windows TSF](win/tsf/) · [安装器](packaging/gui/)

</details>

## 开源许可

白纸输入法的原创代码和文档采用 [MIT 许可证](LICENSE)。拼音词库及其派生数据沿用 GPL-3.0-only，[五笔 86 码表](data/wubi/)沿用 LGPL 第 3 版。手写笔画、表情数据与运行库各有相应许可。详见[词库来源](data/README.md)、[第三方许可说明](NOTICE.md)和 [Android 数据与许可](android/NOTICE.md)。

---

**有哪串拼音让你每次都得翻页？** 欢迎[提一个 Issue](https://github.com/ZhaoZan010903/BaiZhi-IMC/issues/new)。写上你敲的拼音、想要的词，以及白纸实际给的第一项就够了。涉及人名或聊天内容时，记得先换成能复现问题的例子。
