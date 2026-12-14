#!/usr/bin/env bash
# 封神阿拉德 星光初始化/配置诊断候选（L1 离线）：
#  · 在 035c313e 集成候选基础上接入完整 com/starry 菜单 dex（含 StarryInitProvider/
#    StarryApp/MenuService/ModBridge，不截类）+ Manifest（StarryInitProvider provider +
#    SYSTEM_ALERT_WINDOW 权限，authority 包名唯一）
#  · 仅初始化/配置诊断：三个配置控件（无敌/无限技能/伤害倍率）无玩法效果
#  · 不覆盖 fix1/fix2/035c 候选/原版；不安装、不启动游戏
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"
BASE_APK="${FSALD_INTEG_BASE:-$ROOT/08_output/封神阿拉德/fsald_diag_20261214_integ.apk}"
EXPECT_BASE_SHA="035c313ea437a45d6b85631e8d5335606b6ca051e61c9f11c92c7f692bd990c5"
STARRY_APK="$ROOT/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
KS="$ROOT/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
SMALI_BIN="$ROOT/01_tools/smali/smali"
BAKSMALI_BIN="$ROOT/01_tools/smali/baksmali"
PKG="com.achao.ald.dev"
OUT_DIR="$ROOT/08_output/封神阿拉德"
OUT="$OUT_DIR/fsald_starry_init_diag_20261214.apk"
WORK="$ROOT/13_scratch/fsald_starry_init"
[ -f "$BASE_APK" ] || { echo "缺基线: $BASE_APK" >&2; exit 1; }
[ "$(sha256sum "$BASE_APK" | awk '{print $1}')" = "$EXPECT_BASE_SHA" ] || { echo "基线 sha 不符" >&2; exit 1; }
[ -f "$STARRY_APK" ] || { echo "缺星光菜单 APK: ${STARRY_APK}（先跑 gradlew assembleRelease）" >&2; exit 1; }
[ -x "$SMALI_BIN" ] && [ -x "$BAKSMALI_BIN" ] || { echo "缺 smali/baksmali" >&2; exit 1; }
[ -f "$KS" ] || { echo "缺 keystore" >&2; exit 1; }
[ ! -f "$OUT" ] || { echo "输出已存在: $OUT" >&2; exit 1; }
rm -rf "$WORK"; mkdir -p "$WORK"

echo "[1/7] baksmali 星光菜单 dex（收集 com/starry 全量）"
# 菜单 dex 可能分布于 classes.dex/classes2.dex...，全部解出再取 com/starry
STARRY_DEXS=$(python3 - "$STARRY_APK" <<'PY'
import sys, zipfile
z=zipfile.ZipFile(sys.argv[1])
print(' '.join(n for n in z.namelist() if n.endswith('.dex') and n.startswith('classes')))
PY
)
[ -n "$STARRY_DEXS" ] || { echo "星光 APK 无 dex" >&2; exit 1; }
i=0
for d in $STARRY_DEXS; do
  i=$((i+1))
  unzip -p "$STARRY_APK" "$d" > "$WORK/starry_$i.dex"
  "$BAKSMALI_BIN" d -o "$WORK/sd_$i" "$WORK/starry_$i.dex"
done
mkdir -p "$WORK/smali_in/com"
found=0
for j in $(seq 1 $i); do
  if [ -d "$WORK/sd_$j/com/starry" ]; then
    cp -r "$WORK/sd_$j/com/starry" "$WORK/smali_in/com/" 2>/dev/null || true
    found=1
  fi
done
[ "$found" = 1 ] || { echo "星光 dex 无 com/starry" >&2; exit 1; }
[ -f "$WORK/smali_in/com/starry/magic/StarryInitProvider.smali" ] || { echo "缺 StarryInitProvider.smali" >&2; exit 1; }
[ -f "$WORK/smali_in/com/starry/magic/menu/MenuService.smali" ] || { echo "缺 MenuService.smali" >&2; exit 1; }
[ -f "$WORK/smali_in/com/starry/magic/bridge/ModBridge.smali" ] || { echo "缺 ModBridge.smali" >&2; exit 1; }
[ -f "$WORK/smali_in/com/starry/magic/StarryApp.smali" ] || { echo "缺 StarryApp.smali" >&2; exit 1; }

echo "[2/7] smali assemble → menu.dex"
"$SMALI_BIN" assemble -o "$WORK/menu.dex" "$WORK/smali_in"
ls -l "$WORK/menu.dex"

echo "[3/7] baksmali fsald classes.dex → 合并 com/starry → 重组"
unzip -p "$BASE_APK" classes.dex > "$WORK/fsald_classes.dex"
"$BAKSMALI_BIN" d -o "$WORK/fsd" "$WORK/fsald_classes.dex"
if [ -d "$WORK/fsd/com/starry" ]; then echo "宿主已有 com/starry，冲突" >&2; exit 1; fi
cp -r "$WORK/smali_in/com" "$WORK/fsd/"
"$SMALI_BIN" assemble -o "$WORK/classes_new.dex" "$WORK/fsd"
ls -l "$WORK/classes_new.dex"

echo "[4/7] Manifest 注入 provider + 权限（基于 035c 二进制 Manifest 的文本重建）"
apktool d -f -s -o "$WORK/mf_dec" "$BASE_APK" >/dev/null 2>&1
python3 - "$WORK/mf_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
p=sys.argv[1]; pkg=sys.argv[2]
t=open(p,encoding='utf-8').read()
assert 'StarryInitProvider' not in t
if 'SYSTEM_ALERT_WINDOW' not in t:
    t=t.replace('<uses-permission', '    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>' + chr(10) + '    <uses-permission', 1)
svc='''        <service
            android:name="com.starry.magic.menu.MenuService"
            android:enabled="true"
            android:exported="false"
            android:stopWithTask="false"/>'''
prov='''        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="com.starry.magic.init.%s"
            android:exported="false"
            android:grantUriPermissions="false"/>''' % pkg
t=t.replace('</application>', svc + chr(10) + prov + chr(10) + '    </application>', 1)
open(p,'w',encoding='utf-8').write(t)
print('manifest patched (provider+service+permission)')
PY
rm -rf "$WORK/mf_dec"/smali* 2>/dev/null || true
apktool b -f "$WORK/mf_dec" -o "$WORK/mf_only.apk" >/dev/null 2>&1
unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
ls -l "$WORK/AndroidManifest.xml"

echo "[5/7] 外科 zip 合并（资源/so/ABI 全保持，仅换 classes.dex + Manifest）"
python3 - "$BASE_APK" "$WORK/classes_new.dex" "$WORK/AndroidManifest.xml" "$WORK/unsigned.apk" <<'PY'
import sys, zipfile
src, dex, mf, dst = sys.argv[1:]
zin=zipfile.ZipFile(src,'r'); zout=zipfile.ZipFile(dst,'w')
for info in zin.infolist():
    name=info.filename
    if name.startswith('META-INF/'): continue
    data = open(dex,'rb').read() if name=='classes.dex' else (open(mf,'rb').read() if name=='AndroidManifest.xml' else zin.read(name))
    zi=zipfile.ZipInfo(name, info.date_time)
    zi.compress_type=info.compress_type
    if name=='resources.arsc': zi.compress_type=zipfile.ZIP_STORED
    zi.external_attr=info.external_attr; zi.internal_attr=info.internal_attr; zi.create_system=info.create_system
    zout.writestr(zi, data)
zout.close(); zin.close()
print('merged')
PY

echo "[6/7] zipalign + 签名 + verify"
"$NIXIANG_ZIPALIGN" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$OUT" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null
echo "[6b] badging"
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null)"
echo "$BADGING" | grep -q "package: name='$PKG'" || { echo "包名不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "native-code: 'armeabi-v7a'" || { echo "ABI 不符" >&2; exit 1; }
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ "$CERT" = "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" ] || { echo "证书不符: $CERT" >&2; exit 1; }
echo "[6c] provider 断言（二进制 Manifest）"
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null | grep -q 'StarryInitProvider' || { echo "缺 provider" >&2; exit 1; }
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null | grep -q "com.starry.magic.init.$PKG" || { echo "authority 不符" >&2; exit 1; }
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null | grep -q 'MenuService' || { echo "缺 MenuService 声明" >&2; exit 1; }
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null | grep -q 'SYSTEM_ALERT_WINDOW' || { echo "缺权限" >&2; exit 1; }

echo "[7/7] 条目差异白名单（解压 SHA256）+ dex 依赖断言"
python3 - "$BASE_APK" "$OUT" "$CERT" <<'PY'
import hashlib, json, sys, zipfile
src,dst,cert=sys.argv[1:]
def sha(e):
    h=hashlib.sha256()
    while True:
        d=e.read(1<<22)
        if not d: break
        h.update(d)
    return h.hexdigest()
za=zipfile.ZipFile(src); zb=zipfile.ZipFile(dst)
na={i.filename for i in za.infolist()}; nb={i.filename for i in zb.infolist()}
added=sorted(nb-na); removed=sorted(na-nb); changed=[]
same=na&nb
for n in sorted(same):
    if sha(za.open(n))!=sha(zb.open(n)): changed.append(n)
allowed_add={'META-INF/STARRY.RSA','META-INF/STARRY.SF','META-INF/STARRY.MF'}
allowed_remove={'META-INF/NETEASE.RSA','META-INF/NETEASE.SF'}
expect_changed={'classes.dex','AndroidManifest.xml','META-INF/MANIFEST.MF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
bad=[n for n in added if n not in allowed_add]+[n for n in removed if n not in allowed_remove]+[n for n in changed if n not in expect_changed]
if bad: print('BAD_ENTRIES',bad); sys.exit(1)
# dex 类依赖：新 dex 必须同时含宿主类与 com/starry 关键类
d=zipfile.ZipFile(dst).read('classes.dex')
for k in [b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService', b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/StarryApp']:
    assert k in d, k
print('dex_dependencies_ok')
man={'base_apk':src,'output_apk':dst,
 'base_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'output_sha256':hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'added':added,'removed':removed,'sha256_changed':changed,
 'signer_sha256':cert,'entries_total':len(nb),
 'provider':'com.starry.magic.StarryInitProvider',
 'authority':'com.starry.magic.init.'+sys.argv[3],
 'complete':True}
json.dump(man,open('13_scratch/fsald_live_diag/starry_init_manifest.json','w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('manifest_written complete=True')
PY

echo "OUT=$OUT"
echo "SHA256=$(sha256sum "$OUT" | awk '{print $1}')"
echo "[done]"
