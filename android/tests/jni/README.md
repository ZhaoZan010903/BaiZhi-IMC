# Android JNI 回归测试

用自测应用调用正式版的 [Bridge.java](../../app/src/main/java/im/baizhi/Bridge.java)、四种 ABI 的 libbaizhi.so 和打包词库。测试包名和 Instrumentation 的目标都固定为 **im.baizhi.jnitest**。它没有输入法服务、网络权限或外部存储权限，不用启用或切换系统键盘。所有词库写入都在这个测试应用的私有目录中。

## 构建

在仓库根目录运行，使用 PowerShell 7。首次在本机准备工具时可给第一条命令增加 -FetchTools。已有最新的完整 Android 构建时，可以跳过第一条命令。

~~~powershell
pwsh -File android/Build.ps1 -NativeOnly
pwsh -File android/tests/Test-Bridge.ps1
~~~

不传 -Serial 只编译并验证测试包，输出到 build/android/jni-test/BaiZhi-JniTest.apk。每次签名使用单独生成的短期测试密钥，签完即删除密钥文件。

## 在临时测试设备运行

选择一台已连接的临时测试机，用它的实际 ADB 序列号替换 SERIAL。默认 ADB 服务端口为 5074，可以显式指定其他端口。

~~~powershell
pwsh -File android/tests/Test-Bridge.ps1 -Serial SERIAL -ServerPort 5074
~~~

命令将重新生成测试包，在指定设备上安装并运行 Android Instrumentation。返回 BAIZHI_JNI_PASS 和 INSTRUMENTATION_CODE 为 -1 表示通过。失败会打印阶段、断言数和异常栈并返回非零退出码。正常结束或捕获到异常时，脚本都会卸载本次安装的测试包。若设备上已有同名包，脚本会停止以保护原有数据。

覆盖全拼、长句、九键退格与改选、首选上屏、九键学习和停用学习、中英文切换及混排、纠错删除线和行内预编辑、小鹤与自然码双拼、五笔连续上屏、繁体、标点、全半角、表情、13 组共享符号、希腊字母、颜文字、算式键盘和候选提交、个人词库导入和错误回滚。这套检查只验证 Java 和原生引擎间的交互。键盘触控和编辑框中的实际显示需另做界面验证。
