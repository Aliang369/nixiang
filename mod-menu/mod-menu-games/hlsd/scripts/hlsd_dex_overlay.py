#!/usr/bin/env python3
"""火力苏打 1.42.2327580 · ACE 零增条目布局：引导类合并进官方 classes2.dex 等长原地覆盖。

复用蓝色星原 1.0.1 已实测形态（lsxyly_dex_pack.py / lsxyly_dex_overlay_raw.py）：
  - 官方包所有 ZIP 条目/字段/顺序不变，只原地替换 classes2.dex 的压缩流；
  - classes2.dex 反编译（去 debug info）→ 合并 bootstrap smali + 在 GamePlayerActivity.onCreate
    invoke-super 之后调用 HlsdPayloadLoader.start(p0)（与斌哥 Cargo.bootstrap 同位置）→ Pad 类补齐到官方 usize → 精确 deflate 到官方 csize。
"""
import argparse, hashlib, os, shutil, struct, subprocess, sys, zlib

NIXIANG = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", ".."))
JAVA_BIN = os.environ.get("NIXIANG_JAVA", "java")
BAKSMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "baksmali-fat.jar")
SMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "smali-fat.jar")
ENTRY = "classes2.dex"
PAD_CLASS = "com/hlsdpad/Pad"
ANCHOR = "    invoke-super {p0, p1}, Lcom/unity3d/player/UnityPlayerActivity;->onCreate(Landroid/os/Bundle;)V\n"
INJECT = "    invoke-super {p0, p1}, Lcom/unity3d/player/UnityPlayerActivity;->onCreate(Landroid/os/Bundle;)V\n    invoke-static {p0}, Lcom/starry/magic/hlsd/HlsdPayloadLoader;->start(Landroid/content/Context;)V\n"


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


def write_pad(path, pkg, n):
    write_pad_body(path, pkg, "A" * n)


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
    ap.add_argument("--base", required=True)
    ap.add_argument("--bootstrap-smali", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--java", default=JAVA_BIN)
    ap.add_argument("--api", type=int, default=29)
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)
    tree = os.path.join(work, "tree")

    data = bytearray(open(a.base, "rb").read())
    lho, csize, usize, method = find_entry(data, ENTRY)
    if method != 8:
        raise SystemExit("classes3.dex not deflated (method=%d)" % method)
    nl, el = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nl + el
    comp_official = bytes(data[doff:doff + csize])
    d = zlib.decompressobj(-15)
    dex_official = d.decompress(comp_official) + d.flush()
    if len(dex_official) != usize:
        raise SystemExit("official classes3.dex inflate mismatch %d != %d" % (len(dex_official), usize))
    print("[1] official %s usize=%d csize=%d lho=%d" % (ENTRY, usize, csize, lho), flush=True)

    src_dex = os.path.join(work, "classes2_orig.dex")
    open(src_dex, "wb").write(dex_official)
    run([a.java, "-jar", BAKSMALI_JAR, "d", "--debug-info", "false", "-a", str(a.api), "-o", tree, src_dex])
    print("[2] baksmali ok -> %s" % tree, flush=True)

    bs = os.path.abspath(a.bootstrap_smali)
    if not os.path.isdir(bs):
        raise SystemExit("missing bootstrap smali dir: " + bs)
    copied = 0
    for root_dir, _dirs, files in os.walk(bs):
        for fn in files:
            if not fn.endswith(".smali"):
                continue
            src = os.path.join(root_dir, fn)
            rel = os.path.relpath(src, bs)
            dst = os.path.join(tree, rel)
            if os.path.exists(dst):
                raise SystemExit("bootstrap class conflicts with official dex: " + rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(src, dst)
            copied += 1
    print("[3] merged bootstrap smali files=%d" % copied, flush=True)

    ga = os.path.join(tree, "com", "xindong", "t3game", "GamePlayerActivity.smali")
    t = open(ga, encoding="utf-8").read()
    if t.count(ANCHOR) != 1:
        raise SystemExit("GamePlayerActivity anchor count=%d" % t.count(ANCHOR))
    t = t.replace(ANCHOR, INJECT)
    open(ga, "w", encoding="utf-8").write(t)
    print("[4] patched GamePlayerActivity.onCreate after invoke-super", flush=True)

    pad_file = os.path.join(tree, PAD_CLASS + ".smali")
    os.makedirs(os.path.dirname(pad_file), exist_ok=True)
    pad_pkg = PAD_CLASS.replace("/", "_")
    out_dex = os.path.join(work, "classes2_patched.dex")
    n = 0
    size = 0
    for i in range(12):
        write_pad(pad_file, pad_pkg, n)
        if os.path.exists(out_dex):
            os.remove(out_dex)
        run([a.java, "-jar", SMALI_JAR, "a", "-a", str(a.api), "-o", out_dex, tree])
        size = os.path.getsize(out_dex)
        delta = usize - size
        print("[5.%d] pad n=%d assembled=%d delta=%d" % (i, n, size, delta), flush=True)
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
        for token in (b"HlsdPayloadLoader", b"HlsdHooks", b"HlsdSigSpoof", b"GuardBoot", b"GuardEd25519", b"GamePlayerActivity"):
            if token not in dex:
                raise SystemExit("patched dex missing token: " + token.decode())
        comp = deflate_to_exact(dex, csize)
        if comp is not None:
            print("[5.def] deflate fit at pad variant=%d comp=%d" % (attempt, len(comp)), flush=True)
            break
    if comp is None:
        raise SystemExit("no deflate padding fit after pad variants")
    if len(comp) != csize:
        raise SystemExit("compressed size mismatch %d != %d" % (len(comp), csize))
    if zlib.decompress(comp, -15) != dex:
        raise SystemExit("deflate roundtrip mismatch")
    data[doff:doff + csize] = comp
    open(a.out, "wb").write(data)
    print("[6] wrote %s (%d B) dex_md5=%s dex_sha256=%s" % (
        a.out, len(data), hashlib.md5(dex).hexdigest(), hashlib.sha256(dex).hexdigest()), flush=True)


if __name__ == "__main__":
    main()