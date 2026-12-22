#!/usr/bin/env bash
# 月圆之夜 1.6.30.5/vc415 官方原版：优先复用已拉取并核对过的 02_apks 输入；缺失时才只读从设备拉取。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PKG="com.ztgame.yyzy"
SERIAL="${SERIAL:-emulator-5554}"
OUT_DIR="$NIXIANG/02_apks/月圆之夜"
OUT="$OUT_DIR/月圆之夜_1.6.30.5_vc415_official.apk"
META="$SCRIPT_DIR/official_apk.json"
EXPECT_MD5="c4b056c67da85576d03a1958319c11f0"
EXPECT_SIGNER_SHA256="e9bd08017131dbd325f85639b49515ac5db9112118b7bf65fa9b6027afbe4c79"
mkdir -p "$OUT_DIR"
if [ ! -f "$OUT" ]; then
  [ "$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: $SERIAL not device" >&2; exit 1; }
  REMOTE="$(adb -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p' | head -1)"
  case "$REMOTE" in /data/app/*) ;; *) echo "ERROR: unexpected path $REMOTE" >&2; exit 1 ;; esac
  TMP="$OUT.part"
  rm -f "$TMP"
  adb -s "$SERIAL" pull "$REMOTE" "$TMP" >/dev/null
  mv "$TMP" "$OUT"
fi
GOT="$(md5sum "$OUT" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_MD5" ] || { echo "ERROR: official md5=$GOT != $EXPECT_MD5" >&2; exit 1; }
CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
SIGNER="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
[ "$SIGNER" = "$EXPECT_SIGNER_SHA256" ] || { echo "ERROR: signer $SIGNER != official giant baseline" >&2; exit 1; }
python3 - "$META" "$OUT" "$SIGNER" <<'PY'
import hashlib, json, os, sys
from pathlib import Path
meta, apk, signer = sys.argv[1:]
p = Path(apk)
b = p.read_bytes()
d = {"package": "com.ztgame.yyzy", "game": "月圆之夜", "channel": "official", "kind": "official_from_device",
     "apk_path": apk, "size": len(b), "md5": hashlib.md5(b).hexdigest(), "sha256": hashlib.sha256(b).hexdigest(),
     "version_name": "1.6.30.5", "version_code": 415, "signer_sha256": signer,
     "official_signer_sha256_baseline": "e9bd08017131dbd325f85639b49515ac5db9112118b7bf65fa9b6027afbe4c79"}
Path(meta).write_text(json.dumps(d, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print("official md5=" + d["md5"], "sha256=" + d["sha256"])
PY
echo "DONE fetch_official $OUT"
