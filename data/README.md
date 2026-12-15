# 白纸输入法词库

白纸输入法 0.6 的名称在[补充词表](../engine/terms.hpp)中维护。输入 `baizhishurufa` 可直接选择“白纸输入法”，输入 `bzsrf` 时保留原有首选。0.4 和 0.5 通过词库中的记录位置记住用户分段选出的词，因此本次更名保留原始词表、历史词条和编译后的 `qing.lex`。

`lexicon.tsv` 是可直接编译的 UTF-8 纯文本词库，无表头和 BOM，使用 LF 换行。每行依次为小写拼音、词条、整数权重，以一个制表符分隔。拼音按字用空格分隔，ü 写作 v。例如

```text
ni hao	你好	985000
nv	女	3362646
```

共 589,387 条记录，包含 40,596 个不同的单字和 542,032 个不同的多字词。部分字词有多个读音。16,188 条记录含有需用 UTF-16 代理对表示的汉字，校验拼音个数时按 Unicode 码点计数。权重用于候选排序，包含频率统计和人工调整。

## 0.8.0 的本地模型

[训练器](../tools/train.c)使用本目录的词库、日常表达、[自编对话样本](dialogues.tsv)和[内置搭配](../engine/predictions.tsv)重建基础参数。输入法分发包保留原始词库许可。完整输入文件、采样与量化实现随源代码提供。个人档案不参加基础训练。详见[存储与训练说明](../docs/intelligence.md)。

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

在本目录执行 `python emoji/build.py`，用本地快照和中文词库生成 `../engine/emoji.inc`。脚本按类别提取完整写法，排除肤色变体，再把中文注释转为拼音，合并英文名称和关键词。日常 C++ 构建直接使用生成好的表，共 1,898 个表情。常用拼音别名在 `../engine/emoji.hpp` 中维护。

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

