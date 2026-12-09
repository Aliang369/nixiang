#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把指定 dex 里某个「返回字段值」的静态方法改成恒返回 true（字节级最小改动）。

用途（斗破苍穹：巅峰对决 / com.djcqo.my）：Lark 门禁的
com.lark.injector.hostlib.HostLib.isTaskSuccess()Z 原本是
    sget-boolean v0, HostLib->sTaskSuccess:Z ; return v0
改成
    const/4 v0, #1 ; return v0 ; nop
即门禁永远认为「任务已完成」，宿主不再拉起激活插件。

为什么用字节补丁而不是 smali 重汇编：只动 3 个 code unit（6 B），dex 其余
字节（含全部方法表、调试信息、其它类）保持逐字节一致，产物可审计。

用法:
    python patch_lark_gate_dex.py <in.dex> <out.dex> [--class L...;] [--method name]

退出码非 0 = 补丁未按预期生效（模式不符 / 回读校验失败），调用方必须停。
"""
import argparse
import hashlib
import struct
import sys
import zlib


def uleb128(buf, off):
    result = 0
    shift = 0
    while True:
        byte = buf[off]
        off += 1
        result |= (byte & 0x7F) << shift
        if not (byte & 0x80):
            return result, off
        shift += 7


class Dex:
    def __init__(self, buf):
        if buf[:4] != b'dex\n':
            raise SystemExit('not a dex file (magic=%r)' % buf[:4])
        self.buf = buf
        u32 = lambda off: struct.unpack_from('<I', buf, off)[0]
        self.string_ids_off = u32(60)
        self.type_ids_off = u32(68)
        self.method_ids_off = u32(92)
        self.method_ids_size = u32(88)
        self.class_defs_off = u32(100)
        self.class_defs_size = u32(96)

    def string(self, idx):
        off = struct.unpack_from('<I', self.buf, self.string_ids_off + 4 * idx)[0]
        _, off = uleb128(self.buf, off)
        end = self.buf.index(b'\x00', off)
        return self.buf[off:end].decode('utf-8', 'replace')

    def type_name(self, idx):
        return self.string(struct.unpack_from('<I', self.buf, self.type_ids_off + 4 * idx)[0])

    def find_method(self, class_desc, method_name):
        for ci in range(self.class_defs_size):
            base = self.class_defs_off + 32 * ci
            if self.type_name(struct.unpack_from('<I', self.buf, base)[0]) != class_desc:
                continue
            class_data_off = struct.unpack_from('<I', self.buf, base + 24)[0]
            if not class_data_off:
                continue
            off = class_data_off
            static_fields, off = uleb128(self.buf, off)
            instance_fields, off = uleb128(self.buf, off)
            direct_methods, off = uleb128(self.buf, off)
            virtual_methods, off = uleb128(self.buf, off)
            for _ in range(static_fields + instance_fields):
                _, off = uleb128(self.buf, off)
                _, off = uleb128(self.buf, off)
            for count in (direct_methods, virtual_methods):
                method_idx = 0
                for _ in range(count):
                    diff, off = uleb128(self.buf, off)
                    method_idx += diff
                    _, off = uleb128(self.buf, off)          # access_flags
                    code_off, off = uleb128(self.buf, off)
                    name_idx = struct.unpack_from('<I', self.buf, self.method_ids_off + 8 * method_idx + 4)[0]
                    if self.string(name_idx) == method_name:
                        return method_idx, code_off
        return None, 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src')
    ap.add_argument('dst')
    ap.add_argument('--class', dest='cls', default='Lcom/lark/injector/hostlib/HostLib;')
    ap.add_argument('--method', dest='method', default='isTaskSuccess')
    args = ap.parse_args()

    raw = open(args.src, 'rb').read()
    buf = bytearray(raw)
    dex = Dex(buf)
    method_idx, code_off = dex.find_method(args.cls, args.method)
    if not method_idx and code_off == 0:
        raise SystemExit('method not found: %s->%s' % (args.cls, args.method))

    regs, ins, outs, tries, debug_off, insns_size = struct.unpack_from('<HHHHII', buf, code_off)
    print('target %s->%s method_idx=%d code_off=%d regs=%d ins=%d tries=%d insns=%d'
          % (args.cls, args.method, method_idx, code_off, regs, ins, tries, insns_size))
    if tries or insns_size != 3:
        raise SystemExit('unexpected code_item shape (tries=%d insns=%d)' % (tries, insns_size))

    insn_off = code_off + 16
    insns = [struct.unpack_from('<H', buf, insn_off + 2 * i)[0] for i in range(insns_size)]
    print('before: ' + ' '.join('0x%04x' % x for x in insns))
    if (insns[0] & 0xFF) != 0x63 or (insns[2] & 0xFF) != 0x0F:
        raise SystemExit('unexpected opcodes (expect sget-boolean + return)')

    struct.pack_into('<H', buf, insn_off + 0, 0x1012)   # const/4 v0, #1
    struct.pack_into('<H', buf, insn_off + 2, 0x000F)   # return v0
    struct.pack_into('<H', buf, insn_off + 4, 0x0000)   # nop（保持 code unit 数不变）

    buf[12:32] = hashlib.sha1(bytes(buf[32:])).digest()                 # sha-1 signature
    struct.pack_into('<I', buf, 8, zlib.adler32(bytes(buf[12:])) & 0xFFFFFFFF)  # adler32 checksum

    # ---- 回读自检：重新解析产物，确认方法体与长度 ----
    out = bytes(buf)
    chk = Dex(out)
    midx2, coff2 = chk.find_method(args.cls, args.method)
    if midx2 != method_idx or coff2 != code_off or len(out) != len(raw):
        raise SystemExit('post-check failed: idx/off/size mismatch')
    after = [struct.unpack_from('<H', out, insn_off + 2 * i)[0] for i in range(insns_size)]
    print('after : ' + ' '.join('0x%04x' % x for x in after))
    if after != [0x1012, 0x000F, 0x0000]:
        raise SystemExit('post-check failed: insns=%r' % (after,))
    if out[8:12] != raw[8:12]:
        print('checksum changed as expected: %s -> %s' % (raw[8:12].hex(), out[8:12].hex()))

    open(args.dst, 'wb').write(out)
    print('OK  %s (%d B) md5 %s -> %s' % (args.dst, len(out),
                                          hashlib.md5(raw).hexdigest(), hashlib.md5(out).hexdigest()))


if __name__ == '__main__':
    sys.exit(main())
