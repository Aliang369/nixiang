# 03 装机与运行证据（1.46.1）

## 1. 授权与装机

- 用户 2026-12-02 明确选择「现在卸载并安装星光版（授权清数据）」。
- 官方签名包无法覆盖安装 ⇒ 卸载后全新安装；`firstInstallTime = 2026-12-02 23:04:10`。
- 闭环：设备 `base.apk` md5 `bfbe3d0812158fd719dc6c1bf17f1b19` == 产物；包内 so `a2838cd59f449ae83d777601a19316a4` == 本地产物；签名 `CN=StarryMagic`。
- 回退包：`02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk`（官方原版）。

## 2. 装机预检（关键行见 `04_run_lines.txt`）

```
✓ 包已安装: .../base.apk
✓ 菜单 so 加载标记: StarryAppFactory: SignatureKiller mounted: PackageInfo.CREATOR replaced, PM/Parcel caches cleared
✓ 菜单弹出标记: MenuService: native menu shown mode=ACTIVITY
✓ 授权通过标记: ModBridge: auth game_id synced from native: aygd3
✓ PASS_TO_HUMAN —— so 加载/菜单弹出/空转 3 分钟无崩溃
```

登录侧：SDK 自报签名 `sig=B147F6A4…76E3`（＝官方证书 SHA-256），说明运行时替换轨生效；游戏以原账号 `uid=3009937009`（角色 `迪迦奥特曼`）进服。

## 3. 冷启 4 次（关键行见 `04_run_lines.txt`）

每次：`am force-stop` → `logcat -c` → 后台 `adb logcat` 流式落盘 → `am start -W` → 95 s。

| # | LaunchState / TotalTime | `[sf3] lib ready` | `MOD 已就绪 ready=1` | 进服 uid | 崩溃 |
|---|---|---|---|---|---|
| 1 | COLD / 487 ms | 23:15:30 | 1 | 3009937009 | 0 |
| 2 | COLD / 437 ms | 23:17:09 | 1 | 3009937009 | 0 |
| 3 | COLD / 488 ms | 23:18:48 | 1 | 3009937009 | 0 |
| 4 | COLD / 406 ms | 23:20:12 | 1 | 3009937009 | 0 |

崩溃判定：`FATAL EXCEPTION|SIGSEGV` 计数 0；dropbox/tombstones 无新增本包记录。

## 4. 注意

- 本版游戏不再打印 1.45.3 的 `InitSuccessCallBack/LoginSuccessCallBack` 文本；改用「进服事件 + `[sf3] lib ready` + 0 崩溃」判定启动通过。
- 本目录保留可复现命令与关键原始行。
