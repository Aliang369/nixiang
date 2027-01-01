#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
BASE="$NIXIANG/02_apks/苍翼：混沌效应_1.1.8（官方原版包）.apk"
[ -f "$BASE" ] || { echo "ERROR: base.apk missing" >&2; exit 1; }
SHA="$(sha256sum "$BASE" | awk '{print $1}')"
MD5="$(md5sum "$BASE" | awk '{print $1}')"
[ "$SHA" = "558b3fbc9f3646ea30b5c394b55f843d728dd2b58de7a1a226c2246abef21293" ] || { echo "ERROR: base sha256=$SHA" >&2; exit 1; }
[ "$MD5" = "4798f84b9d22c1c9379495ca7b198999" ] || { echo "ERROR: base md5=$MD5" >&2; exit 1; }
"${NIXIANG_PYTHON:-python}" - "$BASE" <<'PY'
import sys, zipfile, hashlib
z = zipfile.ZipFile(sys.argv[1])
expect = {
    "lib/arm64-v8a/libil2cpp.so": "ba52d12c76e6087fa70f1d8da29de6e7f45ff1b1025b9e4377e592ba5d8544c3",
    "lib/arm64-v8a/libunity.so": "8ee0b3b8faa4a0f11ac8daa2590ab6b8c6d4852c3ec35554f22c7163470c4221",
    "lib/arm64-v8a/libpuerts.so": "092958192d503bd684af02665063eacdd4432eb20214b9e997c3f4663ec99807",
    "assets/bin/Data/Managed/Metadata/global-metadata.dat": "7897023693669a63b5fe06eae96404ae46fa89f5543a18a42d6e4370963703c3",
}
for name, want in expect.items():
    got = hashlib.sha256(z.read(name)).hexdigest()
    if got != want:
        raise SystemExit("core hash mismatch %s: %s" % (name, got))
names = set(z.namelist())
for n in ("classes.dex", "classes2.dex", "classes3.dex"):
    if n not in names:
        raise SystemExit("official dex missing: " + n)
if "classes4.dex" in names:
    raise SystemExit("official APK already contains classes4.dex")
print("base core hashes ok; dex layout classes.dex/2/3")
PY
"$NIXIANG_APKSIGNER" verify --print-certs "$BASE" 2>&1 | grep -q '53b98f974cbeb5c8d6733e610a5af7cdb32a209252c34c6822e59a25e483d4c9' || { echo "ERROR: official signer cert mismatch" >&2; exit 1; }
echo "check_apk ok sha256=$SHA md5=$MD5"