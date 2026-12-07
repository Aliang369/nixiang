#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""汉克旅店 热更程序集提取器（UnityFS + LZ4/LZ4HC，明文 PE）

输入：APK 内 bundle 或设备 YooAsset 缓存里的 bundle（UnityFS 头）
输出：Assembly-CSharp.dll（明文 .NET 程序集）

用法：
  python3 04_scripts/汉克旅店/extract_hotupdate_dll.py <bundle> <out.dll> [--expect-size N] [--expect-sha256 HEX]

判据：
  - bundle 头必须是 "UnityFS\0"；
  - 解压后的 SerializedFile 里必须找到 PE（MZ + PE\0\0 + CLI 目录非空）；
  - 给了 --expect-size / --expect-sha256 时必须逐项命中，否则非零退出。

本脚本只依赖 Python 标准库 + lz4（LZ4/LZ4HC 块）。
"""
import argparse
import hashlib
import io
import struct
import sys


def be32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def be64(b, o):
    return struct.unpack_from(">Q", b, o)[0]


def cstr(b, o):
    e = b.index(b"\x00", o)
    return b[o:e].decode("utf-8", "replace"), e + 1


def decompress_block(data, comp_type, usize):
    if comp_type == 0:
        return data
    if comp_type in (2, 3):  # LZ4 / LZ4HC
        import lz4.block
        return lz4.block.decompress(data, uncompressed_size=usize)
    if comp_type == 1:  # LZMA（Unity 私有头：u64 size + 5 字节 props + 数据）
        import lzma
        if len(data) < 13:
            raise ValueError("LZMA 块过短")
        props = data[5:10]
        dict_size = struct.unpack_from("<I", props, 1)[0]
        filters = [{
            "id": lzma.FILTER_LZMA1,
            "lc": props[0] % 9,
            "lp": (props[0] // 9) % 5,
            "pb": props[0] // 45,
            "dict_size": dict_size,
        }]
        return lzma.decompress(data[13:], format=lzma.FORMAT_RAW, filters=filters)
    raise ValueError("未知压缩类型 %d" % comp_type)


def parse_unityfs(blob):
    if blob[:8] != b"UnityFS\x00":
        raise ValueError("不是 UnityFS bundle: %r" % blob[:8])
    o = 8
    version = be32(blob, o); o += 4
    unity_ver, o = cstr(blob, o)
    unity_rev, o = cstr(blob, o)
    total_size = be64(blob, o); o += 8
    cbi_size = be32(blob, o); o += 4
    ubi_size = be32(blob, o); o += 4
    flags = be32(blob, o); o += 4
    if version >= 7:
        # UnityFS v7+：头部按 16 字节对齐后再放 blocksInfo
        o = (o + 15) & ~15
    header_end = o

    comp_type = flags & 0x3F
    blocks_at_end = bool(flags & 0x80)
    combined = bool(flags & 0x40)
    print("[hdr] version=%d unity=%s rev=%s size=%d cbi=%d ubi=%d flags=0x%x comp=%d atEnd=%s combined=%s"
          % (version, unity_ver, unity_rev, total_size, cbi_size, ubi_size, flags, comp_type,
             blocks_at_end, combined))

    if blocks_at_end:
        bi_off = len(blob) - cbi_size
        data_off = header_end
    else:
        bi_off = header_end
        data_off = header_end + cbi_size

    bi_raw = blob[bi_off:bi_off + cbi_size]
    bi = decompress_block(bi_raw, comp_type, ubi_size)
    if len(bi) != ubi_size:
        raise ValueError("blocksInfo 长度不符: %d != %d" % (len(bi), ubi_size))

    p = 16  # uncompressedDataHash
    nblocks = struct.unpack_from(">I", bi, p)[0]; p += 4
    blocks = []
    for _ in range(nblocks):
        us, cs, bf = struct.unpack_from(">IIH", bi, p); p += 10
        blocks.append((us, cs, bf))
    nnodes = struct.unpack_from(">I", bi, p)[0]; p += 4
    nodes = []
    for _ in range(nnodes):
        noff, nsize, nflags = struct.unpack_from(">QQI", bi, p); p += 20
        path, p = cstr(bi, p)
        nodes.append((noff, nsize, nflags, path))
    print("[blk] blocks=%d nodes=%d" % (nblocks, nnodes))
    for n in nodes:
        print("      node off=%d size=%d flags=0x%x path=%s" % n)

    if not combined:
        # 老格式：blocksInfo 与 directory 分开，节点表前还有 block 表；本作实测为 combined。
        raise ValueError("非 combined blocksInfo 格式暂不支持")

    out = bytearray()
    q = data_off
    for i, (us, cs, bf) in enumerate(blocks):
        raw = blob[q:q + cs]; q += cs
        dec = decompress_block(raw, bf & 0x3F, us)
        if len(dec) != us:
            raise ValueError("block %d 长度不符: %d != %d" % (i, len(dec), us))
        out += dec
    print("[dat] 解压后 %d B" % len(out))

    # 每个 node 是 SerializedFile；本作只关心 DLL，直接在所有 node 数据里找 PE。
    streams = []
    for noff, nsize, nflags, path in nodes:
        streams.append((path, bytes(out[noff:noff + nsize])))
    return streams


def is_pe(b, off):
    if b[off:off + 2] != b"MZ":
        return False
    if off + 0x40 > len(b):
        return False
    e = struct.unpack_from("<I", b, off + 0x3C)[0]
    if not (0 < e < len(b) - off - 4) or b[off + e:off + e + 4] != b"PE\x00\x00":
        return False
    magic = struct.unpack_from("<H", b, off + e + 24)[0]
    dd = off + e + 24 + (96 if magic == 0x10B else 112)
    if dd + 14 * 8 + 8 > len(b):
        return False
    cli_rva, cli_sz = struct.unpack_from("<II", b, dd + 14 * 8)
    return cli_rva != 0 and cli_sz != 0


def pe_length(b, off):
    """按 PE section 表求文件长度（最后一个 section 的 raw 末尾）。"""
    e = struct.unpack_from("<I", b, off + 0x3C)[0]
    nsec = struct.unpack_from("<H", b, off + e + 6)[0]
    opt_size = struct.unpack_from("<H", b, off + e + 20)[0]
    sec = off + e + 24 + opt_size
    end = sec + nsec * 40
    for i in range(nsec):
        p = sec + i * 40
        raw_size, raw_ptr = struct.unpack_from("<II", b, p + 16)
        end = max(end, off + raw_ptr + raw_size)
    return end - off


def find_dll(streams, expect_size):
    cands = []
    for path, data in streams:
        # 强锚点：TextAsset 的 u32 长度前缀 + MZ
        if expect_size:
            anchor = struct.pack("<I", expect_size) + b"MZ"
            start = 0
            while True:
                i = data.find(anchor, start)
                if i < 0:
                    break
                cands.append((path, i + 4, expect_size, "len-prefix"))
                start = i + 1
        start = 0
        while True:
            i = data.find(b"MZ", start)
            if i < 0:
                break
            if is_pe(data, i):
                n = pe_length(data, i)
                if 1_000_000 < n < 20_000_000:
                    cands.append((path, i, n, "pe-scan"))
            start = i + 1
    if not cands:
        raise SystemExit("未找到 PE 程序集")
    # 去重，优先 len-prefix 且长度符合期望
    seen = set()
    out = []
    for c in cands:
        key = (c[0], c[1], c[2])
        if key in seen:
            continue
        seen.add(key)
        out.append(c)
    out.sort(key=lambda x: (x[3] != "len-prefix", x[2]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bundle")
    ap.add_argument("out")
    ap.add_argument("--expect-size", type=int, default=0)
    ap.add_argument("--expect-sha256", default="")
    a = ap.parse_args()

    blob = io.open(a.bundle, "rb").read()
    streams = parse_unityfs(blob)
    cands = find_dll(streams, a.expect_size)
    print("[pe ] 候选 %d 个" % len(cands))
    for c in cands[:10]:
        print("      %s off=%d size=%d (%s)" % c)

    chosen = None
    for path, off, size, how in cands:
        data = next(d for p, d in streams if p == path)
        dll = data[off:off + size]
        sha = hashlib.sha256(dll).hexdigest()
        ok_size = (not a.expect_size) or size == a.expect_size
        ok_sha = (not a.expect_sha256) or sha == a.expect_sha256
        print("[chk] off=%d size=%d sha256=%s size_ok=%s sha_ok=%s"
              % (off, size, sha, ok_size, ok_sha))
        if ok_size and ok_sha:
            chosen = dll
            break
    if chosen is None:
        # 没有命中期望时，退回第一个候选，但按参数要求失败
        if a.expect_size or a.expect_sha256:
            raise SystemExit("没有候选命中期望的 size/sha256")
        path, off, size, how = cands[0]
        data = next(d for p, d in streams if p == path)
        chosen = data[off:off + size]

    io.open(a.out, "wb").write(chosen)
    print("[out] %s  %d B  sha256=%s"
          % (a.out, len(chosen), hashlib.sha256(chosen).hexdigest()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
