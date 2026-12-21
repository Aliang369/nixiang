#!/usr/bin/env python3
"""异环 1.6.0 · TapTap 改包法：classes5.dex 等长原地覆盖（官方证书回灌 + 登录恒 WEB）。

依据 skill/re-analyze/login/taptap-web-login.md 改包法两处（与蓝色星原 1.0.1 同 SDK 形态）：
  1) TapSignKit.getSign(Context)String -> 常量官方证书 DER MD5 2b252b43c7b2a489d32f11ceb6283fd3；
  2) LoginTypes$Companion.from(Activity, Actions) -> 直接返回 LoginTypes.WEB（绕过客户端 SSO）。
ACE 布局约束：只改 classes5.dex 压缩流，usize/csize/CRC/method 等 ZIP 字段保持官方值，Pad 类补齐长度。
"""
import argparse, hashlib, os, re, shutil, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import yh_dex_overlay as ov

ENTRY = "classes5.dex"
CERT_MD5 = "2b252b43c7b2a489d32f11ceb6283fd3"
PAD_CLASS = "com/yhpad5/Pad"


def patch_tapsign(text):
    pat = re.compile(r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n.*?\n\.end method", re.S)
    hits = pat.findall(text)
    if len(hits) != 1: raise SystemExit("TapSignKit.getSign anchor count=%d" % len(hits))
    new = ("\n".join([
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        "    .registers 5",
        "",
        '    const-string v0, "' + CERT_MD5 + '"',
        "",
        "    return-object v0",
        ".end method",
    ]))
    return pat.sub(lambda m: new, text, count=1)


def patch_from(text):
    pat = re.compile(r"\.method public final from\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;\n.*?\n\.end method", re.S)
    hits = pat.findall(text)
    if len(hits) != 1: raise SystemExit("LoginTypes$Companion.from anchor count=%d" % len(hits))
    new = ("\n".join([
        ".method public final from(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;",
        "    .registers 4",
        "",
        "    sget-object v0, Lcom/taptap/sdk/login/impl/data/model/LoginTypes;->WEB:Lcom/taptap/sdk/login/impl/data/model/LoginTypes;",
        "",
        "    return-object v0",
        ".end method",
    ]))
    return pat.sub(lambda m: new, text, count=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk-in", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--java", default="java")
    ap.add_argument("--api", type=int, default=29)
    a = ap.parse_args()
    work = os.path.abspath(a.work)
    if os.path.isdir(work): shutil.rmtree(work)
    os.makedirs(work)
    tree = os.path.join(work, "tree")
    data = bytearray(open(a.apk_in, "rb").read())
    lho, csize, usize, method = ov.find_entry(data, ENTRY)
    if method != 8: raise SystemExit(ENTRY + " not deflated (method=%d)" % method)
    nl, el = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nl + el
    comp = bytes(data[doff:doff + csize])
    d = zlib.decompressobj(-15)
    dex_orig = d.decompress(comp) + d.flush()
    if len(dex_orig) != usize: raise SystemExit("official classes5 inflate mismatch")
    print("[1] official %s usize=%d csize=%d lho=%d" % (ENTRY, usize, csize, lho), flush=True)
    src = os.path.join(work, "classes5_orig.dex")
    open(src, "wb").write(dex_orig)
    ov.run([a.java, "-jar", ov.BAKSMALI_JAR, "d", "--debug-info", "false", "-a", str(a.api), "-o", tree, src])
    print("[2] baksmali ok -> %s" % tree, flush=True)
    ts = os.path.join(tree, "com", "taptap", "sdk", "kit", "internal", "utils", "TapSignKit.smali")
    lt = os.path.join(tree, "com", "taptap", "sdk", "login", "impl", "data", "model", "LoginTypes$Companion.smali")
    for p in (ts, lt):
        if not os.path.isfile(p): raise SystemExit("missing smali: " + p)
    t = patch_tapsign(open(ts, encoding="utf-8").read())
    if CERT_MD5 not in t: raise SystemExit("TapSignKit patch verify failed")
    open(ts, "w", encoding="utf-8").write(t)
    l = patch_from(open(lt, encoding="utf-8").read())
    if "isClientLogin" in l: raise SystemExit("LoginTypes$Companion still calls isClientLogin")
    open(lt, "w", encoding="utf-8").write(l)
    print("[3] TapTap patches applied: TapSignKit.getSign=%s, LoginTypes.from=WEB" % CERT_MD5, flush=True)
    pad_file = os.path.join(tree, PAD_CLASS + ".smali")
    os.makedirs(os.path.dirname(pad_file), exist_ok=True)
    pad_pkg = PAD_CLASS.replace("/", "_")
    out_dex = os.path.join(work, "classes5_patched.dex")
    n = 0
    for i in range(12):
        ov.write_pad(pad_file, pad_pkg, n)
        if os.path.exists(out_dex): os.remove(out_dex)
        ov.run([a.java, "-jar", ov.SMALI_JAR, "a", "-a", str(a.api), "-o", out_dex, tree])
        size = os.path.getsize(out_dex)
        delta = usize - size
        print("[4.%d] pad n=%d assembled=%d delta=%d" % (i, n, size, delta), flush=True)
        if delta == 0: break
        n += delta
        if n < 0: raise SystemExit("pad negative: base classes5 exceeds official usize by %d" % (-delta))
    else:
        raise SystemExit("pad did not converge")
    dex = None
    comp_new = None
    for attempt in range(0, 40):
        if attempt:
            nb = attempt
            body = "A" * (n // 2) + "B" * nb + "A" * (n - n // 2 - nb)
            ov.write_pad_body(pad_file, pad_pkg, body)
            if os.path.exists(out_dex): os.remove(out_dex)
            ov.run([a.java, "-jar", ov.SMALI_JAR, "a", "-a", str(a.api), "-o", out_dex, tree])
            if os.path.getsize(out_dex) != usize:
                raise SystemExit("pad variant %d changed dex size to %d" % (attempt, os.path.getsize(out_dex)))
        dex = open(out_dex, "rb").read()
        if len(dex) != usize: raise SystemExit("assembled classes5 size mismatch")
        for tok in (CERT_MD5.encode(),):
            if tok not in dex: raise SystemExit("classes5 missing token " + tok.decode())
        comp_new = ov.deflate_to_exact(dex, csize)
        if comp_new is not None:
            print("[5.def] deflate fit attempt=%d comp=%d" % (attempt, len(comp_new)), flush=True)
            break
    if comp_new is None: raise SystemExit("classes5 deflate fit failed")
    if zlib.decompress(comp_new, -15) != dex: raise SystemExit("classes5 deflate roundtrip mismatch")
    data[doff:doff + csize] = comp_new
    open(a.out, "wb").write(data)
    print("[6] wrote %s (%d B) dex_md5=%s dex_sha256=%s" % (a.out, len(data), hashlib.md5(dex).hexdigest(), hashlib.sha256(dex).hexdigest()), flush=True)


if __name__ == "__main__":
    main()
