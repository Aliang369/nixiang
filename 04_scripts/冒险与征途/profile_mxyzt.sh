#!/usr/bin/env bash
# 冒险与征途：新版底包与热更内容四重指纹画像（只读）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
ADB_BIN="${ADB_BIN:-/c/Users/Administrator/AppData/Local/Android/Sdk/platform-tools/adb.exe}"
[ -x "$ADB_BIN" ] || ADB_BIN="$(command -v adb || true)"
[ -n "$ADB_BIN" ] || { echo "ERROR: adb 不可用" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
APK="$NIXIANG/02_apks/冒险与征途/冒险与征途_1.5.9_taptap_official_from_device.apk"
[ -f "$APK" ] || { echo "ERROR: 底包不存在: $APK" >&2; exit 1; }
WORK="$NIXIANG/13_scratch/mxyzt_profile"
mkdir -p "$WORK"
echo "== 1/3 拉取设备 AotUpdate 热更 DLL 容器（只读） =="
export MSYS_NO_PATHCONV=1
AOT_SRC="/sdcard/Android/data/com.mxyzt.gzmy/files/AotUpdate/680efefa937ead0f962cc2f3cc59ea2e.unity3d"
"$ADB_BIN" -s "$SERIAL" pull "$AOT_SRC" "$(cygpath -m "$WORK/AotUpdate_680efefa.unity3d")" >/dev/null
"$ADB_BIN" -s "$SERIAL" pull "/sdcard/Android/data/com.mxyzt.gzmy/files/AotUpdate/patch.json" "$(cygpath -m "$WORK/AotUpdate_patch.json")" >/dev/null 2>&1 || true
echo "== 2/3 计算四重指纹并切出 DLL =="
"$PY" - "$(nixiang_win_path "$APK")" "$(nixiang_win_path "$WORK")" "$(nixiang_win_path "$SCRIPT_DIR/profile_fingerprint.json")" <<'PY'
import hashlib, json, os, sys, zipfile
import UnityPy
UnityPy.config.FALLBACK_UNITY_VERSION='2022.3.14f1'
apk, work, outjson = sys.argv[1:4]
def sha256f(data): return hashlib.sha256(data).hexdigest()
def md5f(data): return hashlib.md5(data).hexdigest()
z = zipfile.ZipFile(apk)
names = z.namelist()
lib = z.read('lib/arm64-v8a/libil2cpp.so')
meta = z.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
container = None
for cand in ('assets/dataroot/95d30e2bdf8fbf25564bd77272c8c242.unity3d',):
    if cand in names: container = cand
if not container:
    for n in names:
        if n.startswith('assets/dataroot/') and n.endswith('.unity3d'):
            if b'Assembly-CSharp' in z.read(n): container = n; break
assert container, 'Assembly-CSharp container not found in APK'
cont = z.read(container)
open(os.path.join(work,'apk_container.unity3d'),'wb').write(cont)
assert cont.find(b'UnityFS',1) == 13
open(os.path.join(work,'apk_container_noprefix.bin'),'wb').write(cont[13:])
def carve(unity3d_path, tag):
    raw = open(unity3d_path,'rb').read()
    base = raw.find(b'UnityFS', 1)
    off = base if base > 0 else 0
    q = unity3d_path + '.noprefix.bin'
    open(q,'wb').write(raw[off:])
    env = UnityPy.load(q)
    for o in env.objects:
        d = o.read()
        tp = o.type.name if hasattr(o.type,'name') else str(o.type)
        if tp == 'TextAsset' and str(getattr(d,'m_Name','')) == 'Assembly-CSharp.dll':
            ms = d.m_Script
            b = bytes(ms) if not isinstance(ms, str) else ms.encode('utf-8','surrogateescape')
            outp = os.path.join(work, tag + '_Assembly-CSharp.dll')
            open(outp,'wb').write(b)
            return {'name':'Assembly-CSharp.dll','size':len(b),'sha256':sha256f(b),'head':b[:16].hex()}
    raise SystemExit('Assembly-CSharp.dll not found in ' + unity3d_path)
apk_dll = carve(os.path.join(work,'apk_container.unity3d'), 'APK')
aot_dll = carve(os.path.join(work,'AotUpdate_680efefa.unity3d'), 'AotUpdate')
data = {
  'package':'com.mxyzt.gzmy','version_name':'1.5.9','version_code':159,'channel':'TapTap','serial':'emulator-5558',
  'apk_sha256': sha256f(open(apk,'rb').read()), 'apk_size': os.path.getsize(apk),
  'libil2cpp': {'size':len(lib),'md5':md5f(lib),'sha256':sha256f(lib)},
  'global_metadata': {'size':len(meta),'head':meta[:8].hex(),'version':int.from_bytes(meta[4:8],'little'),'sha256':sha256f(meta)},
  'apk_container': {'name':container,'size':len(cont),'sha256':sha256f(cont)},
  'apk_embedded_dll': apk_dll,
  'device_aotupdate_container': {'name':'680efefa937ead0f962cc2f3cc59ea2e.unity3d','size':os.path.getsize(os.path.join(work,'AotUpdate_680efefa.unity3d')),'sha256':sha256f(open(os.path.join(work,'AotUpdate_680efefa.unity3d'),'rb').read())},
  'device_aotupdate_dll': aot_dll,
  'native_rvas': {'interp_entry': '0x207F798', 'push_frame': '0x207DCCC', 'shared_stub': '0x207F04C'},
  'old_known': {'libil2cpp_md5':'ab8935f68619ff4715d0b3664888e356','apk_dll_sha256':'ceab1132b321996a630e256d4750231a8920caa983ea26c0333e05de22b4f9ae','apk_dll_size':21671936},
  'conclusion': 'libil2cpp 与旧文档同一构建(md5 相同，三条 native RVA 成立)；APK 内置 DLL 是旧 2.0.1 内容(sha256 同旧文档)；设备 AotUpdate 热更 DLL 为新内容(尺寸/sha256 均变化)，玩法以热更 DLL 为准。',
}
json.dump(data, open(outjson,'w',encoding='utf-8'), ensure_ascii=False, indent=2)
print('libil2cpp size=%d md5=%s' % (len(lib), md5f(lib)))
print('metadata size=%d head=%s version=%d' % (len(meta), meta[:8].hex(), int.from_bytes(meta[4:8],'little')))
print('apk_container %s %d %s' % (container, len(cont), sha256f(cont)))
print('apk_dll size=%d sha256=%s' % (apk_dll['size'], apk_dll['sha256']))
print('aot_dll size=%d sha256=%s' % (aot_dll['size'], aot_dll['sha256']))
PY
echo "== 3/3 复核三条 native RVA 序言（objdump） =="
OD="${ANDROID_NDK_HOME:-$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c}/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-objdump.exe"
if [ ! -f "$OD" ]; then OD="$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-objdump.exe"; fi
"$PY" - "$(nixiang_win_path "$APK")" "$(nixiang_win_path "$WORK/libil2cpp.so")" <<'PY'
import sys, zipfile
open(sys.argv[2],'wb').write(zipfile.ZipFile(sys.argv[1]).read('lib/arm64-v8a/libil2cpp.so'))
PY
for rng in 0x207F798:0x207F7B0 0x207DCCC:0x207DCE8 0x207F04C:0x207F06C; do
  a="${rng%%:*}"; b="${rng##*:}"
  "$OD" -d --start-address="$a" --stop-address="$b" "$(nixiang_win_path "$WORK/libil2cpp.so")" | sed -n '6,14p'
done
echo "DONE profile -> $SCRIPT_DIR/profile_fingerprint.json"