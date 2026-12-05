#!/usr/bin/env bash
# 核对 4.3.0 官方底包、斌哥对照包与核心 ELF 指纹；只读，不修改输入。
set -euo pipefail

ROOT="${NIXIANG:-$(cd "$(dirname "$0")/../.." && pwd)}"
OFFICIAL="$ROOT/02_apks/植物大战僵尸2/植物大战僵尸2_4.3.0_taptap_official_from_device.apk"
BINGE="$ROOT/02_apks/植物大战僵尸2/植物大战僵尸2_4.3.0_binge_from_device.apk"
TMP="$(mktemp -d /tmp/zwdzjs2_input.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

sha() {
  if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}';
  else sha256sum "$1" | awk '{print $1}'; fi
}

[[ -f "$OFFICIAL" ]] || { echo "missing official: $OFFICIAL" >&2; exit 1; }
[[ -f "$BINGE" ]] || { echo "missing binge: $BINGE" >&2; exit 1; }
[[ "$(sha "$OFFICIAL")" == "3a1c2a8429a574573d07eb568753285b3b0be89e339c8fbc41e0c6351bd77986" ]] \
  || { echo "official SHA mismatch" >&2; exit 1; }
[[ "$(sha "$BINGE")" == "8a9c1fa43a15c6193746c0ca8b9b8f55fd33381531db30779408aebef4a5234e" ]] \
  || { echo "binge SHA mismatch" >&2; exit 1; }

unzip -p "$OFFICIAL" lib/arm64-v8a/libSrc.so > "$TMP/libSrc.so"
unzip -p "$BINGE" lib/arm64-v8a/libSrc.so > "$TMP/libSrc_binge.so"
unzip -p "$OFFICIAL" classes7.dex > "$TMP/classes7.dex"
unzip -p "$BINGE" classes7.dex > "$TMP/classes7_binge.dex"

LIB_SHA="$(sha "$TMP/libSrc.so")"
[[ "$LIB_SHA" == "a16dd0b856223b5760f0844231b89b9e9fa4289541daaeb2db9b9160fc542967" ]] \
  || { echo "libSrc SHA mismatch: $LIB_SHA" >&2; exit 1; }
[[ "$(sha "$TMP/libSrc_binge.so")" == "$LIB_SHA" ]] \
  || { echo "libSrc official/binge mismatch" >&2; exit 1; }
[[ "$(sha "$TMP/classes7.dex")" == "6c5b75b9b95218e67b57c318413ef9435ccb4d39d76152c16281233c2bfde07c" ]] \
  || { echo "classes7 SHA mismatch" >&2; exit 1; }
[[ "$(sha "$TMP/classes7_binge.dex")" == "$(sha "$TMP/classes7.dex")" ]] \
  || { echo "classes7 official/binge mismatch" >&2; exit 1; }

python3 "$ROOT/04_scripts/_common/detect_abis.py" "$OFFICIAL" | grep -qx 'arm64-v8a' \
  || { echo "ABI mismatch: expected arm64-v8a" >&2; exit 1; }

echo "official_sha=3a1c2a8429a574573d07eb568753285b3b0be89e339c8fbc41e0c6351bd77986"
echo "libSrc_sha=$LIB_SHA"
echo "classes7_sha=$(sha "$TMP/classes7.dex")"
echo "abi=arm64-v8a"
