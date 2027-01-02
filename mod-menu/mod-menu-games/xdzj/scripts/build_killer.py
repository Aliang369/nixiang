#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""现代战舰 xdzj — 私有 MT KillerApplication193 签名兼容 dex 烘焙（只处理签名查询，文件重定向留空禁用）。"""
import argparse
import base64
import hashlib
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path


def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    sys.exit(1)


def cert_der_from_v2(apk: Path) -> bytes:
    with apk.open("rb") as f:
        f.seek(0, 2)
        sz = f.tell()
        f.seek(sz - 65557 if sz > 65557 else 0)
        tail = f.read()
        pos = tail.rfind(b"PK\x05\x06")
        if pos < 0:
            die("EOCD not found")
        cd_off = struct.unpack_from("<I", tail, pos + 16)[0]
        f.seek(cd_off - 24)
        size2 = struct.unpack("<Q", f.read(8))[0]
        magic = f.read(16)
        if magic != b"APK Sig Block 42":
            die("APK Sig Block magic missing")
        blk_start = cd_off - size2 - 8
        f.seek(blk_start)
        size1 = struct.unpack("<Q", f.read(8))[0]
        if size1 != size2:
            die("sig block size mismatch")
        body = f.read(size1 - 24)
    pairs = {}
    p = 0
    while p + 8 <= len(body):
        ln = struct.unpack_from("<Q", body, p)[0]
        p += 8
        pid = body[p:p + 4]
        val = body[p + 4:p + ln]
        p += ln
        pairs[struct.unpack("<I", pid)[0]] = val
    v2 = pairs.get(0x7109871A) or pairs.get(0xF05368C0)
    if not v2:
        die("v2/v3 signing block entry missing")

    def lp(b, off):
        n = struct.unpack_from("<I", b, off)[0]
        return b[off + 4:off + 4 + n], off + 4 + n

    signers, _ = lp(v2, 0)
    signer, _ = lp(signers, 0)
    signed_data, _ = lp(signer, 0)
    _, o3 = lp(signed_data, 0)
    certs_seq, _ = lp(signed_data, o3)
    der, _ = lp(certs_seq, 0)
    return der


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--java", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    game_dir = Path(__file__).resolve().parents[1]
    nixiang = game_dir.parents[2]
    base = nixiang / "02_apks" / "Modern Warships(官方原版).apk"
    tpl = game_dir / "assets" / "killer_smali"
    jar = nixiang / "01_tools" / "smali" / "smali-fat.jar"
    stage = nixiang / "13_scratch" / "xdzj_killer" / "dec"

    der = cert_der_from_v2(base)
    sha = hashlib.sha256(der).hexdigest()
    if sha != "9f638f2527f523a1150d9b90344b8f9bf125bbd60dd44ab900ff3727fb8aa1dd":
        die("official cert sha256 mismatch: " + sha)
    sig = base64.b64encode(der).decode("ascii")
    pkg = "com.Shooter.ModernWarships"

    if stage.exists():
        shutil.rmtree(stage)
    stage.parent.mkdir(parents=True, exist_ok=True)
    # 模板存放在 assets/killer_smali/bin/mt/...，对应 Java 包 bin.mt.signature
    shutil.copytree(tpl / "bin", stage / "bin")
    f = stage / "bin" / "mt" / "signature" / "KillerApplication193.smali"
    if not f.is_file():
        die("missing template smali: " + str(f))
    t = f.read_text(encoding="utf-8")
    if "@@CERT_B64_WRAPPED@@" not in t or '"@@PKG@@"' not in t:
        die("template placeholders missing")
    wrapped = "\\n".join(sig[j:j + 64] for j in range(0, len(sig), 64)) + "\\n"
    t = t.replace("@@CERT_B64_WRAPPED@@", wrapped)
    t = t.replace('"@@PKG@@"', '"%s"' % pkg)
    f.write_text(t, encoding="utf-8")

    # 确认 killOpen 在空参时只走 return-void（不改文件路径读取）
    if "killOpen" not in t:
        die("killOpen call missing")

    tmp_dex = stage.parent / "killer.dex"
    if tmp_dex.exists():
        tmp_dex.unlink()
    r = subprocess.run([a.java, "-jar", str(jar), "assemble", str(stage), "-o", str(tmp_dex)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        die("smali assemble failed: " + (r.stdout + r.stderr)[-2000:])
    data = tmp_dex.read_bytes()
    for must in (pkg.encode(), sig[:40].encode(), b"KillerApplication193", b"Landroid/app/Application;"):
        if must not in data:
            die("killer dex missing expected bytes: " + must.decode(errors="ignore"))
    for bad in (b"@@", b"mxyzt", b"muyegame", b"blfx"):
        if bad in data:
            die("killer dex contains forbidden marker: " + bad.decode())
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    print("[killer] built %s (%d B, sha256=%s)" % (out, len(data), hashlib.sha256(data).hexdigest()))


if __name__ == "__main__":
    main()
