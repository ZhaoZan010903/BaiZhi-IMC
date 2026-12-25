# 白纸输入法的中文训练语料

0.9.3 在基础与补充快照之外，加入[日常聊天](chat.md)、[商品问答](commerce.md)和[中文提问与工作语句](instruct.md)。[分开比较语料带来的变化](updates.md) · [神经模型训练与测试](../../docs/typing-093.md)

离线训练使用两种输入。**句段**用来学习字词搭配，**按轮保留的对话**用来学习上文和下一次输入之间的联系。两种输入会用到同一份正文，统计时不能把字数相加。安装包只需带上生成的权重和许可说明，原文、原始对话、参与者信息与留出集不进入安装包。

完整快照中共有 **1,775,089 个不同句段、19,625,922 个汉字**。其中 296,153 段长度至少为 16 字。另有 9,556 段训练对话，共 242,665 个发言。最后一个发言之前至少有 500 字上文的对话有 1,444 段。这些数字反映数据覆盖范围。输入准确率和实际采用的训练量需要分别测量。

[额外的 204,229 段中文材料](extension.md)单独制备，用于 0.9.2 的稀疏同音词排序和扩展组句网络。合并主语料后共 1,979,318 个句段、22,331,389 个汉字。下文数字仅统计最初冻结的主语料。

## 从仓库根目录重建

脚本仅使用 Python 标准库，已用 Python 3.12 验证。Windows 下将命令里的 `python` 换成自己的 Python 解释器路径即可。源文件约 483 MiB，保留一套中间结果还需约 101 MiB。归档直接流式读取，训练机无需展开整套网站、录音或图片。

### 没有旧版 Tatoeba 快照

先重建可直接从固定版本获取的公开语料。首次联网下载需要显式传入 `--fetch`。之后可去掉此参数，用本地缓存重建。

```powershell
python -B tools/corpora/rebuild.py --without-tatoeba --fetch
python -B tests/corpora_check.py --audit --cache build/agent-corpus/public
```

结果在 `build/agent-corpus/public/`。这套版本有 1,663,521 个句段、18,657,495 个汉字。调用后续 C++ 训练器时，训练根目录和来源配置分别传入 `build/agent-corpus/public` 与 `build/agent-corpus/public/sources.tsv`。这份配置会跳过空的 Tatoeba 文件。原始对话的截取方式保持一致，但去重顺序和留出筛选会受数据来源影响，两套语料生成的权重不可混用来做等价复现实验。

### 重建包含 Tatoeba 的完整快照

Tatoeba 的同名文件每周更新。完整复现需要现有 2026-12-12 的普通话导出归档，SHA-256 见 [sources.tsv](sources.tsv) 最后一行。将已归档的 `cmn_sentences_detailed.tsv.bz2` 放在 `build/agent-corpus/raw/`，也可沿用项目此前的 `build/cmn_sentences_detailed.tsv.bz2`。如果缺失或哈希不符，脚本会停下，不会将更新的导出静默当作旧版。

```powershell
python -B tools/corpora/rebuild.py --fetch
python -B tests/corpora_check.py --audit
```

结果在 `build/agent-corpus/`。后续训练使用仓库中的 [来源权重与采样比例](../writing/sources.tsv)。文件名中含有 `heldout` 的材料仅供评测。请逐项传入 `dialogs/train.tsv` 和 `dialogs/meetings-train.tsv`，避免把同目录中的留出文件一起读入。

### 验证与新增评测

只跑小型单元测试，无需语料、网络或训练模型。

```powershell
python -B tests/corpora_check.py
```

有本地语料缓存后，还能单独检查自编场景与回复词表。检查器会分开核对评测目标和留出整句，发现碰撞时打印原始行号、命中轮次和正文。回复词表只用来检查重合，不会被当作训练材料。两项参数都可重复指定，也可以和 `--audit` 一起使用。

```powershell
python -B tests/corpora_check.py --check-dialogs data/writing/scenes.tsv --check-replies data/writing/replies.tsv
```

完整审计会逐文件核对摘要、行数、字数、长度、字符范围、重复和留出重合情况。预期的五份报告摘要见 [标准版](reports.tsv) 和 [公开源版](reports-public.tsv)。每份报告又记录实际输出文件的 SHA-256。一次独立的重复构建产生了相同的五份标准版报告。

评测输入若有改动，请在新缓存中全量重建。可以重复传入 `--exclude 路径.tsv` 增加额外评测，每行最后一列须为纯汉字目标，清洗和审计两边使用相同的参数。此时报告会随评测变化，可用 `--unpin` 允许新的报告摘要。该参数不跳过原料校验、输出摘要核对、评测指纹检查或重合检查。更新仓库中的固定摘要前，建议复核统计变化并用同一组测试对比模型。

任一上游链接失效或重新压缩导致哈希变化时，可将与清单完全一致的原文件放进相应缓存的 `raw/` 目录。只有重新审核来源和许可后才能在新实验中采用不同快照。

## 训练输入

全部输出为 UTF-8、LF 换行、无 BOM。下表为完整快照中各类句段的统计。每个来源保留独立文件，实际权重和抽样量由训练配置决定。

| `train/` 下的文件 | 句段 | 汉字 | 来源与取舍 |
| --- | ---: | ---: | --- |
| `tatoeba.txt` | 104,805 | 888,173 | [Tatoeba](https://tatoeba.org/) 普通话例句，复用旧版导出和署名 |
| `voice.txt` | 19,908 | 153,446 | [Common Voice](https://github.com/common-voice/common-voice/tree/5c3af468d1480b984b585c29069efae1315c387c/server/data) 大陆和台湾普通话贡献句 |
| `kdconv.txt` | 78,908 | 703,048 | [KdConv](https://github.com/thu-coai/KdConv/tree/653db76432de09a004ba708a68f8bbd5500e6bec) 电影、音乐和旅行训练对话 |
| `crosswoz.txt` | 79,017 | 850,345 | [CrossWOZ](https://github.com/thu-coai/CrossWOZ/tree/df82c9fdff91b9b130f2d6b89110d3870ba6260e) 出行、餐饮、住宿等任务训练对话 |
| `reference.txt` | 47,342 | 732,842 | Common Voice 按 CC0 分发的中文参考句文件 |
| `literature.txt` | 19,500 | 153,107 | 鲁迅的《呐喊》《彷徨》《朝花夕拾》《野草》 |
| `assistant.txt` | 20,415 | 208,125 | [Amazon MASSIVE 1.1](https://github.com/alexa/massive) 的中文助手请求，只取训练集的 utterance 字段 |
| `news.txt` | 183,795 | 2,163,410 | [维基新闻](https://dumps.wikimedia.org/zhwikinews/20261201/) 已发布中文新闻正文，按标记排除转载、非正文及另有授权的材料 |
| `technical.txt` | 115,335 | 1,238,181 | [Kubernetes 中文资料](https://github.com/kubernetes/website/tree/7420e6bb42351bac86b577b41cf0aa54e28a4e1a/content/zh-cn) 的说明性文字，排除代码块和元数据 |
| `meetings.txt` | 1,058,442 | 12,051,030 | [archive.tw](https://github.com/audreyt/archive.tw/tree/58621e0e13ffc23a30b5257c887a17d37f05ca29) 2015 至 2021 年公开会议及访谈的发言正文 |
| `prompts.txt` | 198 | 1,795 | [MozTW](https://github.com/moztw/cc0-sentences/tree/b473f2a3ee52920dce26d86cc02117479e257c18/zh-TW) 两份普通话投稿句，排除聊天日志、地名表和生成文本 |
| `spoken.txt` | 33,186 | 367,164 | 已授权的例句和对话按原发言重切分，保留双字短答和逗号两侧的短语衔接 |
| `essays.txt` | 14,238 | 115,256 | 鲁迅《南腔北调集》和朱自清《欧游杂记》 |

`spoken.txt` 所有句段来自既有语料，包含 879 个双字短答。它能让训练器看到去掉短停顿后的连续输入，其中的词组已部分出现在其他语料。避免据此重复估计独立语料量。

### 多轮对话

`dialogs/*.tsv` 每行保留同一次对话中连续的一段，第一列是来源，其余每列是按发言顺序排列的一轮纯简体中文。原始发言命中敏感信息过滤、评测隔离规则或超出处理长度时，在该处截断，取最长的合格连续片段。不跨越删除的轮次拼接上下文。座谈会可能有多位发言人，轮序只表示前后关系。

| 来源 | 训练场次 | 训练轮数 | 留出场次 | 留出轮数 | 留出末轮前有 ≥500 字 |
| --- | ---: | ---: | ---: | ---: | ---: |
| KdConv | 3,600 | 56,418 | 432 | 4,831 | 19 |
| CrossWOZ | 4,998 | 59,787 | 372 | 2,977 | 6 |
| 公开会议与访谈 | 958 | 126,460 | 69 | 3,155 | 67 |
| 合计 | 9,556 | 242,665 | 873 | 10,963 | 92 |

前两类来自官方训练分区，留出来自 KdConv 的 dev 和 CrossWOZ 的 val，分别写进 `train.tsv`、`heldout.tsv`。公开会议按日期的固定摘要分组，同一天的录音文本只进入同一侧，分别写进 `meetings-train.tsv`、`meetings-heldout.tsv`。只提取发言段落，不使用发言人字段和参会名单。快照里有一份格式损坏的 XML，已按文件名排除。

### 字典与词典

- `dictionaries/han.tsv` 每行依次为汉字、无声调读音、读音样本数。来自 [Unicode 17.0.0 Unihan](https://www.unicode.org/reports/tr38/) 的 kMandarin 和 kHanyuPinlu，覆盖 20,924 字、21,010 条读音记录。零表示只有默认读音，没有测得频数。
- `dictionaries/words.tsv` 每行依次为词条、原频数和来源。共 461,606 条记录，来自 [jieba](https://github.com/fxsjy/jieba/tree/67fa2e36e72f69d9134b8a1037b83fbb070b9775) 以及 [清华大学开放中文词库](https://github.com/thunlp/THUOCL/tree/a30ce79d895d01ab5132a5c74c29703ff7efb4cc) 的十个领域。同源归一后取最大频数，不同来源仍分别保留。同一词在不同来源的原频数含义不同，不宜直接相加。

## 清洗和隔离

1. [基础脚本](../../tools/corpora/prepare.py) 校验来源、转换繁简体并按标点和非汉字边界拆分。简体转换使用 [OpenCC](https://github.com/BYVoid/OpenCC/tree/553a89715de7a5dabcd5706b8987179e7fe82eec) 的词组优先、单字回退规则，会议材料另用地区词汇对照表。仅保留 U+4E00 至 U+9FFF 范围内的字。普通分句限制为 3 至 96 字，口语重切分可保留双字回复。排除长号码、网址、邮件和明显重复串。
2. 仅读取 `tests/*.tsv` 最后一列的纯汉字目标、四列记录中的末段上文与目标组合，以及 `tests/composition.cpp` 中至少四字的中文宽字符串，构成排除表。本次去重后共 826 项。完全相同的目标一律剔除，五字及以上的目标还会按完整子串检查。短词仍可作为其他长句中的普通词汇。逐键测试的拼音和得分不参与训练。冻结语料后编写的 [场景示例](../../tests/examples/) 单独存放，供开发调试和演示，与训练词汇和场景有交集，不能当作留出评测。
3. 除旧版已用的 Tatoeba 外，基础来源按规范化文本的 SHA-256 稳定抽取 8 至 24 字句段，作为单句留出，共 1,217 条。再扫描原先写出的训练材料，移除任何包含留出整句的行。其他来源也使用这份隔离名单。
4. [多轮处理](../../tools/corpora/dialogs.py) 和 [会议处理](../../tools/corpora/meetings.py) 还会检查整轮发言是否已出现在训练句段、词条或按轮拼接的训练对话中。多轮留出每轮至少六字。10,963 个留出发言中有 10,961 个不同的整轮字符串。后续补充来源继续执行以上过滤。
5. [独立检查](../../tests/corpora_check.py) 最后重新遍历已生成的输入，逐项核对摘要并检查重复和完整目标重合。隔离保证适用于本目录脚本生成的材料，范围为上述完整字符串。常识词、短语、同话题材料以及相近改写仍可能重合。其他自编训练集也应分别核查。

## 来源与分发

原料清单按步骤分为 [基础材料](sources.tsv)、[问答新闻和技术文档](supplement.tsv)、[对话验证分区](dialogs.tsv)、[公开会议与投稿](meetings.tsv) 和 [补充散文](extra.tsv)。每行含缓存文件名、原始字节数、SHA-256 和下载地址。程序只取清单里的文件。原始文件、正文、留出集和中间统计均保留在被 Git 忽略的构建目录。

[第三方声明](NOTICE.txt) 列出作者、论文、许可证和处理方式。Tatoeba 的贡献者名单另见 [NOTICE.tatoeba.txt](../NOTICE.tatoeba.txt)。发行时请同时保留两份声明。KdConv 与 CrossWOZ 的数据由作者团队直接纳入各自仓库，两份固定快照均包含 Apache-2.0 根许可，未见单独的数据许可或附加 NOTICE。新闻正文按[维基新闻的版权说明](https://zh.wikinews.org/wiki/Wikinews:版权信息)署名。文学作品只处理 Project Gutenberg 标明美国公版的电子书正文，跳过发行说明等附加内容。在其他地区重新分发原文前应另核当地适用条件。

这批会议数据的篇幅大、地区用语集中。即使用地区词汇转换，口语习惯和语法差异仍然存在。新闻、技术文档、文学作品及服务对话也存在题材偏向。训练时应控制各类别的采样比例，用日常输入和工作场景的独立测试来选择最终权重。
