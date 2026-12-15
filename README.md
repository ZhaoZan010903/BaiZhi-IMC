<p align="center">
  <img width="100%" src="docs/baizhi.svg" alt="白纸输入法 · 更小，更轻便，更安全，更懂你。输入 shouduao，多打的 u 被划掉，按空格得到「收到」。">
</p>

<p align="center">
  <strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-0.8.1-Setup.exe">Windows 安装包 · 0.8.1 预览版</a></strong>
  　·　<strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-0.8.1-Preview.zip">免安装试打 ZIP</a></strong>
  　·　<strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-Android-0.8.1-Preview.apk">Android 并行试用 · 0.8.1</a></strong>
</p>

<p align="center">
  <a href="docs/guide.md">Windows 指南</a>
  　·　<a href="android/README.md">Android 指南</a>
  　·　<a href="docs/symbols.md">符号怎么打</a>
  　·　<a href="docs/intelligence.md">白纸记住了什么</a>
  　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases">发布记录</a>
</p>

**白纸是一款离线中文输入法。** 在电脑上用全拼、简拼、双拼或五笔 86，到了手机上还可以用九键和手写。不用注册账号，断开网络也能打字、纠错、学词。

做白纸，最开始是因为我想关掉一个提示。

我打了两个字「收到」，按下空格，底下又冒出一排词，问我要不要按 Tab 继续写。可我这句话一共就两个字啊。

所以在白纸里，**选完词，候选栏就收起来。** Tab 留给你切输入框、缩进代码。等你真的打算再说点什么，敲下一个字母，白纸再来帮忙。

> [0.8.1 预览版](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.8.1-preview.1) 可以先试打。电脑上解压 ZIP，打开 `QingTry.exe` 就行。手机上装过白纸，也可以保留旧版，两个版本的词库各自保存。
>
> 之前的版本　[Windows 0.7.1 正式版](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.7.1) · [Android 0.7.1 首测版](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.7.1-android.1)

## 0.8.2 · 敲完 haodi，空格就是「好滴」

当前源码可以[本地构建](#自己编译-082)。上方 GitHub 下载链接仍指向已发布的 0.8.1 预览版。

| 试一下 | 你会看到 |
| --- | --- |
| `haod` → `haodi` → 退格 | 好的 → 好滴 → 好的。输入 `aodi` 仍是“奥迪” |
| `shouduao` | 多按的 u 带删除线，空格选“收到”，Enter 原样输入 |
| “开会。”后输入 `jidezs` | 全拼和首字母可以混着写，候选中有“记得准时参加” |
| 中文全拼依次按 V、E | 展开表情面板。点分类，滚动翻页，点中直接插入。继续输入 `heart` 或 `xiaoku` 可搜索 |

![白纸输入法 0.8.2 的表情面板](docs/emoji-panel-082.png)

[纠错回归和速度](docs/verification-082.md) · [表情操作](docs/guide.md#表情与个人词库) · [本地智能输入](docs/intelligence.md)

## 更小，更轻便，更安全，更懂你

**更小。** 0.8.1 把拼音、五笔、表情和本机学习一起装进去，Windows 安装包约 18.6 MB。Android 再带上九键、手写和四种处理器架构，APK 约 22.9 MB。[看看这次怎么测的](docs/verification-081.md)

**更轻便。** Windows 上可以先试打，不用安装。平时打拼音，五笔词库就留在硬盘上。手机上第一次打开手写，白纸才去加载笔画。

**更安全。** 输入和选词留在这台设备上。Android 版没有申请联网权限。学习可以暂停，记住的习惯也可以逐条删。自己的词库里存了什么，随时能打开看。

**更懂你。** 比如我打「了」，只想按一个 `l`。第一次选给白纸看，下次按空格就行。至于「来」，我还是习惯打 `lai`。

![一开始 l 的第一项是来，按 2 选了。下次 l 首选了，lai 仍然首选来。](docs/shortcut.svg)

## 0.8.1 · 想打个 ①，怎么还得去复制？

列清单，打到第一行，我想要一个带圈的 1。换到符号页，翻了两页，回来时已经忘了第一条要写什么。

现在，中文全拼下敲 `yi`，第一排是「一、以、已、意、①」。按 <kbd>4</kbd> 还是「意」，按 <kbd>5</kbd> 就是 ①。要写到第十二条，直接打 `v12`，按空格得到 ⑫。

<p align="center">
  <img width="49%" src="docs/ordinal.svg" alt="yi 按 5，给「发会议纪要」前面加一个 ①">
  <img width="49%" src="docs/delta.svg" alt="deerta 按 2 选 Δ，按 3 选 δ">
</p>

写物理作业也一样。念「德尔塔」，就打 `deerta`。想要大写的 Δ，按 2。小写的 δ，按 3。

| 想写 | 按读音找 | 知道要哪个，直接敲完按空格 |
| --- | --- | --- |
| ①　②　⑫ | `yi`、`er`、`shier` | `v1`、`v2`、`v12` |
| +　−　×　÷ | `jiahao`、`jianhao`、`chenghao`、`chuhao` | `vjiahao`、`vjianhao`、`vchenghao`、`vchuhao` |
| √　∫　∞ | `genhao`、`jifen`、`wuqiongda` | `vsqrt`、`vjifen`、`vinfinity` |
| Δ　π　Ω | `deerta`、`yuanzhoulv`、`oumu` | `vdelta`、`vpi`、`vomega` |
| ℃　m²　m/s² | `sheshidu`、`pingfangmi`、`jiasudu` | `vsheshidu`、`vpingfangmi`、`vjiasudu` |

想不起名字，敲 `vf` 看常用符号，`vm` 看数学，`vg` 看希腊字母，`vp` 看物理和单位。手机上点 **123 → 符号**，就能按分类挑。两端共用[同一份符号表](docs/symbols.md)。

### 12 加 3 乘 2，等于多少？

敲 `v12+3*2`，答案已经在候选栏里了。只填答案，按空格。想把过程也写出来，按一下 <kbd>→</kbd> 再按空格。

![输入 v12+3*2，空格得到 18，右方向键加空格得到 12+3×2=18](docs/equation.svg)

加上括号试试 `v(12+3)*2`，答案就变成了 30。写算式时，数字继续参与计算，左右键换候选。按等号也能确认。手机中文键盘点 **123 → 算式**，可以直接按键算。算式和结果都不拿来学词。

### 今天想回一个笑脸，还是一串笑脸？

`vx` 找 Emoji，`vy` 找颜文字。只打这两个字母就可以翻页，接着打拼音或英文能缩小范围。

![vxheart 选红心，vyxiao 选笑脸颜文字](docs/faces.svg)

| 今天的心情 | Emoji | 颜文字 |
| --- | --- | --- |
| 开心 | `vxsmile` → 😊 | `vyxiao` → `(^_^)` |
| 好的 | `vxdianzan` → 👍 | `vyok` → `(￣▽￣)ゞ` |
| 哭了 | `vxku` → 😭 | `vyku` → `(T_T)` |
| 喜欢 | `vxheart` → ❤️ | `vyai` → `(｡♥‿♥｡)` |

原来打 `xiaoku` 选 😂 的习惯照旧。Windows 上按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd>，手机上点笑脸，都能打开表情面板。双拼和五笔继续按原方案使用 `v` 键。

## 同样是 `kh`，去银行「开会」？

先敲 `yinhang`，按空格选「银行」。等你接着打 `kh`，排第一的是「开户」。换成「线上」再敲 `kh`，这回才是「开会」。

![银行后面的 kh 选开户，线上后面的 kh 选开会](docs/context.svg)

前面只打了一个字也行。`yi` 选「意」，接着打 `wai`，首选是「外」。手一滑，把 `a` 按成了旁边的 `s`，白纸仍然能把「意外」接起来。

<p align="center">
  <img src="docs/context-080.png" width="49%" alt="先选意，再打 wai，首选外">
  <img src="docs/context-typo-080.png" width="49%" alt="把 wai 按成 wsi，仍然能选外">
</p>

再试试「邮」后面打 `xiang`，还有「照」后面打 `xiang`。前一个要「箱」，后一个要「相」。

### 上一句说完了，下一句呢？

打「开会。」之后，白纸收起候选栏。等你敲下 `jd`，原来的第一项还在，第二项是「记得准时参加」。

![开会后输入 jd，第二位是「记得准时参加」](docs/dialogue-080.png)

你常常连着说的两段话，反复确认后也能成为候选。习惯把推荐放在第三位，可以在「智能输入」里选「保守」。喜欢刚打完句号就看到下一句，可以打开「连续联想」。

白纸用一套自己写的 [C 语言小型神经网络](engine/neural.h)配合词库和本机记录，给能接上的候选排序。能接多长，取决于词库里有什么、你常用哪些说法。[看看白纸是怎么学的](docs/intelligence.md)

<details>
<summary>想看看「记得准时参加」是怎么算出来的？</summary>

![白纸把已上屏的开会和句号交给 GRU，把 jd 交给词表检索，再给匹配的回复打分](docs/neural-overview.svg)

[四张图读懂白纸的神经网络](docs/neural-network.md)　跟着一次真实计算，看 32 个数怎样随输入变化，再看手动改选一个字会更新哪些权重。

</details>

## 打「张薇」和 GitHub，都不用切走

中文全拼下输入 `zhangwei`，按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>N</kbd>，手机上点「人名」。选过「张薇」，下次可以试试只打 `zw`。

要给同事发 GitHub 地址，敲 `gith` 就能选 GitHub。要的正好是这四个小写字母，Windows 上按 <kbd>Enter</kbd> 原样输入。

<p align="center">
  <img src="docs/names-080.png" width="49%" alt="人名候选里的张伟、张威、张维、张薇">
  <img src="docs/english-080.png" width="49%" alt="中文模式里用 gith 补全 GitHub">
</p>

还有个老问题，打「哆啦A梦」，中间那个 A 怎么办？打 `duola`，看到「哆啦」，按住 Shift 敲 A。松开手接着打 `meng`，按空格收尾。知道整词怎么拼，也可以一口气打 `duolaameng`。

## 一句话，打到一半可以偷懒

比如「我想去北京」。前半句敲完了 `woxiang`，后面三个字懒得打全，直接接上 `qbj` 就行。整句只敲首字母 `wxqbj` 也能出来。

![全拼 woxiangqubeijing、混拼 woxiangqbj、简拼 wxqbj，都能打出「我想去北京」](docs/mixed.svg)

遇到 `fangan`，第一项「方案」读作 `fang'an`。按一下右方向键移到「反感」，撇号也往左挪了一格，变成 `fan'gan`。想自己分开，可以直接打 `xi'an` 选「西安」。

<details>
<summary>再试几句长的，还有「夯爆了」</summary>

| 想说的话 | 试试这样敲 |
| --- | --- |
| 今天晚上我们一起去吃饭吧 | `jtwswmyqqcfb` |
| 爱你老己 | `ainilaoji` 或 `anlj` |
| 中式DNA觉醒 | `zhongshidnajuexing` 或 `zsdnajx` |
| 穿了和穿搭是两回事 | `clhcdslhs` |

第一次敲 `hbl`，白纸先给「回报率」，「夯爆了」紧跟在后面。如果常用第二个，选它就好。完整输入 `hangbaole`，第一次就能直接按空格。当前版本沿用[346 条网络用语和聊天短句](data/trends.md)，更新词表跟着版本走。

</details>

## 手比脑子快的时候

`shouduao`，这串拼音就是我想做纠错的原因。多按了一个 `u`，发现时后面的 `ao` 也打完了。白纸把多余的 `u` 划掉，「收到」照样排第一。

| 多敲一个 `u` | 漏了一个 `i` | `ao` 按成了 `oa` |
| :---: | :---: | :---: |
| ![shouduao 纠正为收到](docs/candidate-shouduao.png) | ![beijng 补上 i 得到北京](docs/candidate-beijng.png) | ![nihoa 调换字母得到你好](docs/candidate-nihoa.png) |

红线划掉多余或按错的字母，蓝色标出补回来的部分。猜对了按空格，猜错了换个候选。退格仍按你实际敲过的顺序删。

0.8.2 会先匹配完整拼音。就算旧档案里常选“奥迪”，敲 `haodi` 也保留 `hao'di`。同音词仍可按习惯排序，手动置顶和个人词库仍然优先。[问题记录和复现方法](问题记录.md)

## 我打的是「松竹里」，怎么成了「送助理」？

第一次敲 `songzhuli`，白纸还真把「送助理」排在第一。

先别清空重打。在同一串拼音里，先选「松竹」，剩下的 `li` 再选「里」。**下次再打，第一项就是「松竹里」了。**

![逐段学词演示。分两次选出松竹和里，下次直接选松竹里](docs/learn.svg)

想自己定一个缩写，打开个人词库，写一行 `dz 松竹里北门`。以后打 `dz`，两个字母就到家了。Windows 上右键候选、Android 上长按候选，还能固定、降权或隐藏一个词。

<details>
<summary>它在我的设备上记了些什么？</summary>

基础神经网络参数和 Windows 自动学习文件合计约 **27.64 MB**，采用固定容量。这个数字和安装包体积、运行内存是三个不同的量。手工添加的个人词库另存。

Windows 记录放在 `%LOCALAPPDATA%\QingIME`。其中有计数、词库索引、上下文指纹、权重，也有可读的短码、词语和手动规则。手机上的学习数据保存在应用自己的目录，两个设备各学各的。

这些文件没有另外加密。卸载 Windows 版会保留个人数据。请别把密码或验证码存进个人词库。想暂停学习，可以关掉「记住选词习惯」。要清除已有记录，打开「我的习惯」。[数据说明与清理方法](docs/guide.md#自动记住打字习惯)

</details>

## 下班打卡，敲两个字母

写工作记录时敲 `sj`，通常按 <kbd>2</kbd> 是当前时分，按 <kbd>5</kbd> 可以精确到秒。第一项还给「时间」这个词。

![sj 的候选栏。按 2 输入 18:32，按 5 输入 18:32:07，实际使用时读取电脑当前时间](docs/clock.svg)

日期用 `rq`，星期用 `xq`。想知道明天几号，可以直接打 `mingtian`。[更多时间、日期和取字快捷键](docs/guide.md#时间日期和取字)

## 你习惯怎么打「你好」？

| 用什么打 | 怎么打 |
| --- | --- |
| 全拼、小鹤双拼、自然码双拼 | `nihao`、`nihc`、`nihk` |
| 五笔 86 | `wqvb`。连打 `wqvbkhlg`，先选「你好」，再选「中国」 |
| Android 九键 | `64426`。上方可以横滑改选读音 |
| Android 手写 | 一次写一个字。写错一笔，点「撤笔」 |

<p align="center">
  <img width="31%" src="android/screens/pinyin.png" alt="手机 26 键全拼">
  <img width="31%" src="android/screens/nine.png" alt="手机九键输入你好">
  <img width="31%" src="android/screens/ink.png" alt="手机手写输入木">
</p>

Windows 上右键悬浮栏或候选栏就能换方案。想盯着光标打字，组字时按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>P</kbd>，拼音就从候选栏搬进编辑框。轻按 Shift 切换中英文。

<p align="center">
  <img src="docs/menu-072.png" width="240" alt="悬浮栏右键菜单">
  <img src="docs/scheme-072.png" width="240" alt="四种输入方案与你好示例">
</p>

## 可以先试打，再决定装不装

<img align="right" src="docs/installer.png" width="42%" alt="Windows 安装器里的立即安装和先试打">

**Windows 10 / 11 x64**　[下载安装包 0.8.1](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-0.8.1-Setup.exe) · [免安装试打](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-0.8.1-Preview.zip) · [试打指南](docs/preview.md)

打开 EXE，点「先试打」，无需管理员权限。决定安装时点「立即安装」或「立即升级」，授权后用 <kbd>Win</kbd> + <kbd>空格</kbd> 选「白纸输入法」。原来的默认输入法会保留。

**Android 8.0 及以上**　[下载并行试用包 0.8.1](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/BaiZhi-IMC-Android-0.8.1-Preview.apk)

打开「白纸输入法 · 试用」，点「启用」，在系统输入法列表里打开试用版，返回后点「选择」。[手机安装、权限与三种布局](android/README.md)

<br clear="all">

Windows 安装包尚未进行代码签名。请从 [0.8.1 预览版发布页](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.8.1-preview.1)下载，并核对 [SHA-256 校验值](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.1-preview.1/SHA256SUMS.txt)。Android 0.8.1 尚未在手机或模拟器上实测。

## 自己编译 0.8.2

Windows 和 Android 共用一套 C++20 引擎、C11 神经网络和符号表。桌面界面放在 [win](win/)，手机界面放在 [android](android/)，都在同一个主分支维护。

在 Windows x64 上打开 PowerShell 7，按需运行。初次构建会下载并校验工具，测试不会自动安装输入法。

```powershell
# Windows 免安装试打
.\Build.ps1 -FetchCompiler -Test -Preview
.\tools\Bundle-Preview.ps1

# Windows 安装包
.\Build.ps1 -FetchCompiler -Test -Installer

# Android 原包名版和并行试用版，另需 Node.js 20 或更高版本
.\android\Build.ps1 -FetchTools -Test
.\android\Build.ps1 -Preview
```

成品在 `release`。本地新签名的 Android 包无法直接覆盖用其他证书签名的旧版，可以选择 `-Preview.apk` 并行试用。

[0.8.2 验证与速度](docs/verification-082.md) · [输入和纠错](engine/session.cpp) · [符号库](engine/symbols.inc) · [算式解析](engine/arithmetic.hpp) · [本机学习](engine/intelligence.hpp) · [Windows TSF](win/tsf/) · [Android 键盘](android/app/src/main/java/im/baizhi/Keyboard.java)

## 开源许可

白纸输入法的原创代码和文档采用 [MIT 许可证](LICENSE)。拼音词库及其派生数据沿用 GPL-3.0-only，[五笔 86 码表](data/wubi/)沿用 LGPL 第 3 版。手写笔画、表情数据与运行库各有相应许可。详见[词库来源](data/README.md)、[第三方许可说明](NOTICE.md)和 [Android 数据与许可](android/NOTICE.md)。

---

**有哪串拼音让你每次都得翻页？** 欢迎[提一个 Issue](https://github.com/ZhaoZan010903/BaiZhi-IMC/issues/new)。写上你敲的拼音、想要的词，以及白纸实际给的第一项就够了。涉及人名或聊天内容时，记得先换成能复现问题的例子。
