#!/usr/bin/env python3
# 地址 -> 字符串/数据 反查：按 ELF 段表把 vaddr 映射到文件偏移
import struct, sys

class Elf:
    def __init__(self, path):
        self.f = open(path, 'rb').read()
        f = self.f
        e_shoff = struct.unpack_from('<Q', f, 0x28)[0]
        es = struct.unpack_from('<H', f, 0x3a)[0]
        n = struct.unpack_from('<H', f, 0x3c)[0]
        si = struct.unpack_from('<H', f, 0x3e)[0]
        self.sh = []
        for i in range(n):
            o = e_shoff + i * es
            name, typ, flags, addr, off, size, link, info, align, ent = struct.unpack_from('<IIQQQQIIQQ', f, o)
            self.sh.append((name, typ, flags, addr, off, size, ent))
        stroff = self.sh[si][4]
        self.names = {}
        for s in self.sh:
            e = f.index(b'\x00', stroff + s[0])
            self.names[f[stroff + s[0]:e].decode()] = s

    def read(self, addr, n):
        for name, typ, fl, a, off, size, ent in self.sh:
            if typ != 8 and a <= addr < a + size:
                d = self.f[off + (addr - a): off + (addr - a) + n]
                return d
        return b''

    def cstr(self, addr, maxlen=300):
        d = self.read(addr, maxlen)
        z = d.find(b'\x00')
        return d[:z if z >= 0 else len(d)]

if __name__ == '__main__':
    e = Elf(sys.argv[1])
    for a in sys.argv[2:]:
        v = int(a, 16)
        print("0x%x: %r" % (v, e.cstr(v)))
