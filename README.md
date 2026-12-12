<p align="center">
  <img width="100%" src="docs/baizhi.svg" alt="白纸输入法。让输入，轻一点。拼错的 u 划掉，留下「收到」。">
</p>

<p align="center">
  <strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.6.0/BaiZhi-IMC-0.6.0-Setup.exe">↓ 下载 Windows 安装包</a></strong>
 　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.6.0">版本记录</a>
 　·　<a href="docs/guide.md">使用指南</a>
 　·　<a href="docs/verification.md">实测数据</a>
</p>
<p align="center"><sub>0.6.0　 /　 Windows 10、11 x64　 /　 C++20　 /　 本地拼音</sub></p>

---

## 只想回一句「收到」。

赶着出门，手机响了，手已经在键盘上打完了 `shouduao`。多了一个 `u`。还得退三格，重打一遍？

**按一下空格就好。**

<img src="docs/candidate-shouduao.png" width="480" alt="输入 shouduao，只有多余的 u 被红线划掉，首选收到">

白纸把多敲的字母划掉，把漏掉的字母补成蓝色。你看得见它改了哪一笔。想保留原文，按 <kbd>Enter</kbd>，八个字母原样交还。

收到。候选栏收起。<kbd>Tab</kbd> 继续留给你正在用的编辑器。

## 在这页纸上试三笔

<table>
<tr><td width="33%"><strong>01　拼音写到一半</strong><br><br><code>leisizhey</code><br><br>最后一个字只敲了声母，依然能选「类似这样」。</td>
<td width="33%"><strong>02　手指慢了一拍</strong><br><br><code>beijng</code><br><br>北京的 <code>i</code> 漏了。蓝色字母告诉你补在何处。</td>
<td width="34%"><strong>03　两颗键按反了</strong><br><br><code>nihoa</code><br><br>划去 <code>oa</code>，补上 <code>ao</code>。第一候选是「你好」。</td></tr>
<tr><td><img src="docs/candidate-leisizhey.png" alt="lei'si'zhe'y"></td>
<td><img src="docs/candidate-beijng.png" alt="bei'jing"></td>
<td><img src="docs/candidate-nihoa.png" alt="ni'hao"></td></tr>
</table>

<details>
<summary><strong>有一道题，六个字母，两种读法。你会把 fangan 从哪里断开？</strong></summary>

<br>

| 你想打的是 | 白纸在候选栏里写 |
| --- | --- |
| 方案 | <code>fang'an</code> |
| 反感 | <code>fan'gan</code> |

用方向键从「方案」移到「反感」，撇号也跟着挪了一格。你也可以亲手敲下单引号，例如 `xi'an` 指定「西安」。

</details>

## 把光标还给聊天框

默认只有候选栏显示拼音。喜欢在原文上组字？输入时按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>P</kbd>，白纸会记住你选的位置。空闲时，这个组合键仍然可以打开编辑器的命令面板。

| 拼音在候选栏 | 拼音在编辑框 |
| :---: | :---: |
| ![候选栏模式](docs/shouduao-candidate.png) | ![编辑框模式](docs/shouduao-inline.png) |

<p align="center"><img src="docs/status-cn.png" width="295" alt="中文输入悬浮栏">　<img src="docs/status-en.png" width="295" alt="英文输入悬浮栏"></p>

拖动纸飞机就能挪走悬浮栏。轻按 <kbd>Shift</kbd> 切中英文，任务栏上的「中」和「A」会跟着切换。习惯用键盘的话，右键隐藏悬浮栏就好。

## 有些字，可以少打几次

| 想写的内容 | 怎么敲 |
| --- | --- |
| 现在几点了 | `sj`，通常按 2 取时分，按 5 精确到秒 |
| 今天几号、星期几 | `rq`、`xq`，或者试试 `mingtian` |
| 日期和时间、Unix 时间戳 | `dt`、`sjc` |
| 从「收到」里取一个字 | <kbd>[</kbd> 取「收」，<kbd>]</kbd> 取「到」 |
| 👍、😂、❤️ | `dianzan`、`xiaoku`，或 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> 搜表情 |
| 中英文标点、全半角 | <kbd>Ctrl</kbd> + <kbd>.</kbd>、<kbd>Shift</kbd> + <kbd>空格</kbd> |

**还有一些字，只有你知道怎么选。** 比如你常去的「松竹里」。输入 `songzhuli`，先选「松竹」，再选「里」。下一次，白纸就能把「松竹里」作为整词候选。常用词、最近改选和前后搭配也会影响排序。翻页、浏览、取消都不算确认。

<details>
<summary>这些记忆放在哪里？</summary>

词频与习惯各用一个 16 KiB 文件，放在本机 `%LOCALAPPDATA%\QingIME`。保存的是词条指纹、计数和词库位置，没有逐键输入日志。手工短语另存，卸载时保留。文件没有加密，请勿写入密码、验证码等敏感内容。[查看数据说明](docs/guide.md#自动记住打字习惯)

日常输入在本机完成，无需登录。没有广告、云端 AI、语音服务、皮肤商店或独立驻留进程。

</details>

## 拆开这架纸飞机

<img align="right" src="docs/installer.png" width="46%" alt="白纸输入法安装器，蓝色折纸飞机，立即安装与先试打">

**[下载白纸输入法 0.6.0](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.6.0/BaiZhi-IMC-0.6.0-Setup.exe)**

1. 双击 EXE，选「先试打」即可体验，无需管理员权限。
2. 选「立即安装」或「立即升级」，确认 Windows 管理员授权。现有默认输入法保持不变。
3. 按 <kbd>Win</kbd> + <kbd>空格</kbd>，选「白纸输入法」。

从清简拼音升级可保留个人词库。旧窗口可能需要完全退出后重开。可在 Windows「已安装的应用」里卸载。

<br clear="all">

> 此版本尚未进行代码签名。请从本仓库的 [Releases](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases) 下载，并对照发布页的 SHA-256 校验文件。

## 留给喜欢看代码的人

在 18,900 次预热后的固定按键样本里，0.6.0 的引擎 P50 为 **9.2 微秒**，P95 为 **19.7 微秒**。包含候选框调用的 64 位 Windows TSF 测试中，每键 P50 约 **0.49 毫秒**。两项测试的范围不同，详见[测试环境、样本和限制](docs/verification.md)。

```powershell
git clone https://github.com/ZhaoZan010903/BaiZhi-IMC.git
cd BaiZhi-IMC
.\Build.ps1 -FetchCompiler -Test -Installer
```

构建脚本下载并校验指定版本的 LLVM-MinGW，输出位于 `release\`。构建和测试不会自动安装输入法。

[音节切分与候选排序](engine/decode.cpp) · [错键标注与组字](engine/session.cpp) · [本机学习](engine/habits.hpp) · [Windows TSF](win/tsf/) · [安装器](packaging/gui/) · [词库来源](data/README.md) · [许可与致谢](NOTICE.md)

---

<p align="center"><strong>字留下，白纸退场。</strong></p>
<p align="center"><sub>如果有一串拼音总是选错，欢迎在 <a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/issues">Issues</a> 留下拼音、期望结果和实际候选。请隐去私人聊天内容。</sub></p>
