#!/usr/bin/env bash
# 蓝本：04_scripts/弓箭传说2/surgical_gjc2_1.1.9.sh；本文件只做平台适配与
# 2026-10-28 TapTap 改包法接线，原脚本的官包本体零改动/逐条目审计不减少。
# 弓箭传说2 1.2.0（com.xq.archeroii.ua / TapTap）星光外科组装：
#   · Manifest 保留 HabbyApplication；factory → StarryAppComponentFactory
#     + StarryInitProvider（首个 provider 之前）+ MenuService + 3 权限
#   · classes3.dex：TapSignKit.getSign → 官方 MD5 b298339c…
#   · 新增 classes4.dex（星光菜单）/ classes5.dex（KillerApplication193）
#   · 新增 lib/arm64-v8a/libstarry_magic.so + libc++_shared.so
#   · classes.dex / classes2.dex / resources.arsc / assets/** / 官方 so 字节不变
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/gjc2_win_common.sh"

ORIG_APK="$BASE_APK"
ORIG_MD5="$BASE_MD5"
OUT="$OUT_DIR"
UNSIGNED="$OUT/${GAME}_${VERSION}_surgical-unsigned.apk"
MF_CACHE="$SURGICAL_DIR/AndroidManifest.xml"
NEW_DEX="$SURGICAL_DIR/classes4.dex"
PATCHED_CLASSES="$SURGICAL_DIR/classes3.dex"
KILLER_DEX="$SURGICAL_DIR/classes5.dex"
SO_PREBUILT="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
AUTHORITY="${PKG}.starryinit"

[ -f "$ORIG_APK" ] || { echo "ERROR: missing $ORIG_APK" >&2; exit 1; }
[ -f "$NEW_DEX" ] || { echo "ERROR: missing ${NEW_DEX}（先跑 gjc2_build_dex_win.sh）" >&2; exit 1; }
[ -f "$PATCHED_CLASSES" ] || { echo "ERROR: missing ${PATCHED_CLASSES}（先跑 gjc2_build_dex_win.sh）" >&2; exit 1; }
[ -f "$KILLER_DEX" ] || { echo "ERROR: missing ${KILLER_DEX}（先跑 gjc2_build_dex_win.sh）" >&2; exit 1; }
[ -f "$SO_PREBUILT" ] || { echo "ERROR: missing ${SO_PREBUILT}（先跑 gjc2_build_so_win.sh）" >&2; exit 1; }
[ -n "$NDK_DIR" ] && [ -d "$NDK_DIR" ] || { echo "ERROR: 找不到 NDK" >&2; exit 1; }
CXX_SHARED="$NDK_DIR/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
[ -f "$CXX_SHARED" ] || { echo "ERROR: missing libc++_shared.so at $CXX_SHARED" >&2; exit 1; }
[ -n "$PY" ] || { echo "ERROR: 无 python" >&2; exit 1; }
[ -f "$APKTOOL_JAR" ] || { echo "ERROR: missing $APKTOOL_JAR" >&2; exit 1; }
[ -f "$JAVA_BIN" ] || { echo "ERROR: missing java $JAVA_BIN" >&2; exit 1; }

echo "[check] so        = $SO_PREBUILT ($(md5f "$SO_PREBUILT"))"
echo "[check] menu dex  = $NEW_DEX ($(md5f "$NEW_DEX"))"
echo "[check] tap dex   = $PATCHED_CLASSES ($(md5f "$PATCHED_CLASSES"))"
echo "[check] killer dex= $KILLER_DEX ($(md5f "$KILLER_DEX"))"
ACTUAL_MD5="$(md5f "$ORIG_APK")"
[ "$ACTUAL_MD5" = "$ORIG_MD5" ] || { echo "ERROR: 底包指纹不符 ${ACTUAL_MD5}（期望 ${ORIG_MD5}）" >&2; exit 1; }
echo "[check] 底包      = $ORIG_APK ($ACTUAL_MD5)"

for s in "com/starry/magic/StarryInitProvider" "com/starry/magic/menu/MenuService" \
         "com/starry/magic/sign/StarryAppComponentFactory" "com/starry/magic/sign/TapLoginForceWeb"; do
  LC_ALL=C grep -aqF "$s" "$NEW_DEX" || { echo "ERROR: $NEW_DEX 缺 $s" >&2; exit 1; }
done
LC_ALL=C grep -aqF "b298339c438d6645a4b649b984360c26" "$PATCHED_CLASSES" \
  || { echo "ERROR: classes3.dex 缺官方证书 MD5（TapSignKit 未补丁）" >&2; exit 1; }
LC_ALL=C grep -aqF "bin/mt/signature/KillerApplication193" "$KILLER_DEX" \
  || { echo "ERROR: classes5.dex 缺 KillerApplication193" >&2; exit 1; }
echo "[check] dex 关键类/常量齐备"

WORK="$BUILD_ROOT/surgical_work"
rm -rf "$WORK"
mkdir -p "$WORK" "$OUT" "$SURGICAL_DIR"

echo "[1/4] binary AndroidManifest（保留 HabbyApplication；factory + provider/service/权限）"
if [ -f "$MF_CACHE" ]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  APKTOOL=( "$JAVA_BIN" -jar "$(winpath "$APKTOOL_JAR")" )
  echo "  apktool d -f -s --no-assets"
  ${APKTOOL[@]+"${APKTOOL[@]}"} d -f -s --no-assets -o "$(winpath "$WORK/orig_dec")" "$(winpath "$ORIG_APK")" >/dev/null
  "$PY" - "$(winpath "$WORK/orig_dec/AndroidManifest.xml")" "$PKG" "$AUTHORITY" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1]); pkg = sys.argv[2]; authority = sys.argv[3]
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + '\n'.join(perms) + '\n' + t[i:]

old_factory = 'android:appComponentFactory="androidx.core.app.CoreComponentFactory"'
new_factory = 'android:appComponentFactory="com.starry.magic.sign.StarryAppComponentFactory"'
if new_factory not in t:
    if old_factory not in t:
        raise SystemExit("expected CoreComponentFactory not found")
    t = t.replace(old_factory, new_factory, 1)

if 'android:name="com.habby.sdkhubv2.HabbyApplication"' not in t:
    raise SystemExit("HabbyApplication missing or replaced")

if "com.starry.magic.StarryInitProvider" not in t:
    prov = '''        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % authority
    i = t.find("<provider")
    if i >= 0:
        ls = t.rfind("\n", 0, i) + 1
        indent = t[ls:i]
        prov = "\n".join((indent + ln.strip()) if ln.strip() else ln for ln in prov.splitlines()) + "\n"
        t = t[:ls] + prov + t[ls:]
    else:
        t = t.replace("</application>", prov + "\n    </application>", 1)

if "com.starry.magic.menu.MenuService" not in t:
    svc = '''        <service
            android:name="com.starry.magic.menu.MenuService"
            android:enabled="true"
            android:exported="false"
            android:foregroundServiceType="specialUse"
            android:stopWithTask="false">
            <property
                android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"
                android:value="MOD menu overlay" />
        </service>
'''
    t = t.replace("</application>", svc + "\n    </application>", 1)

p.write_text(t, encoding="utf-8")
print("  text Manifest patched (HabbyApplication preserved)")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  ${APKTOOL[@]+"${APKTOOL[@]}"} b -f "$(winpath "$WORK/orig_dec")" -o "$(winpath "$WORK/mf_only.apk")" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached → $MF_CACHE"
fi
echo "  manifest size = $(filesize "$WORK/AndroidManifest.xml") B"

echo "[2/4] binary Manifest 回读校验（provider/service/权限/factory + 官方节点不变）"
AAPT2_BIN=""
if [ -n "$BUILD_TOOLS" ]; then
  if [ -f "$BUILD_TOOLS/aapt2.exe" ]; then AAPT2_BIN="$BUILD_TOOLS/aapt2.exe"; elif [ -f "$BUILD_TOOLS/aapt2" ]; then AAPT2_BIN="$BUILD_TOOLS/aapt2"; fi
fi
[ -n "$AAPT2_BIN" ] || { echo "ERROR: 无 aapt2，无法做 manifest 回读校验" >&2; exit 1; }
"$AAPT2_BIN" dump xmltree --file AndroidManifest.xml "$(winpath "$ORIG_APK")" > "$WORK/tree_orig.txt"
"$PY" - "$(winpath "$WORK/AndroidManifest.xml")" "$(winpath "$WORK/mf_check.apk")" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[2], "w")
i = zipfile.ZipInfo("AndroidManifest.xml"); i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], "rb").read()); z.close()
PY
"$AAPT2_BIN" dump xmltree --file AndroidManifest.xml "$(winpath "$WORK/mf_check.apk")" > "$WORK/tree_new.txt" 2>/dev/null \
  || { echo "ERROR: aapt2 无法解析新 manifest" >&2; exit 1; }
for t in "com.starry.magic.StarryInitProvider" "com.starry.magic.menu.MenuService" \
         "android.permission.FOREGROUND_SERVICE_SPECIAL_USE" \
         "com.starry.magic.sign.StarryAppComponentFactory" \
         "com.habby.sdkhubv2.HabbyApplication" "com.xq.archeroii.ua.TapTapKitInitProvider"; do
  grep -qF "$t" "$WORK/tree_new.txt" || { echo "ERROR: 新 manifest 缺 $t" >&2; exit 1; }
done
if grep -qF "SignSpoof" "$WORK/tree_new.txt"; then echo "ERROR: 新 manifest 仍含已删除的 SignSpoof" >&2; exit 1; fi
sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_orig.txt" > "$WORK/o.norm"
sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_new.txt" > "$WORK/n.norm"
"$PY" - "$(winpath "$WORK/o.norm")" "$(winpath "$WORK/n.norm")" <<'PY'
import sys
from collections import Counter
from pathlib import Path
def canon(path):
    stack, out = [], []
    for ln in Path(path).read_text(encoding='utf-8').splitlines():
        if not ln.strip(): continue
        ind = len(ln) - len(ln.lstrip(' '))
        core = ln.strip()
        if core.startswith('N:'): continue
        if core.startswith('E:'):
            lv = (ind + 2) // 4
            stack = stack[:lv - 1]
            stack.append(core[2:].strip().split(' ')[0])
            out.append('/'.join(stack))
        elif core.startswith('A:') and stack:
            out.append('/'.join(stack[:ind // 4]) + '|' + core)
    return Counter(out)
o, n = canon(sys.argv[1]), canon(sys.argv[2])
dropped = o - n; added = sum((n - o).values())
unexpected = {k: v for k, v in dropped.items()
              if not ('appComponentFactory' in k and 'androidx.core.app.CoreComponentFactory' in k)}
if unexpected:
    for k, v in list(unexpected.items())[:10]:
        print(f'  LOST x{v}: {k}', file=sys.stderr)
    raise SystemExit('manifest 重建丢失官方节点（%d 项）' % sum(unexpected.values()))
if not (15 <= added <= 40):
    raise SystemExit('manifest 新增节点数异常（%d 项）' % added)
print('  manifest ok (新增 %d 项 / 丢弃 %d 项=旧 factory)' % (added, sum(dropped.values())))
PY

echo "[3/4] surgical zip merge（原 dex/arsc/assets/lib 字节不变）"
"$PY" - "$(winpath "$ORIG_APK")" "$(winpath "$WORK")" "$(winpath "$UNSIGNED")" \
  "$(winpath "$SO_PREBUILT")" "$(winpath "$CXX_SHARED")" \
  "$(winpath "$PATCHED_CLASSES")" "$(winpath "$NEW_DEX")" "$(winpath "$KILLER_DEX")" <<'PY'
import sys, zipfile
from pathlib import Path
src = Path(sys.argv[1]); work = Path(sys.argv[2]); dst = Path(sys.argv[3])
so = Path(sys.argv[4]).read_bytes(); cxx = Path(sys.argv[5]).read_bytes()
tap = Path(sys.argv[6]).read_bytes(); menu = Path(sys.argv[7]).read_bytes(); killer = Path(sys.argv[8]).read_bytes()
manifest = (work / 'AndroidManifest.xml').read_bytes()
replace = {'AndroidManifest.xml': manifest, 'classes3.dex': tap}
extras = {
    'classes4.dex': menu,
    'classes5.dex': killer,
    'lib/arm64-v8a/libstarry_magic.so': so,
    'lib/arm64-v8a/libc++_shared.so': cxx,
}
with zipfile.ZipFile(src, 'r') as zin, zipfile.ZipFile(dst, 'w') as zout:
    for item in zin.infolist():
        name = item.filename
        if name == 'META-INF/MANIFEST.MF' or (name.startswith('META-INF/') and name.endswith(('.SF', '.RSA', '.DSA', '.EC'))):
            continue
        if name in extras:
            continue
        data = replace.get(name)
        if data is None:
            data = zin.read(item)
        info = zipfile.ZipInfo(name, item.date_time)
        info.compress_type = zipfile.ZIP_STORED if name == 'resources.arsc' else item.compress_type
        info.external_attr = item.external_attr
        info.create_system = 3
        zout.writestr(info, data)
    for name in ['classes4.dex', 'classes5.dex', 'lib/arm64-v8a/libstarry_magic.so', 'lib/arm64-v8a/libc++_shared.so']:
        data = extras[name]
        info = zipfile.ZipInfo(name)
        info.compress_type = zipfile.ZIP_STORED if name.startswith('lib/') and name.endswith('.so') else zipfile.ZIP_DEFLATED
        info.create_system = 3
        zout.writestr(info, data)
print('  zip entries written')
PY

echo "[4/4] 官方本体零改动审计（逐条目）"
"$PY" - "$(winpath "$ORIG_APK")" "$(winpath "$UNSIGNED")" "$(winpath "$SO_PREBUILT")" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
src, dst, so_path = sys.argv[1:4]
changed = {'AndroidManifest.xml', 'classes3.dex'}
added = {'classes4.dex', 'classes5.dex', 'lib/arm64-v8a/libstarry_magic.so', 'lib/arm64-v8a/libc++_shared.so'}
guards = ['classes.dex', 'classes2.dex', 'resources.arsc',
          'lib/arm64-v8a/libil2cpp.so', 'lib/arm64-v8a/libunity.so',
          'lib/arm64-v8a/libtapsdkcore.so', 'lib/arm64-v8a/libthemis.so',
          'assets/bin/Data/Managed/Metadata/global-metadata.dat']
with zipfile.ZipFile(src) as a, zipfile.ZipFile(dst) as b:
    an, bn = set(a.namelist()), set(b.namelist())
    for n in guards:
        if n not in an: raise SystemExit('guard missing in base: '+n)
        if n not in bn: raise SystemExit('guard missing in output: '+n)
        if hashlib.sha256(a.read(n)).digest() != hashlib.sha256(b.read(n)).digest():
            raise SystemExit('protected entry changed: '+n)
        print('  GUARD %s sha256=%s ok' % (n, hashlib.sha256(b.read(n)).hexdigest()[:16]))
    for n in a.namelist():
        if n in changed or n in added: continue
        if n.startswith('META-INF/') and (n == 'META-INF/MANIFEST.MF' or n.endswith(('.SF', '.RSA', '.DSA', '.EC'))):
            continue
        if n not in bn: raise SystemExit('lost entry: '+n)
        if hashlib.sha256(a.read(n)).digest() != hashlib.sha256(b.read(n)).digest():
            raise SystemExit('unexpected modified entry: '+n)
    extra = sorted(set(b.namelist()) - an - added)
    if extra: raise SystemExit('unexpected added entries: %r' % extra)
    print('  unchanged entries ok; added: %s' % sorted(added))
    if hashlib.sha256(Path(so_path).read_bytes()).digest() != hashlib.sha256(b.read('lib/arm64-v8a/libstarry_magic.so')).digest():
        raise SystemExit('packaged libstarry_magic.so != build output')
print('  starry so == build output ok')
PY

echo "[surgical] done → $UNSIGNED"
echo "[surgical] md5=$(md5f "$UNSIGNED") size=$(filesize "$UNSIGNED")"
