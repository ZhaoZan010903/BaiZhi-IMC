# 白纸手写

每次在手写区写一个汉字。识别器使用本地笔画模板，按落笔和抬笔分段，对每笔按弧长取五个点，先比对方向分布，再从前 128 个候选中双向匹配笔画。调换笔顺、反向行笔以及把横折断成两笔都有一定容错。建议写清楚每一笔，草书、整句连写和字库外的字没有可靠支持。识别器不会写出笔迹文件，也不会访问网络。

## 生成数据

在仓库根目录用 Node.js 20 或更新版本执行以下命令。首次运行需安装 curl 并联网，之后可以复用本机缓存离线打包。

~~~powershell
node android/ink/prepare.js
~~~

构建脚本核验下载包的 SHA-256，缓存位置为 [build/android/ink](../../build/android/ink/)。它在 [build/android/assets](../../build/android/assets/) 生成以下四个文件，分发时请一同保留。

| 文件 | 内容 |
| --- | --- |
| ink.bin | 9,574 个字或部件的笔画模板，覆盖 GB2312 全部 3,755 个一级汉字，约 1.44 MiB |
| NOTICE-ink.txt | 材料来源、修改说明及校验值。文件内容也保存在 ink.bin 头部 |
| ARPHICPL.TXT | 文鼎公众授权书原件 |
| ARPHICPL-zh-CN.txt | 文鼎公众授权书简体中文版 |

## 回归测试

在装有 JDK 17 或更新版本的环境中执行以下命令即可独立测试，不需要 Android SDK。

~~~powershell
javac --release 8 -encoding UTF-8 -d build/android/ink android/app/src/main/java/im/baizhi/InkRecognizer.java android/tests/InkTest.java
java -cp build/android/ink im.baizhi.InkTest build/android/assets/ink.bin
~~~

测试包括 30 条人工绘制的简化坐标轨迹、平移和缩放、逆笔顺、横折拆笔、模型损坏、非法输入和候选数上限。脚本会测量预热后的桌面 JVM 在八笔样例上的检索时间，结果不代表真机响应时间或实际用户的手写识别率。

在最后一条命令末尾加上 `--all` 可额外对 9,574 个模板进行可重复的倾斜、宽度变化和笔画扰动测试。测试分别统计一级汉字和其余字形的前六候选命中，防止常用字权重过大，挤掉字形本身匹配的生僻字。

## 数据授权

笔画来自 [hanzi-writer-data 2.0.1](https://www.npmjs.com/package/hanzi-writer-data/v/2.0.1)，上游为 [Make Me a Hanzi](https://github.com/skishore/makemeahanzi) 和文鼎字体。Copyright © 1999 Arphic Technology Co., Ltd. 2026 年 12 月 13 日，白纸将笔画中线归一化并重采样，计算方向特征，加入 GB2312 常用字标记，转换为 BZI1 格式。生成的数据遵循[文鼎公众授权书](https://github.com/chanind/hanzi-writer-data/blob/master/ARPHICPL.TXT)，可依该授权再分发，不附带担保。项目 MIT 许可适用于白纸自行编写的识别器及构建脚本。
