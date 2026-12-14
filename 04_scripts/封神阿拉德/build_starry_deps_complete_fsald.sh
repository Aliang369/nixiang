#!/usr/bin/env bash
# 封神阿拉德 星光初始化/配置诊断（deps_complete）：v2 .class 描述符闭包 keep=131
# 保留实际必需的四类（boot/LateInitProvider, boot/StarryInitProvider, cocos/CocosJsBridge, wgdzz/DexInstaller）
# 不删调用、不改授权/签名校验、不注入 killer、不改公共框架。离线构建，不安装。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"
BASE_APK="$ROOT/08_output/封神阿拉德/fsald_diag_20261214_integ.apk"
EXPECT_BASE_SHA="035c313ea437a45d6b85631e8d5335606b6ca051e61c9f11c92c7f692bd990c5"
STARRY_APK="$ROOT/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
PRUNER="$ROOT/13_scratch/fsald_starry_init_pruned/prune_closure_v2.py"
KS="$ROOT/01_tools/starry_release.jks"
SMALI_BIN="$ROOT/01_tools/smali/smali"
BAKSMALI_BIN="$ROOT/01_tools/smali/baksmali"
PKG="com.achao.ald.dev"
APP_CLASS="com.etond.utility.so.SoApplication"
OUT="$ROOT/08_output/封神阿拉德/fsald_starry_deps_complete_diag_20261214.apk"
WORK="$ROOT/13_scratch/fsald_deps_complete"
ROOTS="com/starry/magic/StarryInitProvider,com/starry/magic/menu/MenuService,com/starry/magic/bridge/ModBridge,com/starry/magic/StarryApp"
for f in "$BASE_APK" "$STARRY_APK" "$KS" "$PRUNER" "$SMALI_BIN" "$BAKSMALI_BIN"; do [ -f "$f" ] || { echo "缺文件: $f" >&2; exit 1; }; done
[ "$(sha256sum "$BASE_APK" | awk '{print $1}')" = "$EXPECT_BASE_SHA" ] || { echo "基线 sha 不符" >&2; exit 1; }
[ ! -f "$OUT" ] || { echo "输出已存在，拒绝覆盖: $OUT" >&2; exit 1; }
rm -rf "$WORK"; mkdir -p "$WORK/smali_in/com"

echo "[1/8] 解出星光 com/starry 全量（仅本地，无网络）"
i=0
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

echo "[2/8] v2 .class 描述符闭包（不扩大、不缩小）"
python3 "$PRUNER" "$WORK/smali_in/com/starry" "$ROOTS" "$WORK/pruned" > "$WORK/closure.json"
python3 - "$WORK/closure.json" <<'PY'
import json,sys
r=json.load(open(sys.argv[1],encoding='utf-8'))
print('  total=%d keep=%d drop=%d dangling=%d' % (r['total'],r['keep'],r['drop'],r['dangling_count']))
assert r['keep']==131, 'keep must be 131, got %d' % r['keep']
assert r['roots_missing']==[], r['roots_missing']
for c in ('com/starry/magic/boot/LateInitProvider','com/starry/magic/boot/StarryInitProvider','com/starry/magic/cocos/CocosJsBridge','com/starry/magic/wgdzz/DexInstaller'):
    assert c in r['kept'], 'required class missing: '+c
PY

echo "[3/8] 宿主 dex 重组"
unzip -p "$BASE_APK" classes.dex > "$WORK/base_classes.dex"
"$BAKSMALI_BIN" d -o "$WORK/fsd_base" "$WORK/base_classes.dex"
cp -r "$WORK/fsd_base" "$WORK/fsd_new"
if [ -d "$WORK/fsd_new/com/starry" ]; then echo "宿主已有 com/starry，冲突" >&2; exit 1; fi
mkdir -p "$WORK/fsd_new/com/starry"
cp -r "$WORK/pruned/"* "$WORK/fsd_new/com/starry/"
"$SMALI_BIN" assemble -o "$WORK/classes_new.dex" "$WORK/fsd_new"
ls -l "$WORK/classes_new.dex"

echo "[4/8] Manifest：application 不变，仅 provider/service（权限零新增）"
apktool d -f -s -o "$WORK/mf_dec" "$BASE_APK" >/dev/null 2>&1
python3 - "$WORK/mf_dec/AndroidManifest.xml" "$PKG" "$APP_CLASS" <<'PY'
import sys,re
p,pkg,app=sys.argv[1:]
t=open(p,encoding='utf-8').read()
m=re.search(r'<application[^>]*android:name="([^"]+)"',t)
assert m and m.group(1)==app, 'application mismatch: %s' % (m.group(1) if m else 'none')
assert 'StarryInitProvider' not in t
svc='        <service'+chr(10)+'            android:name="com.starry.magic.menu.MenuService"'+chr(10)+'            android:enabled="true"'+chr(10)+'            android:exported="false"'+chr(10)+'            android:stopWithTask="false"/>'
prov='        <provider'+chr(10)+'            android:name="com.starry.magic.StarryInitProvider"'+chr(10)+'            android:authorities="com.starry.magic.init.%s"' % pkg+chr(10)+'            android:exported="false"'+chr(10)+'            android:grantUriPermissions="false"/>'
t=t.replace('</application>', svc+chr(10)+prov+chr(10)+'    </application>',1)
open(p,'w',encoding='utf-8').write(t)
print('  manifest ok: app=%s, provider+service only' % app)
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

echo "[6/8] zipalign + 签名 + badging + Manifest/权限断言"
"$NIXIANG_ZIPALIGN" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "${STARRY_KS_ALIAS:-starry}" --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" --out "$OUT" "$WORK/aligned.apk"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null)"
echo "$BADGING" | grep -q "package: name='$PKG'" || { echo "包名不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "native-code: 'armeabi-v7a'" || { echo "ABI 不符" >&2; exit 1; }
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ "$CERT" = "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" ] || { echo "证书不符" >&2; exit 1; }
XT="$("$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$OUT" 2>/dev/null)"
echo "$XT" | grep -q 'com.starry.magic.init.com.achao.ald.dev' || { echo "authority 不符" >&2; exit 1; }
echo "$XT" | grep -q 'StarryInitProvider' || { echo "缺 provider" >&2; exit 1; }
echo "$XT" | grep -q 'MenuService' || { echo "缺 service" >&2; exit 1; }
echo "$XT" | grep -q "android:name(0x01010003)=\"$APP_CLASS\"" || { echo "application 被改" >&2; exit 1; }
BASE_PERM="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$BASE_APK" 2>/dev/null | grep '^uses-permission' | sort)"
OUT_PERM="$(echo "$BADGING" | grep '^uses-permission' | sort)"
[ "$BASE_PERM" = "$OUT_PERM" ] || { echo "权限集合变化" >&2; exit 1; }
echo "  permissions unchanged ($(echo "$OUT_PERM" | wc -l))"

echo "[7/8] 原 2338 类零差异 + 真实代码引用完整性"
"$BAKSMALI_BIN" d -o "$WORK/new_smali" "$WORK/classes_new.dex"
python3 - "$WORK/fsd_base" "$WORK/new_smali" "$WORK/pruned" <<'PY'
import sys, os, re
from pathlib import Path
base,new,pruned=map(Path,sys.argv[1:])
CLASS_RE=re.compile(r'^\.class\b[^\n]*?(L[^;\s]+;)',re.M)
def index(root):
    d={}
    for p in root.rglob('*.smali'):
        t=p.read_text(encoding='utf-8',errors='replace'); m=CLASS_RE.search(t)
        assert m, p
        n=m.group(1)[1:-1]
        assert n not in d, ('dup',n)
        d[n]=p
    return d
b=index(base); n=index(new); k=index(pruned)
added=set(n)-set(b); removed=set(b)-set(n)
assert not removed, ('removed',list(removed)[:5])
assert added==set(k), (len(added),len(k),list(added-set(k))[:5],list(set(k)-added)[:5])
def norm(p):
    return chr(10).join(s.strip() for s in p.read_text(encoding='utf-8',errors='replace').splitlines()
                        if s.strip() and not s.strip().startswith(('.line','.source')))
bad=[c for c in b if norm(b[c])!=norm(n[c])]
print('  host_classes=%d added=%d identical=%d mismatch=%d' % (len(b),len(added),len(b)-len(bad),len(bad)))
assert not bad, bad[:5]
# 真实代码引用（不含字符串常量）悬空检查
REF=re.compile(r'L(com/starry/[A-Za-z0-9_$/]+);')
code_missing={}
for c in k:
    t=k[c].read_text(encoding='utf-8',errors='replace')
    miss=[r for r in set(REF.findall(t)) if r not in n]
    if miss: code_missing[c]=sorted(miss)
print('  code_ref_missing=%d' % sum(len(v) for v in code_missing.values()))
if code_missing:
    for c2,v in list(code_missing.items())[:5]: print('   ',c2,'->',v)
assert not code_missing, 'code-level dangling starry refs'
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
added=sorted(nb-na); removed=sorted(na-nb)
changed=[n for n in sorted(na&nb) if sha(za.open(n))!=sha(zb.open(n))]
ok_add={'META-INF/STARRY.MF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
ok_rm={'META-INF/NETEASE.RSA','META-INF/NETEASE.SF'}
ok_ch={'classes.dex','AndroidManifest.xml','META-INF/MANIFEST.MF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
bad=[x for x in added if x not in ok_add]+[x for x in removed if x not in ok_rm]+[x for x in changed if x not in ok_ch]
if bad: print('BAD',bad); sys.exit(1)
c=json.load(open(clo,encoding='utf-8'))
man={'base_apk':src,'output_apk':dst,
 'base_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'output_sha256':hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'added':added,'removed':removed,'sha256_changed':changed,'signer_sha256':cert,
 'entries_total':len(nb),'provider':'com.starry.magic.StarryInitProvider',
 'authority':'com.starry.magic.init.com.achao.ald.dev','app_class':'com.etond.utility.so.SoApplication',
 'permissions_unchanged':True,'host_classes':2338,
 'starry_total':c['total'],'starry_keep':c['keep'],'starry_drop':c['drop'],
 'required_kept':['com/starry/magic/boot/LateInitProvider','com/starry/magic/boot/StarryInitProvider','com/starry/magic/cocos/CocosJsBridge','com/starry/magic/wgdzz/DexInstaller'],
 'code_ref_missing':0,'dynamic_gaps':c['dangling'],'dynamic_gap_note':'prefix/backup class names, not code refs',
 'expected_network_fields':['game_id','device_id','token','version','cert_digest'],
 'network_note':'MenuService -> o/x0 downstream posts to auth.xgmfyx.cn/v1/presence; calls unchanged, not executed here',
 'complete':True}
json.dump(man,open('13_scratch/fsald_live_diag/starry_deps_complete_manifest.json','w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('  metadata complete=True')
PY
echo "OUT=$OUT"
echo "SHA256=$(sha256sum "$OUT" | awk '{print $1}')"
ls -l "$OUT" | awk '{print "SIZE="$5}'
