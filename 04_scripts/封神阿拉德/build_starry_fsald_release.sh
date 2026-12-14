#!/usr/bin/env bash
# ============================================================================
#  build_starry_fsald_release.sh — 封神阿拉德 星光正式候选包（外科 zip 组装）
#
#  归属：框架/出包线（packager）。离线构建 + 静态自检；不装机、不 adb。
#  产物：08_output/封神阿拉德/fsald_starry_v1_20261214.apk（新名字，禁覆盖）
#
#  包内改动（白名单，其余条目逐字节不变）：
#    · 替换 assets/bin/Data/Managed/Assembly-CSharp.dll  ← FUNC_DLL（功能 DLL）
#    · 新增 lib/armeabi-v7a/libstarry_magic.so            ← SO（本游戏 v7a 配置 so）
#    · 新增 lib/armeabi-v7a/libc++_shared.so              ← NDK sysroot 配套
#    · 新增 classes<N>.dex（N = next_free_dex.py 最小空闲下标；只含 com/starry[+dev/mars]）
#    · AndroidManifest.xml 注入 StarryInitProvider（authority 唯一、exported=false）
#      [+ MenuService 声明] [+ SYSTEM_ALERT_WINDOW（FSALD_ALERT_WINDOW=1，默认 1）]
#    · META-INF/* 由 apksigner 重写（v1 签名文件替换）
#
#  铁律：
#    · 原包只读；08_output 已有文件一律不覆盖
#    · 构建输出只在工作区纯 ASCII 路径（13_scratch/fsald_release）
#    · 不写 app/src/main/jniLibs/**，不改 Main.cpp/MainModern.cpp/GameConfig.h/公共 Android.mk
#    · 参数全部可由环境变量覆盖；关键输入做 sha256 断言（*SHA=auto 显式放开）
#
#  用法：
#    bash 04_scripts/封神阿拉德/build_starry_fsald_release.sh
#    FSALD_FUNC_DLL=/p/Assembly-CSharp.dll FSALD_FUNC_DLL_SHA=<sha> \
#      bash 04_scripts/封神阿拉德/build_starry_fsald_release.sh
# ============================================================================
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"

# ---- 可覆盖参数 ------------------------------------------------------------
BASE_APK="${FSALD_BASE_APK:-$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk}"
EXPECT_BASE_SHA="${FSALD_BASE_SHA:-5ee8dba11f39e8ebeea773e012fa5f291290c1a88048fc6c4fb88871c9b811e1}"
FUNC_DLL="${FSALD_FUNC_DLL:-$ROOT/13_scratch/fsald_analysis/probe/Assembly-CSharp.integ.dll}"
EXPECT_FUNC_SHA="${FSALD_FUNC_DLL_SHA:-12a90c1791bc4021a4432592f6babd8fc6a1c7fe55b1485745a85037b8d11359}"
SO="${FSALD_SO:-$ROOT/13_scratch/fsald_framework/libs/armeabi-v7a/libstarry_magic.so}"
EXPECT_SO_SHA="${FSALD_SO_SHA:-4615b951ceb44a8734f1a71a95da5c35f49bc348bdd20e26cb071fdba70f7fba}"
NDK="${ANDROID_NDK_HOME:-$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c}"
CXX_SH="${FSALD_CXX_SH:-$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/arm-linux-androideabi/libc++_shared.so}"
MENU_APK="${FSALD_MENU_APK:-$ROOT/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk}"
OUT="${FSALD_OUT:-$ROOT/08_output/封神阿拉德/fsald_starry_v1_20261214.apk}"
WORK="${FSALD_WORK:-$ROOT/13_scratch/fsald_release}"
KS="${FSALD_KS:-$ROOT/01_tools/starry_release.jks}"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
ALERT_WINDOW="${FSALD_ALERT_WINDOW:-1}"
APKTOOL="${APKTOOL_BIN:-}"
[ -n "$APKTOOL" ] || APKTOOL="$ROOT/01_tools/apktool/apktool"
[ -x "$APKTOOL" ] || APKTOOL="$(command -v apktool || true)"
SMALI_BIN="$ROOT/01_tools/smali/smali"
BAKSMALI_BIN="$ROOT/01_tools/smali/baksmali"

PKG="com.achao.ald.dev"
PROVIDER="com.starry.magic.StarryInitProvider"
AUTHORITY="com.starry.magic.init.$PKG"
EXPECT_CERT="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"
DLL_ENTRY="assets/bin/Data/Managed/Assembly-CSharp.dll"

die() { echo "FAIL: $*" >&2; exit 1; }
sha_of() { sha256sum "$1" 2>/dev/null | awk '{print $1}'; }
check_sha() { # <file> <expect|auto> <label>
  local got; got="$(sha_of "$1")"
  if [ "$2" = "auto" ]; then
    echo "  WARN $3 sha 未钉（*SHA=auto）: $got"; return 0
  fi
  [ "$got" = "$2" ] || die "$3 sha 不符：got=$got expect=$2 ($1)"
  echo "  OK   $3 sha=$got"
}

echo "================ build_starry_fsald_release ================"
echo "BASE_APK : $BASE_APK"
echo "FUNC_DLL : $FUNC_DLL"
echo "SO       : $SO"
echo "CXX      : $CXX_SH"
echo "MENU_APK : $MENU_APK"
echo "OUT      : $OUT"

echo "[1/8] 输入存在性 + sha256 断言"
for f in "$BASE_APK" "$FUNC_DLL" "$SO" "$CXX_SH" "$MENU_APK" "$KS" "$SMALI_BIN" "$BAKSMALI_BIN"; do
  [ -f "$f" ] || die "缺文件: $f"
done
[ -n "$APKTOOL" ] && [ -x "$APKTOOL" ] || die "缺 apktool（01_tools/apktool/apktool 或 PATH）"
[ -n "@{NIXIANG_ZIPALIGN:-}" ] && [ -f "$NIXIANG_ZIPALIGN" ] || die "缺 zipalign（env.sh 未解析到 build-tools）"
[ -n "@{NIXIANG_APKSIGNER:-}" ] && [ -f "$NIXIANG_APKSIGNER" ] || die "缺 apksigner"
check_sha "$BASE_APK" "$EXPECT_BASE_SHA" "原包"
check_sha "$FUNC_DLL" "$EXPECT_FUNC_SHA" "功能 DLL"
check_sha "$SO"       "$EXPECT_SO_SHA"   "配置 so"
[ ! -f "$OUT" ] || die "输出已存在，拒绝覆盖: $OUT"

python3 - "$BASE_APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); names = z.namelist()
assert 'classes.dex' in names, 'base 无 classes.dex'
hit = [n for n in names if 'starry' in n.lower()]
assert not hit, 'base 已含星光谱系条目: %r' % hit
for req in ('assets/bin/Data/Managed/Assembly-CSharp.dll', 'AndroidManifest.xml', 'resources.arsc'):
    assert req in names, 'base 缺条目 ' + req
print('  base 结构 OK: entries=%d dex=%r' % (len(names), [n for n in names if n.endswith('.dex')]))
PY

echo "[2/8] 探测最小空闲 dex 下标（禁硬编码）"
N="$(python3 "$ROOT/04_scripts/_common/next_free_dex.py" "$BASE_APK")" || die "next_free_dex.py 失败"
case "$N" in ''|*[!0-9]*) die "next_free_dex 返回非法值: $N" ;; esac
[ "$N" -ge 2 ] || die "空闲 dex 下标异常: $N"
MENU_DEX_NAME="classes$N.dex"
if python3 -c 'import sys,zipfile;sys.exit(0 if sys.argv[2] in zipfile.ZipFile(sys.argv[1]).namelist() else 1)' "$BASE_APK" "$MENU_DEX_NAME"; then
  die "base 已含 $MENU_DEX_NAME"
fi
echo "  目标菜单 dex = $MENU_DEX_NAME"

echo "[3/8] 从菜单 APK 抽 com/starry（+ dev/mars 依赖）→ smali assemble"
rm -rf "$WORK"; mkdir -p "$WORK/menu_smali/com"
MENU_DEXS="$(python3 - "$MENU_APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
print(' '.join(sorted(n for n in z.namelist() if n.startswith('classes') and n.endswith('.dex'))))
PY
)"
[ -n "$MENU_DEXS" ] || die "菜单 APK 无 dex"
i=0
for d in $MENU_DEXS; do
  i=$((i + 1))
  unzip -p "$MENU_APK" "$d" > "$WORK/src_$i.dex"
  "$BAKSMALI_BIN" d -o "$WORK/sd_$i" "$WORK/src_$i.dex" >/dev/null
  if [ -d "$WORK/sd_$i/com/starry" ]; then
    cp -r "$WORK/sd_$i/com/starry" "$WORK/menu_smali/com/"
  fi
  if [ -d "$WORK/sd_$i/dev" ]; then
    cp -r "$WORK/sd_$i/dev" "$WORK/menu_smali/"
  fi
done
[ -f "$WORK/menu_smali/com/starry/magic/StarryInitProvider.smali" ] || die "菜单 dex 缺 StarryInitProvider"
CLASS_COUNT="$(find "$WORK/menu_smali" -name '*.smali' | wc -l | tr -d ' ')"
[ "$CLASS_COUNT" -ge 100 ] || die "抽出的类太少($CLASS_COUNT)，菜单 APK 可能不是 release 全量"
echo "  抽出 smali 类数 = $CLASS_COUNT"
"$SMALI_BIN" assemble -o "$WORK/$MENU_DEX_NAME" "$WORK/menu_smali" >/dev/null
ls -l "$WORK/$MENU_DEX_NAME" | awk '{print "  menu dex size =", $5}'

echo "[3b] 菜单 dex 类存在性 + 非平台依赖审计"
python3 - "$WORK/$MENU_DEX_NAME" <<'PY'
import sys, re
b = open(sys.argv[1], 'rb').read()
for k in (b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService',
          b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/StarryApp'):
    assert k in b, 'dex 缺类: %r' % k
types = {t.decode() for t in re.findall(rb'L([A-Za-z0-9_$/%s]+);' % b'', b)}
own = {t for t in types if t.startswith(('com/starry/', 'dev/mars/'))}
plat = ('java/', 'android/', 'org/json/', 'dalvik/', 'javax/', 'org/xml/', 'org/w3c/', 'org/apache/', 'org/w3c/')
outside = sorted(t for t in types if not t.startswith(('com/starry/', 'dev/mars/')) and not t.startswith(plat))
print('  dex 类存在性 OK；内部类=%d；平台外引用=%d' % (len(own), len(outside)))
if outside:
    print('  WARN 平台外引用: %r' % outside[:20])
PY

echo "[4/8] Manifest 注入（provider + service[ + SYSTEM_ALERT_WINDOW]）"
MFD="$WORK/mf_dec"
"$APKTOOL" d -f -s -o "$MFD" "$BASE_APK" >/dev/null 2>&1 || die "apktool d 失败"
python3 - "$MFD/AndroidManifest.xml" "$PKG" "$PROVIDER" "$AUTHORITY" "$ALERT_WINDOW" <<'PY'
import sys, re
path, pkg, provider, authority, alert = sys.argv[1:]
t = open(path, encoding='utf-8').read()
assert 'StarryInitProvider' not in t, 'Manifest 已含 StarryInitProvider'
assert authority not in t, 'authority 冲突: ' + authority
if '<provider' in t:
    print('  WARN 宿主已有 provider（顺序铁律：本 provider 需排在其前）')
    for m in re.finditer(r'<provider[^>]*android:authorities="([^"]+)"', t):
        assert m.group(1) != authority, 'authority 与既有 provider 冲突: ' + authority
if alert == '1' and 'SYSTEM_ALERT_WINDOW' not in t:
    t = t.replace('<uses-permission',
                  '    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>' + chr(10) + '    <uses-permission', 1)
    print('  已加 SYSTEM_ALERT_WINDOW')
svc = ('        <service android:name="com.starry.magic.menu.MenuService" android:enabled="true"'
       ' android:exported="false" android:stopWithTask="false"/>' + chr(10))
prov = ('        <provider android:name="%s" android:authorities="%s" android:exported="false"'
        ' android:grantUriPermissions="false"/>' % (provider, authority) + chr(10))
assert '</application>' in t, 'Manifest 无 </application>'
t = t.replace('</application>', svc + prov + '    </application>', 1)
open(path, 'w', encoding='utf-8').write(t)
print('  manifest patched: provider+service%s' % ('+ALERT_WINDOW' if alert == '1' else ''))
PY
rm -rf "$MFD"/smali* 2>/dev/null || true
"$APKTOOL" b -f "$MFD" -o "$WORK/mf_only.apk" >/dev/null 2>&1 || die "apktool b 失败"
unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.bin"
[ -s "$WORK/AndroidManifest.bin" ] || die "未取出二进制 Manifest"
python3 - "$WORK/AndroidManifest.bin" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
assert b[:4] == bytes((3, 0, 8, 0)), 'Manifest 不是真 AXML: %r' % b[:4]
print('  AXML 头 OK（03 00 08 00），len=%d' % len(b))
PY

echo "[5/8] zip 外科合并（其余条目元数据 + 内容逐字节保持）"
python3 - "$BASE_APK" "$OUT.unsigned" "$FUNC_DLL" "$SO" "$CXX_SH" \
         "$WORK/$MENU_DEX_NAME" "$MENU_DEX_NAME" "$WORK/AndroidManifest.bin" "$DLL_ENTRY" <<'PY'
import sys, zipfile
base, dst, dll, so, cxx, dex, dexname, mfbin, dll_entry = sys.argv[1:]
dll_b = open(dll, 'rb').read(); so_b = open(so, 'rb').read()
cxx_b = open(cxx, 'rb').read(); dex_b = open(dex, 'rb').read()
mf_b  = open(mfbin, 'rb').read(); DT = (2026, 12, 14, 0, 0, 0)
zin = zipfile.ZipFile(base, 'r'); zout = zipfile.ZipFile(dst, 'w')
existing = set(zin.namelist())
new = ((dexname, dex_b), ('lib/armeabi-v7a/libstarry_magic.so', so_b),
       ('lib/armeabi-v7a/libc++_shared.so', cxx_b))
for name, _ in new:
    assert name not in existing, '条目已存在: ' + name
kept = 0
for info in zin.infolist():
    name = info.filename
    if name.startswith('META-INF/'):
        continue                      # v1 签名文件由 apksigner 重写
    if name == dll_entry:
        data = dll_b
    elif name == 'AndroidManifest.xml':
        data = mf_b
    else:
        data = zin.read(name)
    zi = zipfile.ZipInfo(name, info.date_time)
    zi.compress_type = info.compress_type
    zi.external_attr = info.external_attr
    zi.internal_attr = info.internal_attr
    zi.create_system = info.create_system
    zout.writestr(zi, data)
    kept += 1
for name, data in new:
    zi = zipfile.ZipInfo(name, DT)
    zi.compress_type = zipfile.ZIP_DEFLATED
    zi.external_attr = 0o644 << 16
    zi.create_system = 3
    zout.writestr(zi, data)
zout.close(); zin.close()
print('  merged: kept=%d added=%d dropped META-INF' % (kept, len(new)))
PY

echo "[6/8] zipalign -p 4 + apksigner sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$OUT.unsigned" "$OUT.aligned" >/dev/null
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --out "$OUT" "$OUT.aligned" >/dev/null
rm -f "$OUT.unsigned" "$OUT.aligned"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null || die "apksigner verify 失败"
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | tr -d ':' | tr 'A-Z' 'a-z')"
[ "$CERT" = "$EXPECT_CERT" ] || die "证书不符: $CERT"
echo "  signer = $CERT"

echo "[7/8] badging / 包身份"
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null)"
printf '%s\n' "$BADGING" | grep -q "package: name='$PKG'" || die "包名不符"
printf '%s\n' "$BADGING" | grep -q "versionCode='1'" || die "versionCode 不符"
printf '%s\n' "$BADGING" | grep -q "versionName='1.0'" || die "versionName 不符"
printf '%s\n' "$BADGING" | grep -q "native-code: 'armeabi-v7a'" || die "ABI 不符"
if printf '%s\n' "$BADGING" | grep -qi 'application-debuggable'; then die "包被标 debuggable"; fi
echo "  badging OK: $PKG 1.0(vc1) armeabi-v7a"

echo "[8/8] 成品自检（条目白名单 / 嵌入指纹 / dex / provider）"
python3 - "$BASE_APK" "$OUT" "$FUNC_DLL" "$SO" "$CXX_SH" "$MENU_DEX_NAME" "$WORK" <<'PY'
import hashlib, json, sys, zipfile
base, out, dll, so, cxx, dexname, work = sys.argv[1:]
def shab(b): return hashlib.sha256(b).hexdigest()
def sha(e):
    h = hashlib.sha256()
    while True:
        d = e.read(1 << 22)
        if not d: break
        h.update(d)
    return h.hexdigest()
za = zipfile.ZipFile(base); zb = zipfile.ZipFile(out)
na = {i.filename for i in za.infolist()}; nb = {i.filename for i in zb.infolist()}
added = sorted(nb - na); removed = sorted(na - nb)
changed = [n for n in sorted(na & nb) if sha(za.open(n)) != sha(zb.open(n))]
ok_add = {dexname, 'lib/armeabi-v7a/libstarry_magic.so', 'lib/armeabi-v7a/libc++_shared.so',
          'META-INF/STARRY.RSA', 'META-INF/STARRY.SF', 'META-INF/STARRY.MF'}
ok_rm  = {'META-INF/NETEASE.RSA', 'META-INF/NETEASE.SF'}
ok_ch  = {'assets/bin/Data/Managed/Assembly-CSharp.dll', 'AndroidManifest.xml', 'META-INF/MANIFEST.MF'}
bad = ([n for n in added if n not in ok_add] + [n for n in removed if n not in ok_rm]
       + [n for n in changed if n not in ok_ch])
print('  added  =', added)
print('  removed=', removed)
print('  changed=', changed)
assert not bad, 'BAD_ENTRIES %r' % bad
assert shab(zb.read('assets/bin/Data/Managed/Assembly-CSharp.dll')) == shab(open(dll, 'rb').read()), 'DLL 嵌入不符'
assert shab(zb.read('lib/armeabi-v7a/libstarry_magic.so')) == shab(open(so, 'rb').read()), 'so 嵌入不符'
assert shab(zb.read('lib/armeabi-v7a/libc++_shared.so')) == shab(open(cxx, 'rb').read()), 'libc++ 嵌入不符'
d = zb.read(dexname)
for k in (b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService',
          b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/StarryApp'):
    assert k in d, '菜单 dex 缺 %r' % k
assert sha(za.open('classes.dex')) == sha(zb.open('classes.dex')), '宿主 classes.dex 被改'
assert shab(za.read('resources.arsc')) == shab(zb.read('resources.arsc')), 'resources.arsc 被改'
man = {'base_apk': base, 'output_apk': out,
       'base_sha256': hashlib.sha256(open(base, 'rb').read()).hexdigest(),
       'output_sha256': hashlib.sha256(open(out, 'rb').read()).hexdigest(),
       'func_dll': dll, 'func_dll_sha256': hashlib.sha256(open(dll, 'rb').read()).hexdigest(),
       'so_sha256': hashlib.sha256(open(so, 'rb').read()).hexdigest(),
       'libcxx_sha256': hashlib.sha256(open(cxx, 'rb').read()).hexdigest(),
       'menu_dex': dexname, 'menu_dex_sha256': shab(d),
       'added': added, 'removed': removed, 'sha256_changed': changed,
       'host_classes_dex_unchanged': True, 'resources_arsc_unchanged': True,
       'entries_total': len(nb), 'provider': 'com.starry.magic.StarryInitProvider',
       'authority': 'com.starry.magic.init.com.achao.ald.dev'}
json.dump(man, open(work + '/build_manifest.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
print('  白名单/嵌入指纹/宿主 dex OK；manifest -> %s/build_manifest.json' % work)
PY

XT="$("$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null)"
printf '%s\n' "$XT" | grep -q "$PROVIDER" || die "成品 Manifest 缺 provider"
printf '%s\n' "$XT" | grep -q "$AUTHORITY" || die "成品 Manifest 缺 authority"
printf '%s\n' "$XT" | grep -q 'com.starry.magic.menu.MenuService' || die "成品 Manifest 缺 MenuService"
printf '%s\n' "$XT" | grep -q 'exported(0x01010010)=false' || die "provider exported 非 false"
echo "  Manifest 复读 OK: provider/authority/service/exported=false"

echo "-- 成品指纹 --"
ls -l "$OUT" | awk '{print "  SIZE   =", $5}'
echo "  SHA256 = $(sha_of "$OUT")"
echo "[done] $OUT"
