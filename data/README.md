# 白纸输入法词库

自 0.9.0 起，白纸把基础读音、项目自编内容和个人词库分开维护。基础拼音表保留罕见字、多音字、词频以及旧版档案依赖的记录位置。项目词条独立编译，改动它们无需重写基础表。运行时文件为 `baizhi.lex`。Windows 与 Android 使用同一份记录布局和量化系数。

## 0.9.3 的拼音与语境模型

Windows 与 Android 共用 11 份[离线权重和训练配置](writing/README.md)。其中九份在构建时并入词库的扩展区，音节切分表和场景系数表随引擎编译。另有一份很小的[重叠句式统计](../engine/repeat.inc)，用于判断「来不来」这类口语表达。普通构建直接使用这些文件，重新训练使用指定的公开语料、词典和自编内容。完整原始语料需要按[来源与归档说明](corpora/README.md)另行制备。

## 0.9.1 的组句模型

[搭配训练表](composition.tsv)给出词类、相邻词与句法结构。[口语统计](spoken.tsv)来自 [Tatoeba](https://downloads.tatoeba.org/exports/per_language/cmn/) 的普通话快照，来源、贡献者与许可见[署名文件](NOTICE.tatoeba.txt)。共 89,397 条输入记录。工具转为简体，在非汉字处断开，在每段两侧附加起止标记，聚合一至三元频数，忽略只出现一次的三元组。未保留原句和输入历史。

正常构建直接读取仓库内的统计表。若要从存档复算，使用 PowerShell 7 在 Windows 上执行 `./tools/Spoken.ps1 -Archive <快照文件>`。工具只接受与署名文件 SHA-256 一致的快照。上游每周更新，当前下载可能已经变化。模型和所有测试均可离线执行。

## 白纸自编数据

| 文件 | 输入与产物 |
| --- | --- |
| [topics.tsv](topics.tsv) | 48 个话题，1,148 条线索和 1,656 条带读音的短语。线索与短语用于训练，短语还用于全拼、简拼和混拼检索 |
| [phrasing.tsv](phrasing.tsv) | 手工编写的词组、搭配和组句模板。构建器抽取组合，结合对话、主题和日常表达训练相邻两字、三字的偏好 |
| [terms.tsv](terms.tsv) | 470 行常用短语、拼写别名、中英混写及大小写。213 行参加直接匹配，272 行参与英文候选，其中 15 行共用 |
| [trends.tsv](trends.tsv) | 465 条口语和网络用语，908 种完整和缩写编码。[维护说明](trends.md) |
| [dialogues.tsv](dialogues.tsv) | 105 组接句线索、回复和读音，供跨句预测和基础训练使用 |
| [conversation.tsv](conversation.tsv) | 参与基础词库合并和训练的日常搭配 |

各表可能收录同一个词，表中数字不能相加当作独立词数。运行时按输出去重。白纸不收集用户输入来制作这些文件。

### 增补词条

用 UTF-8 和 LF 保存。词语与读音之间用 Tab 分隔。主题表用 `#@` 开启一个话题，名称后按 Tab，再写以空格分隔的线索。下面每行写分音节读音和一个词。修改话题名称会改变它在个人关联中的标识，调整顺序不影响标识。

常用词表的三列依次是索引方式、读音、输出文本。`phrase` 生成全拼和首字母，`exact` 只匹配完整编码，`english` 加入英文候选，`both` 兼有英文提示和直接匹配。大写字母块作为字面按键，小写音节须与输出中的汉字逐字对应。旧编码可以用全大写的 `exact` 别名单独保留。

```text
phrase	bai zhi shu ru fa	白纸输入法
exact	SVG dong tu	SVG 动图
both	GITHUB	GitHub
```

[读音校验器](../tools/readings.hpp)从基础表提取单字的可用读音。[词表编译器](../tools/terms.cpp)检查长度、音节、字段及重复编码。[回归测试](../tests/trends.cpp)使用真实会话逐条检查项目短语和口语编码的首屏命中与上屏结果。只想添加自己的表达，可直接使用个人词库编辑器。

## 基础拼音与原始词频

`lexicon.tsv` 是可直接编译的 UTF-8 纯文本词库，无表头和 BOM，使用 LF 换行。每行依次为小写拼音、词条、整数权重，以一个制表符分隔。拼音按字用空格分隔，ü 写作 v。例如

```text
ni hao	你好	985000
nv	女	3362646
```

共 589,387 条记录，包含 40,596 个不同的单字和 542,032 个不同的多字词。部分字词有多个读音。16,188 条记录含有需用 UTF-16 代理对表示的汉字，校验拼音个数时按 Unicode 码点计数。权重用于候选排序，包含频率统计和人工调整。

## 构建和模型

[统一构建入口](../tools/Train.ps1)对源文件和输出做 SHA-256 校验。基础 GRU 使用拼音词库、日常表达、对话和内置搭配。主题分类器使用自编样本学习，参照基础表检查音节。句子排序器使用自编语料、基础词频以及同音竞争项。基础词表和依赖上游词频的数据保留上游来源和许可。上述基础模型的输入表、采样与量化实现随源码提供。0.9.2 的扩展训练依赖另行制备的语料快照。个人档案不参加基础训练。[训练、查询和存储说明](../docs/intelligence.md)

[拼音编译器](../tools/compile.cpp)在兼容旧标识的记录区之后追加整词、简拼和接续查询的哈希索引、搭配系数和 1 MiB 的纠错过滤器。头部区分文件版本，记录区大小仍为 30,352,680 字节。旧档案中的记录编号无需迁移。二分查找和加速索引由[全表对照测试](../tests/sequence.cpp)核验。

## 来源和修改

简体中文数据来自 [雾凇拼音 Rime Ice](https://github.com/iDvel/rime-ice/tree/31ab2d1b4d0b12e94ec7346d9994998c4b02ff25)，由 Dvel 和上游贡献者维护。本目录保留了对应 [GPL-3.0-only 许可全文](LICENSE.rime-ice.txt)及 [上游源文件](source/cn_dicts/)。各源文件的注释列出了原始资料和贡献者。

2026 年 12 月 12 日对基础词库做了以下整理。

* 保留 `8105.dict.yaml` 中 8,757 条常规字音，权重最低为 2。
* 从 `41448.dict.yaml` 补入 37,516 条未收录字音，权重均为 1。
* 采用 `base.dict.yaml` 的 543,065 条词语。为了使拼音与汉字逐字对齐，跳过 359 条带间隔号等标点的词。多字词权重上限为 1,500,000，避免个别异常值挤占简拼候选。
* 合并手工整理的 [日常用语](conversation.tsv)，新增 49 条、提高 156 条权重，另有 16 条保留上游较高的权重。
* 以拼音和词条的组合去重，按拼音和词条的 Unicode 顺序输出。

本目录的雾凇中文词库、词库生成脚本及由其生成的词库数据适用 GPL-3.0-only。分发编译后的词库时请一并提供许可、来源、修改说明以及对应的可编辑词库和构建脚本，并遵守许可证条款。

## 表情数据

[`emoji/emoji-test.txt`](emoji/emoji-test.txt) 来自 [Unicode Emoji 15.1](https://www.unicode.org/Public/emoji/15.1/emoji-test.txt)，[`emoji/annotations-zh.json`](emoji/annotations-zh.json) 是 [CLDR 45](https://github.com/unicode-org/cldr-json/tree/45.0.0/cldr-json/cldr-annotations-full/annotations/zh) 的中文注释。原始 Unicode 数据适用随附的 [Unicode 许可](emoji/LICENSE.txt)。

在本目录执行 `python emoji/build.py` 可以重建 [表情表](../engine/emoji.inc)与[检索索引](../engine/emoji_index.inc)，加 `--check` 只检查生成文件。日常构建直接使用仓库中的产物。生成器按分类提取完整写法，排除肤色变体，用项目词库把中文注释转为拼音，合并英文关键词。

[口语和短名称](emoji/phrases.tsv)、[地区名称](emoji/regions.tsv)以及组合表情的命名规则补齐了本地快照里缺少的名称。全部 1,898 个基础表情都有中文说明。单字母和双字母前缀索引保留原始顺序，再核对完整关键词。反向查名用 UTF-16 排序的索引，最近使用记录仍沿用旧编号。日常拼音的直接别名在 [emoji.hpp](../engine/emoji.hpp) 中维护。

## 复现

平时构建和使用输入法不需要下载词典或运行 Python。要重新生成、核对本目录的文本词库，在此目录使用 Python 3.9 或更新版本，无需安装第三方包。

```powershell
# 用本地快照重新生成
python rebuild.py --source-dir source

# 离线核对现有文件，保持文件不变
python rebuild.py --source-dir source --check

# 从上游固定版本下载后核对，保持文件不变
python rebuild.py --check
```

脚本在读取上游快照时逐一核对 SHA-256。直接运行 `python rebuild.py` 会下载固定版本并重建词库及许可。原版 `lexicon.tsv` 的 SHA-256 为 `9d6ee2f1e0b8baa248eaf11e1e2cf80a311797a50f77853f2b2a4ca7a57aa964`。

