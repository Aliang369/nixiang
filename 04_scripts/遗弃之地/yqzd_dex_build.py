#!/usr/bin/env python3
# script-policy: {"purpose":"遗弃之地 0.1.70 星光版 · 三个 dex 等长改造并原地覆盖官方包","inputs":"官方 TapTap 底包 + Cargo.smali + 官方证书指纹常量","outputs":"未签名成品 APK（CD 的 crc/csz/usz/lho 全部沿用官方值）","boundary":"只改三个 dex 内容；不新增/删除条目；不签名、不插 cargo","evidence":"10_docs/遗弃之地/分析_0.1.70_原版对照与复刻清单_20261202.md §2"}
"""遗弃之地 0.1.70 · dex 等长改造（含 Pad 补齐 + deflate 定长 + CD 零改动）

用法：
  python3 04_scripts/遗弃之地/yqzd_dex_build.py \
     --base 02_apks/遗弃之地/yqzd_0.1.70_taptap_base.apk \
     --cargo-smali /tmp/yqzd_cargo/smali \
     --out 13_scratch/yqzd_stage/c163.apk
"""
import argparse, os, re, shutil, struct, subprocess, sys, zlib

NIXIANG = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "smali-fat.jar")
BAKSMALI = os.path.join(NIXIANG, "01_tools", "smali", "baksmali")
JAVA = os.environ.get("NIXIANG_JAVA", "java")

SHA1_CERT = "01:FE:3C:40:DC:49:11:1C:12:5C:BB:91:07:38:33:7F:43:D9:3F:2F"
MD5_CERT = "78f6bcb52729766e5e3336b442737102"

def sh(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write((r.stdout or "")[-2000:] + "\n" + (r.stderr or "")[-2000:] + "\n")
        raise SystemExit("cmd failed: " + " ".join(cmd))
    return r


def find_entry(data, name):
    eocd = data.rfind(b"PK\x05\x06")
    if eocd < 0:
        raise SystemExit("no EOCD")
    cd_off = struct.unpack_from("<I", data, eocd + 16)[0]
    total = struct.unpack_from("<H", data, eocd + 10)[0]
    p = cd_off
    for _ in range(total):
        if data[p:p + 4] != b"PK\x01\x02":
            raise SystemExit("bad CD")
        method, = struct.unpack_from("<H", data, p + 10)
        csize, = struct.unpack_from("<I", data, p + 20)
        usize, = struct.unpack_from("<I", data, p + 24)
        nlen, elen, clen = struct.unpack_from("<HHH", data, p + 28)
        nm = bytes(data[p + 46:p + 46 + nlen])
        lho, = struct.unpack_from("<I", data, p + 42)
        if nm == name.encode():
            return lho, csize, usize, method
        p += 46 + nlen + elen + clen
    raise SystemExit("entry not found: " + name)


def read_entry(data, name):
    lho, csize, usize, method = find_entry(data, name)
    nlen, elen = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nlen + elen
    blob = bytes(data[doff:doff + csize])
    raw = zlib.decompress(blob, -15) if method == 8 else blob
    if len(raw) != usize:
        raise SystemExit("entry size mismatch " + name)
    return raw, lho, csize, usize, method


def _deflate_cands(buf, wide):
    """枚举压缩参数。注意：不能改 dex 内容（string_ids 必须保持字典序），只能调参数找死长度。"""
    lvls = (9, 8, 7) if not wide else (9, 8, 7, 6, 5)
    wbs = (15, 14, 13, 12) if not wide else (15, 14, 13, 12, 11)
    mls = (9, 8, 7, 6) if not wide else (9, 8, 7, 6, 5, 4)
    sts = (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED) if not wide else (
        zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED, zlib.Z_RLE, zlib.Z_FIXED)
    out = []
    for lvl in lvls:
        for wb in wbs:
            for ml in mls:
                for st in sts:
                    co = zlib.compressobj(lvl, zlib.DEFLATED, -wb, ml, st)
                    out.append(co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH))
    return out


def deflate_to_exact(buf, target):
    """产出长度恰为 target 的 raw deflate 流（尾部补 5B 空 stored 块，最后一块换 final 标记）。"""
    for wide in (False, True):
        for base in _deflate_cands(buf, wide):
            extra = target - len(base)
            if extra >= 5 and extra % 5 == 0:
                out = (base + b"\x00\x00\x00\xff\xff" * (extra // 5))[:-5] + b"\x01\x00\x00\xff\xff"
                if len(out) == target and zlib.decompress(out, -15) == buf:
                    return out
    raise SystemExit("no deflate exact match (target=%d)" % target)


def assemble(tree, out):
    if os.path.exists(out):
        os.remove(out)
    sh([JAVA, "-jar", SMALI_JAR, "a", "-a", "24", "-o", out, tree])
    return os.path.getsize(out)


def write_pad(tree, cls, n, k=0):
    path = os.path.join(tree, cls + ".smali")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    k = max(0, min(n, k))
    body = "A" * (n - k) + "Z" * k   # 尾部掺 Z 调熵（smali 会重排 string_ids，字典序安全）
    with open(path, "w") as f:
        f.write((".class public final L%s;\n.super Ljava/lang/Object;\n\n"
                 ".method public static pad()Ljava/lang/String;\n    .registers 1\n\n"
                 '    const-string v0, "%s"\n\n    return-object v0\n.end method\n') % (cls, body))


def replace_method_body(path, sig, body):
    lines = open(path, encoding="utf-8").read().split("\n")
    try:
        start = next(i for i, l in enumerate(lines) if l.startswith(".method ") and sig in l)
    except StopIteration:
        raise SystemExit("method not found: %s in %s" % (sig, path))
    end = next(i for i in range(start, len(lines)) if lines[i].strip() == ".end method")
    head = lines[:start + 1]
    tail = lines[end:]
    return "\n".join(head + body + tail), path


def patch_app_activity(tree):
    p = os.path.join(tree, "com/cocos/game/AppActivity.smali")
    txt = open(p, encoding="utf-8").read()
    hook = ("    invoke-static {p0}, Lcom/starry/magic/yqzd/Cargo;->bootstrap(Landroid/content/Context;)V")
    if "Cargo;->bootstrap" in txt:
        return p
    anchor = "    invoke-super {p0, p1}, Lcom/cocos/lib/CocosActivity;->onCreate(Landroid/os/Bundle;)V"
    if anchor not in txt:
        raise SystemExit("AppActivity onCreate anchor missing")
    txt = txt.replace(anchor, anchor + "\n\n" + hook, 1)
    open(p, "w", encoding="utf-8").write(txt)
    return p


def patch_simple(tree, rel, sig, body):
    p = os.path.join(tree, rel)
    if not os.path.exists(p):
        raise SystemExit("missing: " + rel)
    txt, _ = replace_method_body(p, sig, body)
    open(p, "w", encoding="utf-8").write(txt)
    return p


def build_dex(base_data, work, name, mutate, target_usize):
    tree = os.path.join(work, name.replace(".dex", ""))
    if os.path.exists(tree):
        shutil.rmtree(tree)
    raw, lho, csize, usize, method = read_entry(base_data, name)
    src = os.path.join(work, name)
    open(src, "wb").write(raw)
    sh([BAKSMALI, "d", src, "-o", tree, "--debug-info", "false"])
    mutate(tree)
    out = os.path.join(work, "out_" + name)
    for attempt in range(12):
        cls = "com/starry/magic/yqzd/Pad" + ("" if attempt == 0 else chr(65 + attempt - 1))
        pad_file = os.path.join(tree, cls + ".smali")
        n = max(target_usize - usize, 0)
        dex = b""
        kk = 0 if attempt == 0 else max(1, (n * attempt) // 10)
        for it in range(8):
            write_pad(tree, cls, n, kk)
            size = assemble(tree, out)
            d = target_usize - size
            print("  [%s] pad(%s) iter=%d len=%d size=%d delta=%d" % (name, cls[-6:], it, n, size, d))
            if d == 0:
                break
            n += d
            kk = 0 if attempt == 0 else max(1, (n * attempt) // 10)
            if n < 0:
                raise SystemExit("pad negative")
        else:
            raise SystemExit("pad not converged for " + name)
        dex = open(out, "rb").read()
        if len(dex) != target_usize:
            raise SystemExit("dex size mismatch")
        try:
            comp = deflate_to_exact(dex, csize)
            return comp, dex, lho, csize, usize, method
        except SystemExit:
            print("  [%s] 压缩余数不匹配，换 Pad 类名重编（attempt=%d）" % (name, attempt + 1))
            os.remove(pad_file)
    raise SystemExit("deflate exact failed after retries: " + name)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--cargo-smali", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="/tmp/yqzd_dexbuild")
    a = ap.parse_args()

    os.makedirs(a.work, exist_ok=True)
    data = bytearray(open(a.base, "rb").read())

    specs = []
    specs.append(("classes.dex", None))
    specs.append(("classes2.dex", None))
    specs.append(("classes3.dex", None))

    def mut1(tree):
        shutil.copytree(os.path.join(a.cargo_smali, "com"), os.path.join(tree, "com"), dirs_exist_ok=True)
        patch_app_activity(tree)

    def mut2(tree):
        patch_simple(tree, "com/hortorgames/gamesdk/common/utils/SignCheck.smali",
                     "getCertificateSHA1Fingerprint",
                     ["    .registers 1", "",
                      '    const-string p0, "%s"' % SHA1_CERT, "",
                      "    return-object p0"])

    def mut3(tree):
        patch_simple(tree, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali", "getSign",
                     ["    .registers 2", "",
                      '    const-string p1, "%s"' % MD5_CERT, "",
                      "    return-object p1"])
        patch_simple(tree, "com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali",
                     "canHandle",
                     ["    .registers 3", "",
                      "    const/4 p0, 0x0", "",
                      "    return p0"])


    muts = {"classes.dex": mut1, "classes2.dex": mut2, "classes3.dex": mut3}

    for name, _ in specs:
        lho, csize, usize, method = find_entry(data, name)
        print("[%s] usize=%d csize=%d" % (name, usize, csize))
        comp, dex, lho, csize, usize, method = build_dex(data, a.work, name, muts[name], usize)
        if zlib.decompress(comp, -15) != dex:
            raise SystemExit("inflate check failed " + name)
        nl, el = struct.unpack_from("<HH", data, lho + 26)
        doff = lho + 30 + nl + el
        data[doff:doff + csize] = comp
        print("[%s] ok (CD untouched)" % name)

    open(a.out, "wb").write(data)
    print("[done]", a.out, len(data))


if __name__ == "__main__":
    main()
