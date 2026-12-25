# 中文提问与工作语句

白纸从 100 万组公开合成问答中选出 **1,150,088 个训练句段，共 16,995,094 个汉字**。另留 1,800 段单独检查。里面有许多项目沟通、日程安排、提问和请求。这一批按单句使用，两个来源不同的句子不会接成对话。

数据来自 guoxz 的 [GX-Chinese-Instruct-1M-2508 固定版本](https://huggingface.co/datasets/guoxz/GX-Chinese-Instruct-1M-2508/tree/ba98c6db2852ea7fe95f31cf0d95da99c3fa4edc)。作者在数据卡中标注由 deepseek-v3-0324 合成，许可为 [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0)。见[署名和改动](instruct-NOTICE.txt)、[输入文件摘要](instruct.tsv)和[产物摘要](instruct-reports.tsv)。

## 为什么少用这一批

输入法要学的是人们会怎样打字。长回答常包含带编号的小标题、整段格式要求和重复的开场白。清洗后主要保留了提问一侧，另有少量回答片段。即便清洗过，合成问题仍偏向书面工作请求。每轮用轮换采样取这一批的约 **7/16**，让[口语对话](chat.md)有足够的训练机会。商品咨询使用[另一套独立对话](commerce.md)。

## 怎么挑句子

1. 核验原始数据卡和 Parquet 的长度与 SHA-256。只接受固定的两列和行数。整个消息先过滤网址、疑似联系方式、持续数字、标记及一部分不宜推荐的内容。不会从一串联系方式中截出看起来正常的部分再训练。
2. 规范化文本并抽取 5 到 60 个汉字的连续片段。过滤机器指令、重复文本和固定套话，按问题与回答各自限量。相同开头通过哈希桶限额，避免同一种模板主导排序。
3. 和之前训练集、留出集及项目的固定测试目标做重合检查。固定目标来自 `tests` 目录第一层的 TSV 和 `tests/composition.cpp`。`tests/examples` 下的演示题可能与训练材料重合，不能作为独立测试。按来源行另划留出候选，取固定哈希顺序的 2,000 条作为保留池。训练句也要排除包含池中整句的情况。
4. 对训练和保留池都应用[附加筛选](../../tools/corpora/instruct_quality.py)。从 1,165,670 个待选训练片段中去掉 11,414 个明显提示语、1,022 个编辑指令和 3,146 个截断片段。保留池选前 1,800 个合格片段，不用多余条目补回训练集。

这些检查不能识别所有近义复述或不合适的表达。数据未经过逐句人工校对，不能作为事实来源。公开仓库保留训练工具、清单、声明和模型，不附原始问答。训练程序不读取用户输入记录。

## 本机复算

先按[主语料](README.md)、[扩充语料](extension.md)、[中文对话](chat.md)和[商品咨询](commerce.md)生成各自的固定版本。在仓库根目录使用 Python 3.12 与 PyArrow 27.0.0。

```powershell
python -B -X utf8 -m doctest tools/corpora/instruct_quality.py
python -B -X utf8 tools/corpora/instruct.py --fetch
python -B -X utf8 tools/corpora/instruct.py --audit
python -B -X utf8 tools/corpora/instruct.py --verify
```

第一次运行下载约 2.60 GB，写入 `build/agent-corpus/instruct/`。已有完整原料时可以省略 `--fetch`。`--audit` 对现有产物重新筛查和核算。`--verify` 从本地原料重建临时副本，并和仓库摘要逐项比较，不会替换现有产物。
