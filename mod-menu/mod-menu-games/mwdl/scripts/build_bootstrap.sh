#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MWDL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MWDL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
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
STAGE="$NIXIANG/13_scratch/mwdl_bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out"
w() { cygpath -m "$1"; }
SRCS="$STAGE/sources.txt"
{ find "$MWDL/bootstrap/src" -name "*.java"; find "$NIXIANG/mod-menu/bootstrap-shared/src" -name "*.java"; } | sort > "$SRCS"
[ -s "$SRCS" ] || { echo "ERROR: no bootstrap sources" >&2; exit 1; }
ARGV="$STAGE/javac_args.txt"
: > "$ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$ARGV"; done < "$SRCS"
"$JAVAC" -nowarn -encoding UTF-8 --release 8 -classpath "$(w "$AJAR")" -d "$(w "$STAGE/classes")" "@$(w "$ARGV")"
CLS_LIST="$STAGE/classes.list"
find "$STAGE/classes" -name "*.class" | sort > "$CLS_LIST"
[ -s "$CLS_LIST" ] || { echo "ERROR: no class output" >&2; exit 1; }
CLS_ARGV="$STAGE/d8_args.txt"
: > "$CLS_ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV"; done < "$CLS_LIST"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 21 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out")" "@$(w "$CLS_ARGV")"
[ -f "$STAGE/out/classes.dex" ] || { echo "ERROR: d8 produced no classes.dex" >&2; exit 1; }
mkdir -p "$MWDL/build/bootstrap"
cp -f "$STAGE/out/classes.dex" "$MWDL/build/bootstrap/classes5.dex"
echo "[bootstrap] done → $MWDL/build/bootstrap/classes5.dex ($(wc -c < "$MWDL/build/bootstrap/classes5.dex") B)"

# 签名轨（旧迷雾大陆路线）：官方证书 + 运行时 PackageInfo/Parcel 替换，作为独立 classes6.dex。
KILLER_SRC="$NIXIANG/04_scripts/暗影格斗3/assets/sf3_killer_smali"
KILLER_STAGE="$NIXIANG/13_scratch/mwdl_killer"
BASE_APK="$NIXIANG/02_apks/迷雾大陆/迷雾大陆_16.0.0_taptap_official.apk"
[ -f "$BASE_APK" ] || { echo "ERROR: official base missing: $BASE_APK" >&2; exit 1; }
[ -d "$KILLER_SRC/mt/signature" ] || { echo "ERROR: killer smali missing: $KILLER_SRC" >&2; exit 1; }
rm -rf "$KILLER_STAGE"
mkdir -p "$KILLER_STAGE"
"${NIXIANG_PYTHON:-python}" "$MWDL/scripts/prepare_killer_smali.py" \
  --base "$BASE_APK" --killer-src "$KILLER_SRC" --out "$KILLER_STAGE/smali"
bash "$NIXIANG/01_tools/smali/smali" assemble -o "$MWDL/build/bootstrap/classes6.dex" "$KILLER_STAGE/smali" >/dev/null
[ -s "$MWDL/build/bootstrap/classes6.dex" ] || { echo "ERROR: killer dex build failed" >&2; exit 1; }
echo "[bootstrap] killer dex → $MWDL/build/bootstrap/classes6.dex ($(wc -c < "$MWDL/build/bootstrap/classes6.dex") B)"
