#!/usr/bin/env bash
# 蓝本：04_scripts/爆裂防线/blfx_build_dex_win.sh；本文件只做平台适配与 gjc2 路径适配。
# 产出：
#   07_patched/弓箭传说2/surgical/classes4.dex（星光菜单 Java 桥）
#   07_patched/弓箭传说2/surgical/classes5.dex（MT 签名杀手 KillerApplication193）
#   07_patched/弓箭传说2/surgical/classes3.dex（TapSignKit.getSign 回灌官方 MD5）
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=gjc2_win_common.sh
. "$HERE/gjc2_win_common.sh"

SRC="$STARRY_SRC/app/src/main/java"
DEX_NAME="classes4.dex"
MIN_API=23
LOG="$NIXIANG/06_dumped/$GAME/_dex_build_win.log"

die() { echo "ERROR: $*" >&2; exit 1; }
[ -n "${JAVA_HOME_J17:-}" ] || die "NIXIANG_JAVA17 未解析（env.sh）"
[ -f "$JAVAC_BIN" ] || die "javac 不存在: $JAVA_HOME_J17"
[ -f "$JAR_BIN" ] || die "jar 不存在: $JAVA_HOME_J17"
[ -n "$BUILD_TOOLS" ] || die "NIXIANG_BUILD_TOOLS 未解析（env.sh）"
D8="$BUILD_TOOLS/d8.bat"
[ -f "$D8" ] || D8="$BUILD_TOOLS/d8"
[ -f "$D8" ] || die "d8 不存在: $BUILD_TOOLS"

SDK_ROOT="$(cd "$BUILD_TOOLS/../.." && pwd)"
AJAR=""
for cand in "$SDK_ROOT/platforms/android-36/android.jar" \
            "$SDK_ROOT/platforms/android-35/android.jar" \
            "$SDK_ROOT/platforms/android-34/android.jar"; do
  [ -f "$cand" ] && AJAR="$cand" && break
done
[ -n "$AJAR" ] && [ -f "$AJAR" ] || die "android.jar 未找到（$SDK_ROOT/platforms）"
[ -d "$SRC" ] || die "Java 源目录不存在: $SRC"

STAGE_ROOT="$BUILD_ROOT/dex"
rm -rf "$STAGE_ROOT"
mkdir -p "$STAGE_ROOT/src" "$STAGE_ROOT/gen/com/starry/magic" "$STAGE_ROOT/classes" "$STAGE_ROOT/out"
mkdir -p "$(dirname "$LOG")"

echo "[1/5] 源拷贝 → $STAGE_ROOT/src（ASCII 路径）"
cp -a "$SRC/." "$STAGE_ROOT/src/" || die "源拷贝失败"

echo "[2/5] 生成 R / BuildConfig 桩"
cat > "$STAGE_ROOT/gen/com/starry/magic/R.java" <<'EOF'
package com.starry.magic;
/** 构建期 R 桩：本机不做 aapt2 资源编译。 */
public final class R {
    private R() {}
    public static final class layout { private layout() {} public static final int activity_main = 0x7f010001; }
    public static final class drawable {
        private drawable() {}
        public static final int ic_menu_info_details  = 0x7f040001;
        public static final int stat_sys_download_done = 0x7f040002;
    }
    public static final class string {
        private string() {}
        public static final int copy = 0x7f050001;
        public static final int cut = 0x7f050002;
        public static final int paste = 0x7f050003;
        public static final int selectAll = 0x7f050004;
    }
    public static final class id {
        private id() {}
        public static final int background = 0x7f020001;
        public static final int btn_cdn_inject = 0x7f020002;
        public static final int btn_diag_copy = 0x7f020003;
        public static final int btn_diag_refresh = 0x7f020004;
        public static final int btn_diag_share = 0x7f020005;
        public static final int btn_pass_through_test = 0x7f020006;
        public static final int btn_request_allfiles = 0x7f020007;
        public static final int btn_request_overlay = 0x7f020008;
        public static final int cb_cdn_auto_close = 0x7f020009;
        public static final int copy = 0x7f02000a;
        public static final int cut = 0x7f02000b;
        public static final int paste = 0x7f02000c;
        public static final int progress = 0x7f02000d;
        public static final int secondaryProgress = 0x7f02000e;
        public static final int selectAll = 0x7f02000f;
        public static final int tv_cdn_status = 0x7f020010;
        public static final int tv_diag_detail = 0x7f020011;
        public static final int tv_diag_headline = 0x7f020012;
        public static final int tv_pass_through_count = 0x7f020013;
    }
}
EOF
cat > "$STAGE_ROOT/gen/com/starry/magic/BuildConfig.java" <<'EOF'
package com.starry.magic;
public final class BuildConfig {
    private BuildConfig() {}
    public static final boolean DEBUG = false;
    public static final String  VERSION_NAME = "1.2.0";
    public static final int     VERSION_CODE = 41;
}
EOF

echo "[3/5] javac 编译（$(basename "$AJAR")）"
(
  find "$STAGE_ROOT/src" -name '*.java'
  printf '%s\n' "$STAGE_ROOT/gen/com/starry/magic/R.java" "$STAGE_ROOT/gen/com/starry/magic/BuildConfig.java"
) > "$STAGE_ROOT/srcs.txt"
: > "$STAGE_ROOT/argv.txt"
while IFS= read -r f; do printf '"%s"\n' "$(winpath "$f")" >> "$STAGE_ROOT/argv.txt"; done < "$STAGE_ROOT/srcs.txt"
JRC=0
"$JAVAC_BIN" -nowarn -encoding UTF-8 --release 11 \
  -classpath "$(winpath "$AJAR")" -d "$(winpath "$STAGE_ROOT/classes")" \
  "@$(winpath "$STAGE_ROOT/argv.txt")" > "$STAGE_ROOT/javac.log" 2>&1 || JRC=$?
if [ "$JRC" -ne 0 ]; then
  echo "--- javac 失败（尾部 40 行）---" >&2
  tail -40 "$STAGE_ROOT/javac.log" >&2
  die "javac rc=$JRC"
fi
NCLS="$(find "$STAGE_ROOT/classes" -name '*.class' | wc -l | tr -d ' ')"
echo "      class 文件 $NCLS 个"

echo "[4/5] 打包 class → jar"
"$JAR_BIN" cf "$(winpath "$STAGE_ROOT/classes.jar")" -C "$(winpath "$STAGE_ROOT/classes")" . \
  > "$STAGE_ROOT/jar.log" 2>&1 || { tail -20 "$STAGE_ROOT/jar.log" >&2; die "jar 失败"; }

echo "[5/5] R8 混淆 → dex（min-api ${MIN_API}）"
export ANDROID_SDK_ROOT="$SDK_ROOT"
export ANDROID_HOME="$SDK_ROOT"
OBF="$NIXIANG/04_scripts/_common/obfuscate_menu_dex.sh"
[ -f "$OBF" ] || die "缺混淆脚本: $OBF"
DRC=0
bash "$OBF" "$(winpath "$STAGE_ROOT/classes.jar")" "$(winpath "$STAGE_ROOT/out/classes.dex")" \
  > "$STAGE_ROOT/r8.log" 2>&1 || DRC=$?
if [ "$DRC" -ne 0 ]; then
  echo "--- R8 失败（尾部 40 行）---" >&2
  tail -40 "$STAGE_ROOT/r8.log" >&2
  die "R8 混淆失败 rc=$DRC"
fi
[ -f "$STAGE_ROOT/out/classes.dex" ] || die "R8 未产出 classes.dex"

mkdir -p "$SURGICAL_DIR"
cp -f "$STAGE_ROOT/out/classes.dex" "$SURGICAL_DIR/$DEX_NAME"
echo "[build_dex] 菜单 dex → $SURGICAL_DIR/$DEX_NAME ($(md5f "$SURGICAL_DIR/$DEX_NAME"))"

[ -n "$PY" ] || die "无 python3/python"
echo "[build_dex] TapTap 改包法：补丁 classes3.dex（TapSignKit.getSign）"
"$PY" "$HERE/gjc2_patch_tapsdk_dex.py" \
  --apk "$BASE_APK" --out "$SURGICAL_DIR/classes3.dex" --work "$BUILD_ROOT/tapdex"
echo "[build_dex] 签名杀手 dex：classes5.dex（KillerApplication193）"
"$PY" "$NIXIANG/04_scripts/爆裂防线/blfx_build_killer_dex.py" \
  --apk "$BASE_APK" --pkg "$PKG" \
  --template "$NIXIANG/04_scripts/爆裂防线/assets/blfx_killer_smali" \
  --out "$SURGICAL_DIR/classes5.dex"

# 字节自检
"$PY" - "$SURGICAL_DIR/$DEX_NAME" "$SURGICAL_DIR/classes3.dex" "$SURGICAL_DIR/classes5.dex" <<'PY'
import sys, hashlib
menu, patched, killer = sys.argv[1:4]
b = open(menu,'rb').read()
need = [b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService',
        b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/sign/StarryAppComponentFactory',
        b'com/starry/magic/sign/TapLoginForceWeb']
miss = [n.decode() for n in need if n not in b]
print('[menu] size=%d md5=%s' % (len(b), hashlib.md5(b).hexdigest()))
if miss: raise SystemExit('missing menu classes: '+', '.join(miss))
c = open(patched,'rb').read()
if b'b298339c438d6645a4b649b984360c26' not in c:
    raise SystemExit('classes3.dex: TapSignKit patch missing official MD5')
print('[tap]  size=%d md5=%s official_MD5=OK' % (len(c), hashlib.md5(c).hexdigest()))
k = open(killer,'rb').read()
if b'Lbin/mt/signature/KillerApplication193;' not in k:
    raise SystemExit('classes5.dex: KillerApplication193 class missing')
for n in [b'@@CERT_B64', b'@@PKG']:
    if n in k: raise SystemExit('classes5.dex: unbaked placeholder: %r' % n)
if b'com.xq.archeroii.ua' not in k:
    raise SystemExit('classes5.dex: package not baked')
print('[killer] size=%d md5=%s pkg_baked=OK' % (len(k), hashlib.md5(k).hexdigest()))
PY

{
  echo "game      : $GAME ($TAG)"
  echo "menu_dex  : $DEX_NAME"
  echo "built_at  : $(date '+%Y-%m-%d %H:%M:%S')"
  echo "javac     : $JAVAC_BIN"
  echo "androidjar: $AJAR"
  echo "menu_md5  : $(md5f "$SURGICAL_DIR/$DEX_NAME")"
  echo "tap_md5   : $(md5f "$SURGICAL_DIR/classes3.dex")"
  echo "killer_md5: $(md5f "$SURGICAL_DIR/classes5.dex")"
} > "$LOG"
echo "[build_dex] done"
