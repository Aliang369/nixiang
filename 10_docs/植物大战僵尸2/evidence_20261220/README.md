# 植物大战僵尸2 4.3.2 双机实测证据（2026-12-20）

## 设备

- 小米真机：`96f0d883` / M2102K1AC / Xiaomi / Android 14 (SDK 34) / arm64-v8a / 页大小 4096 / 无 root。
- 模拟器：`emulator-5554` / SGT-AL10 / Android 14 / x86_64 + houdini / root。

## 最终正式包身份

- 文件：`08_output/植物大战僵尸2/植物大战僵尸2_4.3.2_zwdzjs2-releaseSigned.apk`。
- 大小 `2,550,001,933 B`，MD5 `a608aaa707e088087973a58f592696a5`，SHA-256 `6647a4f0f5acbe7071e1c4bf5c7b35a3690e97e4e6739ecbf49f055e4a8c91c5`。
- Guard 核心构建 `gcb_20261220073243_fb5720f8`，watermark `wm_20261220073243_f4924c`。
- hook `libzwdzjs2_hook.so` 411,312 B，MD5 `e29e12d5a67e788b5a70dc284eb86a80`，SHA-256 `dd98a835eac830362dece4fb6d0fc9de777ecce3086e874b8b641c66f0384aab`。
- menu.apk 672,274 B，MD5 `9688ad0830855dbede445d99c9f3dd74`，SHA-256 `a91603f35bcdf9fa307dc62660383f0e859b5d59cceb615f29a81d8af04018a1`。
- 两端设备 `base.apk` 的 MD5 均与本地正式包一致（安装脚本闭环核对输出）。

## 最终正式包实测（手机）

- 装机预检：`post_install_precheck.sh --game 植物大战僵尸2 --serial 96f0d883 --pkg com.popcap.pvz2cthdbk --idle-min 1` → `PASS_TO_HUMAN`（2026-12-20 15:39 起，Guard 校验、overlay attached、anti_hack hooked @rva 0x5b1aad4、空转 1 分钟无崩溃）。
- 真机 logcat 关键行（进程 28753 / 30187 / 2837）：

```text
12-20 15:39:24.572 28753 28753 I Zwdzjs2 : payload: verified core=gcb_20261220073243_fb5720f8 version=1.0.0 wm=wm_20261220073243_f4924c
12-20 15:39:24.637 28753 28753 I Zwdzjs2Overlay: guard available=true core=gcb_20261220073243_fb5720f8 hostCert=83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d
12-20 15:39:25.529 28753  3547 I Zwdzjs2 : [Zwdzjs2] libSrc mapped variant=hot-files
12-20 15:39:25.539 28753  3547 I Zwdzjs2 : [Zwdzjs2] anti_hack hooked @rva 0x5b1aad4
12-20 15:42:31.723 28753 28753 I Zwdzjs2 : [Zwdzjs2] state sun=1 cd=1
12-20 15:42:31.730 28753 28753 I Zwdzjs2 : [Zwdzjs2] set_cooldown hooked @rva 0x57cdf9c
12-20 15:42:31.733 28753 28753 I Zwdzjs2 : [Zwdzjs2] get_packet_cd hooked @rva 0x57cdf44
12-20 15:42:31.736 28753 28753 I Zwdzjs2 : [Zwdzjs2] get_start_cd hooked @rva 0x57ce058
12-20 15:42:31.739 28753 28753 I Zwdzjs2 : [Zwdzjs2] set_start_cd hooked @rva 0x57ce0b0
12-20 15:42:31.743 28753 28753 I Zwdzjs2 : [Zwdzjs2] cd_start_real hooked @rva 0x458e5a0
12-20 15:42:31.746 28753 28753 I Zwdzjs2 : [Zwdzjs2] cd_ready hooked @rva 0x458e860
12-20 15:42:31.749 28753 28753 I Zwdzjs2 : [Zwdzjs2] board_draw hooked @rva 0x24da17c
12-20 15:42:31.749 28753 28753 I Zwdzjs2 : [Zwdzjs2] install pass: ok=7 dead=0/7
12-20 15:43:12.102  2837  2837 I Zwdzjs2 : [Zwdzjs2] state sun=1 cd=1
12-20 15:43:12.625  2837  7247 I Zwdzjs2 : [Zwdzjs2] install pass: ok=7 dead=0/7
```

- 用户确认（2026-12-20）：「手机和模拟器功能都没问题」。

## 最终正式包实测（模拟器）

- 同一正式包安装后 `emulator-5554` logcat 关键行（进程 4596）：

```text
12-20 15:37:25.016  4596  4596 I Zwdzjs2 : [Zwdzjs2] state sun=1 cd=1
12-20 15:37:25.027  4596  4596 I Zwdzjs2 : [Zwdzjs2] set_cooldown hooked @rva 0x57cdf9c
12-20 15:37:25.086  4596  4596 I Zwdzjs2 : [Zwdzjs2] cd_ready hooked @rva 0x458e860
12-20 15:37:25.096  4596  4596 I Zwdzjs2 : [Zwdzjs2] board_draw hooked @rva 0x24da17c
12-20 15:37:25.096  4596  4596 I Zwdzjs2 : [Zwdzjs2] install pass: ok=7 dead=0/7
```

- 用户确认（2026-12-20）：模拟器两项功能正常。

## 根因与修复证据（诊断版，仅用于取证，最终包已去掉诊断代码）

- 真机实际映射 `/data/data/com.popcap.pvz2cthdbk/files/libSrc.so`：size 104,733,120，FNV-1a64 `c9a26f747292ba24`，与本地热更版 `77b58d1f…` 相同；模拟器同文件一致。
- 修复前真机诊断（15:18，`ZWDZJS2_DIAG=1` 诊断版）：hook 命中但范围校验恒失败，字段读写被静默跳过：

```text
12-20 15:18:01.770 21621 27392 I Zwdzjs2 : [Zwdzjs2] [diag] board_draw self=0xb400007d8a701000 sunOn=1 seed=0x00000000 rot=0 val=0x00002328 readOk=0 writeOk=0
12-20 15:18:20.883 21621 27392 I Zwdzjs2 : [Zwdzjs2] [diag] cd_start self=0xb400007d8f3ead80 cdOn=1 pre1b4=0x00000000 pre1b8=255 w1b4=0 w1b8=0
12-20 15:18:27.392 21621 27392 I Zwdzjs2 : [Zwdzjs2] [diag] cd_ready self=0xb400007d6fac7c80 cdOn=1 pre1b4=0x00000000 pre260=255 w1b4=0 w260=0
```

- 根因：Android 14 arm64 Scudo 堆指针高 8 位带 tag（如 `0xb400007d…`），`/proc/self/maps` 为未打 tag 地址；`OkRange` 未去 tag，范围比较恒 false。模拟器 x86_64 指针无 tag，故不复现。
- 修复：`Zwdzjs2Mod.cpp` 增加 `UntagPtr(p) = p & 0x00FFFFFFFFFFFFFFULL`，`OkRange` 与 `SafeReadI32/SafeWriteI32/SafeWriteU8` 统一去 tag 后再比较/读写。
- 修复后真机诊断（15:26，`ZWDZJS2_DIAG=1` 诊断版）：

```text
12-20 15:26:44.526 25476 25476 I Zwdzjs2 : [Zwdzjs2] state sun=1 cd=1
12-20 15:26:44.555 25476 25476 I Zwdzjs2 : [Zwdzjs2] install pass: ok=7 dead=0/7
12-20 15:26:59.595 25476 30058 I Zwdzjs2 : [Zwdzjs2] [diag] maps ranges read=3529 write=1838
12-20 15:26:59.595 25476 30058 I Zwdzjs2 : [Zwdzjs2] [diag] board_draw self=0xb400007d72750000 sunOn=1 seed=0x0000000D rot=13 val=0x0464A000 readOk=1 writeOk=1
12-20 15:27:16.831 25476 30058 I Zwdzjs2 : [Zwdzjs2] [diag] cd_start self=0xb400007dd99b8680 cdOn=1 pre1b4=0x7F7FFFFF pre1b8=1 w1b4=1 w1b8=1
12-20 15:27:58.397 25476 30058 I Zwdzjs2 : [Zwdzjs2] [diag] cd_ready self=0xb400007d72a76e80 cdOn=1 pre1b4=0x00000000 pre260=0 w1b4=1 w260=1
```

- 诊断版真机实测功能正常；去掉诊断代码重打最终正式包后，手机与模拟器再次实测均正常（见上）。

## 崩溃哨兵

- 采集窗口内两端 `logcat` 过滤 `FATAL EXCEPTION|Fatal signal|ANR in|SIGSEGV|SIGABRT` 均无命中。
