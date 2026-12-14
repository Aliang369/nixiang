#!/usr/bin/env bash
# 封神阿拉德 星光初始化/配置诊断候选（v2 精准裁剪）
#  · 仅保留 StarryInitProvider/MenuService/ModBridge/StarryApp 的引用闭包
#  · 排除其他游戏 GameHookImpl、dwdlm 签名桥/工厂、TapTap 网页登录、cocos 专用
#  · 原 2338 类规范化 smali 必须与基线一致；Manifest application 属性不变；权限零新增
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
APP_CLASS="com.etond.utility.so.SoApplication"
OUT_DIR="$ROOT/08_output/封神阿拉德"
OUT="$OUT_DIR/fsald_starry_init_pruned_diag_20261214.apk"
WORK="$ROOT/13_scratch/fsald_starry_init_pruned"
ROOTS="com/starry/magic/StarryInitProvider,com/starry/magic/menu/MenuService,com/starry/magic/bridge/ModBridge,com/starry/magic/StarryApp"
for f in "$BASE_APK" "$STARRY_APK" "$KS" "$SMALI_BIN" "$BAKSMALI_BIN"; do [ -f "$f" ] || { echo "缺文件: $f" >&2; exit 1; }; done
[ "$(sha256sum "$BASE_APK" | awk '{print $1}')" = "$EXPECT_BASE_SHA" ] || { echo "基线 sha 不符" >&2; exit 1; }
[ ! -f "$OUT" ] || { echo "输出已存在: $OUT" >&2; exit 1; }
mkdir -p "$WORK"

echo "[1/8] 解出星光菜单全量 com/starry"
i=0; mkdir -p "$WORK/smali_in/com"
for d in $(python3 - "$STARRY_APK" <<'PY'
import sys, zipfile
z=zipfile.ZipFile(sys.argv[1]); print(' '.join(n for n in z.namelist() if n.startswith('classes') and n.endswith('.dex')))
PY
); do
  i=$((i+1)); unzip -p "$STARRY_APK" "$d" > "$WORK/s_$i.dex"
  "$BAKSMALI_BIN" d -o "$WORK/sd_$i" "$WORK/s_$i.dex"
  if [ -d "$WORK/sd_$i/com/starry" ]; then cp -r "$WORK/sd_$i/com/starry" "$WORK/smali_in/com/"; fi
done
[ -f "$WORK/smali_in/com/starry/magic/StarryInitProvider.smali" ] || { echo "缺 StarryInitProvider" >&2; exit 1; }

echo "[2/8] 引用闭包裁剪（类型/方法/字段 + 反射字符串保守保留）"
rm -rf "$WORK/pruned"
python3 "$ROOT/13_scratch/fsald_starry_init/prune_closure.py" "$WORK/smali_in/com/starry" "$ROOTS" "$WORK/pruned" > "$WORK/closure.json"
python3 - "$WORK/closure.json" <<'PY'
import json,sys
r=json.load(open(sys.argv[1],encoding='utf-8'))
print('  total=%d keep=%d drop=%d' % (r['total'],r['keep'],r['drop']))
assert r['roots_missing']==[], r['roots_missing']
PY

echo "[3/8] 宿主 dex 重组（原 2338 类 + 裁剪后 com/starry）"
unzip -p "$BASE_APK" classes.dex > "$WORK/base_classes.dex"
"$BAKSMALI_BIN" d -o "$WORK/fsd_base" "$WORK/base_classes.dex"
cp -r "$WORK/fsd_base" "$WORK/fsd_new"
if [ -d "$WORK/fsd_new/com/starry" ]; then echo "宿主已有 com/starry，冲突" >&2; exit 1; fi
cp -r "$WORK/pruned/com/starry" "$WORK/fsd_new/com/"
"$SMALI_BIN" assemble -o "$WORK/classes_new.dex" "$WORK/fsd_new"
ls -l "$WORK/classes_new.dex"

echo "[4/8] Manifest：application 不变，仅 provider/service"
apktool d -f -s -o "$WORK/mf_dec" "$BASE_APK" >/dev/null 2>&1
python3 - "$WORK/mf_dec/AndroidManifest.xml" "$PKG" "$APP_CLASS" <<'PY'
import sys,re
p,pkg,app=sys.argv[1:]
t=open(p,encoding='utf-8').read()
m=re.search(r'<application[^>]*android:name="([^"]+)"',t)
assert m, 'application name missing'
assert m.group(1)==app, 'application name mismatch: %s' % m.group(1)
assert 'StarryInitProvider' not in t
svc='        <service'+chr(10)+'            android:name="com.starry.magic.menu.MenuService"'+chr(10)+'            android:enabled="true"'+chr(10)+'            android:exported="false"'+chr(10)+'            android:stopWithTask="false"/>'
prov='        <provider'+chr(10)+'            android:name="com.starry.magic.StarryInitProvider"'+chr(10)+'            android:authorities="com.starry.magic.init.%s"' % pkg+chr(10)+'            android:exported="false"'+chr(10)+'            android:grantUriPermissions="false"/>'
t=t.replace('</application>', svc+chr(10)+prov+chr(10)+'    </application>',1)
open(p,'w',encoding='utf-8').write(t)
print('  manifest patched: application=%s provider+service only, no permission change' % app)
PY
rm -rf "$WORK/mf_dec"/smali* 2>/dev/null || true
apktool b -f "$WORK/mf_dec" -o "$WORK/mf_only.apk" >/dev/null 2>&1
unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"

echo "[5/8] zip 合并"
python3 - "$BASE_APK" "$WORK/classes_new.dex" "$WORK/AndroidManifest.xml" "$WORK/unsigned.apk" <<'PY'
import sys, zipfile
src,dex,mf,dst=sys.argv[1:]
dex_b=open(dex,'rb').read(); mf_b=open(mf,'rb').read()
zin=zipfile.ZipFile(src,'r'); zout=zipfile.ZipFile(dst,'w')
for info in zin.infolist():
    name=info.filename
    if name.startswith('META-INF/'): continue
    data=dex_b if name=='classes.dex' else (mf_b if name=='AndroidManifest.xml' else zin.read(name))
    zi=zipfile.ZipInfo(name, info.date_time); zi.compress_type=info.compress_type
    if name=='resources.arsc': zi.compress_type=zipfile.ZIP_STORED
    zi.external_attr=info.external_attr; zi.internal_attr=info.internal_attr; zi.create_system=info.create_system
    zout.writestr(zi,data)
zout.close(); zin.close(); print('  merged')
PY

echo "[6/8] zipalign + 签名 + badging + Manifest 断言"
"$NIXIANG_ZIPALIGN" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$OUT" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null)"
echo "$BADGING" | grep -q "package: name='$PKG'" || { echo "包名不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "native-code: 'armeabi-v7a'" || { echo "ABI 不符" >&2; exit 1; }
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ "$CERT" = "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" ] || { echo "证书不符: $CERT" >&2; exit 1; }
XT="$("$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null)"
echo "$XT" | grep -q 'com.starry.magic.init.com.achao.ald.dev' || { echo "authority 不符" >&2; exit 1; }
echo "$XT" | grep -q 'StarryInitProvider' || { echo "缺 provider" >&2; exit 1; }
echo "$XT" | grep -q 'MenuService' || { echo "缺 MenuService" >&2; exit 1; }
echo "$XT" | grep -q "android:name(0x01010003)=\"$APP_CLASS\"" || { echo "application 被改" >&2; exit 1; }
BASE_PERM="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$BASE_APK" 2>/dev/null | grep '^uses-permission' | sort)"
OUT_PERM="$(echo "$BADGING" | grep '^uses-permission' | sort)"
[ "$BASE_PERM" = "$OUT_PERM" ] || { echo "权限集合变化" >&2; diff <(echo "$BASE_PERM") <(echo "$OUT_PERM") | head; exit 1; }
echo "  permissions unchanged: $(echo "$OUT_PERM" | wc -l)"

echo "[7/8] dex 类集合 + 原 2338 类规范化 smali 比对 + 依赖闭包无漏/无禁类"
"$BAKSMALI_BIN" d -o "$WORK/new_smali" "$WORK/classes_new.dex"
python3 - "$WORK/fsd_base" "$WORK/new_smali" "$WORK/pruned" <<'PY'
import sys, os
from pathlib import Path
base, new, pruned = map(Path, sys.argv[1:])
def classes(root):
    return {str(p.relative_to(root)).replace(os.sep,'/') for p in root.rglob('*.smali')}
b=classes(base); n=classes(new); k=classes(pruned)
added=n-b; removed=b-n
assert not removed, ('removed', list(removed)[:5])
assert added==k, ('added != pruned', len(added), len(k), list(added-k)[:5], list(k-added)[:5])
forbidden=[c for c in n if c.startswith(('com/starry/magic/games/','com/starry/magic/dwdlm/','com/starry/magic/cocos/')) or 'TapTapWebLogin' in c or 'KillerFactory' in c]
assert not forbidden, ('forbidden kept', forbidden[:10])
def norm(p):
    out=[]
    for line in p.read_text(encoding='utf-8',errors='replace').splitlines():
        s=line.strip()
        if not s or s.startswith('.line') or s.startswith('.source'): continue
        out.append(s)
    return chr(10).join(out)
bad=[]
for c in sorted(b):
    if norm(base/c)!=norm(new/c): bad.append(c)
print('  original_classes=%d added=%d identical=%d mismatch=%d' % (len(b), len(added), len(b)-len(bad), len(bad)))
assert not bad, ('semantic mismatch', bad[:5])
PY

echo "[8/8] 条目差异 + 元数据"
python3 - "$BASE_APK" "$OUT" "$CERT" "$WORK/closure.json" <<'PY'
import hashlib,json,sys,zipfile
src,dst,cert,clo=sys.argv[1:]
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
for n in sorted(na&nb):
    if sha(za.open(n))!=sha(zb.open(n)): changed.append(n)
allowed_add={'META-INF/STARRY.MF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
allowed_remove={'META-INF/NETEASE.RSA','META-INF/NETEASE.SF'}
expect_changed={'classes.dex','AndroidManifest.xml','META-INF/MANIFEST.MF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
bad=[x for x in added if x not in allowed_add]+[x for x in removed if x not in allowed_remove]+[x for x in changed if x not in expect_changed]
if bad: print('BAD',bad); sys.exit(1)
c=json.load(open(clo,encoding='utf-8'))
man={'base_apk':src,'output_apk':dst,
 'base_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'output_sha256':hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'added':added,'removed':removed,'sha256_changed':changed,
 'signer_sha256':cert,'entries_total':len(nb),
 'provider':'com.starry.magic.StarryInitProvider',
 'authority':'com.starry.magic.init.com.achao.ald.dev',
 'app_class':'com.etond.utility.so.SoApplication',
 'permissions_unchanged':True,
 'starry_total':c['total'],'starry_keep':c['keep'],'starry_drop':c['drop'],
 'dropped':c['dropped'],'complete':True}
json.dump(man,open('13_scratch/fsald_live_diag/starry_init_pruned_manifest.json','w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('  metadata complete=True')
PY
echo "OUT=$OUT"
echo "SHA256=$(sha256sum "$OUT" | awk '{print $1}')"
ls -l "$OUT" | awk '{print "SIZE="$5}'
