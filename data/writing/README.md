# 0.9.3 的离线中文模型

Windows 和 Android 共用下表中的 11 份文件。前六份由[离线训练脚本](../../tools/Train-Writing.ps1)重建，其余五份按[字音和语境训练步骤](../../docs/typing-093.md#重建训练)生成。普通构建读仓库里的成品，安装后不需要下载训练材料。查看[语境如何影响候选](../../docs/typing-092.md)、[语境更新与实测](../corpora/updates.md)和[数据来源、许可与版本](../corpora/README.md)。

## 一次训练生成什么

| 文件 | 训练器 | 内容 | 文件字节 |
| --- | --- | --- | ---: |
| [mandarin.bzw](mandarin.bzw) | [位置网络](../../tools/phrase-train.cpp) 与 [组句](../../tools/writing.cpp) | 64 维量化网络、字符表和 2,516,582 项搭配增益 | 17,563,678 |
| [expanded.bzw](expanded.bzw) | 扩展语料训练的第二套位置网络和字符表 | 九轮训练，比较长句中的不同写法 | 17,563,678 |
| [conditional.bzs](conditional.bzs) | [稀疏条件训练器](../../tools/sparse-train.cpp) | 15,210 组读音、53,339 个词、2,741,872 条条件权重 | 22,665,904 |
| [forecast.bzf](forecast.bzf) | [跨轮预测](../../tools/forecast.cpp)与[增量合并](../../tools/forecast-update.cpp) | 32,767 个词，1,114,980 条有方向的联系 | 5,191,648 |
| [senses.inc](senses.inc) | [场景分类](../../tools/sense-train.cpp) | 81 个场景、44,740 项线索和目标权重，编入引擎 | 1,163,843 |
| [relations.bzd](relations.bzd) | [分布关联](../../tools/distribution-train.cpp) | 59,499 个词语特征、3,341,128 条关系 | 14,316,524 |
| [boundaries.inc](boundaries.inc) | [音节切分](../../tools/neural/boundaries.js) | 字母边界、全拼与简拼的转移代价，编入引擎 | 801,262 |
| [reader.bzn](reader.bzn) | [双向拼音预测](../../tools/neural/baizhi_train.py) | 已选前缀和待解释按键，两个 128 维循环网络 | 6,985,764 |
| [listener.bzl](listener.bzl) | [多轮语境模型](../../tools/neural/train_context.py) | 六段历史与本次拼音，四层注意力网络 | 7,828,064 |
| [continuations.bzc](continuations.bzc) | [简拼接续](../../tools/neural/continuations.cpp) | 同句末尾一至三个字和新按键，1,111,642 条条件统计 | 9,961,492 |
| [lexlinks.bzk](lexlinks.bzk) | [词语关联](../../tools/Train-Lexlinks.ps1) | 49,152 个上文词，752,385 条有方向的关联 | 6,608,920 |

其中九份二进制文件由[词库构建器](../../tools/sequence.cpp)转换为定长表。源文件大小、展开后映射的表、运行时内存和安装包压缩大小分开计算。参见[存储预算](../../docs/intelligence.md#存储与边界)与[文件校验值](SHA256SUMS.txt)。

[口语句式](../../engine/repeat.inc)另由[统计脚本](../../tools/corpora/repetition.py)从公开训练集生成。它只占用 2,292 字节的编译后空间。计算总预算时按编译后的表大小计入一次。

### 句子里哪个字更合适

[采样配置](sources.tsv)第三列表示神经网络每轮抽取该来源句段的百分比。第二列用于计算搭配频数，16 计为一次观测。整套快照中，会议和访谈约占六成字数，采样比例取 5%，频数权重取 1。普通话例句采样 100%，权重取 32。训练还会使用词典中的读音及词条，组句统计纳入 444,512 个词条，位置网络从中选取 185,421 项。词条与句段有重合。

训练时依次遮住候选句中的字。离它一、二、三字的左邻和右邻各占一组位置，四到九字的左右邻居分别共享一组。网络把八组位置提供的 64 维向量汇合，再对比原字、同音字、首字母相同的字和其他负样本。七轮累计 **31,328,125 次抽样更新**。训练日志中的成对判断只检查网络如何比较两种写法。最终输入体验在解码器中单独测量。

[C 推理核](../../engine/phrase_network.h)提供 8,192 个符号位置，输入和输出权重均为有符号 8 位整数。左右文来自正在比较的候选串，不读取应用中光标后的内容。[候选重排](../../engine/rerank.hpp)将网络分数和二至六字的搭配分结合。个人输入不会改写这些公共权重。

### 两套网络如何分工

通用组句网络用 13 类材料训练七轮。[补充语料](../corpora/extension.md)增加了 204,229 个句段、2,705,467 个汉字。扩展网络覆盖两批材料，共 1,979,318 个句段、22,331,389 个汉字。训练时，新增来源的频数权重为 11，采样比例为 65%。九轮共作 56,111,417 次抽样更新。两套网络共享了大部分训练集，独立汉字数不能相加。

查找组合时通用模型先计算候选。至少两条可比较的路径、首条长度达到四字时才进入神经重排。六字起，[选择函数](../../engine/rerank.hpp)比较两套模型对当前第一条候选的相邻字符打分差，单项截在 ±1.5。只有差值之和大于字数乘 0.05，才用扩展网络。每次重排只算一套神经网络，主要比较候选不同的字及其邻居。

### 同音词的稀疏条件表

同一读音对应多个同长词时，用读音和字数定位一个组。训练器先用词频动态规划切分公开语料，再统计一个词前面一至五字的连续片段，以及同一段和前四轮中的其他双字词。额外语料在这里的计数权重为 12。共观察到 4,097,785 次有歧义的词，产生 39,497,332 次特征计数，含 19,491,688 次跨轮计数。训练时会检查冲突，去掉只出现一次的连续搭配、出现不足三次的主题搭配和没有过半支持的选择。留下 1,204,771 条连续搭配、1,537,101 条主题关联。

运行时，[稀疏查表](../../engine/sparse.hpp)为这一组最多 32 个同音词累积证据。只查询当前上文能提取的特征，至多五个连续后缀和 499 个相邻双字。句读两边不会连成词。紧邻的完整词能支持原本常用的首选，避免末尾一个字带偏整词。模型文件通过只读映射访问，系统按需调页。磁盘体积不等于每次按键遍历的数据量。

### 从「火锅」想到「出发」

[场景表](contexts.tsv)有三列，分别表示场景、线索词和该场景中可能用到的词。例如「火锅」属于约饭线索，「出发」属于可能的后续词。这层使用人工先验，表里没有拼音、候选序号或必选答案。训练器依据线索给 711,306 个公开句段附加弱标签，再估计不同词对场景的支持度。来自同一批示例的演示不用于估计泛化能力。

[分布关联](../../engine/distribution.hpp)从 39,390,781 次共现中学习，把直接出现过的词对和共享邻居的词对分开。每个源词最多留 72 条边，1,138,536 条有直接支持，2,202,592 条靠间接关系。较远的关联可能错误，排序还要比较次高分和已有偏好。

[跨轮预测](../../engine/forecast.hpp)在 9,556 段公开对话和 108 段[自编对话](scenes.tsv)的基础上，加入 43,718 段[日常聊天](../corpora/chat.md)和 14,258 段[商品咨询](../corpora/commerce.md)。共 67,640 段、600,335 轮。训练器分别统计同一轮内和随后一至四轮的方向性联系。671,512 条联系的跨轮分数达到 15，部分同时有轮内支持。句段和对话会用到相同的文字，统计字数时只计一次。

键入拼音后，先按已输入的字母筛选，再检查逐音节匹配。没有按键时，仅有 151 条经过筛选的短语可以参与跨轮回复，其中包含[自编短语](replies.tsv)。新语料只补充普通词之间的关联，不能将一段训练原文直接变成回复。分组回放和已知局限见[语境更新记录](../corpora/updates.md)。

## 怎样复算

在 Windows 仓库根目录用 PowerShell 7 执行。普通构建先备好项目工具链。复算还需 Python 标准库和[固定快照](../corpora/README.md#重建包含-tatoeba-的完整快照)，尤其是 2026-12-12 的 Tatoeba 归档。下载仅在显式指定 `--fetch` 时进行。

```powershell
python -B tools/corpora/rebuild.py --fetch
python -B tools/corpora/extension.py --fetch
python -B tools/corpora/extension.py --audit
python -B tools/corpora/chat.py --fetch
python -B tools/corpora/chat.py --audit
python -B tools/corpora/commerce.py --fetch
python -B tools/corpora/commerce.py --audit
python -B tests/corpora_check.py --audit --check-dialogs data/writing/scenes.tsv --check-replies data/writing/replies.tsv
pwsh -File tools/Train-Writing.ps1 -Verify -Profile data/writing/sources.tsv
```

默认输出目录为 `build/writing`。用相同的 LLVM-MinGW、完整语料和默认的七轮、九轮配置复算时，`-Verify` 逐一检查六份产物的 SHA-256。若要对比不同轮数，改用单独的输出目录，去掉 `-Verify`。校验时不会覆盖随仓库提供的模型。

只重建语境模型可加 `-TopicsOnly`。再加 `-LegacyTopics` 可按更新前的语料、算法和文件摘要复算旧版。见[重建及校验步骤](../corpora/updates.md#怎样重建)。

没有旧版 Tatoeba 快照时，可重建其余公开来源的对照组。它有 18,657,495 个汉字，适用于新实验，不能对照完整版的文件摘要。

```powershell
python -B tools/corpora/rebuild.py --fetch --without-tatoeba
python -B tests/corpora_check.py --audit --cache build/agent-corpus/public
pwsh -File tools/Train-Writing.ps1 -Prepared build/agent-corpus/public -OutputDirectory build/writing-public -WithoutExtension -LegacyTopics
```

[训练语料署名](../corpora/NOTICE.txt) · [补充语料署名](../corpora/extension-NOTICE.txt) · [聊天语料署名](../corpora/chat-NOTICE.txt) · [商品咨询署名](../corpora/commerce-NOTICE.txt) · [问答语料署名](../corpora/instruct-NOTICE.txt) · [测试方法和已知问题](../../docs/typing-093.md)
