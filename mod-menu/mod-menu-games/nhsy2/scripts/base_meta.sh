#!/usr/bin/env bash
# 霓虹深渊2 私有构建参数读取：底包路径/版本/官方证书摘要统一取自 official_apk.json（调用方须先设 NIXIANG）
NHSY2_META_FILE="$(cygpath -m "${NIXIANG}/04_scripts/霓虹深渊2/official_apk.json")"
_nhsy2_json_get() {
  "${NIXIANG_PYTHON:-python3}" -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))[sys.argv[2]])' "$NHSY2_META_FILE" "$1"
}
NHSY2_BASE_REL="$(_nhsy2_json_get baseApk)"
NHSY2_BASE="$(cygpath -m "${NIXIANG}/${NHSY2_BASE_REL}")"
NHSY2_BASE_MD5="$(_nhsy2_json_get md5)"
NHSY2_VER_NAME="$(_nhsy2_json_get versionName)"
NHSY2_VER_CODE="$(_nhsy2_json_get versionCode)"
NHSY2_VER_SHORT="$("${NIXIANG_PYTHON:-python3}" -c 'import sys; print(".".join(sys.argv[1].split(".")[:3]))' "$NHSY2_VER_NAME")"
NHSY2_CERT_MD5="$(_nhsy2_json_get officialCertMd5)"
NHSY2_SCRATCH="$NIXIANG/13_scratch/nhsy2/build_work"
NHSY2_RELEASE_APK="$NIXIANG/08_output/霓虹深渊2/霓虹深渊2_${NHSY2_VER_SHORT}_nhsy2-xgyx-releaseSigned.apk"
