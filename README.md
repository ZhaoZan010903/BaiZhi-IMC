<p align="center">
  <img width="100%" src="docs/baizhi.svg" alt="白纸输入法 · 你定读音，白纸排词。">
</p>

<p align="center">
  <strong><a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/BaiZhi-IMC-0.8.3-Setup.exe">Windows 0.8.3 安装包</a></strong>
 　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/BaiZhi-IMC-0.8.3-Preview.zip">免安装试打</a>
 　·　<a href="https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.2/BaiZhi-IMC-Android-0.8.2-Preview.apk">Android 0.8.2 试用版</a>
</p>

**白纸是一款离线中文输入法。** 查词、纠错和神经网络推理都在本机完成，无需账号。你常选的词，白纸可以学。你不想保留的偏好，也能让它忘。

[输入方案](#输入方案)　·　[纠错](#把首选留给拼对的音)　·　[本地 AI](#白纸的-ai-怎样选词)　·　[表情与符号](#表情与符号)　·　[游戏聊天](#游戏聊天)　·　[安装与构建](#安装与构建)

## 输入方案

![全键盘、拼音九键与手写轨迹。全键盘与九键高亮对应的字母，手写区逐笔绘出汉字。](docs/input-modes.svg)

**全拼可以夹着简拼打。** 引擎按音节拆分按键，用词库和前后词的搭配给整句排序，一次最多分析 24 个音节。小鹤双拼和自然码双拼会还原读音，五笔 86 支持短码、前缀补全和连续输入。还支持中英混输、姓名候选和简繁转换。

Windows 和 Android 共用一套 C++ 输入引擎。**Android 另有拼音九键和离线手写。** 九键按数字索引查找读音，允许手动分词。手写识别先按笔画方向和位置筛选字形，再比较笔迹，写错一笔可以单独撤回。

[Windows 使用指南](docs/guide.md) · [Android 使用指南](android/README.md) · [长句解码](engine/sentence.hpp) · [手写识别](android/app/src/main/java/im/baizhi/InkRecognizer.java)

## 把首选留给拼对的音

中文全拼先检查音节边界，再查整词。**完整匹配锁定读音，同音词仍然可以重排。** 词库里再冷门的词也享有这条规则，积极推荐模式同样遵守。

![有完整匹配时，原读音进入首选。同音词按语境排序，漏键、多键、邻键、换位只能提供补充候选。](docs/spelling-paths.svg)

漏键、多键、邻键和换位由纠错引擎处理，模糊音可以独立开关。候选栏标出改动，退格按实际敲下的键删除。用空格或标点接受自动纠错首选时，白纸会跳过这次训练，免得把自己的猜测学成你的习惯。

<details>
<summary>这条规则的收益和代价</summary>

0.8.3 对词库中的 456,566 组普通全拼逐组回放，首选读音改写 **0 次**。每组词频最高的词都在首页。这个测试衡量读音保留，无法判断每个人想选哪个同音词。

有些错拼碰巧也是完整词。优先保留原读音后，596 组单次错键中，预设目标排第一的数量从 588 降至 578，全部 596 组仍能在第一页选到目标词。

[解码器](engine/decode.cpp) · [回放脚本](tests/spelling.js) · [原始问题与评分](问题记录.md) · [新旧版对照](docs/verification-082.md)

</details>

## 白纸的 AI 怎样选词

**词库找词，网络读上文。** 白纸从拼音候选、内置接句和个人短语中挑选推荐。每次确认文字，门控循环单元（GRU）就把新信息写进 32 个数。只浏览候选，不会改变这段记忆。

![32 个真实神经网络分量更新并投影到候选首字向量。青色为正，蓝色为负，亮度表示绝对值。基础相关分叠加个人项后限制在负 6 到 6。](docs/gru-neuron.svg)

图中每个圆点对应一个分量。青色为正，蓝色为负，越亮表示绝对值越大。**更新门**决定留下多少旧状态，**重置门**决定计算新信息时能用多少上文。新状态与候选首字的输出向量逐项相乘、求和，再叠加个人偏好。

遇到与首选同一个字开头的普通中文候选，引擎会复制当前状态，试算一次共同的首字，再比较第二个字。整组候选共用这次计算。

普通中文候选充足时，白纸最多插入一条推荐。均衡档放在第二位，保守档放在第三位。积极档允许高分推荐竞争首位，完整拼音和手动置顶仍受保护。

<details>
<summary>展开计算式、训练方法与个人学习规则</summary>

基础模型由 [C11 训练器](tools/train.c)在构建时用 22,000 条序列训练五轮，量化为 INT8 后随程序发布。输入表和输出表各有 4,096 行，每行 32 维。运行时按 UTF-16 单元查表，参数乘以 `2 / 127` 还原。门权重预先转置，便于并行计算。在[同机测试](docs/verification-082.md)中，处理一个输入单元的前向计算由 2.14 微秒降至 0.62 微秒。

记输入向量为 `x`、上一状态为 `p`。方括号表示拼接，末尾的 1 用于偏置，`⊙` 表示逐项相乘。

```text
z = sigmoid(Wz · [x, p, 1])       更新门
r = sigmoid(Wr · [x, p, 1])       重置门
n = tanh(Wn · [x, r ⊙ p, 1])      新信息
h = z ⊙ p + (1 − z) ⊙ n           新状态

基础分 = 0.26 × dot(h, 首字输出向量)
个人分 = dot(h, 个人整数向量) / 2048 × 时间衰减系数
相关分 = clamp(基础分 + 个人分, −6, 6)
推荐分 = 来源分 + 0.55 × 相关分
```

来源分取决于短语来自哪里、匹配到多长的上文。推荐分用于比较推荐项，不代表概率。缺少上文时相关分为零，缺少个人记录时个人分为零。

开启自适应学习、上文有效且两个候选消耗相同按键数时，主动改选可以调整个人输出向量。令 `Δ` 为选中词的相关分减去原首选的相关分，普通改选的更新幅度为 `0.7 × sigmoid(−Δ)`。沿当前状态方向提高选中词的权重，降低被跳过首选的权重。基础模型保持不变。

</details>

[逐维动画与数值复算](docs/neural-network.md) · [GRU 内核](engine/neural.h) · [候选排序](engine/intelligence.hpp) · [重放工具](tools/neural-trace.cpp)

## 表情与符号

Windows 中文全拼下依次按 <kbd>V</kbd> <kbd>E</kbd>，展开 **5 × 5 表情面板**。鼠标点选、滚轮翻页，接着输入拼音或英文就能搜索。双拼和五笔用 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> 打开，原有编码照常使用。

![五行五列的表情面板。单击红心，表情插到光标位置，原输入框保持焦点。](docs/emoji-click.svg)

面板收录 1,898 个基础 Emoji，分成 10 栏。搜索先匹配完整关键词，再按前缀补充。候选窗接收鼠标点击时不抢焦点，选完就能接着写。Android 沿用触屏候选栏。

**符号可以按读音找，算式可以在行内算。** 序号、希腊字母、单位、上下标和颜文字共用候选栏。全拼输入 `v` 加算式，可以选结果，也可以把整个等式写进正文。

[浅色面板](docs/emoji-panel-082.png) · [深色面板](docs/emoji-dark-082.png) · [符号与算式](docs/symbols.md) · [表情索引](engine/emoji.hpp)

## 游戏聊天

**Windows 0.8.3 的游戏模式把选词和发送分开。** 组词时回车确认候选，按住不放产生的重复按键会被忽略。组词结束后，再按一次回车才交给游戏。Esc 取消当前组词。

![两种显示方式示意。左侧是白纸显示的单行候选窗，右侧是游戏接管后自行绘制、分页的候选。](docs/game-windows.svg)

白纸通过 Windows 文本服务框架（TSF）提供候选、分页、选中与确认接口。游戏接管时，白纸收起外部窗口。由白纸绘制时，聊天框已经显示的拼音就不再重复，只留一行候选。

内置三角洲行动、魔兽世界和英雄联盟对局程序的识别规则，可在「输入设置 → 游戏聊天」添加其他程序。**已通过 32 位和 64 位 Windows 测试宿主验证，三款游戏客户端尚未实测。** 游戏需要开放可编辑的文本接口，独占全屏可能遮挡外部候选窗。

[游戏设置与排查](docs/game-chat.md) · [候选接口](win/tsf/candidate_element.hpp) · [兼容性与性能测试](docs/verification-083.md)

## 安装与构建

**Windows 10 / 11 x64**　安装后按 <kbd>Win</kbd> + <kbd>空格</kbd> 选择白纸。只想试打，解压 ZIP 后运行 `QingTry.exe`，输入仅在试打窗口生效。Windows 文件未签名，下载后请核对 [SHA-256](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/download/v0.8.3/SHA256SUMS.txt)。

**Android 8.0 及以上**　[试用 APK](android/README.md) 使用测试签名和独立包名 `im.baizhi.preview2`，可以与旧版共存，词库分开保存。已通过主机测试，尚待 Android 设备实测。

**学错了，可以忘。** 在「候选与学习」暂停学习，或在「我的习惯」删除规则、清除学习记录。Windows 系统版数据保存在 `%LOCALAPPDATA%\QingIME`。部分记录可以从本机文件恢复，请妥善保管个人词库。[学习与数据管理](docs/intelligence.md)

<details>
<summary>从源码构建 Windows 与 Android 版本</summary>

在 Windows x64 上使用 PowerShell 7。首次构建会下载并校验工具链，Android 另需 Node.js 20 或更新版本。构建与测试不会注册系统输入法。

```powershell
# Windows 安装包
.\Build.ps1 -FetchCompiler -Test -Installer

# 免安装试打 ZIP
.\Build.ps1 -FetchCompiler -Test -Preview
.\tools\Bundle-Preview.ps1

# Android 并行试用 APK
.\android\Build.ps1 -FetchTools -Test -Preview
```

产物位于 `release/`。[输入引擎验证](docs/verification-082.md) · [Windows 聊天与升级验证](docs/verification-083.md)

</details>

原创代码和文档采用 [MIT 许可](LICENSE)。拼音词库及派生数据沿用 GPL-3.0-only，五笔 86 码表沿用 LGPL 第 3 版。[词库来源](data/README.md) · [第三方许可](NOTICE.md) · [Android 数据与许可](android/NOTICE.md) · [所有版本](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases)
