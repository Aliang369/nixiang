#!/usr/bin/env python3
"""从魂坠深境官方底包 v2 签名块提取证书 DER，烘焙本游戏私有 killer smali（不改共享模板）。"""
import argparse
import base64
import hashlib
import shutil
import struct
from pathlib import Path

OFFICIAL_SHA256 = "765f0ea053b08151a961fce09d02576ac993c876682a1ebd900c29b58ca9e516"
PACKAGE = "com.chillyroom.containerofsoul.yw"


def extract_cert_der(apk: Path) -> bytes:
    d = apk.read_bytes()
    i = d.rfind(b"PK\x05\x06")
    assert i > 0, "EOCD not found"
    cd_off = struct.unpack("<I", d[i + 16:i + 20])[0]
    blk_size = struct.unpack("<Q", d[cd_off - 24:cd_off - 16])[0]
    start = cd_off - blk_size - 8
    assert d[start:start + 8] == struct.pack("<Q", blk_size), "APK Signing Block magic mismatch"
    pairs = d[start + 8:cd_off - 24]
    off, v2 = 0, None
    while off < len(pairs):
        plen = struct.unpack("<Q", pairs[off:off + 8])[0]
        pid = struct.unpack("<I", pairs[off + 8:off + 12])[0]
        val = pairs[off + 12:off + 8 + plen]
        if pid == 0x7109871a:
            v2 = val
        off += 8 + plen
    assert v2, "v2 signature block (0x7109871a) not found"
    o = 4
    o += 4
    o += 4
    dg = struct.unpack("<I", v2[o:o + 4])[0]
    o += 4 + dg
    o += 4
    ln = struct.unpack("<I", v2[o:o + 4])[0]
    o += 4
    der = v2[o:o + ln]
    assert der[:1] == b"\x30", "certificate DER malformed"
    return der


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--killer-src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--package", default=PACKAGE)
    a = ap.parse_args()
    out = Path(a.out)
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(a.killer_src, out)
    main_smali = out / "mt/signature/KillerApplication193.smali"
    t = main_smali.read_text(encoding="utf-8")
    der = extract_cert_der(Path(a.base))
    sha = hashlib.sha256(der).hexdigest()
    if sha != OFFICIAL_SHA256:
        raise SystemExit("官方证书指纹不符: %s" % sha)
    b64 = base64.b64encode(der).decode()
    wrapped = "\\n".join(b64[i:i + 76] for i in range(0, len(b64), 76))
    assert "@@CERT_B64_WRAPPED@@" in t and "@@PKG@@" in t, "killer placeholders missing"
    t = t.replace("@@CERT_B64_WRAPPED@@", wrapped).replace("@@PKG@@", a.package)
    assert "@@CERT_B64_WRAPPED@@" not in t and "@@PKG@@" not in t
    main_smali.write_text(t, encoding="utf-8", newline="\n")
    print("killer cert DER md5=%s size=%d sha256=%s" % (hashlib.md5(der).hexdigest(), len(der), sha))


if __name__ == "__main__":
    main()
