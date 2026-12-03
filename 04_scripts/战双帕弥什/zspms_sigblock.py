#!/usr/bin/env python3
# 战双帕弥什 · APK Signing Block 自定义 ID 对工具
#
# 用途：读写签名块里的 ZSPM cargo，供本作载具使用（magic ZSPM / PAIR_ID 0x4D50535A）。
#   1) list    列出包里所有 ID 对
#   2) extract 取出某个 ID 对的 value
#   3) insert  往签名块插入/替换一个 ID 对（CD 后移、EOCD cd_offset 同步修正）
#
# 关键事实：签名块位于中央目录之前，插入会使 CD 与 EOCD 整体后移；
#           所以本工具必须在签名之后执行，且执行后须 apksigner verify 复核。
import argparse, os, struct, sys

MAGIC = b"APK Sig Block 42"
DEFAULT_ID = "ZSPM"


def _find_eocd(f, size):
    """从文件尾部找合法 EOCD（comment 内可能含假 magic，需校验 comment 长度）。"""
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
    f.seek(cd_off - 16)
    if f.read(16) != MAGIC:
        return None
    f.seek(cd_off - 24)
    size = struct.unpack("<Q", f.read(8))[0]
    start = cd_off - size - 8
    f.seek(start)
    if struct.unpack("<Q", f.read(8))[0] != size:
        raise SystemExit("sig block size mismatch")
    f.seek(start + 8)
    body = f.read(size - 24)
    pairs = []
    p = 0
    while p + 12 <= len(body):
        ln = struct.unpack_from("<Q", body, p)[0]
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
    pid_want = _idbytes(a.id)
    with open(a.apk, "rb") as f:
        f.seek(0, 2); size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16); cd_off = struct.unpack("<I", f.read(4))[0]
        blk = _read_block(f, cd_off)
        if not blk:
            raise SystemExit("no signing block")
    for pid, val in blk["pairs"]:
        if pid == pid_want:
            with open(a.out, "wb") as o:
                o.write(val)
            print("extracted %d bytes -> %s" % (len(val), a.out))
            return 0
    raise SystemExit("id not found")


def cmd_insert(a):
    pid_new = _idbytes(a.id)
    with open(a.value, "rb") as v:
        val_new = v.read()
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
            first = True
            while left:
                n = min(left, 1 << 20); buf = bytearray(f.read(n))
                if first:
                    # d[cd_off:] 的第一个字节不是 EOCD；EOCD 在段内偏移 eocd-cd_off
                    first = False
                o.write(buf); left -= n
            # 修正 EOCD 的 cd_offset
            off = eocd + 16 + delta
        with open(a.apk_out, "r+b") as o:
            o.seek(off); o.write(struct.pack("<I", cd_off + delta))
    print("inserted id=%s value=%d delta=%+d -> %s (cd_off %d -> %d)"
          % (a.id, len(val_new), delta, a.apk_out, cd_off, cd_off + delta))
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list"); p.add_argument("apk"); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("extract"); p.add_argument("apk"); p.add_argument("--id", default=DEFAULT_ID); p.add_argument("--out", required=True); p.set_defaults(fn=cmd_extract)
    p = sub.add_parser("insert"); p.add_argument("--in", dest="apk_in", required=True); p.add_argument("--out", dest="apk_out", required=True)
    p.add_argument("--id", default=DEFAULT_ID); p.add_argument("--value", required=True); p.set_defaults(fn=cmd_insert)
    a = ap.parse_args()
    sys.exit(a.fn(a))


if __name__ == "__main__":
    main()
