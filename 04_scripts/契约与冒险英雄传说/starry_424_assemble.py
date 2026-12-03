#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""外科 zip 组装（通用版）：底包逐条保真复制 + 指定条目替换 / 新增。

与 surgical_assets_zip.py 同一套「条目名按原始字节写回」的修法（cp437 回编码 + 清 0x800）：
底包 22,838 条目全部是 flags=0 的原始 UTF-8 字节名，python zipfile 默认会写成 UTF-8+0x800，
Godot 按原始字节查 sparse pack 条目就会全部失配（2026-12-03 test1 事故）。

用法:
    python starry_424_assemble.py <base.apk> <out.apk> \
        --replace <apk内路径>=<本地文件> [--replace ...] \
        --add     <apk内路径>=<本地文件> [--add ...]
"""
import hashlib
import os
import sys
import zipfile


def patch_zipinfo_encoding():
    def _encode(self):
        try:
            raw = self.filename.encode('cp437')
        except UnicodeEncodeError:
            raise SystemExit('条目名无法按 cp437 回编码: %r' % self.filename)
        return raw, self.flag_bits & ~0x800
    zipfile.ZipInfo._encodeFilenameFlags = _encode


def main(argv):
    if len(argv) < 4:
        raise SystemExit(__doc__)
    base, out = argv[1], argv[2]
    replace, add = {}, {}
    i = 3
    while i < len(argv):
        kind = argv[i]
        if kind not in ('--replace', '--add') or i + 1 >= len(argv):
            raise SystemExit('参数错误: %r' % kind)
        dst, _, src = argv[i + 1].partition('=')
        if not src or not os.path.isfile(src):
            raise SystemExit('源文件缺失: %r' % argv[i + 1])
        (replace if kind == '--replace' else add)[dst] = src
        i += 2

    patch_zipinfo_encoding()
    zin = zipfile.ZipFile(base)
    names = zin.namelist()
    for dst in list(replace) + list(add):
        if dst in names and dst in add:
            raise SystemExit('--add 的条目已存在于底包: %s' % dst)
        if dst not in names and dst in replace:
            raise SystemExit('--replace 的条目不在底包: %s' % dst)

    with zipfile.ZipFile(out, 'w') as zo:
        for zi in zin.infolist():
            if zi.filename in replace:
                data = open(replace[zi.filename], 'rb').read()
                nzi = zipfile.ZipInfo(zi.filename, date_time=zi.date_time)
                nzi.compress_type = zi.compress_type
            else:
                with zin.open(zi) as f:
                    data = f.read()
                nzi = zipfile.ZipInfo(zi.filename, date_time=zi.date_time)
                nzi.compress_type = zi.compress_type
            nzi.external_attr = zi.external_attr
            nzi.internal_attr = zi.internal_attr
            zo.writestr(nzi, data)
        for dst, src in add.items():
            data = open(src, 'rb').read()
            nzi = zipfile.ZipInfo(dst, date_time=(2026, 1, 1, 0, 0, 0))
            nzi.compress_type = zipfile.ZIP_DEFLATED
            nzi.external_attr = 0o644 << 16
            zo.writestr(nzi, data)

    # 自检：名字字节 + flag 与底包一致；未改动条目内容一致
    zc = zipfile.ZipFile(out, 'r')
    def raw(zi):
        return zi.orig_filename.encode('utf-8') if (zi.flag_bits & 0x800) else zi.orig_filename.encode('cp437')
    cmap = {raw(mi): mi for mi in zc.infolist()}
    bad = []
    for zi in zin.infolist():
        mi = cmap.get(raw(zi))
        if mi is None:
            bad.append(('missing', raw(zi)[:40])); continue
        if (mi.flag_bits & 0x800) != (zi.flag_bits & 0x800):
            bad.append(('flag', raw(zi)[:40])); continue
        if zi.filename in replace:
            continue
        if zc.read(mi) != zin.read(zi):
            bad.append(('content', raw(zi)[:40]))
    if bad:
        for b in bad[:8]:
            print('  FAIL', b)
        raise SystemExit('自检失败 %d 处' % len(bad))
    print('  组装自检：%d 条名字节/flag 与底包一致，未改动条目逐字节相同（替换 %d、新增 %d）'
          % (len(names) - len(replace), len(replace), len(add)))
    for dst, src in list(replace.items()) + list(add.items()):
        print('    %-34s %10d B  md5=%s' % (dst, os.path.getsize(src), hashlib.md5(open(src, 'rb').read()).hexdigest()))
    print('  out = %s (%d B, %d 条目)' % (out, os.path.getsize(out), len(zc.namelist())))


if __name__ == '__main__':
    main(sys.argv)
