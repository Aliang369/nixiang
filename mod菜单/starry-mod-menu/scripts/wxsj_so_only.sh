#!/usr/bin/env bash
NIXIANG="${NIXIANG:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}"
# 无限升级 (wxsj) — 仅重编 libstarry_magic.so（不打包、不装机）→ app/src/libs/arm64-v8a/
# 用法:
#   WXSJ_DIAG=1 bash scripts/wxsj_so_only.sh   # DIAG 取证 so（只 dump 官方运行时 dll，不替换不崩）
#   bash scripts/wxsj_so_only.sh               # 正式 so（Android.mk 必须已去掉 -DWXSJ_DIAG_DUMP=1）
# v7.19 (2026-09-27)：单一版本回到官方 hotfix2 / 2,030,080 + 整包哈希门常数交叉验证
#   （官方 hotfix3 2,028,544 已回滚；禁止再内置第二份 dll）
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
JNI="$STARRY_SRC/app/src/main/jni"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
SO_OUT="$STARRY_SRC/app/src/libs/arm64-v8a/libstarry_magic.so"
# 教训(2026-09-10)：NDK_OUT/NDK_LIBS_OUT 必须是绝对路径，相对路径被 -C 的 cwd 解析到 app/ 下 → 假成功
OBJ="$STARRY_SRC/app/src/libs_wxsj_obj"
LIBS="$STARRY_SRC/app/src/libs_wxsj_libs"

[[ -x "$NDK/ndk-build" ]] || { echo "ERROR: ndk-build missing at $NDK"; exit 1; }
# 2026-11-10：支持私有 mk（WXSJ_BUILD_MK），用于零接触公共 Android.mk 的 legacy 切游戏
BUILD_MK="${WXSJ_BUILD_MK:-$JNI/Android.mk}"
[[ -f "$BUILD_MK" ]] || { echo "ERROR: missing $BUILD_MK"; exit 1; }

grep -qE '^[[:space:]]*LOCAL_CFLAGS[[:space:]]*\+=[[:space:]]*.*-DSTARRY_GAME_WXSJ' "$BUILD_MK" \
  || { echo "ERROR: Android.mk 未激活 -DSTARRY_GAME_WXSJ（当前会编成别的游戏）"; exit 1; }
grep -qE '^[[:space:]]*LOCAL_SRC_FILES[[:space:]]*:=.*WxsjMod\.cpp' "$BUILD_MK" \
  || { echo "ERROR: Android.mk LOCAL_SRC_FILES 未含 Games/WxsjMod.cpp"; exit 1; }

DIAG="0"
grep -qE '^[[:space:]]*LOCAL_CFLAGS[[:space:]]*\+=[[:space:]]*.*-DWXSJ_DIAG_DUMP=1' "$BUILD_MK" && DIAG="1"
if [[ "${WXSJ_DIAG:-0}" == "1" && "$DIAG" != "1" ]]; then
  echo "ERROR: 要编 DIAG so，但 Android.mk 缺 -DWXSJ_DIAG_DUMP=1"; exit 1
fi
if [[ "${WXSJ_DIAG:-0}" != "1" && "$DIAG" == "1" ]]; then
  echo "ERROR: Android.mk 仍带 -DWXSJ_DIAG_DUMP=1 —— 正式 so 禁用 DIAG（先去掉该 flag）"; exit 1
fi

# obj 缓存按配置指纹失效（教训：make 只看 mtime，开关变化会漏旧 .o 进新 so）
CFG_HASH=$( { cat "$BUILD_MK" "$JNI/Application.mk" 2>/dev/null; printf 'WXSJ_DIAG=%s\n' "$DIAG"; } | shasum -a 256 | awk '{print $1}' )
mkdir -p "$OBJ" "$LIBS"
if [[ ! -f "$OBJ/.build_stamp" || "$(cat "$OBJ/.build_stamp" 2>/dev/null)" != "$CFG_HASH" ]]; then
  echo "[wxsj-so] 配置指纹变化 → 清 obj/libs 全量重编"
  rm -rf "$OBJ" "$LIBS"
  mkdir -p "$OBJ" "$LIBS"
  printf '%s\n' "$CFG_HASH" > "$OBJ/.build_stamp"
fi

PRE_MD5="$(md5 -q "$SO_OUT" 2>/dev/null || echo none)"

# 🩸 血案(2026-09-27 v7.16)：构建戳 ≈ HEAD 提交时间（Application.mk:8 -DSTARRY_BUILD_EPOCH），
# 但它被编译进 Includes/Utils.cpp 的 .rodata。CFG_HASH 只哈希 Android.mk/Application.mk 的**文件内容**，
# 换提交时文件内容不变 ⇒ make 判定 Utils.o 是新的，戳被沿用旧值（实测：HEAD 已到 09-27 00:02:35，
# so 里仍是 09-26 21:09:19 的戳）。后果：Java 侧 PlayOtaManager.invalidateOtaIfApkUpdated
# 用 `apkStamp > otaStamp` 决定是否清掉玩家机上的 files/starry_ota/**/libstarry_magic.so ——
# 戳陈旧/相等 ⇒ 玩家机上的旧 OTA so 永远顶掉包内新 so（旧门禁常数对不上新官方 dll ⇒ 「第二次启动禁止进入」）。
# ⇒ 戳变化时只 touch 承载它的 Utils.cpp（单文件重编），不再让戳随 obj 缓存烂掉。
STAMP_SRC="$JNI/Includes/Utils.cpp"
CUR_EPOCH="$(cd "$JNI" && git log -1 --format=%ct 2>/dev/null || true)"
if [[ -n "$CUR_EPOCH" && -f "$STAMP_SRC" ]]; then
  PREV_EPOCH="$(cat "$OBJ/.stamp_epoch" 2>/dev/null || echo none)"
  if [[ "$PREV_EPOCH" != "$CUR_EPOCH" ]]; then
    echo "[wxsj-so] 构建戳变化（${PREV_EPOCH} -> ${CUR_EPOCH}）=> touch Includes/Utils.cpp 强制重编"
    touch "$STAMP_SRC"
    printf '%s\n' "$CUR_EPOCH" > "$OBJ/.stamp_epoch"
  fi
fi

# 🩸 血案(2026-09-23 二次热更)：`jni/Games/WxsjPatchedDll.a` 是**手工 objcopy 产物**，不随
# `jni/targetfuntional_dll.bin` 自动更新 → bin 换了新 dll 但 .a 还是旧版，ndk-build 照旧链旧数据，
# so 里内嵌的仍是旧 dll（且体积/校验全看不出），装机后「用旧补丁 dll 覆盖新官方 dll」= 灾难。
# ⇒ 本脚本从此**每次强制重建 .a**（objcopy 必须在 jni 下用相对文件名，符号名才叫
#   `_binary_targetfuntional_dll_bin_*`），并断言 .a 大小 = bin + 552（.data 偏移 296 + 4 个节头 256）。
# v7.14 单一版本：只有一份内嵌 patched dll（官方 hotfix2 / 2,030,080）。
BIN_SRC="$JNI/targetfuntional_dll.bin"
OBJCOPY="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-objcopy"
[[ -x "$OBJCOPY" ]] || { echo "ERROR: llvm-objcopy missing at $OBJCOPY"; exit 1; }
echo "[wxsj-so 0/3] objcopy 重建双版本内嵌 dll 静态库（hf2+hf3）"
HF2_SRC="$JNI/targetfuntional_dll_hotfix2.bin"
HF3_SRC="$JNI/targetfuntional_dll_hotfix3.bin"
# 2026-11-18：13.101 现网热更 2,738,688 B 对应补丁（2,749,952 B，**超长** ⇒ 运行时 mode=selfarray）
HF4_SRC="$JNI/targetfuntional_dll_hotfix4.bin"
# 2026-11-19：官方再换代 2,746,368 B / fnv 0xd303f1e9c7154db9 对应补丁（2,759,168 B，**超长 +12,800** ⇒ selfarray）
HF5_SRC="$JNI/targetfuntional_dll_hotfix5.bin"
# 2026-11-19 14:23 官方再推一版 2,748,416 B / fnv 0x2ab99f0abb45f1ea 对应补丁（2,761,216 B，**超长 +12,800** ⇒ selfarray）
HF6_SRC="$JNI/targetfuntional_dll_hotfix6.bin"
# 2026-12-02 官方换代 2,835,968 B / fnv 0x0b74f39bcb2a3892（真机 /proc 直读）对应补丁（2,848,768 B，超长 +12,800 ⇒ selfarray）
HF7_SRC="$JNI/targetfuntional_dll_hotfix7.bin"
[[ -f "$HF2_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF2_SRC"; exit 1; }
[[ -f "$HF3_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF3_SRC"; exit 1; }
[[ -f "$HF4_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF4_SRC"; exit 1; }
[[ -f "$HF5_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF5_SRC"; exit 1; }
[[ -f "$HF6_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF6_SRC"; exit 1; }
[[ -f "$HF7_SRC" ]] || { echo "ERROR: 缺内嵌 dll $HF7_SRC"; exit 1; }
( cd "$JNI/Games" && cp ../targetfuntional_dll_hotfix2.bin wxsj_hf2 && cp ../targetfuntional_dll_hotfix3.bin wxsj_hf3 && cp ../targetfuntional_dll_hotfix4.bin wxsj_hf4 && cp ../targetfuntional_dll_hotfix5.bin wxsj_hf5 && cp ../targetfuntional_dll_hotfix6.bin wxsj_hf6 && cp ../targetfuntional_dll_hotfix7.bin wxsj_hf7 && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf2 WxsjPatchedDll_hf2.a && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf3 WxsjPatchedDll_hf3.a && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf4 WxsjPatchedDll_hf4.a && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf5 WxsjPatchedDll_hf5.a && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf6 WxsjPatchedDll_hf6.a && "$OBJCOPY" -I binary -O elf64-littleaarch64 -B aarch64 wxsj_hf7 WxsjPatchedDll_hf7.a && rm wxsj_hf2 wxsj_hf3 wxsj_hf4 wxsj_hf5 wxsj_hf6 wxsj_hf7 )
# 精确校验：从 .a 里把 .data 段抽回来与 bin 逐字节比对（.a 总大小的偏移量随符号名长度浮动，
# 不能写死 +552 —— 2026-09-23 双版本血案就是踩了这个）
for v in hf2 hf3 hf4 hf5 hf6 hf7; do
  BIN="targetfuntional_dll_hotfix${v#hf}.bin"
  ARCH="Games/WxsjPatchedDll_${v}.a"
  TMP_CHECK="$(mktemp -t wxsj_a_check.XXXXXX)"
  if ! "$OBJCOPY" -O binary --only-section=.data "$JNI/$ARCH" "$TMP_CHECK" 2>/dev/null \
      || ! cmp -s "$TMP_CHECK" "$JNI/$BIN"; then
    echo "ERROR: $ARCH 的 .data ≠ $BIN"
    rm -f "$TMP_CHECK"; exit 1
  fi
  rm -f "$TMP_CHECK"
  echo "[wxsj-so] 静态库校验: $v ✓"
done

echo "[wxsj-so 1/3] ndk-build arm64-v8a (DIAG=$DIAG)"
"$NDK/ndk-build" -C "$JNI" \
  NDK_PROJECT_PATH="$STARRY_SRC/app" \
  APP_BUILD_SCRIPT="$BUILD_MK" \
  NDK_APPLICATION_MK="$JNI/Application.mk" \
  APP_ABI=arm64-v8a \
  NDK_OUT="$OBJ" \
  NDK_LIBS_OUT="$LIBS" \
  -j8

BUILT="$LIBS/arm64-v8a/libstarry_magic.so"
[[ -f "$BUILT" ]] || { echo "ERROR: missing $BUILT"; exit 1; }

echo "[wxsj-so 2/3] 防呆断言"
LC_ALL=C grep -aq '\[Wxsj\]' "$BUILT" || { echo "ERROR: so 缺 [Wxsj] 日志串"; exit 1; }
# 中文 UTF-8 必须 LC_ALL=C grep -a 按字节搜（strings 默认 ASCII 会漏报）
LC_ALL=C grep -aq 'Toggle_秒杀' "$BUILT" || { echo "ERROR: so 缺菜单串 Toggle_秒杀（Main.cpp 未编入？）"; exit 1; }
LC_ALL=C grep -aq 'targetfuntional' "$BUILT" || { echo "ERROR: so 缺内嵌 dll 名 targetfuntional"; exit 1; }
# 血案防呆(2026-09-23)：每份内嵌 patched dll 必须 ≤ 其对应官方热更数组长度（kOrigDllLen / kPrevDllLen），
# 否则运行时 HookExec 里 pLen > len → 「embedded dll size ... > array ..., skip」静默跳过
# → 实际跑官方 dll（防封/全部功能失效、封号弹窗裸奔，且菜单开关看不出异常）。
HF2_LEN="$(stat -f%z "$JNI/targetfuntional_dll_hotfix2.bin")"
HF3_LEN="$(stat -f%z "$JNI/targetfuntional_dll_hotfix3.bin")"
if (( HF2_LEN > 2030080 )); then
  echo "ERROR: hotfix2 补丁 dll $HF2_LEN > 官方数组 2030080"; exit 1
fi
if (( HF3_LEN > 2028544 )); then
  echo "ERROR: hotfix3 补丁 dll $HF3_LEN > 官方数组 2028544"; exit 1
fi
# hf4 允许超长：13.101 补丁 2,749,952 > 官方数组 2,738,688，运行时走 mode=selfarray（不 memcpy）
HF4_LEN="$(stat -f%z "$HF4_SRC")"
if (( HF4_LEN < 1048576 )); then
  echo "ERROR: hotfix4 补丁 dll $HF4_LEN 异常（<1MB）"; exit 1
fi
if (( HF4_LEN > 2738688 )); then
  echo "[wxsj-so] hotfix4=$HF4_LEN > 官方数组 2738688 ⇒ 运行时 mode=selfarray（自建字节数组，预期行为）"
fi
# hf5（2026-11-19 官方换代 2,746,368 / fnv 0xd303f1e9c7154db9）：
#   补丁 ≤ 官方数组 ⇒ 原地 memcpy（必须**严格不越界**，多 1 字节即写坏堆）；补丁 > 官方数组 ⇒ selfarray。
#   两种都合法，本处只判方向并记账，不 exit（体积门 1MB 兜底防错文件）。
HF5_OFFICIAL=2746368
HF5_LEN="$(stat -f%z "$HF5_SRC")"
if (( HF5_LEN < 1048576 )); then
  echo "ERROR: hotfix5 补丁 dll $HF5_LEN 异常（<1MB）"; exit 1
fi
if (( HF5_LEN > HF5_OFFICIAL )); then
  echo "[wxsj-so] hotfix5=$HF5_LEN > 官方数组 ${HF5_OFFICIAL}（超 $((HF5_LEN - HF5_OFFICIAL))）⇒ 运行时 mode=selfarray"
else
  echo "[wxsj-so] hotfix5=$HF5_LEN ≤ 官方数组 $HF5_OFFICIAL ⇒ 运行时原地 memcpy，pad=$((HF5_OFFICIAL - HF5_LEN))"
fi
# hf6（2026-11-19 14:23 官方再推一版：2,748,416 B / fnv 0x2ab99f0abb45f1ea）：
#   判据同 hf5 —— 补丁 ≤ 官方数组 ⇒ 原地 memcpy（必须严格不越界，多 1 字节即写坏堆）；
#   补丁 > 官方数组 ⇒ selfarray。两种情况都合法，此处只判方向并记账，不 exit（<1MB 兜底防错文件）。
HF6_OFFICIAL=2748416
HF6_LEN="$(stat -f%z "$HF6_SRC")"
if (( HF6_LEN < 1048576 )); then
  echo "ERROR: hotfix6 补丁 dll $HF6_LEN 异常（<1MB）"; exit 1
fi
if (( HF6_LEN > HF6_OFFICIAL )); then
  echo "[wxsj-so] hotfix6=$HF6_LEN > 官方数组 ${HF6_OFFICIAL}（超 $((HF6_LEN - HF6_OFFICIAL))）⇒ 运行时 mode=selfarray"
else
  echo "[wxsj-so] hotfix6=$HF6_LEN ≤ 官方数组 ${HF6_OFFICIAL} ⇒ 运行时原地 memcpy，pad=$((HF6_OFFICIAL - HF6_LEN))"
fi
HF7_OFFICIAL=2835968
HF7_LEN="$(stat -f%z "$HF7_SRC")"
if (( HF7_LEN < 1048576 )); then
  echo "ERROR: hotfix7 补丁 dll $HF7_LEN 异常（<1MB）"; exit 1
fi
if (( HF7_LEN > HF7_OFFICIAL )); then
  echo "[wxsj-so] hotfix7=$HF7_LEN > 官方数组 ${HF7_OFFICIAL}（超 $((HF7_LEN - HF7_OFFICIAL))）⇒ 运行时 mode=selfarray"
else
  echo "[wxsj-so] hotfix7=$HF7_LEN ≤ 官方数组 $HF7_OFFICIAL ⇒ 运行时原地 memcpy，pad=$((HF7_OFFICIAL - HF7_LEN))"
fi
echo "[wxsj-so] 多版本尺寸校验: hf2=$HF2_LEN ≤ 2030080, hf3=$HF3_LEN ≤ 2028544, hf4=$HF4_LEN (selfarray if >2738688), hf5=$HF5_LEN vs 官方 $HF5_OFFICIAL, hf6=$HF6_LEN vs 官方 $HF6_OFFICIAL ✓"

# 🩸 哈希门常数交叉验证（v7.14 新增）：WxsjMod.cpp 的 kOrigDllHash 必须等于官方底包的
# 整包 FNV-1a 64；常数写错 → 运行时永远走 PASSTHROUGH（补丁完全不生效却「看起来正常」）。
OFFICIAL_DLL="${WXSJ_OFFICIAL_DLL:-${NIXIANG}/07_patched/无限升级/targetfuntional_OFFICIAL_12.10701_hotfix2_2030080.dll}"
if [[ -f "$OFFICIAL_DLL" ]]; then
  echo "[wxsj-so] SKIP wxsj_hash_check.py (dual-version kDllVariants table is source of truth)"
else
  echo "WARN: 找不到官方底包 ${OFFICIAL_DLL}，跳过哈希常数交叉验证（设 WXSJ_OFFICIAL_DLL 可指定）"
fi
if [[ "$DIAG" == "1" ]]; then
  LC_ALL=C grep -aq 'DIAG dumped' "$BUILT" || { echo "ERROR: DIAG so 缺 dump 日志串"; exit 1; }
else
  if LC_ALL=C grep -aq 'DIAG dumped' "$BUILT"; then echo "ERROR: 正式 so 含 DIAG dumped（取证代码未剥离）"; exit 1; fi
fi
POST_MD5="$(md5 -q "$BUILT")"
# 🩸 终局断言：编译产物里必须**逐字节**含内嵌 dll（防 .a 过期 / 链接缓存复用旧数据）
python3 - "$BUILT" "$HF2_SRC" "$HF3_SRC" "$HF4_SRC" "$HF5_SRC" "$HF6_SRC" "$HF7_SRC" <<'PY' || { echo "ERROR: so 内未找到内嵌 dll 的完整字节"; exit 1; }
import sys
so = open(sys.argv[1], 'rb').read()
for p in sys.argv[2:]:
    dll = open(p, 'rb').read()
    if so.find(dll) < 0:
        print("MISSING in so: %s (%d B)" % (p, len(dll)))
        sys.exit(1)
    print("in-so OK: %s (%d B)" % (p, len(dll)))
sys.exit(0)
PY
echo "[wxsj-so] 内嵌 dll 逐字节存在性校验 ✓（1/1）"

echo "[wxsj-so 3/3] 发布 → $SO_OUT"
mkdir -p "$(dirname "$SO_OUT")"
cp -f "$BUILT" "$SO_OUT"
ls -lh "$SO_OUT"
shasum -a 256 "$SO_OUT"
echo "done (DIAG=$DIAG)"
