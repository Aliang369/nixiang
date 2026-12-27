#!/usr/bin/env bash
# yqqs 私有打包：Guard v2 finalize/register 生成 pin，再把 pin 与载荷一起装进 XGYX 签名块 cargo（APK 内不放 assets pin）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YQQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YQQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
PAYLOAD="$YQQS/build/payload"
STATE="$YQQS/build/guard/state.json"
PIN="$PAYLOAD/starry_guard_pin.json"
CARGO="$PAYLOAD/cargo.bin"
REG="$YQQS/build/guard/register_guard_build.json"
[ -f "$STATE" ] || { echo "ERROR: missing $STATE (run build_payload first)" >&2; exit 1; }
for f in "$PAYLOAD/menu.apk" "$PAYLOAD/libyqqs_hook.so" "$PAYLOAD/libstarryguard.so"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" finalize \
  --state "$STATE" \
  --menu-apk "$PAYLOAD/menu.apk" \
  --hook-so "$PAYLOAD/libyqqs_hook.so" \
  --guard-so "$PAYLOAD/libstarryguard.so" \
  --hook-name libyqqs_hook.so \
  --package com.ChillyRoom.DungeonShooter \
  --game-id yqqs \
  --pin-out "$PIN" \
  --register-out "$REG"
# ACE 静态扫描签名块：明文 cargo 会被检测（8.8.1 用 0xA5 混淆通过，8.9.0 曾漏做）。
# 整包 XOR 0xA5 后再写入，GuardBoot 侧按同一密钥先解密再解析。
FW_DEX="$YQQS/build/bootstrap/framework.dex"
[ -f "$FW_DEX" ] || { echo "ERROR: missing $FW_DEX (run build_bootstrap first)" >&2; exit 1; }
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" pack \
  --menu-apk "$PAYLOAD/menu.apk" \
  --hook-so "$PAYLOAD/libyqqs_hook.so" \
  --pin "$PIN" \
  --framework-dex "$FW_DEX" \
  --out "$CARGO" \
  --game-id yqqs \
  --xor 0xA5
echo "[pack_payload] done cargo=$CARGO pin=$PIN"
