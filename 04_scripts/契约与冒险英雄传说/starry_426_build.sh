#!/usr/bin/env bash
# 契约与冒险：英雄传说 4.26 TapTap —— 星光出包（引擎侧 + 菜单层，菜单 dex 并入 classes3）
#
# 形态（外科 zip 组装，不整包重建）：
#   底包 → 反编译取 assets → 注入 starry_engine.gd + project.binary 追加 autoload
#        → sparsepck 索引回写 → 外科替换/新增 3 个 assets 条目
#        → zipalign → apksigner → 08_output
#
# 不走 apktool b（实测 2026-12-03：整包重建会丢 829/加 787 条目、重写 3 个 dex 与
#   resources.arsc），本轮只允许「新增 1 个脚本」这一个变量。
#
# 4.26 反安装包特征：Main._采集安卓安装包特征 会校验 APK 内 classes4.dex 的 SHA-256，
# 因此菜单 dex 不再新增为 classes4.dex，而是由 qy426_merge_menu_dex.py 合并进 classes3.dex
# （合并后 method_ids < 65536）。APK 内不出现 classes4.dex。
#
# Windows 约束：aapt2 不认含中文的路径 → 反编译资产复制到 13_scratch/qy426_build（纯 ASCII）再处理。
#
# 用法: bash 04_scripts/契约与冒险英雄传说/starry_426_build.sh
set -euo pipefail

GAME="契约与冒险英雄传说"
PKG="com.xmgame.qiyueandmofa"
VER="4.26"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
BASE="$NIXIANG/02_apks/契约与冒险英雄传说/契约与冒险英雄传说_4.26_taptap_official_from_device.apk"
BASE_MD5="f4c72fe48942d25baa2ece24bbffb8df"
DEC="$NIXIANG/03_decompiled/$GAME/apktool_426"
WORK="$NIXIANG/13_scratch/qy426_build"
AST="$WORK/assets"
GD_SRC="$SCRIPT_DIR/starry_engine.gd"
PATCH_PB="$SCRIPT_DIR/patch_project_binary_autoload.py"
UPSERT="$NIXIANG/04_scripts/模拟三国城/sparsepck_upsert.py"
ZIPASM="$SCRIPT_DIR/surgical_assets_zip.py"
CHKNAMES="$SCRIPT_DIR/check_zip_names.py"
OUT_DIR="$NIXIANG/08_output/$GAME"
MENU_LAYER="${MENU_LAYER:-1}"          # 1=带菜单层（dex+so+Manifest）出 test4；0=只引擎侧出 test3
MENU_TPL="$NIXIANG/mod菜单/starry-mod-menu/templates/qyymyxcs_menu_current"
MENU_SO="$NIXIANG/13_scratch/qy426_ndk/libs/arm64-v8a/libstarry_magic.so"
MF_PATCH="$SCRIPT_DIR/patch_qyymyxcs_binary_manifest.py"
ASSEMBLE="$SCRIPT_DIR/starry_424_assemble.py"
# --- TapTap 改包法（现行口径 2026-11-11：包内 TapSDK 类静态可达 ⇒ 静态改 dex，不用运行时 SPI） ---
# 官方证书指纹 = 底包 APK Signing Block v2 第一张证书 DER 的 MD5（星光包是 161fca32…，两者不同）
TAPSIG_MD5="db3cdc54b98052bdbe18bb43abe10d1c"
TAPSIG_PATCH="${TAPSIG_PATCH:-1}"      # 强制 1：菜单层必须带 TapSDK 签名回灌（见下方无条件断言）
# 2026-12-04 事故：默认值曾是 "sign,web"，漏了 sig2（checkSignature 返回值回灌）⇒ 进游戏弹
# 「请通过官方渠道下载游戏」。sig2 把 move-result-object(2 code units) 换成 const-string(3)
# ⇒ 产物正好比漏打版大 4 B（test7 9,610,808 / test8 9,610,804，实测）。
TAPSIG_ONLY="${TAPSIG_ONLY:-sign,web,sig2}"
TAPSIG_TOOL="$SCRIPT_DIR/qy424_tapsdk_patch.py"
MERGE_TOOL="$SCRIPT_DIR/qy426_merge_menu_dex.py"
if [[ "$MENU_LAYER" = "1" ]]; then
  OUT_APK="$OUT_DIR/契约与冒险_${VER}_starry.apk"
else
  OUT_APK="$OUT_DIR/契约与冒险_${VER}_engine.apk"
fi
# 显式覆盖产物名（不改默认分支约定；QY424_OUT_NAME 只给文件名）
[[ -n "${QY424_OUT_NAME:-}" ]] && OUT_APK="$OUT_DIR/${QY424_OUT_NAME}"

APKTOOL="$NIXIANG/01_tools/apktool/apktool"
BT="$NIXIANG/01_tools/android-sdk/build-tools/android-15"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
PY="${PY:-python}"

PASS() { echo "  PASS  $*"; }
FAIL() { echo "  FAIL  $*" >&2; exit 1; }
STEP() { echo; echo "== $* =="; }
md5f() { md5sum "$1" | cut -d' ' -f1; }

if [[ "${STARRY_INSTALL:-0}" != "0" ]]; then
  FAIL "本脚本只出包不装机（装机需单独授权）"
fi

STEP "[0/7] 预检"
if [[ "$TAPSIG_PATCH" = "1" ]]; then
  for f in "$BASE" "$GD_SRC" "$PATCH_PB" "$UPSERT" "$ZIPASM" "$CHKNAMES" "$APKTOOL" "$KS" "$ASSEMBLE" "$MF_PATCH" "$TAPSIG_TOOL" "$MERGE_TOOL" "$MENU_SO"; do
    [[ -f "$f" ]] || FAIL "缺 $f"
  done
else
  for f in "$BASE" "$GD_SRC" "$PATCH_PB" "$UPSERT" "$ZIPASM" "$CHKNAMES" "$APKTOOL" "$KS" "$ASSEMBLE" "$MF_PATCH" "$MENU_SO"; do
    [[ -f "$f" ]] || FAIL "缺 $f"
  done
fi
[[ -x "$BT/zipalign.exe" ]] || FAIL "缺 zipalign"
[[ -f "$BT/apksigner.bat" ]] || FAIL "缺 apksigner.bat"
got="$(md5f "$BASE")"
[[ "$got" == "$BASE_MD5" ]] || FAIL "底包 md5 $got != $BASE_MD5"
PASS "底包 md5 = $BASE_MD5 ($(stat -c %s "$BASE") B)"
if [[ "$TAPSIG_PATCH" = "1" ]]; then
  # 官方证书指纹自证：从底包 v2 签名块取证书 DER 算 MD5，必须等于 TAPSIG_MD5（禁手抄未知值）
  "$PY" - "$BASE" "$TAPSIG_MD5" <<'PY' || FAIL "官方证书指纹与 TAPSIG_MD5 不符"
import hashlib, struct, sys
data = open(sys.argv[1], 'rb').read()
i = data.rfind(b'APK Sig Block 42')
assert i > 0, '无 APK Signing Block'
size = struct.unpack_from('<Q', data, i - 8)[0]
block = data[i + 16 - size - 8:i + 16]
pos, pairs = 8, {}
while pos < len(block) - 24:
    plen = struct.unpack_from('<Q', block, pos)[0]
    pairs[struct.unpack_from('<I', block, pos + 8)[0]] = block[pos + 12:pos + 8 + plen]
    pos += 8 + plen
pair = pairs.get(0x7109871a) or pairs.get(0xf05368c0)
assert pair, '无 v2/v3 pair'
def lp(b, o):
    n = struct.unpack_from('<I', b, o)[0]
    return b[o + 4:o + 4 + n], o + 4 + n
signer = lp(lp(pair, 0)[0], 0)[0]
sd = lp(signer, 0)[0]
sd = sd[:len(sd)]
off = lp(sd, 0)[1]
certs = lp(sd, off)[0]
der = lp(certs, 0)[0]
md5 = hashlib.md5(der).hexdigest()
assert md5 == sys.argv[2], 'BT 证书 MD5 %s != 预期 %s' % (md5, sys.argv[2])
print('  PASS  官方证书 DER %d B md5=%s（= TAPSIG_MD5）' % (len(der), md5))
PY
fi

"$PY" - "$GD_SRC" <<'PY'
import sys
raw = open(sys.argv[1], 'rb').read()
assert not raw.startswith(b'\xef\xbb\xbf'), 'BOM 存在'
assert b'\r\n' not in raw, 'CRLF 存在'
raw.decode('utf-8')
print('  PASS  starry_engine.gd UTF-8 无 BOM / LF（%d B）' % len(raw))
PY

STEP "[1/7] 反编译底包（${DEC}）"
mkdir -p "$WORK"
if [[ ! -d "$DEC" ]]; then
  export PATH="$NIXIANG/01_tools/apktool:$PATH"
  mkdir -p "$(dirname "$DEC")"
  apktool d -f -o "$DEC" "$BASE" >"$WORK/apktool-d.log" 2>&1 || { tail -30 "$WORK/apktool-d.log"; FAIL "apktool d 失败"; }
  PASS "已反编译"
else
  PASS "复用已有反编译目录"
fi
[[ -f "$DEC/assets/assets.sparsepck" ]] || FAIL "反编译产物缺 assets/assets.sparsepck"
[[ -f "$DEC/assets/project.binary" ]] || FAIL "反编译产物缺 assets/project.binary"

STEP "[2/7] 复制 assets 到 ASCII 工作目录"
rm -rf "$AST"
mkdir -p "$AST"
cp -a "$DEC/assets/." "$AST/"
[[ -f "$AST/project.binary" ]] || FAIL "复制后缺 project.binary"
PASS "$(du -sm "$AST" | cut -f1) MB → $AST"

STEP "[3/7] assets 注入（starry_engine.gd + autoload + sparsepck 索引）"
cp -f "$GD_SRC" "$AST/starry_engine.gd"
if "$PY" "$PATCH_PB" "$AST/project.binary" --check >/dev/null 2>&1; then
  PASS "autoload/StarryEngine 已存在"
else
  "$PY" "$PATCH_PB" "$AST/project.binary" | sed 's/^/  /'
  PASS "已追加 autoload/StarryEngine"
fi
"$PY" "$PATCH_PB" "$AST/project.binary" --check | tail -1 | sed 's/^/  /'
"$PY" "$UPSERT" "$WORK" starry_engine.gd project.binary | sed 's/^/  /'

STEP "[4/7] 注入结果静态断言（sparsepck 索引 size/md5 与实物一致）"
"$PY" - "$AST" <<'PY'
import hashlib, struct, sys, os
ast = sys.argv[1]
pck = os.path.join(ast, 'assets.sparsepck')
d = open(pck, 'rb').read()
assert d[:4] in (b'ECFG', b'GDPC'), d[:4]
cnt = struct.unpack_from('<I', d, 0x68)[0]
o = 0x6c
ent = {}
for _ in range(cnt):
    ln = struct.unpack_from('<I', d, o)[0]; o += 4
    path = d[o:o+ln].rstrip(b'\x00').decode('utf-8'); o += ln
    o += 8
    size = struct.unpack_from('<Q', d, o)[0]; o += 8
    md5 = d[o:o+16]; o += 16
    o += 4
    ent[path] = (size, md5)
assert o == len(d), '索引未消费到末尾 %d/%d' % (o, len(d))
print('  sparsepck 条目数 %d' % cnt)
for rel in ('starry_engine.gd', 'project.binary'):
    assert rel in ent, '索引里没有 %s' % rel
    real = open(os.path.join(ast, rel), 'rb').read()
    size, md5 = ent[rel]
    assert size == len(real), '%s size %d != %d' % (rel, size, len(real))
    assert md5 == hashlib.md5(real).digest(), '%s md5 不符' % rel
    print('  PASS  %-22s size=%d md5=%s' % (rel, size, md5.hex()))
PY

if [[ "$MENU_LAYER" = "1" ]]; then
  [[ "$TAPSIG_PATCH" = "1" ]] || FAIL "菜单层必须带 TapSDK 签名回灌（TAPSIG_PATCH=0 已禁用）"
  [[ "$TAPSIG_ONLY" == *sig2* ]] || FAIL "TAPSIG_ONLY 缺 sig2（会弹「请通过官方渠道下载游戏」）：当前=$TAPSIG_ONLY"
fi

STEP "[5/7] 外科 zip 组装"
rm -f "$WORK/surgical.apk"
if [[ "$MENU_LAYER" != "1" ]]; then
  "$PY" "$ZIPASM" "$BASE" "$AST" "$WORK/surgical.apk" starry_engine.gd project.binary assets.sparsepck | sed 's/^/  /'
  PASS "surgical.apk $(stat -c %s "$WORK/surgical.apk") B（仅引擎侧）"
else
  # --- 菜单层：菜单 dex 合并进 classes3.dex（4.26 反安装包特征：不新增 classes4.dex）---
  MENU_DEX="$MENU_TPL/classes4.dex"
  [[ -f "$MENU_DEX" ]] || FAIL "缺菜单 dex: ${MENU_DEX}（先跑 qyymyxcs_build_dex.sh）"
  [[ -f "$MENU_SO" ]] || FAIL "缺 so: ${MENU_SO}（先跑 ndk-build）"
  PASS "菜单 dex 源 = classes4.dex ($(stat -c %s "$MENU_DEX") B)，so = $(stat -c %s "$MENU_SO") B"

  "$PY" - "$BASE" "$WORK/mf_base.xml" <<'PY'
import zipfile, sys
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], 'wb').write(z.read('AndroidManifest.xml'))
PY
  "$PY" "$MF_PATCH" "$WORK/mf_base.xml" "$WORK/mf_new.xml" | sed 's/^/  /'
  PASS "Manifest 补丁完成（$(stat -c %s "$WORK/mf_base.xml") → $(stat -c %s "$WORK/mf_new.xml") B）"

  # --- TapTap 改包法：classes3.dex 内三处最小补丁（不改 so / 不改 Manifest / 不用运行时伪装）---
  TAP_ARGS=()
  if [[ "$TAPSIG_PATCH" = "1" ]]; then
    "$PY" "$TAPSIG_TOOL" --base-apk "$BASE" --work "$WORK/tapsdk_dex" \
      --out "$WORK/classes3_patched.dex" --cert-md5 "$TAPSIG_MD5" --only "$TAPSIG_ONLY" | sed 's/^/  /'
    [[ -f "$WORK/classes3_patched.dex" ]] || FAIL "TapSDK 补丁未产出 classes3.dex"
    PASS "TapSDK 改包法（${TAPSIG_ONLY}）→ classes3.dex $(stat -c %s "$WORK/classes3_patched.dex") B"
  fi
  "$PY" "$MERGE_TOOL" --patched-dex "$WORK/classes3_patched.dex" --menu-dex "$MENU_DEX" \
    --out "$WORK/classes3_merged.dex" --work "$WORK/merge" | sed 's/^/  /'
  [[ -f "$WORK/classes3_merged.dex" ]] || FAIL "菜单 dex 合并未产出 classes3_merged.dex"
  TAP_ARGS=(--replace "classes3.dex=$WORK/classes3_merged.dex")

  "$PY" "$ASSEMBLE" "$BASE" "$WORK/surgical.apk" \
    --add assets/starry_engine.gd="$AST/starry_engine.gd" \
    --replace assets/project.binary="$AST/project.binary" \
    --replace assets/assets.sparsepck="$AST/assets.sparsepck" \
    --replace AndroidManifest.xml="$WORK/mf_new.xml" \
    --add "lib/arm64-v8a/libstarry_magic.so=$MENU_SO" \
    ${TAP_ARGS[@]+"${TAP_ARGS[@]}"} | sed 's/^/  /'
  PASS "surgical.apk $(stat -c %s "$WORK/surgical.apk") B（引擎侧 + 菜单层）"
fi

STEP "[5b/7] 条目名强校验（名字原始字节 / 0x800 flag / CRC / 未改动 md5 / sparsepck 命中率）"
CHANGED_LIST="assets/project.binary assets/assets.sparsepck"
ALLOW_LIST=""
if [[ "$MENU_LAYER" = "1" ]]; then
  CHANGED_LIST="$CHANGED_LIST AndroidManifest.xml"
  CHANGED_LIST="$CHANGED_LIST classes3.dex"
  ALLOW_LIST="--allow=lib/arm64-v8a/libstarry_magic.so"
fi
"$PY" "$CHKNAMES" "$BASE" "$WORK/surgical.apk" $CHANGED_LIST $ALLOW_LIST | sed 's/^/  /'
PASS "surgical.apk 条目名与底包字节一致"

STEP "[6/7] zipalign + apksigner"
rm -f "$WORK/aligned.apk" "$WORK/signed.apk"
"$BT/zipalign.exe" -f -p 4 "$WORK/surgical.apk" "$WORK/aligned.apk" || FAIL "zipalign 失败"
if [[ -n "${JAVA_HOME:-}" ]]; then
  JAVA_HOME_W="$(cygpath -w "$JAVA_HOME")"
else
  JAVA_HOME_W="$(cygpath -w "$(dirname "$(dirname "$(readlink -f "$(command -v java)")")")")"
fi
( export JAVA_HOME="$JAVA_HOME_W"; "$BT/apksigner.bat" sign \
    --ks "$(cygpath -w "$KS")" --ks-key-alias "$KS_ALIAS" \
    --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
    --out "$(cygpath -w "$WORK/signed.apk")" "$(cygpath -w "$WORK/aligned.apk")" ) || FAIL "apksigner 失败"
[[ -f "$WORK/signed.apk" ]] || FAIL "签名产物缺失"
PASS "signed.apk $(stat -c %s "$WORK/signed.apk") B"

STEP "[7/7] 成品断言 + 落盘"
"$PY" - "$WORK/signed.apk" "$BASE" "$MENU_LAYER" "$TAPSIG_PATCH" "$TAPSIG_MD5" "$TAPSIG_ONLY" <<'PY'
import hashlib, sys, zipfile
signed, base, menu, tap = sys.argv[1], sys.argv[2], sys.argv[3] == '1', sys.argv[4] == '1'
CERT = sys.argv[5]
ONLY = sys.argv[6] if len(sys.argv) > 6 else ""
CHANGED = {'assets/starry_engine.gd', 'assets/project.binary', 'assets/assets.sparsepck'}
if menu:
    CHANGED |= {'AndroidManifest.xml', 'classes3.dex'}
z = zipfile.ZipFile(signed); zb = zipfile.ZipFile(base)
n = z.namelist(); nb = zb.namelist()
SIG = {'META-INF/MANIFEST.MF', 'META-INF/STARRY.SF', 'META-INF/STARRY.RSA'}
added = set(n) - set(nb)
assert 'assets/starry_engine.gd' in added, '缺 starry_engine.gd'
ALLOW_ADD = {'assets/starry_engine.gd'} | (set() if not menu else {'lib/arm64-v8a/libstarry_magic.so'})
assert added - ALLOW_ADD <= SIG, '意外新增条目 %r' % (added - ALLOW_ADD - SIG)
if menu:
    assert 'lib/arm64-v8a/libstarry_magic.so' in added, '缺 libstarry_magic.so'
    assert 'classes4.dex' not in added, '4.26 反安装包特征禁止新增 classes4.dex'
    sos = [x for x in n if x.startswith('lib/') and x.endswith('libstarry_magic.so')]
    assert sos == ['lib/arm64-v8a/libstarry_magic.so'], 'so 落位异常 %r' % sos
    print('  PASS  菜单层：菜单 dex 已并入 classes3.dex（无 classes4.dex）+ lib/arm64-v8a/libstarry_magic.so')
assert set(nb) - set(n) == set(), '底包条目丢失 %r' % (set(nb) - set(n))
print('  PASS  条目 %d = 底包 %d + starry_engine.gd + 签名文件 %d' %
      (len(n), len(nb), len(added) - 1))
drift = [x for x in nb if x not in CHANGED and z.read(x) != zb.read(x)]
assert not drift, '未改动条目漂移: %r' % drift[:5]
print('  PASS  条目 %d（底包 %d + starry_engine.gd），其余 %d 条逐字节相同' %
      (len(n), len(nb), len(nb) - len(CHANGED) + 1))
gd = z.read('assets/starry_engine.gd')
assert not gd.startswith(b'\xef\xbb\xbf')
print('  PASS  assets/starry_engine.gd %d B md5=%s' % (len(gd), hashlib.md5(gd).hexdigest()))
pb = z.read('assets/project.binary')
assert b'StarryEngine' in pb and b'*res://starry_engine.gd' in pb
print('  PASS  assets/project.binary %d B 含 autoload/StarryEngine' % len(pb))
pck = z.read('assets/assets.sparsepck')
assert pck.count(b'starry_engine.gd') == 1, 'sparsepck 里 starry_engine.gd 条目异常'
print('  PASS  assets/assets.sparsepck %d B（已回写索引）' % len(pck))
dexs = sorted(x for x in n if x.startswith('classes') and x.endswith('.dex'))
EXPECT_DEX = ['classes.dex', 'classes2.dex', 'classes3.dex']
assert dexs == EXPECT_DEX, dexs
print('  PASS  dex 集合与底包一致：%s' % ','.join(dexs))
if menu:
    d3, b3 = z.read('classes3.dex'), zb.read('classes3.dex')
    assert d3 != b3, 'classes3.dex 与底包逐字节相同（TapSDK/菜单合并没落地）'
    assert b'com/starry/magic/StarryInitProvider' in d3, 'classes3.dex 缺菜单 Provider'
    assert b'com/starry/magic/menu/MenuService' in d3, 'classes3.dex 缺 MenuService'
    assert b'starry_state.txt' in d3, 'classes3.dex 缺 StateMirror 状态文件名'
if tap:
    # dex 字符串池去重：字面量只 1 条，两处 const-string 站点由打补丁工具在 smali 侧断言
    got = d3.count(CERT.encode())
    assert got >= 1, 'classes3.dex 内无官方指纹字面量'
    assert b'com/xmgm/root_jc/android/GodotAndroidPlugin' in d3, 'classes3.dex 缺 root_jc 插件类'
    assert b'com/taptap/sdk/kit/internal/utils/TapSignKit' in d3, 'classes3.dex 缺 TapSignKit'
    assert b'checkSignature' in d3, 'classes3.dex 缺 checkSignature'
    print('  PASS  classes3.dex %d → %d B 已改（官方指纹 %d 处：TapSignKit + root_jc.checkSignature）' % (len(b3), len(d3), got))
    for keep in ('classes.dex', 'classes2.dex'):
        assert z.read(keep) == zb.read(keep), '%s 被意外改动' % keep
print('  PASS  lib/arm64-v8a/libgodot_android.so md5=%s（未动）' %
      hashlib.md5(z.read('lib/arm64-v8a/libgodot_android.so')).hexdigest())
PY
( export JAVA_HOME="$JAVA_HOME_W"; "$BT/apksigner.bat" verify --print-certs "$(cygpath -w "$WORK/signed.apk")" ) > "$WORK/signed.certs.txt" 2>&1 || FAIL "apksigner verify 失败"
grep -q 'CN=StarryMagic' "$WORK/signed.certs.txt" || FAIL "签名主体不是 CN=StarryMagic"
PASS "签名主体 CN=StarryMagic"
"$BT/aapt.exe" dump badging "$WORK/signed.apk" 2>/dev/null | head -2 | sed 's/^/  /'

if [[ "$MENU_LAYER" = "1" ]]; then
STEP "[7b/7] Manifest 差异核对（aapt2 xmltree：只允许 provider + service + 1 条权限）"
"$PY" - "$WORK/signed.apk" "$BASE" "$WORK/mf_new_check.apk" "$(cygpath -w "$BT/aapt2.exe")" <<'PY'
import subprocess, sys, zipfile
signed, base, tmp, aapt2 = sys.argv[1:5]
def tree(apk):
    if apk != signed and apk != base:
        pass
    r = subprocess.run([aapt2, 'dump', 'xmltree', '--file', 'AndroidManifest.xml', apk],
                       capture_output=True, text=True, errors='replace')
    assert r.returncode == 0, r.stderr[-300:]
    return [l.replace(' (line=', ' (line=') for l in r.stdout.splitlines()]
def norm(lines):
    out = set()
    for l in lines:
        l = l.strip()
        import re
        l = re.sub(r' \(line=\d+\)', '', l)
        if l:
            out.add(l)
    return out
a, b = norm(tree(base)), norm(tree(signed))
only_new, only_old = b - a, a - b
assert not only_old, '底包内容丢失: %r' % list(only_old)[:5]
need = ['com.starry.magic.StarryInitProvider',
        'com.xmgame.qiyueandmofa.starryinit',
        'com.starry.magic.menu.MenuService',
        'android.permission.FOREGROUND_SERVICE']
blob = '\n'.join(sorted(only_new))
for k in need:
    assert k in blob, 'Manifest 新增里缺 %s' % k
# 只允许这三类新增：provider 名/authority、service 名、权限名 + stopWithTask 属性
allowed = [k for k in need]
extra = [l for l in only_new if not any(k in l for k in allowed)
         and 'stopWithTask' not in l and 'exported' not in l]
assert not extra, 'Manifest 出现预期外新增: %r' % extra[:5]
print('  PASS  Manifest 差异 = provider/authority + service + FOREGROUND_SERVICE（新增 %d 行，无删除）' % len(only_new))
PY
fi

mkdir -p "$OUT_DIR"
cp -f "$WORK/signed.apk" "$OUT_APK"
PASS "产物 $OUT_APK ($(stat -c %s "$OUT_APK") B, md5 $(md5f "$OUT_APK"))"
echo
echo "DONE  $OUT_APK"
