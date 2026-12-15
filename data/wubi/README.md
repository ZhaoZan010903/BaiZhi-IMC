# 五笔 86 码表

本目录保留 [Rime 五笔字型 86 版](https://github.com/rime/rime-wubi/tree/152a0d3f3efe40cae216d1e3b338242446848d07) 的固定快照。上游提交为 `152a0d3f3efe40cae216d1e3b338242446848d07`，码表版本为 0.7。

| 本地文件 | 上游文件 | SHA-256 |
| --- | --- | --- |
| [wubi86.txt](wubi86.txt) | wubi86.dict.yaml | `f833d86b72341fe82e069a425b6625f29ef85f1bc0f34f6fb7975fe514888b5a` |
| [AUTHORS](AUTHORS) | AUTHORS | `4e4ca0e3ae6763a7cd5913f92c3b28091a7ec97d5cf4fc96c8f1a294e43f2839` |
| [LICENSE.txt](LICENSE.txt) | LICENSE | `da7eabb7bafdf7d3ae5e9f223aa5bdc1eece45ac569dc21b3b037520b4464768` |

三个文件均保留原始字节。上游署名文件说明码表源于 Yu Yuwei 的 ibus-table 和王永民的原始工作。码表及其编译数据遵循 [GNU LGPL 第 3 版](LICENSE.txt)，同时参阅 [GNU GPL 第 3 版全文](../LICENSE.rime-ice.txt)。再分发时请保留许可和署名并按许可提供对应源码。白纸输入法的 [编译器](../../tools/wubi.cpp) 和 [查询实现](../../engine/schemes.hpp) 按项目的 [MIT 许可](../../LICENSE) 提供。

## 离线编译

在仓库根目录运行 `.\Build.ps1 -Test`，构建脚本会编译码表并把生成的 `wubi.lex` 放到 `baizhi.lex` 同目录。已构建过时，单独复现词库可用以下命令。

```powershell
.\build\wubi.exe data/wubi/wubi86.txt build/wubi.lex
Get-FileHash -Algorithm SHA256 -LiteralPath .\build\wubi.lex
```

原始快照编译结果为 2,005,214 字节，SHA-256 为 `3e535b22c8241abf2db4b38e4d10b1be638197226ee9ae8676a7b5a14fb834ab`。32 位与 64 位客户端共用相同的文件格式。

编译器从 YAML 头后的制表符分隔区读取词条、编码和可选权重，忽略注释和用于生成新词的第四列。共保留 136,916 条记录，其中 61,220 条为多字词。99,080 个原始编码按权重降序排列同码候选，权重相同时保持上游顺序。每个不足五个候选的前缀可用更长编码的高频词补足，精确匹配排在补全前。含前缀共 108,389 组。

## 输入例子

| 编码 | 默认首选 |
| --- | --- |
| `q` | 我 |
| `wq`、`wqi`、`wqiy` | 你 |
| `wqvb` | 你好 |
| `khlg` | 中国 |
| `ggtt` | 五笔 |
| `ltif` | 输入法 |
| `kwwl` | 中华人民共和国 |

连续输入 `wqvbkhlg`，第一次确认“你好”后会留下 `khlg`，再确认“中国”。短码连打可用单引号分隔，例如 `wq'vb`。系统在第一次查五笔候选时以只读方式映射词库，切出五笔时可释放映射。
