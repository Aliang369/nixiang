#!/usr/bin/env bash
# 独立校验模式：对已存在的集成候选 APK 做完整验收（不再打包）。
# 用法: bash 04_scripts/封神阿拉德/verify_integ_apk_fsald.sh <apk>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"
OUT="${1:?用法: verify_integ_apk_fsald.sh <apk>}"
APK_IN="$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk"
PROBE="$ROOT/13_scratch/fsald_analysis/probe/Assembly-CSharp.integ.dll"
SO_CFG="$ROOT/13_scratch/fsald_framework/libs/armeabi-v7a/libstarry_magic.so"
CXX_SH="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/arm-linux-androideabi/libc++_shared.so"
EXPECT_PROBE_SHA="12a90c1791bc4021a4432592f6babd8fc6a1c7fe55b1485745a85037b8d11359"
EXPECT_SO_SHA="4615b951ceb44a8734f1a71a95da5c35f49bc348bdd20e26cb071fdba70f7fba"
EXPECT_CERT="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"
for f in "$OUT" "$APK_IN" "$PROBE" "$SO_CFG" "$CXX_SH"; do [ -f "$f" ] || { echo "缺文件: $f" >&2; exit 1; }; done

echo "== 1/7 验签（独立退出码） =="
"$NIXIANG_APKSIGNER" verify "$OUT"; echo "verify_rc=$?"
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
echo "CERT=$CERT"; [ "$CERT" = "$EXPECT_CERT" ] || { echo "证书不符" >&2; exit 1; }

echo "== 2/7 badging 完整解析（不 head 截断） =="
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null)"
echo "$BADGING" | grep -q "package: name='com.achao.ald.dev'" || { echo "包名不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
echo "$BADGING" | grep -q "^native-code: 'armeabi-v7a'" || { echo "ABI 不符" >&2; exit 1; }
echo "badging_ok"

echo "== 3/7 zip 结构 =="
python3 - "$OUT" <<'PYZ'
import sys, zipfile
z=zipfile.ZipFile(sys.argv[1]); bad=z.testzip()
if bad: print('CORRUPT', bad); sys.exit(1)
print('zip_ok entries=', len(z.namelist()))
PYZ

echo "== 4/7 完整条目差异（解压后 SHA256 逐项） =="
python3 - "$APK_IN" "$OUT" "$PROBE" "$SO_CFG" "$CXX_SH" <<'PY'
import hashlib, json, sys, zipfile
src, dst, probe, so, cxx = sys.argv[1:]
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
same=set(na)&set(nb)
changed=[]; unchanged=[]
for n in sorted(same):
    if sha(za.open(n))!=sha(zb.open(n)): changed.append(n)
allowed_add={'lib/armeabi-v7a/libstarry_magic.so','lib/armeabi-v7a/libc++_shared.so',
 'META-INF/NETEASE.RSA','META-INF/NETEASE.SF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
allowed_remove={'META-INF/NETEASE.RSA','META-INF/NETEASE.SF'}  # v1 重签覆盖原签名文件（与 fix1/fix2 已验收行为一致）
expect_changed={'assets/bin/Data/Managed/Assembly-CSharp.dll','META-INF/MANIFEST.MF'}
bad=[n for n in added if n not in allowed_add]+[n for n in removed if n not in allowed_remove]+[n for n in changed if n not in expect_changed]
print('added=',added); print('removed=',removed); print('changed=',changed)
print('unchanged_count=',len(unchanged) if False else len(same)-len(changed))
if bad: print('BAD_ENTRIES',bad); sys.exit(1)
# 嵌入指纹
emb_dll=hashlib.sha256(zb.read('assets/bin/Data/Managed/Assembly-CSharp.dll')).hexdigest()
emb_so=hashlib.sha256(zb.read('lib/armeabi-v7a/libstarry_magic.so')).hexdigest()
emb_cxx=hashlib.sha256(zb.read('lib/armeabi-v7a/libc++_shared.so')).hexdigest()
exp_dll=hashlib.sha256(open(probe,'rb').read()).hexdigest()
exp_so=hashlib.sha256(open(so,'rb').read()).hexdigest()
exp_cxx=hashlib.sha256(open(cxx,'rb').read()).hexdigest()
print('embedded_dll_ok', emb_dll==exp_dll, 'so_ok', emb_so==exp_so, 'cxx_ok', emb_cxx==exp_cxx)
if not (emb_dll==exp_dll and emb_so==exp_so and emb_cxx==exp_cxx): sys.exit(1)
# dex/manifest 未变
du=sha(za.open('classes.dex'))==sha(zb.open('classes.dex'))
mu=sha(za.open('AndroidManifest.xml'))==sha(zb.open('AndroidManifest.xml'))
print('dex_unchanged',du,'manifest_unchanged',mu)
if not du or not mu: print('DEX_OR_MANIFEST_CHANGED'); sys.exit(1)
man={'output_apk':dst,'input_apk':src,
 'output_sha256':hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'input_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'probe_dll_sha256':exp_dll,'native_cfg_sha256':exp_so,'libcxx_sha256':emb_cxx,
 'added':added,'removed':removed,'sha256_changed':changed,
 'signer_sha256':None,'dex_unchanged':du,'manifest_unchanged':mu,'complete':False}
json.dump(man,open('13_scratch/fsald_live_diag/integ_manifest.json','w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('manifest_written')
PY

echo "== 5/7 签名回填与完成标记 =="
python3 - "$OUT" "$CERT" <<'PYM'
import json, sys, hashlib
dst, cert = sys.argv[1], sys.argv[2]
p='13_scratch/fsald_live_diag/integ_manifest.json'
m=json.load(open(p,encoding='utf-8'))
m['signer_sha256']=cert
m['complete']=True
json.dump(m,open(p,'w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('signer backfilled, complete=True')
PYM

echo "== 6/7 native ELF =="
NB="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin"
"$NB/llvm-readelf.exe" -h "$SO_CFG" | grep -E 'Class:|Machine:'
"$NB/llvm-readelf.exe" -d "$SO_CFG" | grep NEEDED

echo "== 7/7 final SHA =="
sha256sum "$OUT" | awk '{print "APK_SHA256="$1}'
ls -l "$OUT" | awk '{print "APK_SIZE="$5}'
echo "[ok] verify complete"
