# Android 上的白纸输入引擎

Android 和 Windows 共用 [engine](../../engine/) 里的 C++20 解码器、候选排序、纠错和联想逻辑，也能读取同一份 baizhi.lex 和 wubi.lex。九键将数字组合解析成一组拼音，选定读音后由同一个 Session 计算候选。替换拼音只更新一次解码状态，保留已选的词和上下文。

在仓库根目录运行 `pwsh -File android/Build.ps1 -FetchTools -NativeOnly` 构建词库和基础模型后，可单独执行以下命令重新生成 Android 源文件。常规 APK 构建会自动执行这一步。

~~~powershell
node android/port/generate.js
~~~

生成结果位于 `build/android/port`。正式构建中的引擎只转换 UTF-16 类型与字面量，共用解码、日历、模型、个人词库与拼写替换逻辑。需要适配测试入口和进程接口时，脚本会核对源码位置。Windows 与 Android 分别实现[桌面存储](../../win/storage.hpp)和[移动存储](platform.hpp)。

- Android 的 wchar_t 为四字节。生成的引擎统一使用 char16_t 和 std::u16string，保留词典和 JNI 接口中的 UTF-16 编码。日历与时钟由 [quick.hpp](../../engine/quick.hpp) 在各平台调用本地时间函数。
- [platform.hpp](platform.hpp) 使用 mmap 读取词库，学习记录保存在应用私有目录。个人词库先写入同目录临时文件，写入成功再通过 rename 切换，已有映射仍可继续读取。
- [hant.hpp](hant.hpp) 用最长匹配处理多字词和部分依赖上下文的简繁转换。比如「头发」和「发展」中的「发」分别转换为「髮」和「發」。人名、地名和依赖语义的一简多繁字可能需要人工确认。

## 在模拟器上运行原生回归

构建过 APK 后可以用已安装的 NDK 运行以下命令。示例面向 Windows PowerShell 和 Android x86_64 模拟器。ARM64 设备将目标改为 aarch64-linux-android26 即可。两个测试可执行文件不会打入 APK。

~~~powershell
node android/port/generate.js --tests
$clang = ".tools/android/ndk/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe"
$dir = "build/android/port"
$options = @("--target=x86_64-linux-android26", "-std=c++20", "-O2", "-static-libstdc++",
    "-I$dir/engine", "-I$dir/include", "-Iandroid/port", "-Wl,-z,max-page-size=16384")
foreach ($test in "engine","t9") {
    & $clang @options "$dir/engine/decode.cpp" "$dir/engine/session.cpp" "$dir/tests/$test.cpp" -o "$dir/$test-probe"
    if ($LASTEXITCODE) { throw "Compilation failed" }
}
~~~

用 adb 在测试设备的 /data/local/tmp 下新建空目录。将两个可执行文件和 build/android/assets-v2 下的 baizhi.lex、wubi.lex、t9.lex 放在同一目录。进入该目录，赋予测试程序执行权限后依次运行。测试会在当前目录创建临时文件，请使用独立测试目录。

~~~sh
chmod 700 engine-probe t9-probe
./engine-probe
./t9-probe
~~~

第一个程序运行 [原有引擎回归](../../tests/engine.cpp) 和 [Android 补充用例](probe.hpp)，覆盖本地习惯、个人词库、日期时间、纠错、繁体转换、双拼、五笔与九键读音替换。第二个程序运行 [九键回归](../tests/t9.cpp)，检查数字组合、拼音覆盖、学习开关、边界和候选转换。

## 简繁数据来源

[data/Simplified-Traditional.xml](data/Simplified-Traditional.xml) 来自 [Unicode CLDR 45](https://github.com/unicode-org/cldr/blob/release-45/common/transforms/Simplified-Traditional.xml)，保留上游版权声明。原始文件 SHA-256 为 B185B5433733C2223A3F7D116DFE07918DBD87BE4C88761D3F0AF3D12B125C08。编译时生成 3,612 条正向直接规则，另有 7 条上下文规则在转换器中实现。原始数据与派生表适用 [Unicode License V3](../../data/emoji/LICENSE.txt)，APK 中的许可文件为 LICENSE.unicode.txt。
