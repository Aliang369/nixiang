#!/usr/bin/env python3
"""火力苏打 1.42.2327580 · TapTap 强制网页登录：官方 classes.dex 等长原地覆盖。

- 锚点：com/taptap/sdk/ui/ActivityHandler.authorize(LoginRequest) 恒抛 ActivityNotFoundException("starry_force_web_login")
  → LoginClient.sendLoginRequest 的 catch → handlePhoneVerify(2) 为 false（无手机登录回调）→ webViewHandler.authorize(p1)。
- 与 classes2.dex 的 bootstrap 覆盖同一机制：baksmali（去 debug info）→ 改 smali → Pad 补齐到官方 usize → 精确 deflate 回官方 csize。
"""
import argparse, hashlib, os, shutil, struct, subprocess, sys, zlib

NIXIANG = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", ".."))
BAKSMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "baksmali-fat.jar")
SMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "smali-fat.jar")
ENTRY = "classes.dex"
TARGET = os.path.join("com", "taptap", "sdk", "ui", "ActivityHandler.smali")
PAD_CLASS = "com/hlsdtappad/Pad"

NEW_AUTHORIZE = """.method public authorize(Lcom/taptap/sdk/LoginRequest;)V
    .registers 4
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Ljava/lang/Exception;
        }
    .end annotation

    new-instance v0, Landroid/content/ActivityNotFoundException;
    const-string v1, "starry_force_web_login"
    invoke-direct {v0, v1}, Landroid/content/ActivityNotFoundException;-><init>(Ljava/lang/String;)V
    throw v0
.end method"""


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        sys.stderr.write("CMD FAILED: " + " ".join(str(x) for x in cmd) + "\n")
        sys.stderr.write(r.stdout[-3000:] + "\n" + r.stderr[-3000:] + "\n")
        raise SystemExit(1)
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
            raise SystemExit("bad central directory")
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


def deflate_to_exact(buf, target):
    best = None
    for level in range(9, 0, -1):
        for strat in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_RLE, zlib.Z_HUFFMAN_ONLY):
            for ml in (9, 8):
                co = zlib.compressobj(level, zlib.DEFLATED, -15, ml, strat)
                s = co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH)
                r = target - len(s)
                if r >= 5 and r % 5 == 0:
                    return (s + b"\x00\x00\x00\xff\xff" * (r // 5))[:-5] + b"\x01\x00\x00\xff\xff"
                if best is None or (0 <= target - len(s) < target - len(best[1])):
                    best = (level, s)
    return None


def write_pad_body(path, pkg, body):
    src = (".class public final L%s;\n"
           ".super Ljava/lang/Object;\n\n"
           ".method public static pad()Ljava/lang/String;\n"
           "    .registers 1\n\n"
           '    const-string v0, "%s"\n\n'
           "    return-object v0\n"
           ".end method\n") % (pkg, body)
    with open(path, "w", encoding="ascii") as f:
        f.write(src)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk-in", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--java", default="java")
    ap.add_argument("--api", type=int, default=21)
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)
    tree = os.path.join(work, "tree")

    data = bytearray(open(a.apk_in, "rb").read())
    lho, csize, usize, method = find_entry(data, ENTRY)
    if method != 8:
        raise SystemExit("classes.dex not deflated (method=%d)" % method)
    nl, el = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nl + el
    d = zlib.decompressobj(-15)
    dex_official = d.decompress(bytes(data[doff:doff + csize])) + d.flush()
    if len(dex_official) != usize:
        raise SystemExit("official classes.dex inflate mismatch %d != %d" % (len(dex_official), usize))
    print("[1] official %s usize=%d csize=%d lho=%d" % (ENTRY, usize, csize, lho), flush=True)

    src_dex = os.path.join(work, "classes_orig.dex")
    open(src_dex, "wb").write(dex_official)
    run([a.java, "-jar", BAKSMALI_JAR, "d", "--debug-info", "false", "-a", str(a.api), "-o", tree, src_dex])
    print("[2] baksmali ok", flush=True)

    tp = os.path.join(tree, TARGET)
    t = open(tp, encoding="utf-8").read()
    start = t.find(".method public authorize(Lcom/taptap/sdk/LoginRequest;)V")
    if start < 0 or t.count(".method public authorize(Lcom/taptap/sdk/LoginRequest;)V") != 1:
        raise SystemExit("ActivityHandler.authorize anchor missing/ambiguous")
    end = t.find("\n.end method", start)
    if end < 0:
        raise SystemExit("authorize end not found")
    end += len("\n.end method")
    t = t[:start] + NEW_AUTHORIZE + t[end:]
    if t.count("starry_force_web_login") != 1:
        raise SystemExit("patch not applied exactly once")
    open(tp, "w", encoding="utf-8").write(t)
    print("[3] patched ActivityHandler.authorize -> throw ActivityNotFoundException", flush=True)

    pad_file = os.path.join(tree, PAD_CLASS + ".smali")
    os.makedirs(os.path.dirname(pad_file), exist_ok=True)
    pad_pkg = PAD_CLASS.replace("/", "_")
    out_dex = os.path.join(work, "classes_patched.dex")
    n = 0
    for i in range(12):
        write_pad_body(pad_file, pad_pkg, "A" * n)
        if os.path.exists(out_dex):
            os.remove(out_dex)
        run([a.java, "-jar", SMALI_JAR, "a", "-a", str(a.api), "-o", out_dex, tree])
        size = os.path.getsize(out_dex)
        delta = usize - size
        print("[4.%d] pad n=%d assembled=%d delta=%d" % (i, n, size, delta), flush=True)
        if delta == 0:
            break
        n += delta
        if n < 0:
            raise SystemExit("pad length negative: base dex exceeds official usize by %d" % (-delta))
    else:
        raise SystemExit("pad did not converge")

    dex = None
    comp = None
    for attempt in range(0, 40):
        if attempt:
            nb = attempt
            body = "A" * (n // 2) + "B" * nb + "A" * (n - n // 2 - nb)
            write_pad_body(pad_file, pad_pkg, body)
            if os.path.exists(out_dex):
                os.remove(out_dex)
            run([a.java, "-jar", SMALI_JAR, "a", "-a", str(a.api), "-o", out_dex, tree])
            if os.path.getsize(out_dex) != usize:
                raise SystemExit("pad variant %d changed dex size to %d" % (attempt, os.path.getsize(out_dex)))
        dex = open(out_dex, "rb").read()
        if len(dex) != usize:
            raise SystemExit("assembled dex size mismatch")
        for token in (b"starry_force_web_login", b"ActivityHandler", b"WebViewHandler"):
            if token not in dex:
                raise SystemExit("patched dex missing token: " + token.decode())
        comp = deflate_to_exact(dex, csize)
        if comp is not None:
            print("[4.def] deflate fit at pad variant=%d comp=%d" % (attempt, len(comp)), flush=True)
            break
    if comp is None:
        raise SystemExit("no deflate padding fit after pad variants")
    if len(comp) != csize:
        raise SystemExit("compressed size mismatch %d != %d" % (len(comp), csize))
    if zlib.decompress(comp, -15) != dex:
        raise SystemExit("deflate roundtrip mismatch")
    data[doff:doff + csize] = comp
    open(a.out, "wb").write(data)
    print("[5] wrote %s (%d B) dex_md5=%s" % (a.out, len(data), hashlib.md5(dex).hexdigest()), flush=True)


if __name__ == "__main__":
    main()
