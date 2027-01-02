#!/usr/bin/env bash
# 现代战舰 — 底包身份核验并落盘 official_apk.json
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/02_apks/Modern Warships(官方原版).apk"
PY="${NIXIANG_PYTHON:-python}"
[ -f "$APK" ] || { echo "ERROR: base apk missing" >&2; exit 1; }
"$PY" - "$APK" "$SCRIPT_DIR/official_apk.json" <<'PY'
import sys, json, hashlib, zipfile, os
p, outp = sys.argv[1], sys.argv[2]
h256 = hashlib.sha256(); hmd5 = hashlib.md5()
with open(p, 'rb') as f:
    while True:
        b = f.read(8 << 20)
        if not b: break
        h256.update(b); hmd5.update(b)
with zipfile.ZipFile(p) as z:
    so_sha = hashlib.sha256(z.read("lib/arm64-v8a/libil2cpp.so")).hexdigest()
    meta_sha = hashlib.sha256(z.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")).hexdigest()
info = {
    "apk_path": os.path.abspath(p).replace("\\", "/"),
    "package": "com.Shooter.ModernWarships",
    "version_name": "0.112.0.120516670",
    "version_code": 120516670,
    "size": os.path.getsize(p),
    "md5": hmd5.hexdigest(),
    "sha256": h256.hexdigest(),
    "official_signer_sha256": "9f638f2527f523a1150d9b90344b8f9bf125bbd60dd44ab900ff3727fb8aa1dd",
    "libil2cpp_arm64_sha256": so_sha,
    "metadata_sha256": meta_sha,
    "game_id": "xdzj",
}
if info["sha256"] != "3687218e2427d4a9aad133bce8a7ec7ac0ca70380fdad1cc57ee5824fbfae3bb":
    raise SystemExit("base sha256 mismatch: " + info["sha256"])
if so_sha != "8e72bb4aecc55da98268629ba49ffc6e61ba1648883e25152fda1dbc2be702a1":
    raise SystemExit("libil2cpp sha256 mismatch")
json.dump(info, open(outp, "w", encoding="utf-8"), ensure_ascii=False, indent=2)
print("[check_apk] base sha256 verified:", info["sha256"])
PY
