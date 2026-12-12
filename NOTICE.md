# 白纸输入法 · 源码与许可

白纸输入法的 C++ 引擎、Windows 输入服务、试打工具及安装程序由本项目维护。仓库公开提供源码，项目原创代码和品牌图形暂未单独授予开源许可。下列第三方材料按各自的许可使用和分发。

| 内容 | 来源和条款 |
| --- | --- |
| 中文词库及其派生数据、词库生成脚本 | [雾凇拼音](https://github.com/iDvel/rime-ice/tree/31ab2d1b4d0b12e94ec7346d9994998c4b02ff25)，Dvel 与上游贡献者。[GPL-3.0-only 全文](data/LICENSE.rime-ice.txt) |
| 表情、中文注释 | Unicode Emoji 15.1 与 CLDR 45。[Unicode 许可](data/emoji/LICENSE.txt) |
| LLVM-MinGW 运行库 | 随构建工具链提供的 [LLVM 许可文本](docs/LICENSE.llvm.txt) |

## 对应源码

[下载 0.6.0 对应源码](https://github.com/ZhaoZan010903/BaiZhi-IMC/archive/refs/tags/v0.6.0.zip) 或查看[该版本的目录树](https://github.com/ZhaoZan010903/BaiZhi-IMC/tree/v0.6.0)。同一发布页提供安装包及对应源码。下载和编译源码无需付费。

- [原始词库快照](data/source/cn_dicts/) · [可编辑拼音与词频](data/lexicon.tsv) · [修改记录、来源及生成方式](data/README.md)
- [词库生成脚本](data/rebuild.py) · [上下文搭配](engine/predictions.tsv) · [编译器](tools/compile.cpp) · [构建脚本](Build.ps1)
- [表情原始数据和生成器](data/emoji/) · [输入引擎](engine/) · [TSF 服务](win/tsf/) · [安装器](packaging/)

安装目录中的 `LICENSE.rime-ice.txt`、`LICENSE.unicode.txt` 与 `LICENSE.llvm.txt` 可离线查看。再分发词库及派生数据时请保留适用的著作权声明及许可，并按相应许可提供对应源码。
