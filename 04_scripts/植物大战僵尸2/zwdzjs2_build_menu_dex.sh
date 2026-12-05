#!/usr/bin/env bash
# 植物大战僵尸2 — 从当前菜单源码重建 classes10.dex，并注入源码构建戳。
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
APP="$NIXIANG/mod菜单/starry-mod-menu"
SMALI="$NIXIANG/01_tools/smali/smali"
BAKSMALI="$NIXIANG/01_tools/smali/baksmali"
TPL="$APP/templates/zwdzjs2_menu_current"
OUT="$TPL/classes10.dex"
WORK="$(mktemp -d /tmp/zwdzjs2_menu.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

export JAVA_HOME="${JAVA_HOME:-$HOME/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home}"
export PATH="$JAVA_HOME/bin:$PATH"

[[ -x "$SMALI" && -x "$BAKSMALI" ]] || { echo "ERROR: smali/baksmali missing" >&2; exit 1; }

echo "[1/5] gradle assembleRelease --offline"
(cd "$APP" && ./gradlew --offline assembleRelease -q)
APK="$APP/app/build/outputs/apk/release/app-release.apk"
[[ -f "$APK" ]] || { echo "ERROR: missing $APK" >&2; exit 1; }

echo "[2/5] extract + baksmali menu classes.dex"
unzip -p "$APK" classes.dex > "$WORK/menu.dex"
"$BAKSMALI" d "$WORK/menu.dex" -o "$WORK/smali" >/dev/null
BC="$WORK/smali/com/starry/magic/BuildConfig.smali"
[[ -f "$BC" ]] || { echo "ERROR: missing BuildConfig.smali" >&2; exit 1; }

SRC_COMMIT="$(git -C "$NIXIANG" log -1 --format=%H -- "mod菜单/starry-mod-menu/app/src/main/java")"
SRC12="${SRC_COMMIT:0:12}"
STAMP="starry-menu:${SRC12}"

echo "[3/5] inject $STAMP"
python3 - "$BC" "$STAMP" <<'PY'
from pathlib import Path
import re, sys
p = Path(sys.argv[1])
stamp = sys.argv[2]
t = p.read_text(encoding="utf-8")
line = '.field public static final MENU_STAMP:Ljava/lang/String; = "%s"\n' % stamp
t2, n = re.subn(
    r'^\.field public static final MENU_STAMP:Ljava/lang/String; = "[^"]*"\n',
    line, t, flags=re.M)
if n == 0:
    t2 = t.rstrip("\n") + "\n\n" + line
p.write_text(t2, encoding="utf-8")
PY

echo "[4/5] assemble classes10.dex"
"$SMALI" a -a 34 -o "$WORK/classes10.dex" "$WORK/smali" >/dev/null
LC_ALL=C grep -aq 'com/starry/magic/StarryInitProvider' "$WORK/classes10.dex" \
  || { echo "ERROR: StarryInitProvider missing" >&2; exit 1; }
LC_ALL=C grep -aq 'com/starry/magic/menu/MenuService' "$WORK/classes10.dex" \
  || { echo "ERROR: MenuService missing" >&2; exit 1; }
LC_ALL=C grep -aq -- "$STAMP" "$WORK/classes10.dex" \
  || { echo "ERROR: build stamp missing" >&2; exit 1; }
if LC_ALL=C grep -aq 'starry_selftest' "$WORK/classes10.dex"; then
  echo "ERROR: release dex contains starry_selftest" >&2
  exit 1
fi

echo "[5/5] write template identity"
mkdir -p "$TPL"
cp -f "$WORK/classes10.dex" "$OUT"
TREE_SHA="$(git -C "$NIXIANG" ls-tree -r HEAD -- "mod菜单/starry-mod-menu/app/src/main/java" | shasum -a 256 | awk '{print $1}')"
{
  printf 'source_commit %s\n' "$SRC_COMMIT"
  printf 'source_tree_sha256 %s\n' "$TREE_SHA"
  printf 'built_at %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  printf 'gradle_task assembleRelease\n'
  printf 'dex_name classes10.dex\n'
} > "$TPL/build_info.txt"

bash "$NIXIANG/04_scripts/_common/menu_tpl_gate.sh" \
  --tpl "$TPL" --dex-name classes10.dex --require-stamp

echo "menu_dex=$OUT"
echo "size=$(stat -f '%z' "$OUT")"
echo "md5=$(md5 -q "$OUT")"
