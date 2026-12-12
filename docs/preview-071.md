# 白纸输入法 0.7.1 · 独立档案试打

日常使用请下载 [0.7.1 正式版](https://github.com/ZhaoZan010903/BaiZhi-IMC/releases/tag/v0.7.1)。打开安装包，点「先试打」就能体验，设置和选词与已安装的白纸共享。

如果想单独保留一份测试档案，在 Windows 10 / 11 x64 上用本版源码运行 `.\Build.ps1 -FetchCompiler -Preview -Test`，然后打开 `build\BaiZhi-0.7.1\QingTry.exe`。本页后续内容针对这种独立构建。请保留同目录的词库、设置和词库管理程序。它只在试打窗口生效，无需管理员权限，不会注册系统键盘或替换已安装的输入法。

## 试试这几组

1. 点击窗口上方的任意示例，观察候选。按空格确认，按 Esc 取消，按退格修改，按 Enter 原样输入。示例会把拼音逐键送进引擎，你也可以直接打字。
2. 先输入 `xianshangkh`，再试 `yinhangkh`。前者预期是“线上开会”，后者是“银行开户”。也可以先上屏“线上”或“银行”，再打 `kh`，看同一个缩写的排序变化。
3. 试试 `woxiangzhidaomingtianbeijingdetianqiz`。只打到最后一个 `z`，就能看到“我想知道明天北京的天气怎么样”。选词后候选栏会收起，Tab 留给应用。
4. 试试 `jtwswmyqqcfb` 得到“今天晚上我们一起去吃饭吧”。试试 `qingbajintianxiawudehuiyijiyaofgw` 得到“请把今天下午的会议纪要发给我”。
5. 打 `xyb`，在新档案里“下一步”排在“显眼包”前面。主动选一次“显眼包”，再输入相同缩写，比较排序。也可试 `zundujiadu`、`jrmsda`、`yyds`。

## 设置与范围

打开 **输入设置 → 候选与学习**，可以单独关闭“长句联想”和“本地热梗词库”，再用相同的拼音对比。以上示例使用中文状态的全拼方案。切换到其他方案后，回到全拼就可以继续使用示例。

- 长句混拼最多分析 24 个音节，编辑区仍最多容纳 96 个拼音按键。候选由本地词频、搭配、拼音匹配和试打档案中的偏好排序。生僻词、歧义和连续简拼可能需要改选。
- 本版内置 346 个网络用语和口语短句，含 670 种完整编码。词表随版本更新，打字时不联网。可试 `hangbaole`、`ainilaoji` 和 `zsdnajx`。
- 词库、偏好和试打学习数据与 Windows 已安装版本分开。首次打开后，试打数据位于程序旁边的 `PreviewData\QingIME`。手工词库以明文保存，请勿输入敏感信息。
- 测试项目包括 23 项长句和歧义样例、670 种热梗编码的首屏与上屏检查，以及 32 位和 64 位隔离输入服务回归。固定样例只验证这些场景。

退出试打、设置和词库窗口后，删除 `PreviewData` 即可重置试打记录。要移除整个预览版，删除解压的文件夹即可。分享时请转发原始 ZIP，以免附带自己的用词记录。

[本版对应源码和词库](https://github.com/ZhaoZan010903/BaiZhi-IMC/archive/refs/tags/v0.7.1.zip) · [许可和署名](https://github.com/ZhaoZan010903/BaiZhi-IMC/blob/v0.7.1/NOTICE.md) · [首个预览版的历史说明](https://github.com/ZhaoZan010903/BaiZhi-IMC/blob/v0.7.1-preview.1/docs/preview-071.md)
