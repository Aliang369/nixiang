#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把 GDRE 回编出的 .gdc 精确填充到指定总长度。

.gdc 结构：b"GDSC" + u32 version + u32 decompressed_size + zstd frame。
Godot 的 GDScript tokenizer 缓冲要求替换条目与原条目总长度一致；本工具：
  1) 若回编帧超长，用 zstd 高压缩级别重压（保留 12 字节头）；
  2) 若不足，追加 zstd skippable frame（magic 0x184D2A50..5F）补足。
用法：pad_gdc.py <in.gdc> <target_total_bytes> <out.gdc>
"""
import struct
import subprocess
import sys

HDR = 12
SKIP_MAGIC = 0x184D2A50


def fail(msg):
    sys.stderr.write("pad_gdc: " + msg + "\n")
    raise SystemExit(2)


def zstd_decompress(frame):
    p = subprocess.run(["zstd", "-d", "-q", "-c"], input=frame,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        fail("zstd -d 失败: " + p.stderr.decode("utf-8", "replace")[:300])
    return p.stdout


def zstd_compress(data, level):
    cmd = ["zstd", "-q", "-c", "--no-check", "-%d" % level]
    if level > 19:
        cmd.insert(1, "--ultra")
    p = subprocess.run(cmd, input=data, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    if p.returncode != 0:
        fail("zstd -%d 失败: %s" % (level, p.stderr.decode("utf-8", "replace")[:300]))
    return p.stdout


def skippable(payload_len, tag=0):
    return struct.pack("<II", SKIP_MAGIC + tag, payload_len) + b"\x00" * payload_len


def main():
    if len(sys.argv) != 4:
        fail("用法: pad_gdc.py <in.gdc> <target_total_bytes> <out.gdc>")
    src, target, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    b = open(src, "rb").read()
    if len(b) < HDR or b[:4] != b"GDSC":
        fail("输入不是 GDSC 字节码: " + src)
    version, dec_size = struct.unpack_from("<II", b, 4)
    header, frame = b[:HDR], b[HDR:]
    plain = zstd_decompress(frame)
    if len(plain) != dec_size:
        fail("头部声明解压尺寸 %d 与实际 %d 不符" % (dec_size, len(plain)))

    if len(b) > target:
        budget = target - HDR
        chosen = None
        last = None
        for level in (22, 21, 20, 19, 18, 17, 15, 12, 9, 6, 3):
            cand = zstd_compress(plain, level)
            last = cand
            if len(cand) <= budget:
                chosen = (level, cand)
                break
        if chosen is None:
            fail("cannot fit: 原始 %d B / 目标 %d B，最高压缩后仍超 %d B"
                 % (len(b), target, len(last) if last else -1))
        level, frame = chosen
        print("  repack level=%d frame=%d budget=%d" % (level, len(frame), budget))
    gap = target - (HDR + len(frame))
    if gap < 0:
        fail("cannot fit: 帧长 %d 超出预算 %d" % (len(frame), target - HDR))
    if gap > 0:
        if gap < 8:
            fail("cannot fit: 仅差 %d B，不足一个 skippable frame 头" % gap)
        frame = frame + skippable(gap - 8)
        print("  pad skippable=%d" % (gap - 8))

    blob = header + frame
    if len(blob) != target:
        fail("最终长度 %d != 目标 %d" % (len(blob), target))
    plain2 = zstd_decompress(frame)
    if len(plain2) != dec_size:
        fail("填充后解压尺寸 %d != 声明 %d" % (len(plain2), dec_size))
    open(out, "wb").write(blob)
    print("  OK %s -> %s (%d B)" % (src, out, len(blob)))


if __name__ == "__main__":
    main()
