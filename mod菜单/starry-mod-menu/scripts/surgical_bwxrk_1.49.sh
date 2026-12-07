#!/usr/bin/env bash
# ================================================================
#  保卫向日葵 (com.bwxrk.yqmy.ty4) 1.49 / vc49 — 星光外科组装
#
#  底包：02_apks/保卫向日葵/保卫向日葵_1.49_official_base.apk
#        （2026-12-07 从雷电 emulator-5554 的 /data/app 只读拉取；
#          1,921,691,800 B / md5 6570c3c6eb5d06ee3c3913bd7da239d5）
#
#  本版框架口径（2026-11-11 起）：
#    - 不再使用 runtime 签名伪装（SignSpoof/SignSpoofAppComponentFactory 已删除）
#    - TapTap 签名：改包法静态回灌 TapSignKit.getSign → 官方证书 DER MD5
#    - TapTap 登录：改包法静态把 DefaultTapLoginFragmentProvider.provide 钉到 Web
#    - 菜单入口：StarryInitProvider + MenuService（原 Application 不动）
#
#  手术（其余条目逐字节保真）：
#   1) classes5.dex 新增（星光菜单 Java 桥，bwxrk_build_dex.sh 产）
#   2) classes3.dex 替换为静态补丁版（签名回灌 / 登录恒 Web / 验签门闩恒放行）
#   3) AndroidManifest.xml：+ StarryInitProvider + MenuService + 前台服务权限
#   4) lib/arm64-v8a/libstarry_magic.so 新增（libs_bwxrk 产物）
#   5) lib/arm64-v8a/libc++_shared.so 新增（新 so 的 DT_NEEDED 硬依赖）
#
#  签名：01_tools/starry_release.jks（CN=StarryMagic，alias starry）——禁换（卡密指纹）
#
#  用法:
#    bash scripts/surgical_bwxrk_1.49.sh
#    STARRY_INSTALL=1 SERIAL=emulator-5554 bash ...     # 出包后尝试 adb install -r
#    STARRY_INSTALL_CLEAN=1 SERIAL=emulator-5554 bash ... # 用户确认后卸载重装
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "${SCRIPT_DIR}/.." && pwd)"
# shellcheck source=/dev/null
source "${STARRY_SRC}/../../04_scripts/_common/env.sh"

NIXIANG="${NIXIANG_ROOT}"
GAME="保卫向日葵"
VERSION="1.49"
PKG="com.bwxrk.yqmy.ty4"
AUTHORITY="${PKG}.starryinit"
SERIAL="${SERIAL:-emulator-5554}"

BASE_APK="${BWXRK_BASE_APK:-${NIXIANG}/02_apks/${GAME}/${GAME}_${VERSION}_official_base.apk}"
BASE_MD5_EXPECT="${BWXRK_BASE_MD5:-6570c3c6eb5d06ee3c3913bd7da239d5}"
DEX_ADD_NAME="classes5.dex"
TAP_DEX_NAME="classes3.dex"
SO_SRC="${STARRY_SRC}/libs_bwxrk/arm64-v8a/libstarry_magic.so"
LIBCXX_SRC="${STARRY_SRC}/libs_bwxrk/arm64-v8a/libc++_shared.so"

# 官方证书（1.49 原包 META-INF/C6GAME.RSA 第一张证书 DER，727 B）
CERT_DER_MD5="63e2fa8906a18d0f46b527e2d74760a8"
CERT_DER_SHA256="24086df98a929d28cee1617eee5520a8d19bcc504415650de0c470825e538c12"

OUT_DIR="${NIXIANG}/08_output/${GAME}"
FINAL="${OUT_DIR}/${GAME}_${VERSION}_starry-releaseSigned.apk"
CACHE_DIR="${NIXIANG}/07_patched/${GAME}/surgical_${VERSION}"
PATCHED_TAP_DEX="${CACHE_DIR}/${TAP_DEX_NAME}"

KS="${STARRY_KS:-${NIXIANG}/01_tools/starry_release.jks}"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
CERT_SHA256="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"

JAVA17="${NIXIANG_JAVA17}"
JAVA="$JAVA17/bin/java.exe"; [ -f "$JAVA" ] || JAVA="$JAVA17/bin/java"
APKTOOL_JAR="${APKTOOL_JAR:-${NIXIANG}/01_tools/apktool/apktool.jar}"
AAPT2="${AAPT2:-${NIXIANG_BUILD_TOOLS}/aapt2.exe}"
[ -f "$AAPT2" ] || AAPT2="${NIXIANG_BUILD_TOOLS}/aapt2"
ZIPALIGN="${NIXIANG_ZIPALIGN:-${NIXIANG_BUILD_TOOLS}/zipalign}"
APKSIGNER="${NIXIANG_APKSIGNER:-${NIXIANG_BUILD_TOOLS}/apksigner}"
PY="${NIXIANG_PYTHON:-python}"
if [[ -n "${NIXIANG_JAVA17:-}" ]]; then
  export JAVA_HOME="${NIXIANG_JAVA17}"
  export PATH="${NIXIANG_JAVA17}/bin:${PATH}"
fi
apktool() { "$JAVA" -jar "${APKTOOL_JAR}" "$@"; }

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }

ASCII_ROOT="${TEMP:-${TMPDIR:-/tmp}}"
if command -v cygpath >/dev/null 2>&1; then
  ASCII_ROOT="$(cygpath -u "${ASCII_ROOT}" 2>/dev/null || printf '%s' "${ASCII_ROOT}")"
fi
mkdir -p "${ASCII_ROOT}" "${OUT_DIR}" "${CACHE_DIR}"

[[ -f "${BASE_APK}" ]] || die "缺底包 ${BASE_APK}（BWXRK_BASE_APK=... 覆盖）"
[[ -f "${SO_SRC}" ]] || die "缺 ${SO_SRC}（先跑 04_scripts/保卫向日葵/bwxrk_build_so.sh）"
[[ -f "${LIBCXX_SRC}" ]] || die "缺 ${LIBCXX_SRC}（先跑 bwxrk_build_so.sh）"
[[ -f "${JAVA}" ]] || die "缺 java: ${JAVA}"
[[ -f "${APKTOOL_JAR}" ]] || die "缺 apktool.jar: ${APKTOOL_JAR}"
[[ -x "${ZIPALIGN}" || -f "${ZIPALIGN}" ]] || die "缺 zipalign: ${ZIPALIGN}"
[[ -x "${APKSIGNER}" || -f "${APKSIGNER}" ]] || die "缺 apksigner: ${APKSIGNER}"
[[ -f "${AAPT2}" ]] || die "缺 aapt2: ${AAPT2}"

LOCK_DIR="/tmp/bwxrk_surgical_149.lockdir"
if ! mkdir "${LOCK_DIR}" 2>/dev/null; then
  die "lock ${LOCK_DIR} held（另一个外科进程在跑）"
fi
echo $$ >"${LOCK_DIR}/pid"
WORK=""
cleanup() { [[ -n "${WORK}" && -d "${WORK}" ]] && rm -rf "${WORK}"; rm -rf "${LOCK_DIR}"; }
trap cleanup EXIT
WORK="$(mktemp -d "${ASCII_ROOT}/bwxrk149_surgical.XXXXXX")"
WORKW="$(cygpath -m "${WORK}" 2>/dev/null || printf '%s' "${WORK}")"
MERGED="${WORK}/merged.apk"

echo "[0/6] 菜单模板新鲜度"
bash "${NIXIANG}/04_scripts/_common/menu_tpl_gate.sh" --tpl "${STARRY_SRC}/templates/bwxrk_menu_current" \
  || die "菜单模板过期 ⇒ 先跑 bash 04_scripts/保卫向日葵/bwxrk_build_dex.sh"
DEX6_SRC="${STARRY_SRC}/templates/bwxrk_menu_current/${DEX_ADD_NAME}"
[[ -f "${DEX6_SRC}" ]] || die "缺 ${DEX6_SRC}"

echo "[1/6] 输入检查"
bsize="$(wc -c <"${BASE_APK}" | tr -d ' ')"
bmd5="$(md5f "${BASE_APK}")"
[[ "${bmd5}" == "${BASE_MD5_EXPECT}" ]] || die "底包指纹不符 ${bmd5}（期望 ${BASE_MD5_EXPECT}）"
[[ "$(wc -c <"${SO_SRC}" | tr -d ' ')" -gt 0 ]] || die "so 为空"
for s in 'Toggle_拿全部技能' '[Bwxrk]'; do
  LC_ALL=C grep -aq "$s" "${SO_SRC}" || die "so 缺 ${s}"
done
LC_ALL=C grep -aq 'StarryInitProvider' "${DEX6_SRC}" || die "${DEX_ADD_NAME} 缺 StarryInitProvider"
LC_ALL=C grep -aq 'com/starry/magic/menu/MenuService' "${DEX6_SRC}" || die "${DEX_ADD_NAME} 缺 MenuService"
echo "[check] 底包 ${bsize} B (md5 ${bmd5}) / ${DEX_ADD_NAME} $(wc -c <"${DEX6_SRC}" | tr -d ' ') B / so $(wc -c <"${SO_SRC}" | tr -d ' ') B ok"

echo "[2/6] TapSDK 静态改包法（sign + web + gate）"
_base_tap_md5="$("${PY}" - "${BASE_APK}" "${TAP_DEX_NAME}" <<'PY'
import sys, zipfile, hashlib
z = zipfile.ZipFile(sys.argv[1])
print(hashlib.md5(z.read(sys.argv[2])).hexdigest())
PY
)"
_cache_ok=0
if [[ -f "${PATCHED_TAP_DEX}" && -f "${CACHE_DIR}/.tap_src_md5" ]]; then
  [[ "$(cat "${CACHE_DIR}/.tap_src_md5")" == "${_base_tap_md5}:${CERT_DER_MD5}" ]] && _cache_ok=1
fi
if [[ "${_cache_ok}" == "1" ]]; then
  echo "  缓存命中 ${PATCHED_TAP_DEX}"
else
  "${PY}" "${NIXIANG}/04_scripts/契约与冒险英雄传说/qy424_tapsdk_patch.py" \
    --base-apk "${BASE_APK}" \
    --work "${WORKW}/tap_patch" \
    --out "${PATCHED_TAP_DEX}" \
    --cert-md5 "${CERT_DER_MD5}" \
    --only sign,web,gate \
    --keep-smali \
    || die "TapSDK 静态补丁失败"
  printf '%s:%s\n' "${_base_tap_md5}" "${CERT_DER_MD5}" > "${CACHE_DIR}/.tap_src_md5"
fi
[[ -f "${PATCHED_TAP_DEX}" ]] || die "缺 ${PATCHED_TAP_DEX}"

# 补丁落地断言（结构化 smali 侧，不靠 grep 二进制）
_tap_smali="${WORK}/tap_patch/smali"
if [[ -d "${_tap_smali}" ]]; then
  grep -q "const-string p1, \"${CERT_DER_MD5}\"" "${_tap_smali}/com/taptap/sdk/kit/internal/utils/TapSignKit.smali" \
    || die "TapSignKit.getSign 未回灌官方指纹"
  "${PY}" - "${_tap_smali}/com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali" <<'PY' \
    || die "DefaultTapLoginFragmentProvider 未钉到 Web"
import sys
t = open(sys.argv[1], encoding='utf-8').read()
anchor = "    aget v2, v3, v2\n\n    const/4 v2, 0x3\n"
if t.count(anchor) != 1:
    raise SystemExit('web anchor count=%d' % t.count(anchor))
PY
  grep -q "const/4 v0, 0x1" "${_tap_smali}/com/taptap/sdk/initializer/repository/GatekeeperRepository.smali" \
    || die "GatekeeperRepository 门闩未恒 true"
fi
LC_ALL=C grep -aq "${CERT_DER_MD5}" "${PATCHED_TAP_DEX}" || die "补丁 dex 内无官方指纹字面量"
echo "  ✓ ${TAP_DEX_NAME} $(wc -c <"${PATCHED_TAP_DEX}" | tr -d ' ') B md5 $(md5f "${PATCHED_TAP_DEX}")"

echo "[3/6] Manifeset（+StarryInitProvider +MenuService；原 Application 不动）"
MF_CACHE="${CACHE_DIR}/AndroidManifest_${VERSION}.xml"
if [[ ! -f "${MF_CACHE}" ]]; then
  apktool d -f -s --no-assets -o "${WORKW}/mf_dec" "${BASE_APK}" >"${WORK}/apktool_d.log" 2>&1 \
    || { tail -30 "${WORK}/apktool_d.log" >&2; die "apktool d 失败"; }
  "${PY}" - "${WORKW}/mf_dec/AndroidManifest.xml" "${AUTHORITY}" <<'PY' || die "manifest 注入失败"
import sys
from pathlib import Path
p = Path(sys.argv[1]); authority = sys.argv[2]
t = p.read_text(encoding='utf-8')
if 'SignSpoofAppComponentFactory' in t:
    raise SystemExit('底包/缓存仍引用已删除的 SignSpoofAppComponentFactory')
perms = []
if 'android.permission.SYSTEM_ALERT_WINDOW' not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if 'android.permission.FOREGROUND_SERVICE_SPECIAL_USE' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find('<uses-permission')
    if i < 0:
        raise SystemExit('no <uses-permission> in manifest')
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if 'com.starry.magic.StarryInitProvider' not in t:
    prov = '''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % authority
    t = t.replace('</application>', prov + '\n    </application>', 1)
if 'com.starry.magic.menu.MenuService' not in t:
    svc = '''
        <service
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
    t = t.replace('</application>', svc + '\n    </application>', 1)
p.write_text(t, encoding='utf-8')
print('  manifest patched: provider+service+perms，application@name 零改动')
PY
  apktool b -f "${WORKW}/mf_dec" -o "${WORKW}/mf_only.apk" >"${WORK}/apktool_b.log" 2>&1 \
    || { tail -30 "${WORK}/apktool_b.log" >&2; die "apktool b 失败"; }
  "${PY}" - "${WORKW}/mf_only.apk" "${MF_CACHE}" <<'PY' || die "提取二进制 manifest 失败"
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], 'wb').write(z.read('AndroidManifest.xml'))
PY
else
  echo "  缓存命中 ${MF_CACHE}"
fi
[[ -f "${MF_CACHE}" ]] || die "缺 ${MF_CACHE}"
[[ "$(wc -c <"${MF_CACHE}" | tr -d ' ')" -gt 1000 ]] || die "manifest 缓存异常"

echo "[4/6] 二进制 Manifest 回读校验（aapt2）"
"${PY}" - "${MF_CACHE}" "${WORKW}/mf_check.apk" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[2], 'w')
i = zipfile.ZipInfo('AndroidManifest.xml')
i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], 'rb').read())
z.close()
PY
"${AAPT2}" dump xmltree --file AndroidManifest.xml "${WORKW}/mf_check.apk" >"${WORK}/tree_new.txt" 2>/dev/null \
  || die "aapt2 无法解析新 manifest"
for need in \
  "com.starry.magic.StarryInitProvider" \
  "com.starry.magic.menu.MenuService" \
  "android.permission.FOREGROUND_SERVICE_SPECIAL_USE"; do
  grep -q "$need" "${WORK}/tree_new.txt" || die "新 manifest 缺 $need"
done
grep -q "SignSpoof" "${WORK}/tree_new.txt" && die "新 manifest 含已删除的 SignSpoof"
echo "  manifest ok（provider/service/权限均在，无 SignSpoof）"

echo "[5/6] surgical zip merge（manifest + classes3 替换 + classes5/so/libc++ 新增）"
"${PY}" - "${BASE_APK}" "${MF_CACHE}" "${PATCHED_TAP_DEX}" "${DEX6_SRC}" "${DEX_ADD_NAME}" \
  "${TAP_DEX_NAME}" "${SO_SRC}" "${LIBCXX_SRC}" "${MERGED}" <<'PY'
import os, sys, zipfile

orig, mf, tapdex, dex_src, dex_name, tap_name, so, libcxx, out = sys.argv[1:10]

REPL = {
    'AndroidManifest.xml': mf,
    tap_name: tapdex,
}
ADD = {dex_name: dex_src}

def is_sig(name):
    u = name.upper()
    if u == 'META-INF/MANIFEST.MF':
        return True
    return name.startswith('META-INF/') and u.endswith(('.SF', '.RSA', '.DSA', '.EC'))

zin = zipfile.ZipFile(orig, 'r')
names = set(zin.namelist())
if dex_name in names:
    sys.exit('底包已含 %s（重复注入嫌疑）' % dex_name)
if tap_name not in names:
    sys.exit('底包缺 %s' % tap_name)

SO_ENTRY = 'lib/arm64-v8a/libstarry_magic.so'
if SO_ENTRY in names:
    REPL[SO_ENTRY] = so
else:
    ADD[SO_ENTRY] = so

CXX_ENTRY = 'lib/arm64-v8a/libc++_shared.so'
if CXX_ENTRY in names:
    print('  底包自带 %s（%d B）→ 不覆盖' % (CXX_ENTRY, zin.getinfo(CXX_ENTRY).file_size))
else:
    ADD[CXX_ENTRY] = libcxx
    print('  底包缺 %s → 注入 %d B' % (CXX_ENTRY, os.path.getsize(libcxx)))

for k in REPL:
    if k not in names:
        sys.exit('底包缺条目 %s' % k)

n_sig = copied = replaced = 0
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, allowZip64=True) as zout:
    for item in zin.infolist():
        n = item.filename
        if is_sig(n):
            n_sig += 1
            continue
        zi = zipfile.ZipInfo(n, date_time=item.date_time)
        zi.external_attr = item.external_attr
        zi.internal_attr = item.internal_attr
        zi.create_system = item.create_system
        zi.comment = item.comment
        zi.compress_type = item.compress_type
        if n in REPL:
            zout.writestr(zi, open(REPL[n], 'rb').read())
            replaced += 1
            continue
        zout.writestr(zi, zin.read(n))
        copied += 1
    for n, p in sorted(ADD.items()):
        zi = zipfile.ZipInfo(n, date_time=(2026, 12, 7, 0, 0, 0))
        zi.external_attr = 0o100644 << 16
        zi.create_system = 3
        zi.compress_type = zipfile.ZIP_DEFLATED
        zout.writestr(zi, open(p, 'rb').read())

z2 = zipfile.ZipFile(out, 'r')
bad = []
for n in names:
    if n in REPL or is_sig(n):
        continue
    a, b = zin.getinfo(n), z2.getinfo(n)
    if a.CRC != b.CRC or a.file_size != b.file_size:
        bad.append(n)
if bad:
    sys.exit('passthrough mismatch (%d entries), first=%s' % (len(bad), bad[0]))
print('  entries: orig=%d copied=%d replaced=%d added=%d dropped_sig=%d'
      % (len(names), copied, replaced, len(ADD), n_sig))
print('  replaced: %s' % ','.join(sorted(REPL)))
print('  added   : %s' % ','.join(sorted(ADD)))
print('  passthrough CRC verified: %d entries' % copied)
print('  out size = %d B' % os.path.getsize(out))
PY

echo "[6/6] zipalign + apksigner + 校验"
"${ZIPALIGN}" -f -p 4 "${MERGED}" "${WORK}/aligned.apk" || die "zipalign failed"
rm -f "${MERGED}"
rm -f "${FINAL}"
"${APKSIGNER}" sign \
  --ks "${KS}" --ks-key-alias "${KS_ALIAS}" \
  --ks-pass "pass:${KS_PASS}" --key-pass "pass:${KS_PASS}" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "${WORK}/final.apk" "${WORK}/aligned.apk" || die "apksigner failed"
rm -f "${WORK}/aligned.apk"
cp -f "${WORK}/final.apk" "${FINAL}"

"${APKSIGNER}" verify --print-certs "${FINAL}" >"${WORK}/certs.txt" 2>&1 || true
LC_ALL=C grep -qi "${CERT_SHA256}" "${WORK}/certs.txt" || die "签发证书 SHA-256 不符"

"${PY}" - "${FINAL}" "${BASE_APK}" "${SO_SRC}" "${DEX6_SRC}" "${PATCHED_TAP_DEX}" \
  "${DEX_ADD_NAME}" "${TAP_DEX_NAME}" "${AAPT2}" "${CERT_DER_MD5}" <<'PY'
import sys, zipfile, hashlib, os, subprocess
apk, base, so, dex_src, tapdex, dex_name, tap_name, aapt2, cert_md5 = sys.argv[1:10]
md5b = lambda b: hashlib.md5(b).hexdigest()
z = zipfile.ZipFile(apk)
bz = zipfile.ZipFile(base)

in_so = md5b(z.read('lib/arm64-v8a/libstarry_magic.so'))
assert in_so == md5b(open(so, 'rb').read()), 'so md5 mismatch %s' % in_so
assert 'lib/arm64-v8a/libc++_shared.so' in z.namelist(), 'libc++_shared.so 缺失'

d = z.read(dex_name)
for s in (b'StarryInitProvider', b'com/starry/magic/menu/MenuService',
          b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/ota/StarryNativeLoad'):
    assert s in d, '%s missing %s' % (dex_name, s.decode())
assert md5b(d) == md5b(open(dex_src, 'rb').read()), '%s 与模板不一致' % dex_name

t = z.read(tap_name)
assert cert_md5.encode() in t, '%s 内无官方指纹' % tap_name
assert md5b(t) == md5b(open(tapdex, 'rb').read()), '%s 与补丁产物不一致' % tap_name

# 零号篡改：libil2cpp.so 必须与底包逐字节相同
assert md5b(z.read('lib/arm64-v8a/libil2cpp.so')) == md5b(bz.read('lib/arm64-v8a/libil2cpp.so')), \
    'libil2cpp.so 被改动'

# 已删除的运行时签名伪装不得复活
for n in z.namelist():
    if n.endswith('.dex'):
        assert b'SignSpoof' not in z.read(n), '%s 含 SignSpoof' % n

os.makedirs('/tmp/bwxrk_mfchk', exist_ok=True)
mfx = '/tmp/bwxrk_mfchk/mf_149.zip'
with zipfile.ZipFile(mfx, 'w', zipfile.ZIP_DEFLATED) as wz:
    wi = zipfile.ZipInfo('AndroidManifest.xml')
    wi.compress_type = zipfile.ZIP_DEFLATED
    wz.writestr(wi, z.read('AndroidManifest.xml'))
r = subprocess.run([aapt2, 'dump', 'xmltree', '--file', 'AndroidManifest.xml', mfx],
                   capture_output=True, text=True)
assert r.returncode == 0, 'aapt2 dump 失败: %s' % r.stderr[-300:]
tree = r.stdout
for s in ('com.starry.magic.StarryInitProvider', 'com.starry.magic.menu.MenuService',
          'android.permission.FOREGROUND_SERVICE_SPECIAL_USE'):
    assert s in tree, 'manifest 缺 %s' % s
assert 'SignSpoof' not in tree
print('  包内校验 ok: so md5=%s / %s / %s / libil2cpp 未改 / manifest 无 SignSpoof'
      % (in_so, dex_name, tap_name))
PY

fsize="$(wc -c <"${FINAL}" | tr -d ' ')"
echo "[done] ${FINAL} (${fsize} B, md5 $(md5f "${FINAL}"), sha256 $(sha256f "${FINAL}"))"

if [[ "${STARRY_INSTALL_CLEAN:-0}" == "1" ]]; then
  echo "[install] clean → ${SERIAL}（卸载重装，会清应用数据）"
  bash "${NIXIANG}/04_scripts/_common/install_starry_apk.sh" --apk "${FINAL}" --pkg "${PKG}" \
    --so-tag '[Bwxrk]' --game-id bwxrk --clean || die "install_starry_apk --clean 失败"
  exit 0
fi

if [[ "${STARRY_INSTALL:-0}" == "1" ]]; then
  echo "[install] 同签覆盖尝试 → ${SERIAL}"
  adb -s "${SERIAL}" install -r --no-incremental "${FINAL}" || {
    echo "WARN: adb install -r 失败（多为异签名）。未做任何卸载；需用户确认后加 STARRY_INSTALL_CLEAN=1。" >&2
    exit 3
  }
  echo "done → ${FINAL}"
  exit 0
fi

echo "skip install（STARRY_INSTALL=1 SERIAL=... 装机；STARRY_INSTALL_CLEAN=1 卸载重装）"
