# 白纸输入法 Android 版 · 开源许可与数据来源

白纸自行编写的 Android 界面、引擎适配和识别器采用 MIT 许可。应用随附的词典、笔画和运行库沿用各自的许可。桌面核心与词库来源另见 NOTICE.md。

- 中文组句、场景和词义联想使用公开语料的量化统计与训练权重。基础语料及补充语料见 NOTICE-corpora.txt 和 NOTICE-extension.txt。Apache License 2.0 全文随 NOTICE-corpora.txt 提供。
- 中文多轮对话使用 HundredCV-Chat 与 Chorus-Duplex，署名及处理说明见 NOTICE-chat.txt。商品咨询使用 SalesLLM-10k 的商品对话，见 NOTICE-commerce.txt。中文指令与问答使用 GX-Chinese-Instruct-1M-2508，见 NOTICE-instruct.txt。
- baizhi.lex 的口语统计由 Tatoeba 普通话例句转换、聚合并量化。CC BY 2.0 FR，完整署名见 NOTICE.tatoeba.txt。
- baizhi.lex、t9.lex 使用雾凇拼音及其派生数据，按 GPL-3.0-only 分发，见 LICENSE.rime-ice.txt。九键索引由 android/native/t9compile.cpp 读取 data/lexicon.tsv、data/trends.tsv、data/topics.tsv 和 data/terms.tsv 编译出的项目词条生成。原始输入及词频修改记录见 data/README.md。
- wubi.lex 使用 Rime 五笔 86 码表。见 LICENSE.wubi.txt 及 LICENSE.rime-ice.txt。
- 简繁转换表来自 Unicode CLDR 45 的 common/transforms/Simplified-Traditional.xml，Copyright © 2005–2007, 2010 Apple Inc., Unicode Inc. and others。与表情数据均适用 LICENSE.unicode.txt。表情使用仓库中的 Unicode Emoji 15.1 和 CLDR 45，项目另行补充中文名称和搜索词。转换脚本位于 android/port/generate.js。上游 https://github.com/unicode-org/cldr/tree/release-45
- 手写模板 ink.bin 由 hanzi-writer-data 2.0.1 笔画中线转换。Copyright © 1999 Arphic Technology Co., Ltd.。见 NOTICE-ink.txt、ARPHICPL.TXT 和 ARPHICPL-zh-CN.txt。可用 android/ink/prepare.js 重建。
- 编译和运行库见 LICENSE.llvm.txt 与 NOTICE-ndk.txt。

以上声明可在应用的“开源许可与数据来源”中离线查看。仓库提供源代码、词库、离线权重及训练脚本。程序构建方法请参阅 android/README.md。公开语料的获取、校验和归档要求见 data/corpora/README.md。再分发时请附对应的完整源代码、数据和许可。
