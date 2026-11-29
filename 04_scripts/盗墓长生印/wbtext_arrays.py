#!/usr/bin/env python3
"""从 WBText.smali 提取 part_a / off / blob 三张表。

判据：array-data 的宽度由 .array-data 后的 1/4 决定；baksmali 把 byte 写成 0x..t / -0x..t，
int 写成 0x.. 十进制。fill-array-data 前的 new-array 给出期望长度。
用法: wbtext_arrays.py <WBText.smali> <outdir>
"""
import re, sys, os, json

PAT = re.compile(r'\.method private static (part_a_fill\d+|off_fill\d+|blob_fill\d+)\([^)]*\)I(.*?)\.end method', re.S)
ARR = re.compile(r'\.array-data (1|4)\s*\n(.*?)\.end array-data', re.S)

def parse_val(tok, width):
    tok = tok.strip()
    if width == 1:
        return int(tok.rstrip('t'), 0) & 0xFF
    return int(tok, 0) & 0xFFFFFFFF

def main(smali, outdir):
    src = open(smali, encoding='utf-8').read()
    os.makedirs(outdir, exist_ok=True)
    tables = {}
    for m in PAT.finditer(src):
        name, body = m.group(1), m.group(2)
        mm = ARR.search(body)
        if not mm:
            continue
        width = int(mm.group(1))
        toks = []
        for line in mm.group(2).splitlines():
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            toks.append(line.split()[0])
        tables[name] = (width, [parse_val(x, width) for x in toks])

    def build(prefix, width):
        out, i = [], 0
        while True:
            k = '%s_fill%d' % (prefix, i)
            if k not in tables:
                break
            w, v = tables[k]
            assert w == width, (k, w)
            out.extend(v)
            i += 1
        return out

    part_a = build('part_a', 1)
    offs = build('off', 4)
    blob = build('blob', 1)
    print('part_a', len(part_a), 'off', len(offs), 'blob', len(blob))
    open(os.path.join(outdir, 'part_a.bin'), 'wb').write(bytes(part_a))
    open(os.path.join(outdir, 'blob.bin'), 'wb').write(bytes(blob))
    json.dump(offs, open(os.path.join(outdir, 'off.json'), 'w'))
    print('part_a=', bytes(part_a).hex())
    print('off[:6]=', offs[:6], 'off[-1]=', offs[-1], 'records=', len(offs) - 1)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
