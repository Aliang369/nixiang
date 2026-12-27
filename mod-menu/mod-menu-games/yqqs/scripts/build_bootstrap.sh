#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YQQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YQQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY_BIN="${NIXIANG_PYTHON:-python}"
SDK_ROOT="$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)"
AJAR=""
for c in "$SDK_ROOT/platforms/android-35/android.jar" "$SDK_ROOT/platforms/android-36/android.jar"; do
  if [ -f "$c" ]; then AJAR="$c"; break; fi
done
[ -n "$AJAR" ] || { echo "ERROR: android.jar missing" >&2; exit 1; }
JAVAC="$NIXIANG_JAVA17/bin/javac.exe"; [ -f "$JAVAC" ] || JAVAC="$NIXIANG_JAVA17/bin/javac"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
D8_JAR="$NIXIANG_BUILD_TOOLS/lib/d8.jar"
[ -f "$D8_JAR" ] || { echo "ERROR: d8.jar missing" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/yqqs_bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out"
w() { cygpath -m "$1"; }
# 关键形态（2026-12-27 复刻 8.8.1）：注入官方 classes.dex 的只有 YqqsCargo 一个类；
# 其余框架类（YqqsBoot/YqqsPayloadLoader/YqqsHooks/UiBridge/GuardBoot/GuardEd25519/killer）
# 全部打包成独立的 framework dex，放进签名块 cargo。这样官方 dex 只多一个类。
SRCS="$STAGE/sources.txt"
ALL_SRCS="$STAGE/all_sources.txt"
{ find "$YQQS/bootstrap/src" -name "*.java"; find "$NIXIANG/mod-menu/bootstrap-shared/src" -name "*.java"; } | sort > "$ALL_SRCS"
[ -s "$ALL_SRCS" ] || { echo "ERROR: no bootstrap sources" >&2; exit 1; }
# 注入 dex 只用 Cargo 加载器
printf '%s\n' "$(w "$YQQS/bootstrap/src/com/starry/magic/yqqs/YqqsCargo.java")" > "$SRCS"
ARGV="$STAGE/javac_args.txt"
: > "$ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$ARGV"; done < "$ALL_SRCS"
"$JAVAC" -nowarn -encoding UTF-8 --release 8 -classpath "$(w "$AJAR")" -d "$(w "$STAGE/classes")" "@$(w "$ARGV")"

# --- 注入 dex：只含 Cargo ---
mkdir -p "$STAGE/out_inject"
CLS_INJ="$STAGE/inject.list"
find "$STAGE/classes" -name "YqqsCargo*.class" | sort > "$CLS_INJ"
[ -s "$CLS_INJ" ] || { echo "ERROR: YqqsCargo class not compiled" >&2; exit 1; }
CLS_ARGV="$STAGE/d8_inject.txt"
: > "$CLS_ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV"; done < "$CLS_INJ"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 21 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out_inject")" "@$(w "$CLS_ARGV")"
[ -f "$STAGE/out_inject/classes.dex" ] || { echo "ERROR: inject d8 failed" >&2; exit 1; }

# --- killer 烘焙进 framework dex（KillerApplication193 + 官方证书），不进官方 classes.dex ---
KILLER_SCRIPT="$NIXIANG/mod菜单/starry-mod-menu/scripts/endfield_killer_dex_1.7.2.sh"
KILLER_SMALI_SRC="$NIXIANG/04_scripts/嘟嘟脸恶作剧/assets/dudl_killer_smali"
OFFICIAL_CERT_MD5="ec8fa0daa69e8ffb4109b4fa6401f121"
BASE="$NIXIANG/02_apks/元气骑士/元气骑士_8.9.0_TapTap_原版_base.apk"
if [ -f "$KILLER_SCRIPT" ] && [ -f "$BASE" ]; then
  mkdir -p "$STAGE/killer_smali" "$STAGE/killer_out"
  echo "[bootstrap] bake signature killer into framework dex"
  JAVA_HOME="$NIXIANG_JAVA17" PYTHON="$PY_BIN" bash "$KILLER_SCRIPT" \
    --pkg com.ChillyRoom.DungeonShooter --base-apk "$BASE" --expect-cert-md5 "$OFFICIAL_CERT_MD5" \
    --smali-src "$KILLER_SMALI_SRC" --merge-into "$STAGE/killer_smali" \
    --out "$STAGE/killer_out/killer.dex" > "$STAGE/killer_bake.log" 2>&1 || { cat "$STAGE/killer_bake.log"; echo "ERROR: killer bake failed" >&2; exit 1; }
  rm -rf "$STAGE/killer_resmali"
  "$JAVA_BIN" -Xmx2g -jar "$NIXIANG/01_tools/smali/baksmali-fat.jar" d "$STAGE/killer_out/killer.dex" -o "$STAGE/killer_resmali" -j 4 --debug-info false >/dev/null 2>&1 || true
fi

# --- framework dex：其余全部框架类 ---
mkdir -p "$STAGE/out_fw"
CLS_FW="$STAGE/fw.list"
find "$STAGE/classes" -name "*.class" | grep -v "YqqsCargo" | sort > "$CLS_FW"
[ -s "$CLS_FW" ] || { echo "ERROR: framework classes missing" >&2; exit 1; }
CLS_ARGV2="$STAGE/d8_fw.txt"
: > "$CLS_ARGV2"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV2"; done < "$CLS_FW"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 21 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out_fw")" "@$(w "$CLS_ARGV2")"
[ -f "$STAGE/out_fw/classes.dex" ] || { echo "ERROR: framework d8 failed" >&2; exit 1; }

# --- 把 killer 的 smali 类并入 framework dex（smali 汇编后与框架 dex 合并）---
if [ -d "$STAGE/killer_resmali" ]; then
  FW_SMALI="$STAGE/fw_smali"
  rm -rf "$FW_SMALI"
  "$JAVA_BIN" -Xmx2g -jar "$NIXIANG/01_tools/smali/baksmali-fat.jar" d "$STAGE/out_fw/classes.dex" -o "$FW_SMALI" -j 4 --debug-info false >/dev/null
  cp -R "$STAGE/killer_resmali/." "$FW_SMALI/"
  echo "[bootstrap] killer merged into framework dex"
  # 8.8.1 的 B0 是 killer 的配套挂载入口（日志 tag StarrySigKiller），8.9 一度缺失。
  # 由 B0.a(ctx) 触发 KillerApplication193 的 <clinit>，与 8.8.1 完全同路径。
  EXTRA="$YQQS/bootstrap/killer_extra"
  if [ -d "$EXTRA" ]; then
    cp -R "$EXTRA/." "$FW_SMALI/"
    echo "[bootstrap] B0 mounted-helper merged into framework dex"
  fi
  "$JAVA_BIN" -Xmx2g -jar "$NIXIANG/01_tools/smali/smali-fat.jar" a "$FW_SMALI" -o "$STAGE/out_fw/classes.dex" >/dev/null
fi

mkdir -p "$YQQS/build/bootstrap"
cp -f "$STAGE/out_inject/classes.dex" "$YQQS/build/bootstrap/bootstrap.dex"
cp -f "$STAGE/out_fw/classes.dex" "$YQQS/build/bootstrap/framework.dex"
rm -f "$YQQS/build/bootstrap/classes7.dex"
echo "[bootstrap] inject=$YQQS/build/bootstrap/bootstrap.dex ($(wc -c < "$YQQS/build/bootstrap/bootstrap.dex") B)"
echo "[bootstrap] framework=$YQQS/build/bootstrap/framework.dex ($(wc -c < "$YQQS/build/bootstrap/framework.dex") B)"
