#!/usr/bin/env python3
"""Decode a WB (斌哥新版菜单) WBTCFG01 v2 text container.

The container lives in libwbmod.so (.wbtext_cfg) or in a runtime .bss dump.
It only carries UI strings; gameplay hook descriptors are separate.

Usage:
  python3 decode_wbtcfg.py <libwbmod.so|bss_dump.bin> [--json out.json]

Verified against:
  嘟嘟脸恶作剧 1.7.0 libwbmod.so (1,614,192 B, sha256 fe872850...)
  count=94 total=6377, container at file offset 0x390c0
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys

MAGIC = b"WBTCFG01"
ENC_LABEL = b"WBText/enc/v2"


def find_container(data: bytes, hint: int | None) -> int:
    if hint is not None:
        if data[hint:hint + 8] != MAGIC:
            raise SystemExit(f"no WBTCFG01 at 0x{hint:x}")
        return hint
    off = data.find(MAGIC)
    while off >= 0:
        # Skip the bare label string in .rodata: require a sane v2 header.
        try:
            ver, _flags, _kdf, _active = struct.unpack_from("<4I", data, off + 8)
            count, total = struct.unpack_from("<2I", data, off + 0x78)
            if ver == 2 and 0 < count < 4096 and off + 0x2494 + total <= len(data):
                return off
        except struct.error:
            pass
        off = data.find(MAGIC, off + 1)
    raise SystemExit("WBTCFG01 container not found")


def keystream(denc: bytes, rec_iv: bytes, block: int) -> bytes:
    # 32-byte blocks; block index is per-record (starts at 0), NOT record index.
    return hashlib.sha256(denc + rec_iv + struct.pack(">I", block)).digest()


def decode(data: bytes, base: int) -> list[str]:
    ver, flags, kdf_variants, active = struct.unpack_from("<4I", data, base + 8)
    if ver != 2:
        raise SystemExit(f"unsupported container version {ver}")
    module = data[base + 0x18:base + 0x30].split(b"\0", 1)[0].decode("latin1")
    ka = data[base + 0x40:base + 0x50]
    kb = data[base + 0x50:base + 0x60]
    perm = data[base + 0x60:base + 0x70]
    tag, key32, count, total = struct.unpack_from("<4I", data, base + 0x70)

    key16 = bytes(ka[i] ^ kb[perm[i]] ^ ((i * 29 + 7) & 0xFF) for i in range(16))
    global_iv = data[base + 0x2484:base + 0x2494]
    denc = hashlib.sha256(global_iv + key16 + ENC_LABEL).digest()

    tab = struct.unpack_from(f"<{count + 1}I", data, base + 0x1480)
    if tab[-1] != total:
        raise SystemExit(f"table total {tab[-1]} != header total {total}")

    rec_base = base + 0x2494
    out: list[str] = []
    for i in range(count):
        rec = data[rec_base + tab[i]:rec_base + tab[i + 1]]
        rec_iv, payload, _mac = rec[:16], rec[16:-32], rec[-32:]
        plain = bytearray(payload)
        for blk in range((len(plain) + 31) // 32):
            ks = keystream(denc, rec_iv, blk)
            start = blk * 32
            for j in range(min(32, len(plain) - start)):
                plain[start + j] ^= ks[j]
        out.append(plain.decode("utf-8", "replace"))

    if module != "libwbmod.so":
        print(f"warn: module field is {module!r}", file=sys.stderr)
    print(f"# ver={ver} flags=0x{flags:x} kdf={kdf_variants} active={active} "
          f"count={count} total={total} tag={tag} key32=0x{key32:x}", file=sys.stderr)
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("--offset", type=lambda s: int(s, 0), default=None)
    ap.add_argument("--json", default=None)
    args = ap.parse_args()

    data = open(args.input, "rb").read()
    texts = decode(data, find_container(data, args.offset))
    for i, text in enumerate(texts):
        print(f"{i}\t{text}")
    if args.json:
        with open(args.json, "w", encoding="utf-8") as fh:
            json.dump(texts, fh, ensure_ascii=False, indent=1)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
