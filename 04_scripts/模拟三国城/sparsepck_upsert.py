#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""模拟三国城 1.09 assets.sparsepck 索引更新

Godot 4.4+ 的 sparse PCK：文件索引在 assets/assets.sparsepck，数据在散装 assets/。
新增/修改 assets 下的文件后，必须把真实大小与 md5 写回索引，否则引擎按旧条目读取
（旧 size 会截断文件，未登记的新文件对 FileAccess 完全不可见）。

用法:
    python3 sparsepck_upsert.py <apktool_dir> <相对 assets 的路径> [更多路径...]
例:
    python3 sparsepck_upsert.py 03_decompiled/模拟三国城/apktool_109 \
        starry_engine.gd project.binary
"""
import struct, hashlib, os, sys


def load(p):
    d = bytearray(open(p, 'rb').read())
    if d[:4] != b'ECFG' and d[:4] != b'GDPC':
        raise SystemExit('不是 sparse pck: %s' % p)
    cnt = struct.unpack_from('<I', d, 0x68)[0]
    o = 0x6c
    ent = {}
    for _ in range(cnt):
        ln = struct.unpack_from('<I', d, o)[0]
        o += 4
        path = bytes(d[o:o + ln]).rstrip(b'\x00').decode('utf-8')
        o += ln
        ent[path] = (o + 8, o + 16)      # size_off, md5_off (offset 在 o)
        o += 16 + 16 + 4
    if o != len(d):
        raise SystemExit('索引未消费到文件末尾，格式不符: %d/%d' % (o, len(d)))
    return d, cnt, ent


def upsert(apktool_dir, rel):
    pck = os.path.join(apktool_dir, 'assets', 'assets.sparsepck')
    src = os.path.join(apktool_dir, 'assets', rel)
    data = open(src, 'rb').read()
    d, cnt, ent = load(pck)
    md5 = hashlib.md5(data).digest()
    if rel in ent:
        so, mo = ent[rel]
        struct.pack_into('<Q', d, so, len(data))
        d[mo:mo + 16] = md5
        print('update %-28s size=%d md5=%s' % (rel, len(data), md5.hex()))
    else:
        b = rel.encode()
        pad = (4 - ((len(b) + 1) % 4)) % 4
        ln = len(b) + 1 + pad
        d.extend(struct.pack('<I', ln) + b + b'\x00' * (1 + pad) +
                 struct.pack('<QQ', 0, len(data)) + md5 + struct.pack('<I', 0))
        struct.pack_into('<I', d, 0x68, cnt + 1)
        print('add    %-28s size=%d md5=%s' % (rel, len(data), md5.hex()))
    open(pck, 'wb').write(d)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    for rel in sys.argv[2:]:
        upsert(sys.argv[1], rel)
