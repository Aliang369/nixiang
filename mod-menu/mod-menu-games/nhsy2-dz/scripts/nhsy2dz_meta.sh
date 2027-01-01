#!/usr/bin/env bash
# 霓虹深渊2（定制）nhsy2-dz 私有构建参数读取与版本同步。
# 私有配置落点：04_scripts/霓虹深渊2/nhsy2dz_meta.json（定制版独立元数据，serial 固定雷电-2 emulator-5558）。
# nhsy2dz_sync_version_meta <official_apk.json>：以传入的 official_apk.json 为同步源，先交叉核对私有
# nhsy2dz_meta.json 的底包/版本/证书与之一致，再从私有 nhsy2dz_meta.json 导出本工程全部参数。
# 这样底包版本同步有单一同步入口，而定制版的设备目标与产物路径不受共享元数据单独改动影响。

nhsy2dz_sync_version_meta() {
  local official_file="${1:?usage: nhsy2dz_sync_version_meta <official_apk.json>}"
  [ -f "$official_file" ] || { echo "ERROR: missing metadata ${official_file}" >&2; return 1; }
  local root_posix="${NIXIANG:-${NIXIANG_ROOT:-}}"
  [ -n "$root_posix" ] || { echo "ERROR: NIXIANG / NIXIANG_ROOT is not set" >&2; return 1; }
  local private_file="${root_posix}/04_scripts/霓虹深渊2/nhsy2dz_meta.json"
  [ -f "$private_file" ] || { echo "ERROR: missing private metadata ${private_file}" >&2; return 1; }
  NHSY2DZ_OFFICIAL_META_FILE="$(cygpath -m "${official_file}" 2>/dev/null || printf '%s' "$official_file")"
  NHSY2DZ_META_FILE="$(cygpath -m "${private_file}" 2>/dev/null || printf '%s' "$private_file")"
  local py="${NIXIANG_PYTHON:-python3}"
  "$py" - "$NHSY2DZ_OFFICIAL_META_FILE" "$NHSY2DZ_META_FILE" <<'PY'
import json, sys
off = json.load(open(sys.argv[1], encoding="utf-8"))
pri = json.load(open(sys.argv[2], encoding="utf-8"))
keys = ("package", "baseApk", "md5", "versionName", "versionCode", "officialCertMd5")
bad = [k for k in keys if pri.get(k) != off.get(k)]
if bad:
    raise SystemExit("ERROR: nhsy2dz_meta.json 与 official_apk.json 字段不一致: %s" % ",".join(bad))
if pri.get("serial") != "emulator-5558":
    raise SystemExit("ERROR: nhsy2dz_meta.json serial 必须为雷电-2 emulator-5558，当前=%r" % pri.get("serial"))
if pri.get("gameId") != "nhsy2-dz":
    raise SystemExit("ERROR: nhsy2dz_meta.json gameId 必须为 nhsy2-dz，当前=%r" % pri.get("gameId"))
PY
  [ $? -eq 0 ] || return 1
  _nhsy2dz_get() { "$py" -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))[sys.argv[2]])' "$NHSY2DZ_META_FILE" "$1"; }
  NHSY2DZ_PKG="$(_nhsy2dz_get package)"
  NHSY2DZ_BASE_REL="$(_nhsy2dz_get baseApk)"
  NHSY2DZ_BASE="$(cygpath -m "${root_posix}/${NHSY2DZ_BASE_REL}" 2>/dev/null || printf '%s/%s' "${root_posix}" "${NHSY2DZ_BASE_REL}")"
  NHSY2DZ_BASE_MD5="$(_nhsy2dz_get md5)"
  NHSY2DZ_BASE_SIZE="$(_nhsy2dz_get size)"
  NHSY2DZ_BASE_SHA256="$(_nhsy2dz_get sha256)"
  NHSY2DZ_VER_NAME="$(_nhsy2dz_get versionName)"
  NHSY2DZ_VER_CODE="$(_nhsy2dz_get versionCode)"
  NHSY2DZ_VER_SHORT="$("$py" -c 'import sys; print(".".join(sys.argv[1].split(".")[:3]))' "$NHSY2DZ_VER_NAME")"
  NHSY2DZ_CERT_MD5="$(_nhsy2dz_get officialCertMd5)"
  NHSY2DZ_SERIAL="$(_nhsy2dz_get serial)"
  NHSY2DZ_SCRATCH="${root_posix}/13_scratch/nhsy2dz"
  NHSY2DZ_RELEASE_APK="$(cygpath -m "${root_posix}/$(_nhsy2dz_get releaseApk)" 2>/dev/null || printf '%s/%s' "${root_posix}" "$(_nhsy2dz_get releaseApk)")"
  export NHSY2DZ_META_FILE NHSY2DZ_OFFICIAL_META_FILE NHSY2DZ_PKG NHSY2DZ_BASE_REL NHSY2DZ_BASE \
    NHSY2DZ_BASE_MD5 NHSY2DZ_BASE_SIZE NHSY2DZ_BASE_SHA256 \
    NHSY2DZ_VER_NAME NHSY2DZ_VER_CODE NHSY2DZ_VER_SHORT NHSY2DZ_CERT_MD5 NHSY2DZ_SERIAL \
    NHSY2DZ_SCRATCH NHSY2DZ_RELEASE_APK
}

nhsy2dz_meta_autoload() {
  nhsy2dz_sync_version_meta "${NIXIANG:-${NIXIANG_ROOT:-}}/04_scripts/霓虹深渊2/official_apk.json"
}
