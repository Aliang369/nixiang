#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""外科式 zip 组装 v3：条目名按原始字节写回（cp437 回编码 + 清 0x800 flag）。

事故（2026-12-03 实测）：底包 22,838 条目全部以「无 UTF-8 flag（flags=0x0000）的
原始 UTF-8 字节」存名；python zipfile 读入按 cp437 解码成 str，写回时若命中非 ASCII
就改用 UTF-8 编码并置 0x800 → 名字字节从 25 B 涨到 35 B（`本地化` → c2b5c2a3…），
Godot 按 sparse pack 里的原始字节查 APK 条目全部失配：18,000/21,950 条打不开，
`Can't open pack-referenced file` 刷屏，引擎 Unable to start。

修法：入口处 monkeypatch `zipfile.ZipInfo._encodeFilenameFlags`，把 str 一律按
cp437 回编码成原始字节、并清掉 0x800 位。因为 str 本来就是 cp437 解码来的，
回编码即字节级还原，且不需要事后扫描 141 MB 字节流。
（v2 的「ASCII 占位名 + 事后字节替换」实现已被本版取代：占位自检是 O(n^2)，
在 22,838 条目上不可用。）

用法:
    python surgical_assets_zip.py <base.apk> <assets_dir> <out.apk> <相对 assets 路径>...
"""
import hashlib
import os
import sys
import zipfile


def md5_of(data):
    return hashlib.md5(data).hexdigest()


def patch_zipinfo_encoding():
    """把条目名写成「原始字节 + 不带 0x800」。"""
    def _encode(self):
        try:
            raw = self.filename.encode('cp437')
        except UnicodeEncodeError:
            raise SystemExit('条目名无法按 cp437 回编码（新增了非 ASCII 名？）%r' % self.filename)
        return raw, self.flag_bits & ~0x800
    zipfile.ZipInfo._encodeFilenameFlags = _encode


def main(argv):
    if len(argv) < 5:
        raise SystemExit(__doc__)
    base, assets_dir, out = argv[1], argv[2], argv[3]
    changed = ["assets/" + p.replace("\\", "/") for p in argv[4:]]
    src = {}
    for name in changed:
        local = os.path.join(assets_dir, name.split("/")[-1])
        if not os.path.isfile(local):
            raise SystemExit("源文件缺失: %s" % local)
        src[name] = local

    patch_zipinfo_encoding()

    zin = zipfile.ZipFile(base, "r")
    names = zin.namelist()
    if len(set(names)) != len(names):
        raise SystemExit("底包有重复条目，拒绝外科组装")

    written = {}
    with zipfile.ZipFile(out, "w") as zout:
        for zi in zin.infolist():
            if zi.filename in src:
                data = open(src[zi.filename], "rb").read()
                nzi = zipfile.ZipInfo(zi.filename, date_time=zi.date_time)
                nzi.compress_type = zi.compress_type
                nzi.external_attr = zi.external_attr
                nzi.internal_attr = zi.internal_attr
                zout.writestr(nzi, data)
                written[zi.filename] = md5_of(data)
                print("  replace %-28s %8d B  md5=%s" % (zi.filename, len(data), written[zi.filename]))
            else:
                nzi = zipfile.ZipInfo(zi.filename, date_time=zi.date_time)
                nzi.compress_type = zi.compress_type
                nzi.external_attr = zi.external_attr
                nzi.internal_attr = zi.internal_attr
                with zin.open(zi) as fsrc:
                    data = fsrc.read()
                zout.writestr(nzi, data)
                written[zi.filename] = md5_of(data)
        for name, local in src.items():
            if name in written:
                continue
            data = open(local, "rb").read()
            nzi = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            nzi.compress_type = zipfile.ZIP_DEFLATED
            nzi.external_attr = 0o644 << 16
            zout.writestr(nzi, data)
            written[name] = md5_of(data)
            print("  add     %-28s %8d B  md5=%s" % (name, len(data), written[name]))

    # 自检：条目名原始字节 + flag + 内容（只比未改动条目）
    zout = zipfile.ZipFile(out, "r")
    def raw(zi):
        return zi.orig_filename.encode('utf-8') if (zi.flag_bits & 0x800) else zi.orig_filename.encode('cp437')
    omap = {}
    for mi in zout.infolist():
        omap[raw(mi)] = mi
    bad = []
    for zi in zin.infolist():
        rb = raw(zi)
        mi = omap.get(rb)
        if mi is None:
            bad.append(('name', rb[:40]))
            continue
        if (mi.flag_bits & 0x800) != (zi.flag_bits & 0x800):
            bad.append(('flag', rb[:40], hex(mi.flag_bits), hex(zi.flag_bits)))
            continue
        if zi.filename in src:
            continue
        if zout.read(mi) != zin.read(zi):
            bad.append(('content', rb[:40]))
    if bad:
        for b in bad[:10]:
            print("  FAIL ", b)
        raise SystemExit("自检失败: %d 处" % len(bad))
    n_changed = sum(1 for n in src if n in names)
    print("  外科自检：%d 条目名字节/flag 与底包一致，未改动条目逐字节相同（改动 %d 个）"
          % (len(names) - n_changed, len(src)))
    print("  out = %s (%d B, %d 条目)" % (out, os.path.getsize(out), len(zout.namelist())))


if __name__ == "__main__":
    main(sys.argv)
