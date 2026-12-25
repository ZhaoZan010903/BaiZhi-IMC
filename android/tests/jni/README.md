# Android JNI 回归测试

用自测应用调用正式版的 [Bridge.java](../../app/src/main/java/im/baizhi/Bridge.java)、四种 ABI 的 libbaizhi.so 和打包词库。测试包名和 Instrumentation 的目标都固定为 **im.baizhi.jnitest**。它没有输入法服务、网络权限或外部存储权限，不用启用或切换系统键盘。所有词库写入都在这个测试应用的私有目录中。

## 构建

在仓库根目录运行，使用 PowerShell 7。首次在本机准备工具时可给第一条命令增加 -FetchTools。已有最新的完整 Android 构建时，可以跳过第一条命令。

~~~powershell
pwsh -File android/Build.ps1 -NativeOnly
pwsh -File android/tests/Test-Bridge.ps1
~~~

不传 -Serial 只编译并验证测试包，输出到 build/android/jni-test/BaiZhi-JniTest.apk。每次签名使用单独生成的短期测试密钥，签完即删除密钥文件。

## 在 Windows x64 上预跑

已有原生构建产物时，在仓库根目录用 PowerShell 7 运行下列命令。第一条读 Android 打包用的词库。第二条在同一份宿主动态库上依次测试两个版本，各用独立的 JVM、词库副本和临时档案。任一版本失败会返回非零退出码。

~~~powershell
pwsh -File android/tests/Test-JniHost.ps1
pwsh -File android/tests/Test-JniHost.ps1 -Lexicon build/android/assets-v2/baizhi.lex -CompareLexicon build/baizhi.lex
~~~

[宿主脚本](../Test-JniHost.ps1) 使用项目内的 JDK、LLVM-MinGW 和 Node.js，在独立临时目录运行 [UTF-16 生成器](../../port/generate.js)。它直接编译应用的 [Bridge.java](../../app/src/main/java/im/baizhi/Bridge.java) 和 [bridge.cpp](../../native/bridge.cpp)，沿用 [BridgeTest.java](BridgeTest.java) 的测试方法与断言。宿主提供测试入口、资源目录和 Windows 文件映射，JVM 开启 `-Xcheck:jni`。全程无需 ADB、模拟器或安装应用。

[补充用例](../host/HostTest.java) 覆盖长拼写、简拼、混拼、九键中断、输入框恢复、隐私开关和删除旧候选。输入「火锅」或「代码」后换行，再打 `chufa`，分别检查「出发」与「触发」。500 字边界使用合成填充词，检查首屏能否找回「火锅」，再多确认一个字，最早的词应离开首屏。接着用「乘法」代替「火锅」，窗口内从未出现目标词「除法」。在第 500 个字后输入 `chufa`，检查首选为「除法」。当「乘」刚刚出窗，或关闭上文后，首选回到「出发」。另有两个并行会话和设置文件异常的测试，核对隐私选项互不覆盖。

默认从 `build/android/assets-v2` 复制三份词库，可用 `-Assets` 指定其他资源目录。修复测试只会损坏临时副本。正常退出和断言失败时均清理临时目录，传 `-Keep` 可保留现场。宿主验证不涵盖 Android 系统回调、触屏、实际 NDK 动态库加载或各 ABI 的运行表现。

## 在临时测试设备运行

选择一台已连接的临时测试机，用它的实际 ADB 序列号替换 SERIAL。默认 ADB 服务端口为 5074，可以显式指定其他端口。

~~~powershell
pwsh -File android/tests/Test-Bridge.ps1 -Serial SERIAL -ServerPort 5074
~~~

命令将重新生成测试包，在指定设备上安装并运行 Android Instrumentation。返回 BAIZHI_JNI_PASS 和 INSTRUMENTATION_CODE 为 -1 表示通过。失败会打印阶段、断言数和异常栈并返回非零退出码。正常结束或捕获到异常时，脚本都会卸载本次安装的测试包。若设备上已有同名包，脚本会停止以保护原有数据。

覆盖全拼、长句、九键退格与改选、首选上屏、九键学习和停用学习、中英文切换及混排、纠错删除线和行内预编辑、小鹤与自然码双拼、五笔连续上屏、繁体、标点、全半角、表情、13 组共享符号、希腊字母、颜文字、算式键盘和候选提交、个人词库导入和错误回滚。这套检查只验证 Java 和原生引擎间的交互。键盘触控和编辑框中的实际显示需另做界面验证。
