# 白纸输入法 · 源码与许可

白纸输入法的原创代码和文档采用 [MIT 许可证](LICENSE)。你可以使用、修改、分发和商用这些内容，分发副本或实质性部分时须保留版权声明和许可声明。

## 第三方材料

下表中的材料和相应的派生数据沿用各自的许可证。分发带词库的安装包时，请一并遵守这些条款。

| 内容 | 来源和条款 |
| --- | --- |
| 中文语境、词义关联及组句模型 | [来源、作者、许可和加工方式](data/corpora/NOTICE.txt) · [上游快照与校验值](data/corpora/sources.tsv) · [本机重建](data/writing/README.md) |
| 中文多轮对话 | [HundredCV-Chat 与 Chorus-Duplex](data/corpora/chat.md) · [署名及修改说明](data/corpora/chat-NOTICE.txt) |
| 中文商品咨询 | [SalesLLM-10k 商品问答](data/corpora/commerce.md) · [署名及修改说明](data/corpora/commerce-NOTICE.txt) |
| 中文指令与问答 | [GX-Chinese-Instruct-1M-2508](data/corpora/instruct.md) · [署名及修改说明](data/corpora/instruct-NOTICE.txt) |
| 普通话口语统计 | [Tatoeba 普通话例句](https://downloads.tatoeba.org/exports/per_language/cmn/)及其贡献者。[CC BY 2.0 FR](https://creativecommons.org/licenses/by/2.0/fr/)，见[完整署名和快照摘要](data/NOTICE.tatoeba.txt)。构建时量化简体字一至三元统计，不分发整句原文。 |
| 中文词库及其派生数据、词库生成脚本 | [雾凇拼音](https://github.com/iDvel/rime-ice/tree/31ab2d1b4d0b12e94ec7346d9994998c4b02ff25)，Dvel 与上游贡献者。[GPL-3.0-only 全文](data/LICENSE.rime-ice.txt) |
| 五笔 86 码表及编译数据 | [Rime 五笔](https://github.com/rime/rime-wubi/tree/152a0d3f3efe40cae216d1e3b338242446848d07)，见[上游署名](data/wubi/AUTHORS)、[LGPL 第 3 版](data/wubi/LICENSE.txt)与 [GPL 第 3 版全文](data/LICENSE.rime-ice.txt) |
| 表情、中文注释 | Unicode Emoji 15.1 与 CLDR 45。白纸另行补充中文名称与检索词。[Unicode 许可](data/emoji/LICENSE.txt) |
| LLVM-MinGW 运行库 | 随构建工具链提供的 [LLVM 许可文本](docs/LICENSE.llvm.txt) |

## 对应源码

每个发布页均提供对应的源码和词库，下载与编译无需付费。

**0.9.3 开发版**　仓库包含程序源码、生成脚本和随软件分发的权重。日常构建不需要上游原始文本。完整重新训练所需的语料快照、归档依赖和不含旧归档的替代配置见[语料说明](data/corpora/README.md)。同音词排序和扩展组句还使用了 [AISHELL 与 OpenAssistant 的公开文字](data/corpora/extension.md)，参见[补充声明](data/corpora/extension-NOTICE.txt)。

**0.9.1**　对应的完整源码、训练输入和词库见同版本的 `BaiZhi-IMC-0.9.1-Source.zip`。

**上一版 0.9.0**　[下载完整源码](https://github.com/ZhaoZan010903/BaiZhi-IMC/archive/refs/tags/v0.9.0.zip) · [浏览此版代码与数据](https://github.com/ZhaoZan010903/BaiZhi-IMC/tree/v0.9.0) · [历史版本与对应源码](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases)

- [原始词库快照](data/source/cn_dicts/) · [可编辑拼音与词频](data/lexicon.tsv) · [修改记录、来源及生成方式](data/README.md)
- [词库生成脚本](data/rebuild.py) · [上下文搭配](engine/predictions.tsv) · [编译器](tools/compile.cpp) · [构建脚本](Build.ps1)
- [自编主题词和训练线索](data/topics.tsv) · [常用短语与英文表](data/terms.tsv) · [组句素材](data/phrasing.tsv) · [接句样本](data/dialogues.tsv)
- [共享训练入口](tools/Train.ps1) · [GRU](tools/train.c) · [主题分类](tools/topics.cpp) · [汉字搭配](tools/sequence.cpp) · [使用雾凇数据的模型和词库说明](data/README.md)
- [白纸自编的离线网络用语与短句](data/trends.tsv) · [词表维护说明](data/trends.md) · [索引生成器](tools/trends.cpp)
- [五笔原始数据及修改说明](data/wubi/) · [五笔编译器](tools/wubi.cpp) · [双拼和五笔查询](engine/schemes.hpp)
- [表情原始数据和生成器](data/emoji/) · [输入引擎](engine/) · [TSF 服务](win/tsf/) · [安装器](packaging/)

Windows 安装版与免安装预览版在 `LICENSE.txt` 中汇集项目许可、Tatoeba 署名和各批语料声明。`LICENSE.rime-ice.txt`、`LICENSE.wubi.txt`、`LICENSE.unicode.txt` 与 `LICENSE.llvm.txt` 可在同一目录离线查看。Android 版可在“开源许可与数据来源”中逐项查看[随包声明](android/NOTICE.md)。再分发词库及派生数据时请保留适用的著作权声明及许可，并按相应许可提供对应源码。
