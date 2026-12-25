# 上一句怎样影响下一次输入

在同一个输入框里，先选完“会议”，接着按下 `jy`，输入法可以用“会议”提供的线索，比较“纪要”和其他同样符合拼音的候选。如果接下来谈到天气、出行，持续出现的新线索会降低旧话题的影响。**此前没有打过的词也能得到支持。** 这里的例子展示工作方式，不承诺固定的候选顺序。

[跨轮预测器](../../engine/forecast.hpp)只用已确认的内容建立临时语境，最多保留 500 个汉字的特征和断句标记。特征码可以反查，仍按私有状态处理。[会话管理](../../engine/intelligence.hpp)在使用前检查语境是否有效。清空记录或超过 90 秒未活动后，旧语境不再参与排序。训练工具只读取准备好的公开材料和项目自编例句，不接触用户词库或私人聊天记录。

## 两张表怎样更新

| 训练阶段 | 累计对话片段 | 累计轮次 | 本阶段使用的材料 |
| --- | ---: | ---: | --- |
| 基础 | 9,664 | 243,097 | [原始快照](README.md)的训练对话和 108 段[自编对话](../writing/scenes.tsv) |
| 加入日常聊天 | 53,382 | 566,778 | [聊天语料](chat.md)中相邻关系完整的 43,718 段对话 |
| 加入商品咨询 | 67,640 | 600,335 | [商品咨询语料](commerce.md)中相邻关系完整的 14,258 段对话 |

**跨轮词图 `forecast.bzf`** 保留 32,767 个词、1,114,980 条方向性联系。[训练器](../../tools/forecast.cpp)分别统计当前轮和后续一至四轮的关联。每个扩展阶段重新读取基础材料及这一阶段包含的对话。表中各行有重合，最终规模看最后一行。

每次扩展都由[合并工具](../../tools/forecast-update.cpp)对比上一次保留的词图和本次重训的词图。已有联系取原强度与本次强度九折中的较大值，避免给重复读取的材料累加分数。每个词最多保留 40 条联系，原有前十条和已获准的短回复联系优先保留。只有同时满足低频、关联少、扩展词表未收录、与自动回复无关的旧词，才会让出位置。两次更新分别替换 723 和 178 个词位。替换前要断开指向旧词的所有联系。

**分布关联表 `relations.bzd`** 读取原始句段和 335,665 条去重的聊天话语，统计一个词附近通常出现哪些词。它不额外读取这些话语的多轮版本，商品咨询中的营销话术也不参与这张通用表。最终 59,499 个特征之间有 3,341,128 条联系。直接共现和共同邻居都能提供同音词辨别线索。

为了控制重训峰值，跨轮训练器按首遍观察到的词数一次分配事件数组。[分布训练器](../../tools/distribution-train.cpp)先在全部语料上统计总量，再按词编号分块处理。每个词对只由一个分块负责，共现事件缓存最多 96 MiB。该限制不包括词表、统计数组和生成的图。客户端仍使用一份跨轮表和一份分布表。

## 怎样重建

在 Windows 仓库根目录使用 PowerShell 7、项目的 LLVM-MinGW 工具链和 Python 3.12。完整复算依赖[原始快照](README.md#重建包含-tatoeba-的完整快照)中 **2026-12-12 的 Tatoeba 归档**。如果只有更新的同名文件，参见下方的公开子集实验。

```powershell
python -B tools/corpora/rebuild.py --fetch
python -B tools/corpora/extension.py --fetch
python -B tools/corpora/extension.py --audit
python -B tools/corpora/chat.py --fetch
python -B tools/corpora/chat.py --audit
python -B tools/corpora/commerce.py --fetch
python -B tools/corpora/commerce.py --audit
pwsh -File tools/Train-Writing.ps1 -TopicsOnly -Verify
```

下载需要显式使用 `--fetch`。缓存齐备后去掉此参数即可离线重建。聊天和商品咨询的准备程序需要前一批材料的摘要来去重、排除留出集。商品咨询中的独立句段不会再重复计入跨轮表。

| [训练命令](../../tools/Train-Writing.ps1)的参数 | 默认输出目录 | 核对对象 |
| --- | --- | --- |
| `-TopicsOnly -Verify` | `build/writing-topics` | 仓库中的两张新版语境表 |
| `-TopicsOnly -LegacyTopics -Verify` | `build/writing-legacy-topics` | 脚本中固定的两张旧表的 SHA-256 |
| `-Verify` | `build/writing` | [六份默认产物](../writing/README.md) |
| `-LegacyTopics -Verify` | `build/writing-legacy` | 两张旧表和其余四份默认产物 |

单独训练两张表时，校验记录位于输出目录的 `TOPICS-SHA256SUMS.txt`。新图的基础版本、中间结果和分布模型的来源配置位于 `topic-stages/`，只有最终模型参与正常构建。自定义目录可以传 `-OutputDirectory`。传入 `-Profile` 时使用[基础来源配置](../writing/sources.tsv)，脚本会为每张表分别添加所需的来源。

只有公开可直接取得的材料时，可重建不含旧版 Tatoeba 的基础对照组。这条路径不要求聊天和商品咨询缓存。由于去重次序和留出样本有差异，不能用完整快照的摘要验证它。

```powershell
python -B tools/corpora/rebuild.py --without-tatoeba --fetch
python -B tests/corpora_check.py --audit --cache build/agent-corpus/public
pwsh -File tools/Train-Writing.ps1 -Prepared build/agent-corpus/public -OutputDirectory build/writing-public-topics -TopicsOnly -LegacyTopics
```

## 简拼与同音词回放

先用普通构建准备一份支持这两张表的词库。下列命令从同一份词库复制出两份临时文件，只替换语境表，再分别回放相同的输入。加上 `-WithHomophones` 时需要 Node.js 来生成全拼样本。

```powershell
pwsh -File Build.ps1
pwsh -File tools/Train-Writing.ps1 -TopicsOnly -LegacyTopics -Verify
pwsh -File tools/Measure-Topics.ps1 -WithHomophones
```

[回放脚本](../../tools/Measure-Topics.ps1)默认比较 `build/writing-legacy-topics` 与 `data/writing`。也可用 `-OriginalDirectory`、`-UpdatedDirectory`、`-Dictionary` 指定另两组权重和同一个底本词库。[词库测试工具](../../tests/topic-lexicon.cpp)仅在 `build/` 下的新目录创建对照副本。脚本结束时删除这两份临时词库，保留输入摘要 `inputs.sha256`、回放程序摘要 `programs.sha256`、固定的测试目标、`ranks.tsv` 和每个来源的回放日志。目标文件含有公开留出文本，只适合在本地验证。

对照实验固定同一个 Windows x64 解码器、词典及其余模型，只替换两张语境表。先用旧词图在下一轮中选择能识别的第一个词，按稳定顺序抽取目标，导出同一批拼音首字母，再让两组逐键输入。每次只提交目标之前的历史，最长 500 字。下表的“新词”指目标词没有出现在该段历史中，仍须是词图中可识别的词。

本文各组对照使用同一份开发词库底本，SHA-256 为 `4A98062FFC73B61A088E308A7060AF15FD13317C7FB496FCCEBA6DF8597FBD1A`。这份底本尚未加入 0.9.3 的两张新神经网络权重。用当前版本重跑时，脚本仍能在同一底本下比较两组词图，命中数可能随解码器和其他模型而变化。

| 留出材料 | 固定目标数 | 首选命中，旧 → 新 | 前五命中，旧 → 新 | 其中新词的首选命中，旧 → 新 |
| --- | ---: | ---: | ---: | ---: |
| 原对话 | 260 | 118 → 117 | 194 → 196 | 57 → 56，计 166 个 |
| 会议 | 260 | 134 → 134 | 195 → 196 | 42 → 42，计 135 个 |
| 日常聊天 | 520 | 172 → 292 | 351 → 409 | 115 → 204，计 419 个 |
| 商品咨询 | 300 | 106 → 182 | 208 → 254 | 62 → 126，计 224 个 |

单独看全拼的同音词选择，原对话和会议的 640 项只给此前轮次时，首选仍为 576 项，前五从 639 项到 638 项。另选 320 项日常聊天同音词，只给此前轮次时首选从 289 项到 292 项，只给本轮已输入的部分时从 301 项到 305 项，两者合用时从 299 项到 304 项。**主要收益在同类对话的简拼，原场景仍有个别退步。**

## 预测到一个词和展示一条回复

[后台回放](../../tools/forecast-eval.cpp)在读入下一轮之前预测。前十命中指下一轮里至少有一个词进入后台前十。新词前十另行排除历史中出现过的词再排名。两个计数会重合。后台预测可以帮助输入拼音后的排序，只有获准的短语能进入未按键时的回复候选。

[回复回放](../../tests/topic-drift.cpp)另行开启连续建议，模拟逐轮确认，记录实际排序给出的至多三条可点选短回复。回复的相对门槛仅与其他获准回复比较。新增普通词不会挤掉已达到门槛的回复，也不能自行成为一条新回复。

| 留出材料 | 可预测轮次 | 后台前十命中，旧 → 新 | 新词前十命中，旧 → 新 | 有回复展示的轮次 | 下轮包含所示短语 | 下轮以所示短语开头 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 原对话 | 5,238 | 4,016 → 4,028 | 2,859 → 2,859 | 410 | 9 | 5 |
| 会议 | 2,190 | 1,796 → 1,817 | 1,186 → 1,142 | 430 | 10 | 2 |
| 日常聊天 | 3,388 | 1,115 → 2,325 | 720 → 1,892 | 251 | 27 | 27 |
| 商品咨询 | 300 | 150 → 227 | 119 → 182 | 101 | 10 | 7 |

最后三列在两组中相同。短语完全出现在下一轮中就记一次，不能据此推断用户会点击，也不表示能生成整句。会议里新词前十少命中 44 轮，提示过往话题和重复用语仍可能占据候选。

### 多看几轮有多大帮助

只用新版词图，在同一批对话上分别保留上一轮、最多 500 个汉字，得到以下后台预测结果。两组判断新词时都排除完整窗口里出现过的词。相应日志为 `history-*.log`。

| 留出材料 | 历史达到 500 字的轮次 | 后台首选命中，上一轮 → 多轮 | 前十命中，上一轮 → 多轮 | 新词前十，上一轮 → 多轮 |
| --- | ---: | ---: | ---: | ---: |
| 原对话 | 67 / 5,238 | 1,776 → 1,849 | 4,019 → 4,028 | 2,868 → 2,859 |
| 会议 | 1,837 / 2,190 | 843 → 840 | 1,808 → 1,817 | 1,142 → 1,142 |
| 日常聊天 | 0 / 3,388 | 653 → 644 | 2,305 → 2,325 | 1,902 → 1,892 |
| 商品咨询 | 0 / 300 | 60 → 56 | 232 → 227 | 185 → 182 |

多轮记录有助于找回已提到的词，首选变化则因材料而异。聊天和商品咨询都没用满 500 字，不能据此判断两种场景应该保留多少字。前面看到的聊天简拼提升包含了新增训练材料的作用，不能全部归因于窗口长度。

## 把问答材料加入分布表会怎样

我们试过把 [GX 中文提问与工作语句](instruct.md)的 16,995,094 个汉字也加入分布关联表。保持跨轮词图、解码器和词库不变，单独重训 `relations.bzd`。试验表有 3,822,547 条联系。两个来源的首选命中变化方向相反，因此**正式分布表保留日常聊天版**。GX 另供神经模型训练使用，常规语境表重建无需下载它。

| 全拼同音词样本 | 样本数 | 首选命中，正式表 → 加入 GX | 改对 / 改错 | 前五命中，正式表 → 加入 GX |
| --- | ---: | ---: | ---: | ---: |
| GX 单句，给出目标前的文字 | 931 | 849 → 855 | 8 / 2 | 929 → 929 |
| 日常聊天，只给本轮目标前的文字 | 3,200 | 3,102 → 3,095 | 3 / 10 | 3,198 → 3,198 |

对照时只向输入法提交左侧已确认的文字，然后逐键输入目标拼音。GX 单句拿掉上文后，正式表只靠全拼命中 816 个首选、928 个前五。两组材料的首选变化都集中在十几条以内，且部分聊天样本来自同一段对话，无法据此推断真实输入中的收益。

[取样程序](../../tests/topic-instruct.js)从 1,800 条 GX 留出句段中，取每句首个符合条件的两至六字同音词。该词前方至少四个字，前文中没出现过这个词，词典频数至少 1,000，另有同长同拼的常用词。符合条件的有 1,575 条，每词至多四次，剩下 1,212 条。固定散列划出 281 条开发样本，另外 931 条用于测试。聊天对照沿用上文按整段对话划分的测试集，取消每词最多四次及总共 320 条的限额。两次聊天测试的样本有重叠，不能把结果相加。

### 单独复算这次试验

先按前文生成 `build/writing-topics` 和词库，再按 [GX 语料说明](instruct.md#本机复算)准备固定的训练与留出材料。以下命令仅在 `build/` 中创建试验文件。来源行中的 3 是计数权重，第三栏的 25 是神经训练配置字段，分布训练器会读取全部句段。

```powershell
$trial='build/topic-gx-check'
New-Item -ItemType Directory -Path $trial -Force | Out-Null
$profile=@(Get-Content -LiteralPath 'build/writing-topics/topic-stages/distribution.tsv' -Encoding utf8)
($profile+@("instruct`t3`t25")) | Set-Content -LiteralPath "$trial/sources.tsv" -Encoding utf8NoBOM
& 'build/writing-topics/distribution-train.exe' 'build/agent-corpus' "$trial/sources.tsv" "$trial/relations.bzd"
if($LASTEXITCODE){throw 'GX trial failed'}
Copy-Item -LiteralPath 'data/writing/forecast.bzf' -Destination "$trial/forecast.bzf"
pwsh -File tools/Measure-Topics.ps1 -InstructAblation -OriginalDirectory data/writing -UpdatedDirectory $trial
```

试验表的 SHA-256 为 `E11993A8ACF27DE80DCAEA140B1A7F697A0E7003C550D27136FCD935E747B7A2`。回放脚本会核对两组的跨轮表一致，再生成 `changes.log` 和 `ranks.tsv`。材料的来源与处理说明见 [GX 声明](instruct-NOTICE.txt)。

## 适用范围与材料说明

- 简拼和跨轮回放按整段对话划分开发和测试，固定随机种子，约四分之一的留出对话用于开发。[全拼测试](../../tests/semantic-corpus.js)沿用原对话和会议的既有回归样本，新增聊天则从同一份测试分区抽取。测量时使用独立临时配置，禁用个人学习。本文数字用于比较这次词图更新，其他解码器版本、更换词典或重新导出目标都可能改变结果。
- 新材料以合成对话为主。日常聊天偏向校园和青年生活，商品咨询有明显的营销话术偏差。测试只反映这些来源上选定的任务，不能代表真实用户的输入准确率。
- 两张表只保存词表中的词、拼音、特征码及统计参数。原始材料和留出集保留在本地训练目录。来源、修改方式和使用限制分别见[基础语料](README.md)、[补充语料](extension.md)、[聊天](chat.md)和[商品咨询](commerce.md)。
- 分发时请保留[主声明](NOTICE.txt)、[例句署名](../NOTICE.tatoeba.txt)、[补充声明](extension-NOTICE.txt)、[聊天声明](chat-NOTICE.txt)和[商品咨询声明](commerce-NOTICE.txt)。
