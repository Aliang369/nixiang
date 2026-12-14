
#!/usr/bin/env bash
# ================================================================
#  build_func_patch_fsald.sh — 封神阿拉德「功能性 IL 补丁」离线构建 + 自检
#
#  做三件事（全部离线，不装机、不 adb、不改 02_apks 原包、不改原 DLL）：
#    1. 从原包提取 assets/bin/Data/Managed/Assembly-CSharp.dll（校验 sha256）
#    2. 注入 FsaldBridge（native 配置桥接）+ 5 个功能挂点 → 新文件名输出
#    3. 自检：桥接语义真值表 / 结构 / 方法体形态签名 / 引用解析 / CFG 栈 / EH 合法性 /
#       真实 IL 执行真值表 / 字节确定性 / 重复注入拒绝
#
#  输出（均在 13_scratch/fsald_func 下）：
#    Assembly-CSharp.func.dll   补丁后程序集（未装机）
#    FsaldFuncTest.dll          IL 执行测试程序集（伪游戏类型 + 可控 native）
#    build.log                  本次运行的完整日志
#
#  用法：bash 04_scripts/封神阿拉德/build_func_patch_fsald.sh
#  退出码：0 全过；非 0 失败（失败点见日志）
# ================================================================
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/04_scripts/封神阿拉德"
WORK="$ROOT/13_scratch/fsald_func"
APK="$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk"
CECIL="$HOME/.nuget/packages/mono.cecil/0.11.4/lib/net40/Mono.Cecil.dll"
CSC="/c/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
PY="${NIXIANG_PYTHON:-python3}"

EXPECT_APK_SHA="5ee8dba11f39e8ebeea773e012fa5f291290c1a88048fc6c4fb88871c9b811e1"
EXPECT_DLL_SHA="ae2130eb2c826a33a84d5391d8849632b0fc8b2df6ac73f5dc98ee29b10b4bc6"

fail() { echo "FAIL: $*" >&2; exit 1; }

[[ -f "$APK" ]]   || fail "缺少原包 $APK"
[[ -f "$CECIL" ]] || fail "缺少 Mono.Cecil $CECIL"
[[ -x "$CSC" ]]   || fail "缺少 csc.exe $CSC"
[[ -d "$SRC/FsaldBridgeSrc" ]] || fail "缺少桥接源目录 $SRC/FsaldBridgeSrc"

mkdir -p "$WORK" "$WORK/src" "$WORK/refs" "$WORK/input" "$WORK/harness"
LOG="$WORK/build.log"
: > "$LOG"
exec > >(tee -a "$LOG") 2>&1

echo "== 0) 环境 =="
echo "ROOT=$ROOT"
APK_SHA="$(sha256sum "$APK" | awk '{print $1}')"
echo "APK sha256=$APK_SHA"
[[ "$APK_SHA" == "$EXPECT_APK_SHA" ]] || fail "原包 sha256 与登记不符"

echo "== 1) 提取托管程序集 + 依赖 =="
rm -f "$WORK/input/Assembly-CSharp.dll"
"$PY" - "$APK" "$WORK/input" "$WORK/refs" <<'PYX'
import os, shutil, sys, zipfile
apk, outdir, refs = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(outdir, exist_ok=True); os.makedirs(refs, exist_ok=True)
z = zipfile.ZipFile(apk)
n = 0
want = 'assets/bin/Data/Managed/'
for name in z.namelist():
    if not (name.startswith(want) and name.endswith('.dll')):
        continue
    base = os.path.basename(name)
    with z.open(name) as s, open(os.path.join(refs, base), 'wb') as d:
        shutil.copyfileobj(s, d)
    if base == 'Assembly-CSharp.dll':
        with z.open(name) as s, open(os.path.join(outdir, base), 'wb') as d:
            shutil.copyfileobj(s, d)
    n += 1
print('managed dll extracted:', n)
PYX
DLL_IN="$WORK/input/Assembly-CSharp.dll"
[[ -f "$DLL_IN" ]] || fail "未提取到 Assembly-CSharp.dll"
IN_SHA="$(sha256sum "$DLL_IN" | awk '{print $1}')"
echo "input dll sha256=$IN_SHA"
[[ "$IN_SHA" == "$EXPECT_DLL_SHA" ]] || fail "输入 DLL sha256 与登记不符，拒绝处理"

echo "== 2) 复制源码到纯 ASCII 目录并编译工具 =="
cp -f "$SRC/FsaldFuncPatcher.cs"       "$WORK/src/"
cp -f "$SRC/FsaldFuncVerify.cs"        "$WORK/src/"
cp -f "$SRC/FsaldFuncHarness.cs"       "$WORK/src/"
cp -f "$SRC/FsaldFuncHarnessMain.cs"   "$WORK/src/"
cp -f "$SRC/FsaldBridgeSrc/FsaldBridgeReference.cs" "$WORK/src/"
cp -f "$SRC/FsaldBridgeSrc/FsaldBridgeRefTest.cs"   "$WORK/src/"
cp -f "$CECIL" "$WORK/Mono.Cecil.dll"
cp -f "$CECIL" "$WORK/src/Mono.Cecil.dll"
cp -f "$CECIL" "$WORK/harness/Mono.Cecil.dll"

cd "$WORK/src" || fail "cd src"
"$CSC" /nologo /target:exe /out:FsaldBridgeRefTest.exe FsaldBridgeReference.cs FsaldBridgeRefTest.cs || fail "编译 FsaldBridgeRefTest"
"$CSC" /nologo /target:exe /platform:anycpu /r:Mono.Cecil.dll /out:FsaldFuncPatcher.exe FsaldFuncPatcher.cs || fail "编译 FsaldFuncPatcher"
"$CSC" /nologo /target:exe /platform:anycpu /r:Mono.Cecil.dll /out:FsaldFuncVerify.exe FsaldFuncVerify.cs || fail "编译 FsaldFuncVerify"
"$CSC" /nologo /target:exe /platform:anycpu /r:Mono.Cecil.dll /out:FsaldFuncHarness.exe FsaldFuncHarness.cs || fail "编译 FsaldFuncHarness"

echo "== 3) 桥接语义真值表（参考实现） =="
./FsaldBridgeRefTest.exe > ref_test.log 2>&1 || { cat ref_test.log; fail "参考实现真值表失败"; }
echo "ref_asserts_passed=$(grep -c '^PASS' ref_test.log)"
tail -1 ref_test.log

echo "== 4) 打补丁（确定性 + 抗重复注入） =="
PATCHER="$WORK/src/FsaldFuncPatcher.exe"
VERIFY="$WORK/src/FsaldFuncVerify.exe"
TMP1="$WORK/out.a.dll"; TMP2="$WORK/out.b.dll"; rm -f "$TMP1" "$TMP2"
"$PATCHER" "$(cygpath -w "$DLL_IN")" "$(cygpath -w "$TMP1")" "$(cygpath -w "$WORK/refs")" || fail "补丁失败"
"$PATCHER" "$(cygpath -w "$DLL_IN")" "$(cygpath -w "$TMP2")" "$(cygpath -w "$WORK/refs")" || fail "补丁失败(第二次)"
S1="$(sha256sum "$TMP1" | awk '{print $1}')"; S2="$(sha256sum "$TMP2" | awk '{print $1}')"
echo "patch sha run1=$S1"
echo "patch sha run2=$S2"
[[ "$S1" == "$S2" ]] && echo "deterministic=BYTE_IDENTICAL" || fail "两次补丁字节不一致"
set +e
"$PATCHER" "$(cygpath -w "$TMP1")" "$(cygpath -w "$WORK/out.double.dll")" "$(cygpath -w "$WORK/refs")" > double.log 2>&1
DBL=$?
set -e
echo "double_patch_rc=$DBL (expect 5)"
[[ "$DBL" == "5" ]] || fail "重复注入未被拒绝"
rm -f "$WORK/out.double.dll" "$TMP2"

OUT="$WORK/Assembly-CSharp.func.dll"
if [[ -f "$OUT" ]]; then
  OLD="$(sha256sum "$OUT" | awk '{print $1}')"
  if [[ "$OLD" == "$S1" ]]; then
    echo "output: 已存在且字节一致，保留不覆盖 ($OUT)"
    rm -f "$TMP1"
  else
    ALT="$WORK/Assembly-CSharp.func.$S1.dll"
    mv -f "$TMP1" "$ALT"
    echo "output: 已存在同名文件但内容不同 ⇒ 不覆盖，改写到 $ALT"
    OUT="$ALT"
  fi
else
  mv -f "$TMP1" "$OUT"
fi
echo "output sha256=$(sha256sum "$OUT" | awk '{print $1}')"
echo "output=$OUT"

echo "== 5) 结构 / 方法体 / 引用 / 栈 / EH 自检 =="
set +e
"$VERIFY" "$(cygpath -w "$DLL_IN")" "$(cygpath -w "$OUT")" "$(cygpath -w "$WORK/refs")" > "$WORK/verify.log" 2>&1
VRC=$?
set -e
cat "$WORK/verify.log"
[[ "$VRC" == "0" ]] || fail "自检器返回 $VRC"

echo "== 6) 真实 IL 执行验证（伪游戏类型 + 可控 native） =="
cd "$WORK/harness" || fail "cd harness"
cp -f "$WORK/src/FsaldFuncHarness.exe" .
cp -f "$WORK/src/FsaldFuncHarnessMain.cs" ./Main.cs
rm -f FsaldFuncTest.dll
set +e
./FsaldFuncHarness.exe "$(cygpath -w "$OUT")" "$(cygpath -w "$WORK/harness")" "$(cygpath -w "$WORK/refs")" > harness_build.log 2>&1
HRC=$?
set -e
cat harness_build.log
[[ "$HRC" == "0" ]] || fail "测试程序集构建失败 $HRC"
"$CSC" /nologo /target:exe /r:FsaldFuncTest.dll /out:FsaldFuncRun.exe Main.cs || fail "编译执行器"
set +e
./FsaldFuncRun.exe > run.log 2>&1
RRC=$?
set -e
cat run.log
[[ "$RRC" == "0" ]] || fail "IL 执行真值表失败 $RRC"

echo "== 7) 收尾校验 =="
FINAL_IN="$(sha256sum "$DLL_IN" | awk '{print $1}')"
FINAL_APK="$(sha256sum "$APK" | awk '{print $1}')"
echo "input  dll sha256=$FINAL_IN  (expect $EXPECT_DLL_SHA)"
echo "apk    sha256=$FINAL_APK  (expect $EXPECT_APK_SHA)"
[[ "$FINAL_IN" == "$EXPECT_DLL_SHA" ]] || fail "原 DLL 被改动"
[[ "$FINAL_APK" == "$EXPECT_APK_SHA" ]] || fail "原包被改动"
echo "output dll sha256=$(sha256sum "$OUT" | awk '{print $1}')"
echo "changed_methods=$(grep -o 'expected_changed=[0-9]*' "$WORK/verify.log" | head -1)"
echo "harness=$(grep -o 'HARNESS_RUN pass=[0-9]* fail=[0-9]*' "$WORK/harness/run.log" | head -1)"
echo "BUILD_OK output=$OUT"
exit 0
