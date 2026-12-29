# 独立 Android 宿主：ABI 打包回归

本目录是独立的 Gradle 根工程，仅与外层独立应用共用 Gradle Wrapper 和架构清单。只编译和加载自有探针库，使用 Android 标准加载方式，不引用业务模块、生产签名、账号或网络服务。

## 离线验证

使用 JDK 17、Android SDK 35、NDK 27.0.12077973、CMake 4.1.1 和 Python 3。设置 JAVA_HOME 和 ANDROID_HOME，在本目录用 Git Bash 执行：

```bash
bash ../../gradlew --offline --no-daemon -p . assembleRelease
python -B test_layout.py
```

离线构建需要本地已有 Gradle 8.13 和 AGP 8.6.0 缓存。只验证异常样本时可运行 `python -B test_layout.py LayoutRules`，无需 Android 工具链。

| 变体 | 预期原生库架构 |
| --- | --- |
| armOnly | arm64-v8a |
| x64Only | x86_64 |
| dual | arm64-v8a 与 x86_64 同包 |

测试检查每个 APK 的 ZIP 完整性、Manifest、DEX、库清单及实际 ELF64 头与机器类型。缺失、重复、多余、架构错配、头部截断或位数错误均应报错。

Release 产物未签名，只作离线检查。如需人工验证，使用 Android Studio 在获准的测试设备运行对应 Debug 变体。界面展示探针编译架构，不根据设备名称猜测。双架构运行验证需分别覆盖两个环境。

本样例不验证其他应用的加载行为、签名、加密或授权服务。

## 核对外层独立应用配置

在本目录执行以下命令，仅检查 Gradle 最终配置，不构建或安装外层应用：

```bash
bash ../../gradlew --offline -p ../.. -I check-profiles.init.gradle :app:help -PexpectedStandaloneAbis=arm64-v8a,armeabi-v7a,x86_64
bash ../../gradlew --offline -p ../.. -I check-profiles.init.gradle :app:help -PstandaloneAbiProfile=arm64-v8a -PexpectedStandaloneAbis=arm64-v8a
bash ../../gradlew --offline -p ../.. -I check-profiles.init.gradle :app:help -PstandaloneAbiProfile=x86_64 -PexpectedStandaloneAbis=x86_64
bash ../../gradlew --offline -p ../.. -I check-profiles.init.gradle :app:help -PstandaloneAbiProfile=dual -PexpectedStandaloneAbis=arm64-v8a,x86_64
```

非法值（例如 `-PstandaloneAbiProfile=unknown`）必须触发配置错误。此检查和三个样例包的测试彼此独立，均不验证生产发布工具。
