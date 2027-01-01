#!/usr/bin/env bash
# 霓虹深渊2 底包核对：校验用户提供的官方底包与 official_apk.json 指纹一致（只读，不修改 02_apks）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NIXIANG/mod-menu/mod-menu-games/nhsy2/scripts/base_meta.sh"
EXPECT_SIZE="$("${NIXIANG_PYTHON:-python3}" -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["size"])' "$NHSY2_META_FILE")"
EXPECT_SHA="$("${NIXIANG_PYTHON:-python3}" -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["sha256"])' "$NHSY2_META_FILE")"
[ -f "${NHSY2_BASE}" ] || { echo "ERROR: missing base ${NHSY2_BASE}" >&2; exit 1; }
[ "$(md5sum "${NHSY2_BASE}" | awk '{print $1}')" = "${NHSY2_BASE_MD5}" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
[ "$(sha256sum "${NHSY2_BASE}" | awk '{print $1}')" = "${EXPECT_SHA}" ] || { echo "ERROR: base sha256 mismatch" >&2; exit 1; }
[ "$(wc -c < "${NHSY2_BASE}" | tr -d ' ')" = "${EXPECT_SIZE}" ] || { echo "ERROR: base size mismatch" >&2; exit 1; }
echo "[base_ready] OK: ${NHSY2_BASE} version=${NHSY2_VER_NAME} vc=${NHSY2_VER_CODE} md5=${NHSY2_BASE_MD5}"
