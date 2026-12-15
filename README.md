<p align="center">
  <img width="100%" src="docs/baizhi.svg" alt="白纸输入法。haodi 保留完整读音，得到好滴。shouduao 划去多余的 u，得到收到。">
</p>

<p align="center">
  <strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/BaiZhi-IMC-0.8.3-Setup.exe">Windows 0.8.3 安装包</a></strong>
  　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/BaiZhi-IMC-0.8.3-Preview.zip">免安装试打</a>
  　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.2/BaiZhi-IMC-Android-0.8.2-Preview.apk">Android 0.8.2 试用版</a>
</p>

**白纸是一款离线中文输入法。** 从拼音到候选，从纠错到个人习惯的学习，每一步都在本机完成。Windows 支持全拼、简拼、小鹤双拼、自然码双拼与五笔 86。Android 共用同一套引擎，另有九键和离线手写。

[Windows 指南](docs/guide.md)　·　[游戏聊天](docs/game-chat.md)　·　[AI 选词动图](#白纸的-ai-怎样选词)　·　[Android 指南](android/README.md)　·　[模型与训练](docs/neural-network.md)　·　[更新记录和校验值](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases)

## 「好滴」里的 h

朋友发来一句「明早九点见」。你敲下 `haodi`，想回「好滴」，输入法却删掉开头的 `h`，把「奥迪」排到了第一位。

在[旧版的评分表](问题记录.md)里，「奥迪」的词库权重约为「好滴」的 147 倍。即使为删掉 `h` 扣了 5 分，「奥迪」仍以 13.32 分胜过了完整拼对的「好滴」（11.12 分）。

从 0.8.2 开始，白纸先按原始按键查找完整读音。**词库中有完整匹配，就把首选留给这个读音。** 漏键、多键、邻键和换位产生的纠错建议仍可供选择，同音词的次序则随个人习惯变化。

| 中文全拼 | 新档案的首选 | 按键细节 |
| --- | --- | --- |
| `haod` → `haodi` | 好的 → 好滴 | 删掉最后一个 `i`，首选回到「好的」 |
| `aodi` | 奥迪 | 两种拼法各自匹配 |
| `shouduao` | 收到 | 多余的 `u` 带删除线。空格确认，普通编辑框中按 Enter 可保留原串 |

[词库回放](docs/verification-082.md)覆盖 456,566 组普通全拼，首选读音均保留了输入字母。保留低频词也有取舍。在另 596 组单次错键测试中，目标词全部进入首页，首选命中从 588 组降至 578 组。例如 `jintan` 优先显示地名「金坛」，「今天」排在后面。

## 表情既可以点选，也可以搜

Windows 中文全拼下依次按 <kbd>V</kbd> <kbd>E</kbd>，无需按住 Shift。每页最多 25 个表情，底部切换分类，滚轮翻页，单击即可插入。选词后焦点留在原输入框。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/emoji-dark-082.png">
    <img width="490" src="docs/emoji-panel-082.png" alt="白纸的 ve 表情面板。五行五列，第二行第一格为红心，底部有十个分类。">
  </picture>
</p>

也可以直接打 `veheart` 或 `vxheart` 找 ❤️，`vyxiao` 找颜文字。双拼和五笔保留 V 键原有用途，按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> 也能打开面板。[符号、序号与行内算式](docs/symbols.md)

## 白纸的 AI 怎样选词

第一次使用白纸时，输入「开会。」再敲 `jd`。第一项仍是「监督」，第二项出现「记得准时参加」。两个字母为什么能带出六个字？这句话又为什么排在第二位？

![GRU 计算实例。句号让第 0 维从负 0.5760 变为负 0.9698。全部 32 维与「记」的向量做点积，得到相关分 1.7737。均衡档把推荐放在第二位。](docs/gru-neuron.svg)

**检索决定有哪些候选。** 「记得准时参加」来自[接句词表](data/dialogues.tsv)。上句末尾匹配「开会」，这条回复的来源分是 `12 + 0.3 × 2 = 12.60`。简拼 `jd`、混拼 `jidezs` 都能找到它。个人反复确认过的片段也可进入候选池。

**神经网络衡量上文与候选的关联。** 确认「开」「会」「。」时，门控循环单元（GRU）依次更新一组 32 维状态。图中每个点代表一个分量，颜色表示正负，亮度表示绝对值。以句号这一步的第 0 维为例，更新门保留约 6.865% 的旧值，其余取自新信息。两部分相加得到 `−0.03954 − 0.93023 ≈ −0.96977`。

用整组状态与「记」的输出向量逐项相乘再求和，得到 `6.8218`。新档案的个人项为零，相关分约为 `0.26 × 6.8218 = 1.7737`。这条回复的最终分数为 **`12.60 + 0.55 × 1.7737 ≈ 13.58`**。

**排序决定推荐位置。** 13.58 用于比较不同的推荐项，分数本身没有概率含义。均衡档保留普通首选，把胜出的推荐放到第二位。像「开会」和「开户」这样首字相同的普通候选，还会在状态副本上比较第二字。浏览候选不会改变已经确认的语境。

<details>
<summary>展开查看门控公式、个人学习和复算方法</summary>

每个 UTF-16 单元映射到 4,096 行输入向量中的一行。INT8 参数按 `2 / 127` 还原。设输入向量为 `x`，上一状态为 `p`，两者各有 32 维。末尾的 1 表示偏置，`⊙` 表示逐项相乘。

```text
z = sigmoid(Wz · [x, p, 1])          更新门
r = sigmoid(Wr · [x, p, 1])          重置门
n = tanh(Wn · [x, r ⊙ p, 1])         新信息
h = z ⊙ p + (1 − z) ⊙ n              当前状态
```

基础模型用 22,000 条序列训练了五轮，随程序发布。开启学习和自适应后，如果上文有效，且两个候选消耗的按键数相同，主动改选可以调整本机的个人输出向量。令 `Δ` 为选中词与被跳过首选的相关分之差，普通改选的更新幅度是 `0.7 × sigmoid(−Δ)`。沿当前状态方向提高选中词的权重，同时降低原首选的权重。基础模型保持不变。

用空格或标点直接接受自动纠错首选时，白纸跳过该词的自动训练。单独按退格也不会让模型记住一次改选。

[逐项复算与训练数据](docs/neural-network.md) · [重放工具](tools/neural-trace.cpp) · [GRU 内核](engine/neural.h) · [候选排序](engine/intelligence.hpp) · [本机学习设置](docs/intelligence.md)

</details>

## Windows 0.8.3 · 游戏聊天

聊天框里按下回车，可能是想确认一个词，也可能是要发出整句话。白纸把这两步分开。**组词中按回车确认候选，选完后再按回车才交给游戏。** 按住回车时，白纸会忽略这次确认产生的自动重复。按 Esc 可以取消当前组词。

支持 Windows 文本服务框架（TSF）的游戏可以接管候选列表，自行绘制和分页。由白纸显示候选时，聊天框里已有的拼音会从候选栏省去，只留一行供选择。免安装版的「游戏 · 聊天」卡片可以用来练习这组按键。

<p align="center">
  <img width="590" src="docs/game-chat-083.png" alt="离线试打窗口中的游戏聊天示例，输入框显示 nihao，单行候选首选你好。">
</p>

白纸会识别三角洲行动、魔兽世界和英雄联盟的对局程序。其他游戏可以在「输入设置 → 游戏聊天」中添加。候选接管和回车选词已通过 32 位与 64 位 Windows 测试，**三款游戏客户端尚未实测**。游戏需要提供可编辑的文本接口。[游戏设置与兼容范围](docs/game-chat.md) · [验证记录](docs/verification-083.md)

## 安装与数据

- **Windows 10 / 11 x64**　安装后按 <kbd>Win</kbd> + <kbd>空格</kbd> 选择白纸。只想试打可解压 ZIP，运行 `QingTry.exe`。试打数据与系统版分开，试打程序只在自己的窗口里工作。Windows 包未签名，下载后可核对 [SHA-256](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/SHA256SUMS.txt)。
- **Android 8.0 及以上**　[试用 APK](android/README.md) 使用测试签名与独立包名 `im.baizhi.preview2`，可保留旧版。两版各自保存词库。已通过主机测试，尚待 Android 设备实测。
- **个人数据**　无需账号。Windows 系统版的个人数据保存在 `%LOCALAPPDATA%\QingIME`。个人词库与部分学习记录可以从本机文件中恢复，请勿录入密码等敏感内容。可在「候选与学习」暂停学习，在「我的习惯」清除记录。

## 从源码构建

在 Windows x64 上使用 PowerShell 7。首次构建会下载并校验工具链，Android 另需 Node.js 20 或更新版本。构建和测试不会注册系统输入法。

```powershell
# Windows 安装包
.\Build.ps1 -FetchCompiler -Test -Installer

# 免安装试打 ZIP
.\Build.ps1 -FetchCompiler -Test -Preview
.\tools\Bundle-Preview.ps1

# Android 并行试用 APK
.\android\Build.ps1 -FetchTools -Test -Preview
```

产物位于 `release/`。0.8.2 与 0.8.1 的同机七轮对照中，预热后引擎每键耗时中位数从 8.7 降至 7.6 微秒，单次 GRU 前向计算从 2.14 降至 0.62 微秒。窗口绘制和应用接管候选的耗时另见 [0.8.2 引擎测试](docs/verification-082.md) 与 [0.8.3 游戏聊天测试](docs/verification-083.md)。

原创代码和文档采用 [MIT 许可](LICENSE)。拼音词库及派生数据沿用 GPL-3.0-only，五笔 86 码表沿用 LGPL 第 3 版。[词库来源](data/README.md) · [第三方许可](NOTICE.md) · [Android 数据与许可](android/NOTICE.md)
