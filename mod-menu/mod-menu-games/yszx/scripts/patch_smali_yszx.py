#!/usr/bin/env python3
"""光阴之外 classes3/classes4 补丁：免广告三处门控 + TapTap 静态改包。"""
import sys
from pathlib import Path

HOOKS = "Lcom/starry/magic/yszx/YszxHooks;->shouldSkipAd()Z"

GATE_MGR = """
    # ---- Yszx 免广告门控（TapAdRewardManager，真展示入口）----
    invoke-static {}, Lcom/starry/magic/yszx/YszxHooks;->shouldSkipAd()Z
    move-result v0
    if-eqz v0, :yszx_mgr_orig
    const-string v0, "Yszx"
    const-string v1, "no-ad gate: TapAdRewardManager.showRewardVideoAutoAd intercepted"
    invoke-static {v0, v1}, Landroid/util/Log;->i(Ljava/lang/String;Ljava/lang/String;)I
    move-object v0, p2
    const/4 v1, 0x1
    const/16 v2, 0x7b
    const-string v3, "\\u91d1\\u5e01"
    const/4 v4, 0x0
    const-string v5, "\\u89c6\\u9891\\u89c2\\u770b\\u5b8c\\u6210"
    invoke-interface/range {v0 .. v5}, Lcom/tapsdk/tapad/group/DirichletAdNative$RewardVideoAutoAdListener;->onRewardVerify(ZILjava/lang/String;ILjava/lang/String;)V
    invoke-interface {v0}, Lcom/tapsdk/tapad/group/DirichletAdNative$RewardVideoAutoAdListener;->onAdShow()V
    invoke-interface {v0}, Lcom/tapsdk/tapad/group/DirichletAdNative$RewardVideoAutoAdListener;->onAdClose()V
    return-void
    :yszx_mgr_orig
"""

GATE_IMPL = """
    # ---- Yszx 免广告门控（TapAdModImpl，上游包装层）----
    invoke-static {}, Lcom/starry/magic/yszx/YszxHooks;->shouldSkipAd()Z
    move-result v0
    if-eqz v0, :yszx_impl_orig
    const-string v0, "Yszx"
    const-string v1, "no-ad gate: TapAdModImpl.getRewardVideo intercepted"
    invoke-static {v0, v1}, Landroid/util/Log;->i(Ljava/lang/String;Ljava/lang/String;)I
    const/4 v0, 0x0
    const-string v1, "\\u89c6\\u9891\\u89c2\\u770b\\u5b8c\\u6210"
    invoke-virtual {p1, v0, v1}, Lcom/sp/sdk/core/callback/RewardVideoCallback;->onResult(ILjava/lang/String;)V
    const-string v1, "\\u5e7f\\u544a\\u9875\\u9762\\u5df2\\u5173\\u95ed"
    invoke-virtual {p1, v1}, Lcom/sp/sdk/core/callback/RewardVideoCallback;->onAdClose(Ljava/lang/String;)V
    return-void
    :yszx_impl_orig
"""

GATE_SP = """
    # ---- Yszx 免广告门控（SPBaseController，真分发入口）----
    invoke-static {}, Lcom/starry/magic/yszx/YszxHooks;->shouldSkipAd()Z
    move-result v0
    if-eqz v0, :yszx_sp_orig
    const-string v0, "Yszx"
    const-string v1, "no-ad gate: SPBaseController.getRewardVideo intercepted"
    invoke-static {v0, v1}, Landroid/util/Log;->i(Ljava/lang/String;Ljava/lang/String;)I
    const/4 v0, 0x0
    const-string v1, "\\u89c6\\u9891\\u89c2\\u770b\\u5b8c\\u6210"
    invoke-virtual {p1, v0, v1}, Lcom/sp/sdk/core/callback/RewardVideoCallback;->onResult(ILjava/lang/String;)V
    const-string v1, "\\u5e7f\\u544a\\u9875\\u9762\\u5df2\\u5173\\u95ed"
    invoke-virtual {p1, v1}, Lcom/sp/sdk/core/callback/RewardVideoCallback;->onAdClose(Ljava/lang/String;)V
    return-void
    :yszx_sp_orig
"""

def find_method(s, sig):
    start = s.find(sig)
    if start < 0:
        raise SystemExit("method signature missing: " + sig)
    end = s.find(".end method", start)
    if end < 0:
        raise SystemExit("method end missing: " + sig)
    return start, end + len(".end method")

def replace_method(path, sig, body):
    p = Path(path)
    s = p.read_text(encoding="utf-8")
    start, end = find_method(s, sig)
    p.write_text(s[:start] + body.rstrip("\n") + s[end:], encoding="utf-8")
    print("  replaced:", p.name, sig[:60])

def inject_gate(path, sig, gate, need_words, label):
    p = Path(path)
    s = p.read_text(encoding="utf-8")
    start, end = find_method(s, sig)
    body = s[start:end]
    if "YszxHooks" in body:
        print("  already patched:", label)
        return
    rs = body.find(".registers ")
    if rs < 0:
        raise SystemExit("no .registers in " + label)
    re_ = body.find("\n", rs)
    cur = int(body[rs + len(".registers "):re_].strip())
    if cur < need_words:
        raise SystemExit("%s .registers=%d < %d" % (label, cur, need_words))
    body = body[:rs] + ".registers %d" % (cur + need_words) + body[re_:]
    ann = body.find(".end annotation")
    if ann >= 0:
        ins = body.find("\n", ann) + 1
    else:
        ins = body.find("\n", body.find(".registers ")) + 1
    body = body[:ins] + gate + body[ins:]
    p.write_text(s[:start] + body + s[end:], encoding="utf-8")
    print("  gate:", label, "registers %d -> %d" % (cur, cur + need_words))

def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: patch_smali_yszx.py <smali_c3> <smali_c4>")
    c3 = Path(sys.argv[1]); c4 = Path(sys.argv[2])
    # 免广告三处门控
    inject_gate(c3 / "com/sp/mod/tapad/manager/TapAdRewardManager.smali",
                ".method public showRewardVideoAutoAd(Lcom/tapsdk/tapad/group/DirichletAdRequest;Lcom/tapsdk/tapad/group/DirichletAdNative$RewardVideoAutoAdListener;)V",
                GATE_MGR, 5, "TapAdRewardManager.showRewardVideoAutoAd")
    inject_gate(c3 / "com/sp/mod/tapad/TapAdModImpl.smali",
                ".method public getRewardVideo(Lcom/sp/sdk/core/callback/RewardVideoCallback;)V",
                GATE_IMPL, 4, "TapAdModImpl.getRewardVideo")
    inject_gate(c4 / "com/sp/common/SPBaseController.smali",
                ".method public getRewardVideo(Lcom/sp/sdk/core/callback/RewardVideoCallback;)V",
                GATE_SP, 2, "SPBaseController.getRewardVideo")
    # TapTap 静态改包法（不复活 SignSpoof）
    replace_method(c3 / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali",
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n"
        "    .registers 3\n"
        "    const-string v0, \"6b200b9d0cc957b39b6c0413c39b9a5b\"\n"
        "    return-object v0\n"
        ".end method")
    replace_method(c3 / "com/taptap/sdk/initializer/service/InitializerServiceImpl.smali",
        ".method public checkInitialize(Z)Z",
        ".method public checkInitialize(Z)Z\n"
        "    .registers 3\n"
        "    const/4 v0, 0x1\n"
        "    return v0\n"
        ".end method")
    replace_method(c3 / "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali",
        ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V",
        ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V\n"
        "    .registers 2\n"
        "    return-void\n"
        ".end method")
    replace_method(c3 / "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali",
        ".method public final isGatekeeperLoadedSuccessfully()Z",
        ".method public final isGatekeeperLoadedSuccessfully()Z\n"
        "    .registers 2\n"
        "    const/4 v0, 0x1\n"
        "    return v0\n"
        ".end method")
    replace_method(c3 / "com/taptap/sdk/login/impl/data/model/LoginTypes$Companion.smali",
        ".method public final from(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;",
        ".method public final from(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;\n"
        "    .registers 4\n"
        "    sget-object v0, Lcom/taptap/sdk/login/impl/data/model/LoginTypes;->WEB:Lcom/taptap/sdk/login/impl/data/model/LoginTypes;\n"
        "    return-object v0\n"
        ".end method")
    print("smali patches applied")

if __name__ == "__main__":
    main()
