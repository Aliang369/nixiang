#!/usr/bin/env python3
"""XGYX 签名块载荷容器：pack / list / extract / insert / verify。"""
import argparse, hashlib, json, os, struct, sys, time

MAGIC = b"APK Sig Block 42"
CONTAINER_MAGIC = b"XGYX"
DEFAULT_ID = "XGYX"

def _find_eocd(f, size):
    back = min(size, 22 + 65535 + 22)
    f.seek(size - back)
    tail = f.read(back)
    pos = tail.rfind(b"PK\x05\x06")
    while pos >= 0:
        if pos + 22 <= len(tail):
            clen = struct.unpack_from("<H", tail, pos + 20)[0]
            if pos + 22 + clen == len(tail):
                return size - back + pos
        pos = tail.rfind(b"PK\x05\x06", 0, pos)
    raise SystemExit("EOCD not found")

def _read_block(f, cd_off):
    if cd_off < 24:
        return None
    f.seek(cd_off - 16)
    if f.read(16) != MAGIC:
        return None
    f.seek(cd_off - 24)
    size = struct.unpack("<Q", f.read(8))[0]
    start = cd_off - size - 8
    if start < 0:
        return None
    f.seek(start)
    if struct.unpack("<Q", f.read(8))[0] != size:
        raise SystemExit("sig block size mismatch")
    f.seek(start + 8)
    body = f.read(size - 24)
    pairs = []
    p = 0
    while p + 12 <= len(body):
        ln = struct.unpack_from("<Q", body, p)[0]
        if ln < 4 or p + 8 + ln > len(body):
            break
        pid = body[p + 8:p + 12]
        val = body[p + 12:p + 8 + ln]
        pairs.append((pid, val))
        p += 8 + ln
    return dict(start=start, size=size, pairs=pairs)

def _idbytes(s):
    if len(s) == 4:
        return s.encode("latin-1")
    return struct.pack("<I", int(s, 16))

def _idname(pid):
    try:
        t = pid.decode("latin-1")
        if all(32 <= ord(c) < 127 for c in t):
            return "%s (0x%08x)" % (t, struct.unpack("<I", pid)[0])
    except Exception:
        pass
    return "0x%08x" % struct.unpack("<I", pid)[0]

def pack_container(game_id, entries):
    gid = game_id.encode("utf-8")
    out = bytearray()
    out += CONTAINER_MAGIC
    out += struct.pack("<HH", 1, 0)
    out.append(len(gid))
    out += gid
    out += struct.pack("<H", len(entries))
    for etype, name, data in entries:
        nb = name.encode("utf-8")
        out.append(etype)
        out += struct.pack("<H", len(nb))
        out += nb
        out += struct.pack("<I", len(data))
        out += hashlib.sha256(data).digest()
        out += data
    return bytes(out)

def parse_container(blob):
    if len(blob) < 10 or blob[:4] != CONTAINER_MAGIC:
        raise SystemExit("bad XGYX container magic")
    p = 4
    version, flags = struct.unpack_from("<HH", blob, p); p += 4
    glen = blob[p]; p += 1
    gid = blob[p:p + glen].decode("utf-8"); p += glen
    count = struct.unpack_from("<H", blob, p)[0]; p += 2
    entries = []
    for _ in range(count):
        etype = blob[p]; p += 1
        nlen = struct.unpack_from("<H", blob, p)[0]; p += 2
        name = blob[p:p + nlen].decode("utf-8"); p += nlen
        dlen = struct.unpack_from("<I", blob, p)[0]; p += 4
        want = blob[p:p + 32]; p += 32
        data = blob[p:p + dlen]; p += dlen
        got = hashlib.sha256(data).digest()
        if want != got:
            raise SystemExit("sha256 mismatch: " + name)
        entries.append((etype, name, data))
    return dict(version=version, flags=flags, game_id=gid, entries=entries)

def cmd_pack(a):
    menu = open(a.menu_apk, "rb").read()
    hook = open(a.hook_so, "rb").read()
    meta = {
        "game_id": a.game_id,
        "container": "XGYX",
        "version": 1,
        "built_at": time.strftime("%Y-%m-%d %H:%M:%S"),
        "menu_apk_sha256": hashlib.sha256(menu).hexdigest(),
        "menu_apk_size": len(menu),
        "hook_sha256": hashlib.sha256(hook).hexdigest(),
        "hook_size": len(hook),
    }
    meta_bytes = json.dumps(meta, ensure_ascii=False, indent=2).encode("utf-8")
    hook_entry = os.path.basename(a.hook_so)
    entries = [
        (1, "menu.apk", menu),
        (2, hook_entry, hook),
        (3, "meta.json", meta_bytes),
    ]
    if getattr(a, "pin", None):
        entries.append((4, "starry_guard_pin.json", open(a.pin, "rb").read()))
    # 框架 dex（ACE 形态：注入官方 dex 的只有 Cargo 加载器，框架代码全在这个独立 dex 里）
    if getattr(a, "framework_dex", None):
        fw = open(a.framework_dex, "rb").read()
        entries.append((5, "framework.dex", fw))
        meta["framework_sha256"] = hashlib.sha256(fw).hexdigest()
        meta["framework_size"] = len(fw)
        meta_bytes = json.dumps(meta, ensure_ascii=False, indent=2).encode("utf-8")
    blob = pack_container(a.game_id, entries)
    # ACE 会静态扫描签名块：明文 cargo 命中检测。整包 XOR（8.8.1 验证过的 0xA5）后再写入，
    # 运行时由 GuardBoot 先解密再解析。--xor 0 可显式关闭（仅用于对照实验）。
    xor_key = int(getattr(a, "xor", 0) or 0)
    if xor_key:
        blob = bytes(b ^ xor_key for b in blob)
    open(a.out, "wb").write(blob)
    print("packed %s: %d bytes, game=%s, entries=%d, xor=0x%02x" % (a.out, len(blob), a.game_id, len(entries), xor_key))

def cmd_list(a):
    with open(a.apk, "rb") as f:
        f.seek(0, 2); size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16); cd_off = struct.unpack("<I", f.read(4))[0]
        blk = _read_block(f, cd_off)
        if not blk:
            print("no signing block"); return 1
        print("block start=%d size=%d pairs=%d" % (blk["start"], blk["size"], len(blk["pairs"])))
        for pid, val in blk["pairs"]:
            print("  id=%s value=%d" % (_idname(pid), len(val)))
    return 0

def cmd_extract(a):
    want = _idbytes(a.id)
    with open(a.apk, "rb") as f:
        f.seek(0, 2); size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16); cd_off = struct.unpack("<I", f.read(4))[0]
        blk = _read_block(f, cd_off)
        if not blk:
            raise SystemExit("no signing block")
    for pid, val in blk["pairs"]:
        if pid == want:
            open(a.out, "wb").write(val)
            print("extracted %d bytes -> %s" % (len(val), a.out))
            return 0
    raise SystemExit("id not found")

def cmd_insert(a):
    pid_new = _idbytes(a.id)
    val_new = open(a.value, "rb").read()
    with open(a.apk_in, "rb") as f:
        f.seek(0, 2); size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16); cd_off = struct.unpack("<I", f.read(4))[0]
        blk = _read_block(f, cd_off)
        if not blk:
            raise SystemExit("no signing block")
        pairs = [(pid, val) for pid, val in blk["pairs"] if pid != pid_new]
        pairs.append((pid_new, val_new))
        body = b"".join(struct.pack("<Q", len(v) + 4) + pid + v for pid, v in pairs)
        newsize = len(body) + 24
        newblock = struct.pack("<Q", newsize) + body + struct.pack("<Q", newsize) + MAGIC
        delta = len(newblock) - (blk["size"] + 8)
        with open(a.apk_out, "wb") as o:
            f.seek(0)
            left = blk["start"]
            while left:
                n = min(left, 1 << 20); o.write(f.read(n)); left -= n
            o.write(newblock)
            f.seek(cd_off)
            left = size - cd_off
            while left:
                n = min(left, 1 << 20); o.write(f.read(n)); left -= n
        with open(a.apk_out, "r+b") as o:
            o.seek(eocd + 16 + delta)
            o.write(struct.pack("<I", cd_off + delta))
    print("inserted id=%s value=%d delta=%+d -> %s" % (a.id, len(val_new), delta, a.apk_out))
    return 0

def cmd_verify(a):
    with open(a.apk, "rb") as f:
        f.seek(0, 2); size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16); cd_off = struct.unpack("<I", f.read(4))[0]
        blk = _read_block(f, cd_off)
        if not blk:
            raise SystemExit("no signing block")
    want = _idbytes(a.id)
    for pid, val in blk["pairs"]:
        if pid == want:
            # 与 pack --xor 对应：明文首 4 字节不是魔数时先解密（兼容未混淆的旧包）
            if val[:4] != CONTAINER_MAGIC:
                key = int(getattr(a, "xor", 0) or 0)
                if not key:
                    raise SystemExit("cargo 已混淆，请传 --xor 0xA5 指定密钥")
                val = bytes(b ^ key for b in val)
            c = parse_container(val)
            print("XGYX game=%s v%d entries=%d" % (c["game_id"], c["version"], len(c["entries"])))
            for etype, name, data in c["entries"]:
                print("  type=%d name=%s size=%d sha256=%s" % (etype, name, len(data), hashlib.sha256(data).hexdigest()))
            return 0
    raise SystemExit("XGYX id not found")

def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack")
    p.add_argument("--menu-apk", required=True); p.add_argument("--hook-so", required=True)
    p.add_argument("--pin", default=None)
    p.add_argument("--out", required=True); p.add_argument("--game-id", default="gyzw")
    p.add_argument("--xor", type=lambda x: int(x, 0), default=0,
                   help="整包 XOR 混淆密钥（默认 0=不混淆）；ACE 保护游戏用 0xA5")
    p.add_argument("--framework-dex", default=None,
                   help="框架 dex（ACE 形态：注入官方 dex 的只有 Cargo 加载器，框架放这里）")
    p.set_defaults(fn=cmd_pack)
    p = sub.add_parser("list"); p.add_argument("apk"); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("extract"); p.add_argument("apk"); p.add_argument("--id", default=DEFAULT_ID); p.add_argument("--out", required=True); p.set_defaults(fn=cmd_extract)
    p = sub.add_parser("insert"); p.add_argument("--in", dest="apk_in", required=True); p.add_argument("--out", dest="apk_out", required=True)
    p.add_argument("--id", default=DEFAULT_ID); p.add_argument("--value", required=True); p.set_defaults(fn=cmd_insert)
    p = sub.add_parser("verify"); p.add_argument("apk"); p.add_argument("--id", default=DEFAULT_ID)
    p.add_argument("--xor", type=lambda x: int(x, 0), default=0, help="cargo 混淆密钥（与 pack 对应）")
    p.set_defaults(fn=cmd_verify)
    a = ap.parse_args()
    sys.exit(a.fn(a))

if __name__ == "__main__":
    main()
