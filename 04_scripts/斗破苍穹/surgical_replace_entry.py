#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""外科 zip 组装：只替换/新增指定条目，其余条目按原始压缩流逐字节搬运。

与 zipfile 重写整包的区别（1 GB 级底包实测）：
  * 未改条目不解压不重压 —— 搬运 raw deflate 流，CRC/压缩率/字节全保持；
  * 不写 data descriptor，不引入 zip64；
  * 原 APK Signing Block 天然丢弃（后续 zipalign + apksigner 重签）。

用法:
    python surgical_replace_entry.py --base in.apk --out out.apk \
        --replace classes8.dex=patched.dex [--replace 名字=文件 ...] [--drop 名字 ...]

退出码非 0 = 组装或自检失败（自检：除被替换条目外，全部条目 CRC32/大小与底包一致）。
"""
import argparse
import struct
import sys
import zipfile
import zlib

LFH = struct.Struct('<IHHHHHIIIHH')
CDH = struct.Struct('<IHHHHHHIIIHHHHHII')


def read_central(path):
    data = open(path, 'rb').read()
    eocd = data.rfind(b'PK\x05\x06')
    if eocd < 0:
        raise SystemExit('EOCD not found: ' + path)
    if data.rfind(b'PK\x06\x07') > eocd:
        raise SystemExit('zip64 not supported: ' + path)
    total, cd_size, cd_off = struct.unpack_from('<HII', data, eocd + 10)
    entries = []
    off = cd_off
    for _ in range(total):
        if data[off:off + 4] != b'PK\x01\x02':
            raise SystemExit('bad central directory at %d' % off)
        (sig, ver_made, ver_need, flag, method, mtime, mdate, crc, csize, usize,
         nlen, elen, clen, disk, iattr, eattr, loff) = CDH.unpack_from(data, off)
        name = data[off + 46:off + 46 + nlen]
        extra = data[off + 46 + nlen:off + 46 + nlen + elen]
        comment = data[off + 46 + nlen + elen:off + 46 + nlen + elen + clen]
        entries.append(dict(ver_made=ver_made, ver_need=ver_need, flag=flag, method=method,
                            mtime=mtime, mdate=mdate, crc=crc, csize=csize, usize=usize,
                            name=name, extra=extra, comment=comment,
                            disk=disk, iattr=iattr, eattr=eattr, loff=loff))
        off += 46 + nlen + elen + clen
    return data, entries


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--replace', action='append', default=[], help='条目名=本地文件')
    ap.add_argument('--drop', action='append', default=[])
    args = ap.parse_args()

    repl = {}
    for spec in args.replace:
        name, _, path = spec.partition('=')
        repl[name.encode('utf-8')] = open(path, 'rb').read()
    drop = {n.encode('utf-8') for n in args.drop}

    data, entries = read_central(args.base)
    names = {e['name'] for e in entries}
    for name in repl:
        if name not in names:
            print('note: %s 不在底包内，将作为新条目追加' % name.decode())
    for name in drop:
        if name not in names:
            raise SystemExit('--drop 条目不存在: %s' % name.decode())

    out = bytearray()
    written = []
    for e in entries:
        name = e['name']
        if name in drop:
            continue
        if name in repl:
            payload = repl[name]
            co = zlib.compressobj(9, zlib.DEFLATED, -15)
            comp = co.compress(payload) + co.flush()
            e = dict(e, method=8, crc=zlib.crc32(payload) & 0xFFFFFFFF,
                     csize=len(comp), usize=len(payload), flag=e['flag'] & ~0x8)
            new_off = len(out)
            out += LFH.pack(0x04034B50, e['ver_need'], e['flag'], e['method'], e['mtime'],
                            e['mdate'], e['crc'], e['csize'], e['usize'],
                            len(name), len(e['extra']))
            out += name + e['extra'] + comp
        else:
            lo = e['loff']
            lname_len, lextra_len = struct.unpack_from('<HH', data, lo + 26)
            start = lo + 30 + lname_len + lextra_len
            new_off = len(out)
            out += data[lo:start + e['csize']]
        written.append((e, new_off))

    cd = bytearray()
    for e, new_off in written:
        cd += CDH.pack(0x02014B50, e['ver_made'], e['ver_need'], e['flag'], e['method'],
                       e['mtime'], e['mdate'], e['crc'], e['csize'], e['usize'],
                       len(e['name']), len(e['extra']), len(e['comment']),
                       e['disk'], e['iattr'], e['eattr'], new_off)
        cd += e['name'] + e['extra'] + e['comment']
    cd_off = len(out)
    out += cd
    out += struct.pack('<IHHHHIIH', 0x06054B50, 0, 0, len(written), len(written),
                       len(cd), cd_off, 0)
    open(args.out, 'wb').write(bytes(out))

    # ---- 自检：条目集合 + 未改条目 CRC/大小 ----
    zb = zipfile.ZipFile(args.base)
    zo = zipfile.ZipFile(args.out)
    bad = zo.testzip()
    if bad is not None:
        raise SystemExit('产物 zip 损坏: %s' % bad)
    base_map = {i.filename: i for i in zb.infolist()}
    out_map = {i.filename: i for i in zo.infolist()}
    for name, info in base_map.items():
        if name in drop or name.encode('utf-8') in repl:
            continue
        o = out_map.get(name)
        if o is None:
            raise SystemExit('产物缺条目: %s' % name)
        if (o.CRC, o.file_size) != (info.CRC, info.file_size):
            raise SystemExit('未改条目被动了: %s' % name)
    for name in repl:
        n = name.decode()
        if zo.read(n) != repl[name]:
            raise SystemExit('替换条目内容不符: %s' % n)
    print('selfcheck OK: 底包 %d 条 → 产物 %d 条；未改条目 CRC/大小逐条一致；替换 %d 条'
          % (len(base_map), len(out_map), len(repl)))


if __name__ == '__main__':
    sys.exit(main())
