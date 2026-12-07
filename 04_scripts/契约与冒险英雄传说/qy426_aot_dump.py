#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""契约与冒险：英雄传说 4.26 —— Godot AOT token 流导出/检索。

用途：不运行游戏，直接从底包 `libgodot_android.so` 里取出 GDAOTENC 容器，
解密 + zstd 解压，解析 511 个脚本的 member / method / 常量表。所有功能挂点
（成员下标、方法 argc、界面文案、存档字段名）都从这里的输出取证。

用法：
    python 04_scripts/契约与冒险英雄传说/qy426_aot_dump.py --summary
    python .../qy426_aot_dump.py --script res://全局/Game_serve.gd
    python .../qy426_aot_dump.py --script res://UI/商店界面/黑市界面.gd \
        --script res://UI/boss刷新表/boss刷新表.gd
    python .../qy426_aot_dump.py --func 2082 --func 1985
    python .../qy426_aot_dump.py --refs 刷新次数,装备刷新次数,BOSS刷新次数

判据：容器 magic 在 so 内必须唯一；解密后 zstd 解压长度等于头部写的长度；
解析必须恰好消费到 token 流末尾（`--summary` 会打印 consumed/len）。
"""
from __future__ import annotations

import argparse
import hashlib
import struct
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_APK = ROOT / "02_apks" / "契约与冒险英雄传说" / "契约与冒险英雄传说_4.26_taptap_official_from_device.apk"
DEFAULT_SO_ENTRY = "lib/arm64-v8a/libgodot_android.so"
MAGIC = b"GDAOTENC"

SIZES = {5: 8, 6: 8, 7: 16, 8: 16, 9: 12, 10: 12, 11: 24, 12: 16,
         13: 16, 14: 16, 15: 16, 16: 24, 17: 36, 18: 48, 19: 64}


def load_token_stream(apk: Path) -> tuple[bytes, dict]:
    import zstandard
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM

    with zipfile.ZipFile(apk) as z:
        so = z.read(DEFAULT_SO_ENTRY)

    off = so.find(MAGIC)
    assert off >= 0, "so 内找不到 GDAOTENC"
    assert so.find(MAGIC, off + 1) < 0, "GDAOTENC 命中数 != 1"

    ver, ct_len = struct.unpack_from("<II", so, off + 8)
    # v2 头（4.26）：magic(8) + ver(4) + ct_len(4) + sha256(32) + count u32(4) + 明文长度 u32(4)
    count, declared = struct.unpack_from("<II", so, off + 48)
    header = so[off:off + 56]
    nonce = so[off + 56:off + 68]
    ct = so[off + 68:off + 68 + ct_len]
    tag = so[off + 68 + ct_len:off + 68 + ct_len + 16]
    key = so[off + 68 + ct_len + 16:off + 68 + ct_len + 16 + 32]
    assert len(key) == 32, "容器尾部 key 长度不是 32"

    comp = AESGCM(key).decrypt(nonce, ct + tag, header)
    raw = zstandard.ZstdDecompressor().decompress(comp, max_output_size=64 * 1024 * 1024)
    assert len(raw) == declared, "解压长度 %d != 头部声明 %d" % (len(raw), declared)
    meta = {
        "apk": str(apk),
        "apk_md5": hashlib.md5(apk.read_bytes()).hexdigest(),
        "so_md5": hashlib.md5(so).hexdigest(),
        "container_va": hex(off),
        "version": ver,
        "container_count": count,
        "compressed_len": len(comp),
        "token_len": len(raw),
        "token_sha256": hashlib.sha256(raw).hexdigest(),
    }
    return raw, meta


class Reader:
    def __init__(self, buf: bytes):
        self.b = buf
        self.pos = 0

    def rd(self, n: int) -> bytes:
        if n < 0 or self.pos + n > len(self.b):
            raise ValueError("越界读取 n=%d pos=%#x" % (n, self.pos))
        v = self.b[self.pos:self.pos + n]
        self.pos += n
        return v

    def u16(self) -> int:
        return struct.unpack("<H", self.rd(2))[0]

    def u32(self) -> int:
        return struct.unpack("<I", self.rd(4))[0]

    def string(self) -> str:
        n = self.u32()
        if n > 100000 or self.pos + n > len(self.b):
            raise ValueError("字符串长度异常 %d pos=%#x" % (n, self.pos - 4))
        s = self.rd(n)
        self.rd((-n) & 3)
        return s.decode("utf-8", "replace")

    def variant(self) -> tuple:
        t = self.u16()
        fl = self.u16()
        if t == 0:
            return ("nil", None)
        if t == 1:
            return ("bool", self.u32() != 0)
        if t == 2:
            return ("int", struct.unpack("<q", self.rd(8))[0] if fl else struct.unpack("<i", self.rd(4))[0])
        if t == 3:
            return ("float", struct.unpack("<d", self.rd(8))[0] if fl else struct.unpack("<f", self.rd(4))[0])
        if t == 4:
            return ("str", self.string())
        if t in SIZES:
            return ("t%d" % t, self.rd(SIZES[t] * (2 if fl else 1)).hex())
        if t == 20:
            return ("color", self.rd(16).hex())
        if t == 21:
            return ("sname", self.string())
        if t == 22:
            a, ns, _ = self.u32(), self.u32(), self.u32()
            names = [self.string() for _ in range(a & 0x7fffffff)]
            subs = [self.string() for _ in range(ns)]
            return ("nodepath", ("/".join(names + subs),))
        if t in (23, 24):
            return ("t%d" % t, self.rd(8).hex())
        if t in (25, 26):
            return ("t%d" % t, None)
        if t == 27:
            n = self.u32()
            if n > 200000:
                raise ValueError("字典大小异常 %d" % n)
            d = {}
            for _ in range(n):
                k = self.variant()
                v = self.variant()
                key = k[1]
                if not isinstance(key, (str, int, float, bool, type(None))):
                    key = str(key)
                d[key] = v
            return ("dict", d)
        if t == 28:
            n = self.u32()
            if n > 200000:
                raise ValueError("数组大小异常 %d" % n)
            return ("arr", [self.variant() for _ in range(n)])
        if t == 29:
            return ("barr", self.rd(self.u32()))
        if t == 30:
            n = self.u32()
            return ("i32arr", list(struct.unpack("<%di" % n, self.rd(4 * n))))
        if t == 32:
            n = self.u32()
            return ("f32arr", list(struct.unpack("<%df" % n, self.rd(4 * n))))
        if t == 34:
            n = self.u32()
            return ("strarr", [self.string() for _ in range(n)])
        raise ValueError("未知 Variant 类型 %d flag=%d pos=%#x" % (t, fl, self.pos - 4))


def plain(v):
    if isinstance(v, tuple) and len(v) == 2 and isinstance(v[0], str):
        if v[0] == "dict":
            return {k: plain(x) for k, x in v[1].items()}
        if v[0] == "arr":
            return [plain(x) for x in v[1]]
        return v[1]
    return v


def rtype(t: tuple) -> str:
    d = t[1] if isinstance(t, tuple) else {}
    if not isinstance(d, dict):
        return str(d)
    g = lambda k: d.get(k, ("", None))[1]
    return "kind=%s builtin=%s native=%s" % (g("kind"), g("builtin"), g("native"))


def tv(v):
    return v[1] if isinstance(v, tuple) and len(v) == 2 else v


def const_value(c) -> object:
    if isinstance(c, tuple) and len(c) == 2 and c[0] == "dict" and isinstance(c[1], dict):
        return plain(c[1].get("value", ("nil", None)))
    return plain(c)


def build_index(root: dict):
    scripts = [s[1] for s in root["scripts"][1]]
    funcs = [f[1] for f in root["functions"][1]]
    return scripts, funcs


def dump_script(scripts, funcs, path: str) -> bool:
    for s in scripts:
        if s["path"][1] != path:
            continue
        print("=" * 100)
        print("SCRIPT %s  base=%s" % (path, s.get("native", ("", ""))[1]))
        print("-- members")
        for m in s["members"][1]:
            mm = m[1]
            print("  %s idx=%s setter=%r getter=%r type=%s" %
                  (tv(mm.get("name")), tv(mm.get("index")), tv(mm.get("setter")), tv(mm.get("getter")),
                   rtype(mm.get("type", ("dict", {})))))
        print("-- constants")
        for name, c in s.get("constants", ("dict", {}))[1].items():
            print("  %s = %s" % (name, const_value(c)))
        print("-- methods")
        for name, idx in s["methods"][1].items():
            fi = idx[1]
            f = funcs[fi] if fi < len(funcs) else {}
            print("  [%d] %s argc=%s defaultargc=%s return=%s line=%s" %
                  (fi, name, f.get("argc", ("", None))[1], f.get("defaultargc", ("", None))[1],
                   rtype(f.get("return", ("dict", {}))), f.get("line", ("", None))[1]))
            if "names" in f:
                print("       names: " + " | ".join(str(x[1]) for x in f["names"][1]))
            if "constants" in f:
                cs = [const_value(c) for c in f["constants"][1]]
                print("       consts: " + " | ".join(str(x) for x in cs)[:2000])
        return True
    print("NOT FOUND " + path, file=sys.stderr)
    return False


def dump_func(scripts, funcs, fidx: int) -> bool:
    if fidx < 0 or fidx >= len(funcs):
        print("函数号越界: %d" % fidx, file=sys.stderr)
        return False
    f = funcs[fidx]
    print("=" * 100)
    print("#%d %s @%s:%s argc=%s defaultargc=%s return=%s" %
          (fidx, f["name"][1], scripts[f["script"][1]]["path"][1],
           f.get("line", ("", None))[1], f.get("argc", ("", None))[1],
           f.get("defaultargc", ("", None))[1], rtype(f.get("return", ("dict", {})))))
    print(" names: " + " | ".join(str(x[1]) for x in f.get("names", ("arr", []))[1]))
    print(" consts: " + " | ".join(str(const_value(c))
                                   for c in f.get("constants", ("arr", []))[1]))
    return True


def refs(scripts, funcs, targets: list[str]) -> None:
    for target in targets:
        hits = []
        for i, f in enumerate(funcs):
            names = [x[1] for x in f.get("names", ("arr", []))[1]]
            consts = []
            for c in f.get("constants", ("arr", []))[1]:
                v = const_value(c)
                if isinstance(v, str):
                    consts.append(v)
            if target in names or target in consts:
                hits.append((i, f["name"][1], scripts[f["script"][1]]["path"][1],
                             f.get("line", ("", None))[1]))
        print("\n== %s  函数引用数=%d" % (target, len(hits)))
        for i, name, path, line in hits:
            print("  #%d %s @%s:%s" % (i, name, path, line))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", default=str(DEFAULT_APK))
    ap.add_argument("--summary", action="store_true")
    ap.add_argument("--script", action="append", default=[])
    ap.add_argument("--func", action="append", type=int, default=[])
    ap.add_argument("--refs", default="")
    a = ap.parse_args()

    raw, meta = load_token_stream(Path(a.apk))
    r = Reader(raw)
    root = r.variant()
    if r.pos != len(raw):
        print("解析未消费到末尾: %#x/%#x" % (r.pos, len(raw)), file=sys.stderr)
        return 1
    scripts, funcs = build_index(root[1])

    if a.summary or not (a.script or a.func or a.refs):
        for k, v in meta.items():
            print("%-16s %s" % (k, v))
        print("%-16s %d" % ("scripts", len(scripts)))
        print("%-16s %d" % ("functions", len(funcs)))
        print("%-16s %#x/%#x" % ("consumed", r.pos, len(raw)))

    ok = True
    for p in a.script:
        ok = dump_script(scripts, funcs, p) and ok
    for f in a.func:
        ok = dump_func(scripts, funcs, f) and ok
    if a.refs:
        refs(scripts, funcs, [x for x in a.refs.split(",") if x])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
