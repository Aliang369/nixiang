#!/usr/bin/env python3
"""蛋壳战机 国服 1.7.0 (vc77) — TapTap「改包法」dex 补丁（classes3.dex）。

1.7.0 的 TapSDK 仍在 classes3.dex，类名/方法签名不变，另按现行口径补 TapSignKit 指纹回灌：
  ① InitializerServiceImpl.checkInitialize(Z)Z / checkLocalInitialize(Z)Z → 恒 true
  ② GatekeeperRepository.isGatekeeperLoadedSuccessfully()Z → 恒 true
     GatekeeperRepository.showErrorToast(TapNetworkException) → return-void
  ③ DefaultTapLoginFragmentProvider.provide(LoginRequest) → aget 后插 const/4 v2,0x3（恒 Web）
  ④ TapSignKit.getSign(Context) → 返回官方证书 DER 的 MD5（f9a9d9f9670a916e3a1426e3a04fd60f）

用法：
  python mod-menu/mod-menu-games/dkzj/scripts/patch_dkzj_taptap.py \
      [--base-apk ...] [--work-dir ...] [--out-dex ...]
退出码：0 成功；1 锚点不唯一/编译失败
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
GAME = "蛋壳战机"
DEX_NAME = "classes3.dex"
DEFAULT_APK = ROOT / "02_apks" / GAME / "蛋壳战机_1.7.0_official_vc77_from_emulator.apk"
DEFAULT_WORK = ROOT / "07_patched" / GAME / "tapsdk_patch"
DEFAULT_OUT = DEFAULT_WORK / "classes3.dex"
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"

P = "com/taptap/sdk"

REPLACE = [
    (
        f"{P}/initializer/service/InitializerServiceImpl.smali",
        ".method public checkInitialize(Z)Z",
        """.method public checkInitialize(Z)Z
    .registers 5

    # 【改包法】恒放行：原实现查 TapInitState$Success，失败 showToast+loge 并 return 0
    const/4 p1, 0x1

    return p1
.end method""",
        "checkInitialize(Z)Z → 恒 true",
    ),
    (
        f"{P}/initializer/service/InitializerServiceImpl.smali",
        ".method public checkLocalInitialize(Z)Z",
        """.method public checkLocalInitialize(Z)Z
    .registers 5

    # 【改包法】恒放行（原实现要求 Success 或 InProgress）
    const/4 p1, 0x1

    return p1
.end method""",
        "checkLocalInitialize(Z)Z → 恒 true",
    ),
    (
        f"{P}/initializer/repository/GatekeeperRepository.smali",
        ".method public final isGatekeeperLoadedSuccessfully()Z",
        """.method public final isGatekeeperLoadedSuccessfully()Z
    .registers 2

    # 【改包法】恒 true（原实现看 _initStateFlow.replayCache 最后一条是否 Success）
    const/4 v0, 0x1

    return v0
.end method""",
        "isGatekeeperLoadedSuccessfully()Z → 恒 true",
    ),
    (
        f"{P}/initializer/repository/GatekeeperRepository.smali",
        ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V",
        """.method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V
    .registers 5

    # 【改包法】掐掉验签失败弹窗（保留 .registers 原值，改小会 smali 编译失败）
    return-void
.end method""",
        "showErrorToast(TapNetworkException) → no-op",
    ),
    (
        f"{P}/kit/internal/utils/TapSignKit.smali",
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 3

    # 【改包法】返回官方证书 DER 的 MD5，绕过改签后的 TapSDK 签名校验
    const-string v0, "f9a9d9f9670a916e3a1426e3a04fd60f"

    return-object v0
.end method""",
        "TapSignKit.getSign(Context) → 官方证书指纹",
    ),
]

INSERT_AFTER = (
    f"{P}/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali",
    "    aget v2, v3, v2\n",
    "    aget v2, v3, v2\n\n    # 【改包法】恒走 WEB 分支（case 3 = WebLoginFragment），强制网页登录\n    const/4 v2, 0x3\n",
    "DefaultTapLoginFragmentProvider.provide → 恒 WebLoginFragment",
)


def md5(p: Path) -> str:
    h = hashlib.md5()
    with p.open("rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print("CMD FAILED:", " ".join(map(str, cmd)), file=sys.stderr)
        print(r.stdout[-2000:], file=sys.stderr)
        print(r.stderr[-4000:], file=sys.stderr)
        raise SystemExit(1)
    return r


def replace_method(text: str, anchor: str, new_block: str, label: str) -> str:
    i = text.find(anchor)
    if i < 0:
        raise SystemExit(f"锚点缺失：{label}（{anchor}）")
    if text.find(anchor, i + 1) >= 0:
        raise SystemExit(f"锚点不唯一：{label}")
    j = text.find(".end method", i)
    if j < 0:
        raise SystemExit(f"锚点方法没有 .end method：{label}")
    j += len(".end method")
    out = text[:i] + new_block + text[j:]
    print(f"  [patch] {label}")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-apk", default=str(DEFAULT_APK))
    ap.add_argument("--work-dir", default=str(DEFAULT_WORK))
    ap.add_argument("--out-dex", default=str(DEFAULT_OUT))
    a = ap.parse_args()

    base = Path(a.base_apk)
    work = Path(a.work_dir)
    out_dex = Path(a.out_dex)
    dec = work / "dec_170"
    work.mkdir(parents=True, exist_ok=True)
    raw = work / DEX_NAME

    if not base.is_file():
        raise SystemExit(f"底包不存在：{base}")
    if not BAKSMALI.is_file() or not SMALI.is_file():
        raise SystemExit("缺 smali/baksmali fat jar（01_tools/smali）")

    with zipfile.ZipFile(base) as z:
        data = z.read(DEX_NAME)
    raw.write_bytes(data)
    print(f"[1/4] {DEX_NAME} ← 底包（{len(data)} B, md5 {hashlib.md5(data).hexdigest()}）")

    if dec.exists():
        shutil.rmtree(dec)
    print("[2/4] baksmali 反汇编")
    run(["java", "-jar", str(BAKSMALI), "d", "-o", str(dec), str(raw)])

    print("[3/4] 应用补丁")
    for rel, anchor, new_block, label in REPLACE:
        f = dec / rel
        if not f.is_file():
            raise SystemExit(f"文件不存在：{rel}")
        t = f.read_text(encoding="utf-8")
        f.write_text(replace_method(t, anchor, new_block, label), encoding="utf-8")

    rel, anchor, inserted, label = INSERT_AFTER
    f = dec / rel
    t = f.read_text(encoding="utf-8")
    if t.count(anchor) != 1:
        raise SystemExit(f"插入点不唯一：{label}（命中 {t.count(anchor)} 次）")
    t = t.replace(anchor, inserted, 1)
    f.write_text(t, encoding="utf-8")
    print(f"  [patch] {label}")

    print(f"[4/4] smali 汇编 → 新 {DEX_NAME}")
    out_dex.parent.mkdir(parents=True, exist_ok=True)
    run(["java", "-jar", str(SMALI), "assemble", "-o", str(out_dex), str(dec)])

    blob = out_dex.read_bytes()
    print(f"[done] {out_dex}  {len(blob)} B  md5 {md5(out_dex)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
