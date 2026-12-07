#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""条目级强校验：候选 APK 的每个条目名必须与底包「字节序列 + 0x800 flag」完全一致。

独立于 surgical_assets_zip.py 的自检（不 import 它），用于事故回归：
2026-12-03 test1 包把 18,003 个非 ASCII 条目名重编码成 UTF-8 并置 0x800，
Godot 按原始字节查 sparse pack 条目 → 18,000/21,950 条 "Can't open"。

比对项：名字原始字节、general purpose flag 的 0x800 位、CRC32、未改动条目的内容 md5，
以及 sparse pack 索引里的每个条目是否都能在 APK 里按原始字节命中。

用法:
    python check_zip_names.py <base.apk> <candidate.apk> [允许改动的相对路径...] [--allow=<允许新增的条目>]
例（菜单层）:
    ... --allow=classes4.dex --allow=lib/arm64-v8a/libstarry_magic.so
例:
    python check_zip_names.py 02_apks/契约与冒险英雄传说/契约与冒险英雄传说_4.26_taptap_official_from_device.apk \
        08_output/契约与冒险英雄传说/契约与冒险_4.26_starry.apk \
        assets/project.binary assets/assets.sparsepck
退出码：0 全 PASS；1 有 FAIL（逐条打印）。
"""
import hashlib
import struct
import sys
import zipfile

SIG_META = ('META-INF/MANIFEST.MF', 'META-INF/STARRY.SF', 'META-INF/STARRY.RSA')


def rawname(zi):
    if zi.flag_bits & 0x800:
        return zi.orig_filename.encode('utf-8')
    return zi.orig_filename.encode('cp437')


def load(path):
    z = zipfile.ZipFile(path)
    out = {}
    for zi in z.infolist():
        out[rawname(zi)] = zi
    return z, out


def pck_entries(pck_bytes):
    """返回 sparse pack 索引里的条目名（原始 UTF-8 字节）。"""
    if pck_bytes[:4] not in (b'ECFG', b'GDPC'):
        raise SystemExit('不是 sparse pck')
    cnt = struct.unpack_from('<I', pck_bytes, 0x68)[0]
    o = 0x6c
    names = []
    for _ in range(cnt):
        ln = struct.unpack_from('<I', pck_bytes, o)[0]
        o += 4
        names.append(bytes(pck_bytes[o:o + ln]).rstrip(b'\x00'))
        o += ln + 36
    if o != len(pck_bytes):
        raise SystemExit('索引未消费到末尾 %d/%d' % (o, len(pck_bytes)))
    return names


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    allow = set()
    rest = []
    for a in argv[3:]:
        if a.startswith('--allow='):
            allow.add(a.split('=', 1)[1])
        else:
            rest.append(a)
    base, cand = argv[1], argv[2]
    changed = set(rest)
    zb, B = load(base)
    zc, C = load(cand)
    fails = []

    missing = [k for k in B if k not in C]
    if missing:
        fails.append('底包条目在候选包中缺失 %d 个，例 %r' % (len(missing), missing[:3]))
    added = [k for k in C if k not in B]
    allowed_add = {'assets/starry_engine.gd'} | set(SIG_META) | allow
    unexpected = [k for k in added if k.decode('utf-8', 'replace') not in allowed_add]
    if unexpected:
        fails.append('意外新增条目 %d 个，例 %r' % (len(unexpected), [x.decode('utf-8','replace')[:60] for x in unexpected[:3]]))

    flag_drift = [k for k in B if k in C and (B[k].flag_bits & 0x800) != (C[k].flag_bits & 0x800)]
    if flag_drift:
        fails.append('0x800 flag 漂移 %d 个，例 %r' % (len(flag_drift), [x[:20] for x in flag_drift[:3]]))

    crc_drift = [k for k in B if k in C and k.decode('utf-8', 'replace') not in changed
                 and B[k].CRC != C[k].CRC]
    if crc_drift:
        fails.append('未改动条目 CRC 漂移 %d 个，例 %r' % (len(crc_drift), [x[:20] for x in crc_drift[:3]]))

    md5_drift = []
    for k in B:
        if k not in C:
            continue
        if k.decode('utf-8', 'replace') in changed:
            continue
        a = zb.read(B[k]); b = zc.read(C[k])
        if hashlib.md5(a).digest() != hashlib.md5(b).digest():
            md5_drift.append(k)
        if len(md5_drift) > 5:
            break
    if md5_drift:
        fails.append('未改动条目内容 md5 漂移 %d 个，例 %r' % (len(md5_drift), [x[:20] for x in md5_drift[:3]]))

    # sparse pack 索引 vs APK 实际条目（原始字节命中率）
    def hit_rate(z, names):
        hit = 0
        miss = []
        for n in names:
            full = b'assets/' + n
            if full in rawnames:
                hit += 1
            else:
                miss.append(n)
        return hit, miss
    for tag, z, rawnames in (('base', zb, B), ('cand', zc, C)):
        n = pck_entries(z.read('assets/assets.sparsepck'))
        hit, miss = hit_rate(z, n)
        pct = 100.0 * hit / len(n)
        print('  %s: sparsepck %d 条，APK 命中 %d (%.1f%%)' % (tag, len(n), hit, pct))
        if miss:
            print('        缺失 %d 条，例: %s' % (len(miss), ' | '.join(m.decode('utf-8','replace') for m in miss[:3])))

    print('  条目数 base=%d cand=%d，新增 %d 个' % (len(B), len(C), len(added)))
    for a in added[:6]:
        print('    + %s' % a.decode('utf-8', 'replace'))
    if len(added) > 6:
        print('    ...（其余 %d 个略）' % (len(added) - 6))
    if fails:
        for f in fails:
            print('  FAIL  ' + f)
        return 1
    print('  PASS  条目名原始字节 / 0x800 flag / CRC / 未改动条目 md5 全部与底包一致')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
