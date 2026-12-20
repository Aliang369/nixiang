# 保卫萝卜2 5.2.8 直装证据（2026-12-20）

## 设备 / 输入

- 设备：`f9a116a2` / OPD2404 / Android 16（SDK 36）/ arm64-v8a。
- 输入：`02_apks/保卫萝卜2/保卫萝卜2_5.2.8_斌哥改包.apk`（用户 2026-12-20 提供）
  - 147,054,685 B，md5 `f8e1c3141eda98f17d0dbc4ab9379411`，sha256 `ed88631931a740d45c97782483582fc06474b9a5397b02ddbebc64bd7a3de60f`。
  - `com.carrot.iceworld`，versionName 5.2.8，versionCode 822，minSdk 24，targetSdk 30，arm64-v8a。
  - 签名证书 SHA-256 `11491cb602665c768f565bc2ae530bddbdf8365af5628d9fdb5ced80238b5eba`（CN=binge2.keystore）。
  - launchable-activity `com.carrot.iceworld.Agreement`。

## 安装（install stage：通过）

```text
[install] 设备当前未装 com.carrot.iceworld → 全新安装
Performing Streamed Install
Success
[install-verify] 设备 base.apk md5 == 本地产物 (f8e1c3141eda98f17d0dbc4ab9379411) ✓
[install]     versionName=5.2.8
[install] done: com.carrot.iceworld (安装成功 + base.apk md5 闭环通过)
```

`adb -s f9a116a2 shell pm path com.carrot.iceworld` →
`package:/data/app/~~8iDghEJ0H46tAjj7oAie4w==/com.carrot.iceworld-qpxsXAFabpsHEsRW6o63jg==/base.apk`

## 启动观察（launch_check stage：失败）

```text
LaunchState: COLD
Activity: com.carrot.iceworld/.CarrotFantasy
TotalTime: 507
[launch] pid=861
    topResumedActivity=ActivityRecord{27050186 u0 com.carrot.iceworld/.CarrotFantasy t217}
12-20 16:36:20.553   861   929 F libc    : Fatal signal 7 (SIGBUS), code 1 (BUS_ADRALN), fault addr 0x1 in tid 929 (GLThread 70), pid 861 (carrot.iceworld)
ERROR: 启动窗口内命中崩溃/ANR
```

`dumpsys activity exit-info com.carrot.iceworld`：
`reason=5 (APP CRASH(NATIVE)) subreason=0 (UNKNOWN) status=7`（pid=861）。

结论：**已安装成功**（安装 + base.apk md5 闭环通过）；该包在本机 Android 16 上**启动即原生崩溃**（SIGBUS BUS_ADRALN，GLThread），本轮未做崩溃修复。
