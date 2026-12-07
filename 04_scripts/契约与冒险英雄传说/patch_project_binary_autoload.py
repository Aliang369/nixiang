#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""契约与冒险 4.26 — project.binary 追加 autoload 条目

Godot 4 二进制工程设置的实测格式（本作 fork，实测 15,513 B / 79 个键值对）:

    offset 0   : "ECFG"
    offset 4   : u32 LE 条目数（含首条 _custom_features；本作 80 = 1 + 79）
    offset 8   : u32 key_len | key 字节 | u32 value_len | value(value_len 字节)
                 value = u32 变体类型(4=String) + u32 串长 + 串字节 + 4 字节对齐补 0
                 条目一直到文件末尾，无结束哨兵

用法:
    python patch_project_binary_autoload.py <project.binary> [--check]
    python patch_project_binary_autoload.py <project.binary> --name StarryEngine --path res://starry_engine.gd

补完必须跑 sparsepck_upsert.py 回写索引（size/md5 变了）。
"""
import struct
import sys

MAGIC = b"ECFG"
HDR = 8            # magic(4) + count(4)
TYPE_STRING = 4


def parse(buf):
    """返回 (count, entries)；entries = [(key, value_bytes, entry_offset)]"""
    if buf[:4] != MAGIC:
        raise SystemExit("不是 ECFG 二进制工程设置: %r" % buf[:4])
    count = struct.unpack_from("<I", buf, 4)[0]
    o = HDR
    entries = []
    while o < len(buf):
        if o + 4 > len(buf):
            raise SystemExit("尾部残留 %d 字节，格式不符" % (len(buf) - o))
        klen = struct.unpack_from("<I", buf, o)[0]
        if klen == 0 or o + 4 + klen + 4 > len(buf):
            raise SystemExit("offset %d 处 key 长度异常 (%d)" % (o, klen))
        start = o
        o += 4
        key = buf[o:o + klen]
        o += klen
        vlen = struct.unpack_from("<I", buf, o)[0]
        o += 4
        if vlen < 4 or o + vlen > len(buf):
            raise SystemExit("offset %d 处 value 长度异常 (%d)" % (o, vlen))
        val = buf[o:o + vlen]
        o += vlen
        entries.append((key.rstrip(b"\x00").decode("utf-8", "replace"), val, start))
    return count, entries


def make_entry(name, res_path):
    key = b"autoload/" + name.encode("utf-8")
    s = ("*" + res_path).encode("utf-8")
    pad = (-len(s)) % 4
    payload = struct.pack("<I", len(s)) + s + b"\x00" * pad
    val = struct.pack("<I", TYPE_STRING) + payload
    return struct.pack("<I", len(key)) + key + struct.pack("<I", len(val)) + val


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    path = argv[1]
    check = "--check" in argv
    name = "StarryEngine"
    res = "res://starry_engine.gd"
    if "--name" in argv:
        name = argv[argv.index("--name") + 1]
    if "--path" in argv:
        res = argv[argv.index("--path") + 1]

    buf = bytearray(open(path, "rb").read())
    count, entries = parse(buf)
    keys = [e[0] for e in entries]
    want = "autoload/" + name
    print("count=%d entries=%d (count-entries=%d)" % (count, len(entries), count - len(entries)))

    if want in keys:
        val = entries[keys.index(want)][1]
        slen = struct.unpack_from("<I", val, 4)[0] if len(val) >= 8 else -1
        got = val[8:8 + slen].decode("utf-8", "replace") if slen > 0 else ""
        print("已存在 %s = %r (type=%d)" % (want, got, struct.unpack_from("<I", val, 0)[0]))
        if got != "*" + res:
            raise SystemExit("已存在但指向 %r，与期望 %r 不符" % (got, "*" + res))
        print("CHECK OK（无需改动）")
        return

    if check:
        raise SystemExit("CHECK FAIL：缺少 %s" % want)

    entry = make_entry(name, res)
    struct.pack_into("<I", buf, 4, count + 1)
    buf.extend(entry)
    open(path, "wb").write(buf)

    buf2 = open(path, "rb").read()
    count2, entries2 = parse(buf2)
    assert count2 == count + 1, (count2, count)
    assert count2 - len(entries2) == count - len(entries), "条目数与计数字段关系漂移"
    assert entries2[-1][0] == want, entries2[-1][0]
    print("ADD  %s = *%s  (%d B -> %d B, count %d -> %d, entries %d)" %
          (want, res, len(buf) - len(entry), len(buf2), count, count2, len(entries2)))
    print("OK")


if __name__ == "__main__":
    main(sys.argv)
