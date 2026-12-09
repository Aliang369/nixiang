#!/usr/bin/env bash
# script-policy: {"purpose":"斗破苍穹：巅峰对决（com.djcqo.my / 第三方 Lark 门禁改包）去卡密激活：只把 classes8.dex 的 HostLib.isTaskSuccess()Z 改成恒 true，宿主不再拉起 Lark 激活插件；其余条目逐字节不动","inputs":"02_apks/斗破苍穹：巅峰对决.apk（md5 6d2276496ce2d14384cea834bb284a82）、01_tools/aosp_testkey/testkey.p12（AOSP 公开测试密钥，与底包同证书）","outputs":"08_output/斗破苍穹/斗破苍穹_1.0.5_vc173_免卡密_同签.apk","boundary":"只做 zip 外科置换 + 重签；禁 apktool b 整包；禁改 so/metadata/assets/manifest；脚本内禁止 install/uninstall","prior_art":"04_scripts/999秒幸存者/mxcz999_surgical.sh（同族外科组装）；10_docs/无限升级Offline_别人改包_去激活码_20261103.md（同类第三方门禁去激活）","difference":"改动面更小：只补 1 个 dex 方法的 3 个 code unit（6 B），用 04_scripts/斗破苍穹/patch_lark_gate_dex.py 字节级打补丁，不做 smali 重汇编","evidence":"10_docs/斗破苍穹/去卡密实现_20261209.md（门禁链路 §2/§9、进服取证 §8）"}
# ================================================================
#  斗破苍穹：巅峰对决 — 去 Lark 卡密门禁（外科组装）
#
#  形态事实（2026-12-09 实测）：
#    包名 com.djcqo.my / versionCode 173 / versionName 1.0.5_1 / minSdk 19 / targetSdk 28
#    启动链：MySplashActivity(supersdk) → com.cmge.dpws.MainActivity(Unity) 先起，
#            Lark 插件(com.lark.injector.plugin.MainActivity) 随后全屏压在上面当门禁。
#    门闩：classes8.dex 的 com.lark.injector.hostlib.HostLib.isTaskSuccess()Z
#          只有它为 true 时 LarkInject.launchPlugin() 才走「任务完成」分支（不拉起插件）。
#
#  用法:
#    DPCQ_BUILD_ALLOW=1 bash 04_scripts/斗破苍穹/dpcq_deactivation.sh
#    bash 04_scripts/斗破苍穹/dpcq_deactivation.sh --dry-run
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
[ -f "$NIXIANG/04_scripts/_common/env.sh" ] && source "$NIXIANG/04_scripts/_common/env.sh"

DRY_RUN=0
for a in "$@"; do
  case "$a" in
    --dry-run) DRY_RUN=1 ;;
    *) echo "ERROR: 未知参数 ${a}（只支持 --dry-run）" >&2; exit 2 ;;
  esac
done

GAME="斗破苍穹"
PKG="com.djcqo.my"
VERSION="1.0.5"
VC="173"
BASE_APK="${DPCQ_BASE_APK:-$NIXIANG/02_apks/斗破苍穹：巅峰对决.apk}"
BASE_MD5_EXPECT="6d2276496ce2d14384cea834bb284a82"
BASE_SHA256_EXPECT="f554b9223e9b121bddfb9afe6f5ef03f912af908f438baa7e01758780a9cc0ac"
PATCH_DEX="classes8.dex"
GATE_CLASS="Lcom/lark/injector/hostlib/HostLib;"
GATE_METHOD="isTaskSuccess"

WORK="$NIXIANG/07_patched/$GAME/lark_gate"
OUT_DIR="$NIXIANG/08_output/$GAME"
SIGNED="$OUT_DIR/${GAME}_${VERSION}_vc${VC}_免卡密_同签.apk"
UNSIGNED="$WORK/unsigned.apk"
ALIGNED="$WORK/aligned.apk"
KS="${DPCQ_KS:-$NIXIANG/01_tools/aosp_testkey/testkey.p12}"
KS_ALIAS="${DPCQ_KS_ALIAS:-testkey}"
KS_PASS="${DPCQ_KS_PASS:-testkey}"
KS_TYPE="${DPCQ_KS_TYPE:-PKCS12}"
PY="${NIXIANG_PYTHON:-python}"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}' | tr -d '\r'; else md5 -q "$1" | tr -d '\r'; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }
sizeb() { stat -c %s "$1" 2>/dev/null || wc -c < "$1"; }

echo "[dpcq] $GAME $VERSION vc$VC / $PKG"
echo "[dpcq] BASE = $BASE_APK"
echo "[dpcq] OUT  = $SIGNED"
echo "[dpcq] 改动面 = $PATCH_DEX 的 ${GATE_CLASS}->${GATE_METHOD}()Z（恒 true），其余条目不动"

if [ "$DRY_RUN" = "1" ]; then
  echo "[dry-run] 未组装、未签名、未写产物。"
  exit 0
fi

[ "${DPCQ_BUILD_ALLOW:-0}" = "1" ] || die "需 DPCQ_BUILD_ALLOW=1 才执行（防误跑）"

# ---- 0. 前置 ----
[ -f "$BASE_APK" ] || die "缺底包: $BASE_APK"
[ -f "$KS" ] || die "缺签名库: $KS"
[ -n "${NIXIANG_ZIPALIGN:-}" ] && [ -n "${NIXIANG_APKSIGNER:-}" ] || die "env.sh 未解析 zipalign/apksigner"
mkdir -p "$WORK" "$OUT_DIR"

echo "[1/7] 底包身份核对"
GOT_MD5="$(md5f "$BASE_APK")"
GOT_SHA="$(sha256f "$BASE_APK")"
[ "$GOT_MD5" = "$BASE_MD5_EXPECT" ] || die "底包 md5 不符: $GOT_MD5 != $BASE_MD5_EXPECT"
[ "$GOT_SHA" = "$BASE_SHA256_EXPECT" ] || die "底包 sha256 不符: $GOT_SHA"
echo "      md5/sha256 OK；size=$(sizeb "$BASE_APK") B"

echo "[2/7] 抽 $PATCH_DEX"
"$PY" - "$BASE_APK" "$WORK/$PATCH_DEX" <<'PYEOF'
import sys, zipfile
src, dst = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(src) as z, z.open('classes8.dex') as f, open(dst, 'wb') as o:
    o.write(f.read())
print('      extracted -> %s' % dst)
PYEOF

echo "[3/7] 打门禁补丁（${GATE_CLASS}->${GATE_METHOD}）"
"$PY" "$SELF_DIR/patch_lark_gate_dex.py" "$WORK/$PATCH_DEX" "$WORK/${PATCH_DEX%.dex}_patched.dex" \
  --class "$GATE_CLASS" --method "$GATE_METHOD"
PATCHED_DEX="$WORK/${PATCH_DEX%.dex}_patched.dex"
[ "$(sizeb "$PATCHED_DEX")" = "$(sizeb "$WORK/$PATCH_DEX")" ] || die "补丁后 dex 长度变化（应为等长字节补丁）"
[ "$(md5f "$PATCHED_DEX")" != "$(md5f "$WORK/$PATCH_DEX")" ] || die "补丁后 dex md5 未变（补丁没生效）"

echo "[4/7] zip 外科置换 → $UNSIGNED"
"$PY" "$SELF_DIR/surgical_replace_entry.py" --base "$BASE_APK" --out "$UNSIGNED" \
  --replace "$PATCH_DEX=$PATCHED_DEX"

echo "[5/7] zipalign → $ALIGNED"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
"$NIXIANG_ZIPALIGN" -c -p 4 "$UNSIGNED" && echo "      align 自检 OK"

echo "[6/7] apksigner（v1+v2+v3，与底包同方案）→ $SIGNED"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-type "$KS_TYPE" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$ALIGNED"
"$NIXIANG_ZIPALIGN" -c -p 4 "$SIGNED" && echo "      align 复验 OK"
"$NIXIANG_APKSIGNER" verify --print-certs "$SIGNED" 2>&1 | head -6

echo "[7/7] 产物复验"
"$PY" - "$BASE_APK" "$SIGNED" "$PATCHED_DEX" "$PATCH_DEX" <<'PYEOF'
import sys, zipfile, hashlib
base, out, patched, name = sys.argv[1:5]
want = open(patched, 'rb').read()
zo = zipfile.ZipFile(out)
got = zo.read(name)
assert got == want, '产物 %s != 补丁 dex' % name
print('      %s md5=%s（与补丁 dex 一致）' % (name, hashlib.md5(got).hexdigest()))
zb = zipfile.ZipFile(base)
bi = {i.filename: i for i in zb.infolist()}
oi = {i.filename: i for i in zo.infolist()}
# v1 签名三件（MANIFEST.MF / *.SF / *.RSA|DSA|EC）重签必然重写，不算「被动过」
def is_v1_sig(n):
    u = n.upper()
    return u == 'META-INF/MANIFEST.MF' or (u.startswith('META-INF/') and u.endswith(('.SF', '.RSA', '.DSA', '.EC')))
diff = []
for n, i in bi.items():
    o = oi.get(n)
    if n == name or is_v1_sig(n):
        continue
    if o is None:
        diff.append(n + ' (缺失)')
    elif (o.CRC, o.file_size) != (i.CRC, i.file_size):
        diff.append(n + ' (CRC/大小变化)')
assert not diff, '未改条目被动了: %r' % diff[:5]
extra = [n for n in oi if n not in bi]
print('      除 %s 与 v1 签名三件外，%d 条 CRC/大小全一致；新增条目 %d 条 %r'
      % (name, len([n for n in bi if n != name and not is_v1_sig(n)]), len(extra), extra[:6]))
PYEOF
echo "[dpcq] size   = $(sizeb "$SIGNED") B"
echo "[dpcq] md5    = $(md5f "$SIGNED")"
echo "[dpcq] sha256 = $(sha256f "$SIGNED")"
echo "[dpcq] DONE $SIGNED"
echo "[dpcq] 提醒：本包与卖家底包同证书（AOSP 测试密钥），可直接 install -r 覆盖安装；脚本内不 install。"
