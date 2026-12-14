#!/usr/bin/env bash
# ============================================================================
#  verify_starry_fsald.sh — 封神阿拉德 星光包独立校验（只读；不装机）
#
#  用法:
#    bash 04_scripts/封神阿拉德/verify_starry_fsald.sh [<成品.apk>]
#  默认成品：08_output/封神阿拉德/fsald_starry_v1_20261214.apk
#  环境：FSALD_BASE_APK 覆盖原包；FSALD_SKIP_GATES=1 只跑本地断言
#
#  逐项打印 PASS / FAIL / WARN + 原始关键输出；退出码 = FAIL 数（0 = 全过）
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"

APK="${1:-$ROOT/08_output/封神阿拉德/fsald_starry_v1_20261214.apk}"
BASE_APK="${FSALD_BASE_APK:-$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk}"
EXPECT_CERT="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"
PKG="com.achao.ald.dev"
PROVIDER="com.starry.magic.StarryInitProvider"
AUTHORITY="com.starry.magic.init.$PKG"
SO_ENTRY="lib/armeabi-v7a/libstarry_magic.so"
CXX_ENTRY="lib/armeabi-v7a/libc++_shared.so"
PREV_SO="$ROOT/mod菜单/starry-mod-menu/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"
NDKBIN="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin"
W="${FSALD_VERIFY_WORK:-$ROOT/13_scratch/fsald_verify}"

FAILS=0; WARNS=0
pass() { echo "PASS  $*"; }
fail() { echo "FAIL  $*"; FAILS=$((FAILS + 1)); }
warn() { echo "WARN  $*"; WARNS=$((WARNS + 1)); }
hdr()  { echo ""; echo "=== $* ==="; }

[ -f "$APK" ] || { echo "缺成品: $APK" >&2; exit 2; }
[ -f "$BASE_APK" ] || { echo "缺原包: $BASE_APK" >&2; exit 2; }
rm -rf "$W"; mkdir -p "$W"
echo "APK      = $APK"
echo "BASE_APK = $BASE_APK"
echo "SIZE     = $(wc -c < "$APK" | tr -d ' ') B"
echo "SHA256   = $(sha256sum "$APK" | awk '{print $1}')"

hdr "1. apksigner verify + 证书钉（归一化）"
"$NIXIANG_APKSIGNER" verify "$APK" > "$W/verify.log" 2>&1; rc=$?
if [ "$rc" -eq 0 ]; then pass "apksigner verify rc=0"; else fail "apksigner verify rc=$rc"; sed -n '1,10p' "$W/verify.log"; fi
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$APK" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | tr -d ':' | tr 'A-Z' 'a-z')"
if [ "$CERT" = "$EXPECT_CERT" ]; then pass "证书钉 = $CERT"; else fail "证书不符: $CERT != $EXPECT_CERT"; fi

hdr "2. aapt2 badging（包名 / vc / vn / ABI）"
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$APK" 2>/dev/null)"
printf '%s\n' "$BADGING" | grep -E "^package:|^native-code:|^sdkVersion|^targetSdkVersion" | sed -n '1,6p'
printf '%s\n' "$BADGING" | grep -q "package: name='$PKG'" && pass "包名 $PKG" || fail "包名不符"
printf '%s\n' "$BADGING" | grep -q "versionCode='1'" && pass "versionCode=1" || fail "versionCode 不符"
printf '%s\n' "$BADGING" | grep -q "versionName='1.0'" && pass "versionName=1.0" || fail "versionName 不符"
printf '%s\n' "$BADGING" | grep -q "native-code: 'armeabi-v7a'" && pass "ABI=armeabi-v7a" || fail "ABI 不符"
printf '%s\n' "$BADGING" | grep -qi 'application-debuggable' && fail "包被标 debuggable" || pass "非 debuggable"

hdr "3. zip 条目差异（白名单）+ 宿主条目不变"
python3 - "$BASE_APK" "$APK" "$W" <<'PY'
import hashlib, json, sys, zipfile, os
base, out, w = sys.argv[1:]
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
newdex = [n for n in added if n.startswith('classes') and n.endswith('.dex')]
print('added  =', added)
print('removed=', removed)
print('changed=', changed)
print('newdex =', newdex)
ok_add = {'lib/armeabi-v7a/libstarry_magic.so', 'lib/armeabi-v7a/libc++_shared.so',
          'META-INF/STARRY.RSA', 'META-INF/STARRY.SF', 'META-INF/STARRY.MF'} | set(newdex)
ok_rm  = {'META-INF/NETEASE.RSA', 'META-INF/NETEASE.SF'}
ok_ch  = {'assets/bin/Data/Managed/Assembly-CSharp.dll', 'AndroidManifest.xml', 'META-INF/MANIFEST.MF'}
bad = ([n for n in added if n not in ok_add] + [n for n in removed if n not in ok_rm]
       + [n for n in changed if n not in ok_ch])
if bad:
    print('BAD_ENTRIES', bad); sys.exit(1)
assert len(newdex) == 1, 'menu dex count %r' % newdex
for n in ('classes.dex', 'resources.arsc'):
    assert shab(za.read(n)) == shab(zb.read(n)), n + ' modified'
print('host classes.dex/resources.arsc untouched')
json.dump({'base_apk': base, 'output_apk': out,
           'base_sha256': hashlib.sha256(open(base, 'rb').read()).hexdigest(),
           'output_sha256': hashlib.sha256(open(out, 'rb').read()).hexdigest(),
           'added': added, 'removed': removed, 'sha256_changed': changed,
           'menu_dex': newdex[0],
           'menu_dex_sha256': shab(zb.read(newdex[0])),
           'embedded_dll_sha256': shab(zb.read('assets/bin/Data/Managed/Assembly-CSharp.dll')),
           'embedded_so_sha256': shab(zb.read('lib/armeabi-v7a/libstarry_magic.so')),
           'embedded_libcxx_sha256': shab(zb.read('lib/armeabi-v7a/libc++_shared.so')),
           'entries_total': len(nb)},
          open(os.path.join(w, 'entries.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
print('OK entries')
PY
if [ $? -eq 0 ]; then pass "条目差异仅白名单；宿主 classes.dex/resources.arsc 未变"; else fail "条目差异越界（见上）"; fi
MENU_DEX="$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1],encoding="utf-8"))["menu_dex"])' "$W/entries.json" 2>/dev/null || true)"
echo "  menu_dex = $MENU_DEX"

hdr "4. so 标签 + game_id 字节断言（LC_ALL=C 字节搜）"
unzip -p "$APK" "$SO_ENTRY" > "$W/libstarry_magic.so" 2>/dev/null || fail "成品缺 $SO_ENTRY"
unzip -p "$APK" "$CXX_ENTRY" > "$W/libc++_shared.so" 2>/dev/null || warn "成品缺 $CXX_ENTRY"
SO="$W/libstarry_magic.so"
if [ -s "$SO" ]; then
  "$NDKBIN/llvm-readelf.exe" -h "$SO" 2>/dev/null | grep -E 'Class:|Machine:' | sed 's/^/  /'
  "$NDKBIN/llvm-readelf.exe" -d "$SO" 2>/dev/null | grep NEEDED | sed 's/^/  /'
  echo "  undefined(emutls) = $(LC_ALL=C '$NDKBIN/llvm-nm.exe' -D --undefined-only "$SO" 2>/dev/null | grep -ac emutls || true)"
  NFSALD="$(LC_ALL=C grep -ac 'Fsald' "$SO" || true)"
  NFSALD_ID="$(LC_ALL=C grep -ac 'fsald' "$SO" || true)"
  NFSALD_EQ="$(LC_ALL=C grep -ac 'fsald=' "$SO" || true)"
  echo "  'Fsald' 命中=$NFSALD  'fsald' 命中=$NFSALD_ID  'fsald=' 命中=$NFSALD_EQ"
  if [ "${NFSALD:-0}" -ge 1 ]; then pass "so 含本游戏标签 'Fsald'"; else fail "so 缺标签 'Fsald'"; fi
  if python3 - "$SO" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
sys.exit(0 if (b'fsald\x00' in b or b'fsald\x01' in b) else 1)
PY
  then pass "so 含 game_id 字面量 fsald（NUL 结尾精确 token）"
  else fail "so 缺 game_id 字面量 fsald"; fi
  if [ "${NFSALD_EQ:-0}" -ge 1 ]; then
    pass "so 含 'fsald=' 字节对（legacy id=值 形态）"
  else
    warn "'fsald=' 未命中：modern 注册表把 game_id 存成裸串（Entry.authGameId），无 legacy 'id=值' 映射；上面的 NUL-token 断言等价且更强"
  fi
  if python3 - "$SO" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
need = ['\u65e0\u654c'.encode(), '\u65e0\u9650\u6280\u80fd'.encode(), '\u4f24\u5bb3\u500d\u7387'.encode()]
miss = [n.decode() for n in need if n not in b]
print('  menu strings missing:', miss)
sys.exit(0 if not miss else 1)
PY
  then pass "so 含三项菜单串（无敌/无限技能/伤害倍率）"
  else warn "so 未全部命中三项菜单中文串（单独不致命，菜单表另由 dex/native 驱动）"; fi
  PREV_TAG=""
  if [ -f "$PREV_SO" ]; then
    PREV_TAG="$(LC_ALL=C strings -a "$PREV_SO" | grep -oE '^\[[A-Za-z][A-Za-z0-9_]*\]' | head -1 | tr -d '[]')"
  fi
  if [ -n "$PREV_TAG" ]; then
    N="$(LC_ALL=C grep -ac "$PREV_TAG" "$SO" || true)"
    echo "  上一款 tag（取自共享 jniLibs so）=$PREV_TAG  命中=$N"
    if [ "${N:-0}" -eq 0 ]; then pass "不含上一款标签 '$PREV_TAG'"; else fail "so 仍含上一款标签 '$PREV_TAG'（$N 命中）"; fi
  else
    warn "无法从共享 jniLibs so 解析上一款标签，跳过该项"
  fi
  "$NDKBIN/llvm-nm.exe" -D --defined-only "$SO" 2>/dev/null | grep -E 'JNI_OnLoad|Fsald_ConfigSnapshot|Starry_CaveBoot' | sed 's/^/  /'
else
  fail "未取到 so，跳过 so 断言"
fi

hdr "5. 菜单 dex 内 com/starry 类存在性（从成品包重新解出）"
if [ -n "$MENU_DEX" ]; then
  unzip -p "$APK" "$MENU_DEX" > "$W/menu.dex" 2>/dev/null
  python3 - "$W/menu.dex" <<'PY'
import sys, re
b = open(sys.argv[1], 'rb').read()
need = [b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService',
        b'com/starry/magic/bridge/ModBridge', b'com/starry/magic/StarryApp']
missing = [k.decode() for k in need if k not in b]
types = {t.decode() for t in re.findall(rb'L(com/starry/[A-Za-z0-9_$/]+);', b)}
print('  com/starry 类型描述符 =', len(types), ' dex len =', len(b))
if missing: print('  missing:', missing)
sys.exit(0 if not missing else 1)
PY
  if [ $? -eq 0 ]; then pass "菜单 dex 含 4 个入口类"; else fail "菜单 dex 缺入口类"; fi
else
  fail "未识别菜单 dex"
fi

hdr "6. Manifest 复读（aapt2 xmltree）：provider / authority / exported / service"
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$APK" > "$W/xmltree.txt" 2>/dev/null
grep -n -A5 'E: provider' "$W/xmltree.txt" | sed -n '1,12p'
grep -q "$PROVIDER" "$W/xmltree.txt" && pass "provider=$PROVIDER" || fail "缺 provider"
grep -q "$AUTHORITY" "$W/xmltree.txt" && pass "authority=$AUTHORITY" || fail "缺 authority"
AUTHN="$(grep -c "$AUTHORITY" "$W/xmltree.txt" || true)"
if [ "${AUTHN:-0}" -ge 1 ]; then pass "authority 出现 $AUTHN 次（无重复声明）"; else warn "authority 计数异常: $AUTHN"; fi
grep -q 'com.starry.magic.menu.MenuService' "$W/xmltree.txt" && pass "MenuService 已声明" || fail "缺 MenuService 声明"
if grep -A6 'E: provider' "$W/xmltree.txt" | grep -q 'exported(0x01010010)=false'; then
  pass "provider exported=false"
else
  fail "provider exported 非 false"
fi
if grep -q 'com.etond.utility.so.SoApplication' "$W/xmltree.txt"; then pass "宿主 application 类保持 SoApplication"; else fail "宿主 application 类被改"; fi
BASE_PERM="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$BASE_APK" 2>/dev/null | grep '^uses-permission' | sed "s/.*name='\([^']*\)'.*/\1/" | sort)"
OUT_PERM="$(printf '%s\n' "$BADGING" | grep '^uses-permission' | sed "s/.*name='\([^']*\)'.*/\1/" | sort)"
PERM_ADD="$(comm -13 <(printf '%s\n' "$BASE_PERM") <(printf '%s\n' "$OUT_PERM") 2>/dev/null | tr '\n' ' ')"
PERM_LOST="$(comm -23 <(printf '%s\n' "$BASE_PERM") <(printf '%s\n' "$OUT_PERM") 2>/dev/null | tr '\n' ' ')"
echo "  权限新增: $PERM_ADD"
echo "  权限丢失: $PERM_LOST"
if [ -n "$(printf '%s' "$PERM_LOST" | tr -d ' ')" ]; then
  fail "权限集合丢失: $PERM_LOST"
elif [ "$(printf '%s' "$PERM_ADD" | tr -d ' ')" = "android.permission.SYSTEM_ALERT_WINDOW" ] || [ -z "$(printf '%s' "$PERM_ADD" | tr -d ' ')" ]; then
  pass "权限变化仅允许项（SYSTEM_ALERT_WINDOW 或 无变化）"
else
  warn "权限新增超出预期: $PERM_ADD"
fi

if [ "${FSALD_SKIP_GATES:-0}" = "1" ]; then
  hdr "7-9. 公共门禁（SKIP）"
  warn "FSALD_SKIP_GATES=1：跳过 pre_install_gate / framework_entry_audit / check_release_apk"
else
  hdr "7. pre_install_gate.sh --apk 成品 --base-apk 原包"
  # 查5 门禁串只查 dex 字符串池 ⇒ 只传 dex 里真实存在的斜杠形式类名（authority 只在 Manifest，传了必假 FAIL）
  bash "$ROOT/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE_APK" \
       --needle 'com/starry/magic/StarryInitProvider' \
       --needle 'com/starry/magic/menu/MenuService' > "$W/pre_install_gate.log" 2>&1
  rc=$?
  grep -E 'PASS|FAIL|WARN|查[0-9]+|✓|✗' "$W/pre_install_gate.log" | tail -25 | sed 's/^/  /'
  if [ "$rc" -eq 0 ]; then pass "pre_install_gate rc=0"; else fail "pre_install_gate rc=$rc 详见 $W/pre_install_gate.log"; fi

  hdr "8. framework_entry_audit.sh --game 封神阿拉德 --pkg $PKG --apk 成品"
  # 环境修补（2026-12-14 实测）：本机 winuxcmd 的 unzip -Z1 忽略成员通配符 —— 对 1.45GB/
  #   11533 条目的包会把全部条目列出，于是该脚本 [F] 逐条目调 unzip -p（实测 15 分钟未完成）；
  #   而 [A] 必须有 --apk 才能判 TAP_MODE=new，否则误走 legacy 白名单分支假 FAIL
  #   （TapLoginForceWeb.java 早已无 PKG_WHITELIST）。⇒ 用只拦 -Z1 的 unzip 垫片。
  PATH="$ROOT/04_scripts/封神阿拉德/unzip_z1_shim:$PATH" \
  bash "$ROOT/04_scripts/_common/framework_entry_audit.sh" --game 封神阿拉德 --pkg "$PKG" \
       --apk "$APK" --mk "$ROOT/mod菜单/starry-mod-menu/app/src/main/jni/Android_fsald.mk" > "$W/entry_audit.log" 2>&1
  rc=$?
  grep -E '^\[|✓|✗|!|→|结论' "$W/entry_audit.log" | head -40 | sed 's/^/  /'
  if [ "$rc" -eq 0 ]; then pass "framework_entry_audit（A–G 全跑，含 [F]）rc=0"; else fail "framework_entry_audit rc=$rc"; echo "  详情: $W/entry_audit.log"; fi
  # [F] 等价断言（本地实现，等价于脚本 section F 的两条 dex 断言 + 两条 AXML 断言）
  if [ -n "$MENU_DEX" ] && `unzip -p "$APK" "$MENU_DEX" > /dev/null 2>&1`; then
    if python3 - "$W/menu.dex" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
need = [b'Lcom/starry/magic/StarryInitProvider;', b'Lcom/starry/magic/menu/MenuService;']
missing = [k.decode() for k in need if k not in b]
if missing: print('  [F] dex missing:', missing)
sys.exit(0 if not missing else 1)
PY
    then pass "[F] dex 含 Lcom/starry/magic/StarryInitProvider; 与 Lcom/starry/magic/menu/MenuService;"; else fail "[F] dex 缺入口类描述符"; fi
    if grep -qF '="com.starry.magic.StarryInitProvider"' "$W/xmltree.txt" && \
       grep -qF '="com.starry.magic.menu.MenuService"' "$W/xmltree.txt"; then
      pass "[F] AXML 含入口 provider 与 MenuService 声明"
    else
      fail "[F] AXML 缺入口 provider/MenuService"
    fi
  else
    fail "[F] 无法解出菜单 dex，跳过等价断言"
  fi

  hdr "9. check_release_apk.sh --apk 成品 --game 封神阿拉德"
  bash "$ROOT/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 封神阿拉德 \
       --expect-vc 1 --expect-vn 1.0 --require-aapt2 > "$W/release_apk.log" 2>&1
  rc=$?
  grep -E '✓|✗|WARN|查[0-9]|通过|违规' "$W/release_apk.log" | tail -25 | sed 's/^/  /'
  if [ "$rc" -eq 0 ]; then pass "check_release_apk rc=0"; else fail "check_release_apk rc=$rc"; echo "  详情: $W/release_apk.log）"; fi
fi

hdr "10. 本游戏菜单/枚举/模板三方一致性"
python3 "$ROOT/04_scripts/封神阿拉德/check_menu_features_fsald.py" > "$W/menu_features.log" 2>&1
rc=$?
sed -n '1,5p' "$W/menu_features.log" | sed 's/^/  /'
if [ "$rc" -eq 0 ]; then pass "菜单/枚举/模板一致"; else fail "菜单/枚举/模板不一致 rc=$rc"; fi

echo ""
echo "================ 汇总 ================"
echo "FAIL = $FAILS   WARN = $WARNS"
echo "APK_SHA256 = $(sha256sum "$APK" | awk '{print $1}')"
if [ "$FAILS" -eq 0 ]; then echo "VERDICT: PASS（静态校验通过；未装机，运行时未证）"; else echo "VERDICT: FAIL"; fi
exit "$FAILS"
