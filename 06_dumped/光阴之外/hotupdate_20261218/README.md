# 光阴之外 设备热更数据 0.0.0.37（2026-12-18）

- 来源：雷电模拟器 `emulator-5554` 的 `/data/data/com.shbq.gyzw.ppyx/files/remotePath`（原样 tar 拉取，未改）
- 版本：`project.manifest` → `version = 0.0.0.37`（APK 内置 `assets/project.manifest` = 0.0.0.24）
- 原始数据：4,917 文件（含 project.manifest）／123,073,897 B；本目录另附 README.md 与 summary.json
- `project.manifest`：4,227,840 B，md5 `84f54af57821ff38fa6c419e30741af9`，sha256 `22efa34815c1440e8218a74afb376dc9a31aad6cd524b1cb5b0dada9f14faec5`
- manifest 共 24,068 条，其中已下载 4,916 条（downloadState=2）逐条 md5+size 全对
- 关键脚本：`assets/script/index.jsc` 2,139,688 B md5 `b5058d823507f3a82e1a67d383088088`；`src/cocos2d-jsb.jsc` 293,308 B md5 `19798babe961f980ec3b114fbde96441`；`src/assets/script/core/framework/proto/autogen/protobufGame.jsc` 77,252 B md5 `91a35ae7f319cae69f453f87354436e9`
- 与 CDN `version.manifest` 同版 0.0.0.37；CDN project.manifest 的 24,068 条 md5/size 与设备全同（CDN 3,059,617 B md5 `e92b99658e54eed05202f31999ec2554`，差异只在 downloadState/updating 字段）

详见 `10_docs/光阴之外/最新数据_20261218.md`。

- 2026-12-19 追加：用运行时 xxtea key（libcocos2djs.so+0x1e71138 → `dd48ff1e-d84f-40`）解开 `assets/script/index.jsc` → `boot_js_0.0.0.37.decrypted.js`（13,325,231 B，md5 `8848619c2c5eba57e8f50c00e1ab5575`）；四锚点偏移见 `10_docs/光阴之外/最新功能基址_20261219.md`。