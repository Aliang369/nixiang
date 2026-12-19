#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SYCS1="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$SYCS1/../../.." && pwd)"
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
STAGE="$NIXIANG/13_scratch/sycs1_bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out"
w() { cygpath -m "$1"; }
SRCS="$STAGE/sources.txt"
{ find "$SYCS1/bootstrap/src" -name "*.java"; find "$NIXIANG/mod-menu/bootstrap-shared/src" -name "*.java"; } | sort > "$SRCS"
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
mkdir -p "$SYCS1/build/bootstrap"
cp -f "$STAGE/out/classes.dex" "$SYCS1/build/bootstrap/classes2.dex"
echo "[bootstrap] done → $SYCS1/build/bootstrap/classes2.dex ($(wc -c < "$SYCS1/build/bootstrap/classes2.dex") B)"

# 签名轨（旧迷雾大陆路线）：官方证书 + 运行时 PackageInfo/Parcel 替换，作为独立 classes3.dex。
KILLER_SRC="$NIXIANG/04_scripts/暗影格斗3/assets/sf3_killer_smali"
KILLER_STAGE="$NIXIANG/13_scratch/sycs1_killer"
BASE_APK="$NIXIANG/02_apks/圣翼传说/7.8.16_base/base.apk"
[ -f "$BASE_APK" ] || { echo "ERROR: official base missing: $BASE_APK" >&2; exit 1; }
[ -d "$KILLER_SRC/mt/signature" ] || { echo "ERROR: killer smali missing: $KILLER_SRC" >&2; exit 1; }
rm -rf "$KILLER_STAGE"
mkdir -p "$KILLER_STAGE"
"${NIXIANG_PYTHON:-python}" "$SYCS1/scripts/prepare_killer_smali.py" \
  --base "$BASE_APK" --killer-src "$KILLER_SRC" --out "$KILLER_STAGE/smali"
bash "$NIXIANG/01_tools/smali/smali" assemble -o "$SYCS1/build/bootstrap/classes3.dex" "$KILLER_STAGE/smali" >/dev/null
[ -s "$SYCS1/build/bootstrap/classes3.dex" ] || { echo "ERROR: killer dex build failed" >&2; exit 1; }
echo "[bootstrap] killer dex → $SYCS1/build/bootstrap/classes3.dex ($(wc -c < "$SYCS1/build/bootstrap/classes3.dex") B)"
