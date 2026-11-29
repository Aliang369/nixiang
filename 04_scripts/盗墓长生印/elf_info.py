#!/usr/bin/env python3
# 解析 ELF64 段表/动态符号/字符串，用于 libwbtext.so 静态取证
import struct, sys

def main(path):
    f = open(path, 'rb').read()
    print("size", len(f))
    e_shoff = struct.unpack_from('<Q', f, 0x28)[0]
    e_shentsize = struct.unpack_from('<H', f, 0x3a)[0]
    e_shnum = struct.unpack_from('<H', f, 0x3c)[0]
    e_shstrndx = struct.unpack_from('<H', f, 0x3e)[0]
    sh = []
    for i in range(e_shnum):
        o = e_shoff + i * e_shentsize
        name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from('<IIQQQQIIQQ', f, o)
        sh.append((name, typ, flags, addr, off, size, link, entsize))
    stroff = sh[e_shstrndx][4]
    names = {}
    for s in sh:
        end = f.index(b'\x00', stroff + s[0])
        n = f[stroff + s[0]:end].decode()
        names[n] = s
        print("%-20s type=%2d addr=0x%x off=0x%x size=0x%x" % (n, s[1], s[3], s[4], s[5]))
    for sname in ('.dynstr',):
        if sname in names:
            s = names[sname]
            d = f[s[4]:s[4] + s[5]]
            toks = [x.decode('utf-8', 'replace') for x in d.split(b'\x00') if x]
            print("== %s (%d) ==" % (sname, len(toks)))
            print(toks if len(toks) < 200 else toks[:200])
    if '.dynsym' in names:
        s = names['.dynsym']
        strtab = names['.dynstr']
        dstr = f[strtab[4]:strtab[4] + strtab[5]]
        cnt = s[5] // s[8]
        out = []
        for i in range(cnt):
            o = s[4] + i * s[8]
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from('<IBBHQQ', f, o)
            if st_name:
                end = dstr.index(b'\x00', st_name)
                out.append((dstr[st_name:end].decode(), st_value, st_size, st_shndx))
        print("== dynsym %d ==" % len(out))
        for n, v, sz, idx in out[:80]:
            print("  0x%08x %6d %s" % (v, sz, n))

if __name__ == '__main__':
    main(sys.argv[1])
