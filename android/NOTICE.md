# 白纸输入法 Android 版 · 0.7.1-android.1

白纸自行编写的 Android 界面、引擎适配和识别器采用 MIT 许可。应用随附的词典、笔画和运行库沿用各自的许可。桌面核心与词库来源另见 NOTICE.md。

- qing.lex、t9.lex 使用雾凇拼音及其派生数据，按 GPL-3.0-only 分发，见 LICENSE.rime-ice.txt。九键索引由 android/native/t9compile.cpp 读取 data/lexicon.tsv、data/trends.tsv 生成。原始输入及词频修改记录见 data/README.md。
- wubi.lex 使用 Rime 五笔 86 码表。见 LICENSE.wubi.txt 及 LICENSE.rime-ice.txt。
- 简繁转换表来自 Unicode CLDR 45 的 common/transforms/Simplified-Traditional.xml，Copyright © 2005–2007, 2010 Apple Inc., Unicode Inc. and others。与表情数据均适用 LICENSE.unicode.txt。转换脚本位于 android/port/generate.js。上游 https://github.com/unicode-org/cldr/tree/release-45
- 手写模板 ink.bin 由 hanzi-writer-data 2.0.1 笔画中线转换。Copyright © 1999 Arphic Technology Co., Ltd.。见 NOTICE-ink.txt、ARPHICPL.TXT 和 ARPHICPL-zh-CN.txt。可用 android/ink/prepare.js 重建。
- 编译和运行库见 LICENSE.llvm.txt 与 NOTICE-ndk.txt。

本地构建的对应源码位于随包提供的源代码目录。重新生成词库与程序的方法请参阅 android/README.md。再分发时请附对应的完整源代码、数据和许可。
