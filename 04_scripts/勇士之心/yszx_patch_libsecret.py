#!/usr/bin/env python3
"""勇士之心 1.0.7 · libsecret.so（arm64-v8a）最小补丁（2 处，8 字节）

底包: 02_apks/勇士之心/勇士之心_1.0.7_taptap_official.apk
      lib/arm64-v8a/libsecret.so 405,672 B / sha256 28eec81b...49d89b

补丁 1  0x545a0  str w9, [x8, #0xf04] → nop
        壳把 dirty 置 1 的 store（dirty @ base+0x6bf04）；NOP 后自检失败（改签/改 manifest）
        不再把 dirty 置位，0x42374 的生命周期门（failedMask!=0 && dirty==0）才放行真实
        Application.onCreate。
补丁 2  0x47e68  tbz w0,#0,0x47f48 → b 0x47f48
        壳的『运行时签名』默认走它自己的文件侧路径（读 APK 签名块 → 改签后的 StarryMagic 证书），
        与壳内置的官方证书 sha256 比对必失败、密钥派生也错。改成强制走 PackageManager
        SigningInfo.getApkContentsSigners() 路径：killer 已让该 API 回官方证书（实测 API=34
        runtime sig SHA-256=de8a75d3… = expect），check-signature=pass、so-decrypt=pass。

注意: 0x3ed0c 的 store 不能 NOP —— 它写的是 0x6bf00 的『自检已跑』标志，生命周期门要求它非 0。

用法: python yszx_patch_libsecret.py <in libsecret.so> <out libsecret.so>
"""
import hashlib, struct, sys

SRC_SHA256 = "28eec81b4d0245350bd0d1bb06b6a10e58e7724723fac05950e44bcb6a49d89b"
PATCHES = {0x545A0: (0xB90F0509, 0xD503201F), 0x47E68: (0x36000700, 0x14000038)}

def main():
    if len(sys.argv) != 3:
        raise SystemExit('usage: yszx_patch_libsecret.py <in.so> <out.so>')
    src, dst = sys.argv[1], sys.argv[2]
    raw = open(src, 'rb').read()
    d = bytearray(raw)
    got = hashlib.sha256(d).hexdigest()
    if got != SRC_SHA256:
        raise SystemExit('libsecret sha256 mismatch: %s' % got)
    for off, (old, new) in PATCHES.items():
        cur = struct.unpack_from('<I', d, off)[0]
        if cur != old:
            raise SystemExit('word mismatch @0x%x: %08x != %08x' % (off, cur, old))
        struct.pack_into('<I', d, off, new)
    open(dst, 'wb').write(bytes(d))
    out = open(dst, 'rb').read()
    if len(out) != len(raw): raise SystemExit('size changed')
    diff = [i for i in range(len(out)) if out[i] != raw[i]]
    if len(diff) != 7: raise SystemExit('unexpected diff bytes: %d' % len(diff))
    print('[yszx_patch_libsecret] ok: dirty-store NOP @0x545a0 + PM-sig-path @0x47e68; sha256=%s' % hashlib.sha256(out).hexdigest())

if __name__ == '__main__':
    main()