#!/usr/bin/env python3
"""LuaJIT 2.1 bytecode dump parser / disassembler.

Format source: LuaJIT v2.1 src/lj_bcdump.h, lj_bcwrite.c, lj_bcread.c.
Used only for read-only static analysis of game LuaJIT bytecode.

Usage:
  ljparse.py list   <file.bc>                 # proto table + string/number constants
  ljparse.py consts <file.bc>                 # all string constants (unique)
  ljparse.py disasm <file.bc> [--proto N]     # disassemble one proto (default: main)
  ljparse.py search <dir> <regex> [--ignore-case]
  ljparse.py refs   <dir> <name>              # constants equal to name, per proto
"""
import os
import re
import struct
import sys

OPS = [
    "ISLT", "ISGE", "ISLE", "ISGT", "ISEQV", "ISNEV", "ISEQS", "ISNES",
    "ISEQN", "ISNEN", "ISEQP", "ISNEP", "ISTC", "ISFC", "IST", "ISF",
    "ISTYPE", "ISNUM", "MOV", "NOT", "UNM", "LEN", "ADDVN", "SUBVN",
    "MULVN", "DIVVN", "MODVN", "ADDNV", "SUBNV", "MULNV", "DIVNV",
    "MODNV", "ADDVV", "SUBVV", "MULVV", "DIVVV", "MODVV", "POW", "CAT",
    "KSTR", "KCDATA", "KSHORT", "KNUM", "KPRI", "KNIL", "UGET", "USETV",
    "USETS", "USETN", "USETP", "UCLO", "FNEW", "TNEW", "TDUP", "GGET",
    "GSET", "TGETV", "TGETS", "TGETB", "TGETR", "TSETV", "TSETS",
    "TSETB", "TSETM", "TSETR", "CALLM", "CALL", "CALLMT", "CALLT",
    "ITERC", "ITERN", "VARG", "ISNEXT", "RETM", "RET", "RET0", "RET1",
    "FORI", "JFORI", "FORL", "IFORL", "JFORL", "ITERL", "IITERL",
    "JITERL", "LOOP", "ILOOP", "JLOOP", "JMP", "BNOT", "BAND", "BOR",
    "BXOR", "BSHL", "BSHR", "BSAR", "FUNCF", "IFUNCF", "JFUNCF",
    "FUNCV", "IFUNCV", "JFUNCV", "FUNCC", "FUNCCW",
]

KGC_CHILD, KGC_TAB, KGC_I64, KGC_U64, KGC_COMPLEX, KGC_STR = range(6)
TAB_NIL, TAB_FALSE, TAB_TRUE, TAB_INT, TAB_NUM, TAB_STR = range(6)


class Proto(object):
    def __init__(self):
        self.index = -1
        self.flags = 0
        self.numparams = 0
        self.framesize = 0
        self.sizeuv = 0
        self.sizekgc = 0
        self.sizekn = 0
        self.sizebc = 0
        self.firstline = 0
        self.numline = 0
        self.bc = []          # list of uint32
        self.uv = []          # list of uint16
        self.kgc = []         # child Proto / str / list / tuple
        self.kn = []          # int / float
        self.children = []
        self.lineinfo = b""
        self.varinfo = b""
        self.chunkname = ""


def uleb(data, p):
    v = 0
    sh = 0
    while True:
        b = data[p]
        p += 1
        v |= (b & 0x7F) << sh
        if b < 0x80:
            return v, p
        sh += 7


def uleb33(data, p):
    b = data[p]
    p += 1
    v = b >> 1
    if v >= 0x40:
        v &= 0x3F
        sh = -1
        while True:
            c = data[p]
            p += 1
            sh += 7
            v |= ((c & 0x7F) << sh)
            if c < 0x80:
                break
    return v, p


def ktabk(data, p):
    tp, p = uleb(data, p)
    if tp >= TAB_STR:
        ln = tp - TAB_STR
        s = data[p:p + ln].decode("utf-8", "replace")
        return s, p + ln
    if tp == TAB_INT:
        v, p = uleb(data, p)
        if v >= 0x80000000:
            v -= 0x100000000
        return v, p
    if tp == TAB_NUM:
        lo, p = uleb(data, p)
        hi, p = uleb(data, p)
        return struct.unpack("<d", struct.pack("<II", lo, hi))[0], p
    if tp == TAB_NIL:
        return None, p
    if tp == TAB_FALSE:
        return False, p
    if tp == TAB_TRUE:
        return True, p
    raise ValueError("bad ktabk type %d" % tp)


def ktab(data, p):
    narray, p = uleb(data, p)
    nhash, p = uleb(data, p)
    arr = []
    for _ in range(narray):
        v, p = ktabk(data, p)
        arr.append(v)
    h = []
    for _ in range(nhash):
        k, p = ktabk(data, p)
        v, p = ktabk(data, p)
        h.append((k, v))
    return {"array": arr, "hash": h}, p


def try_parse_proto(data, p, length, index, chunkname, stack_len):
    """Parse one proto body. Returns (Proto, child_count) or None.

    The game's bytecode packer inserts a small unknown pad between the upvalue
    table and the kgc constants (and, for long chunk names, before the name
    length). We therefore locate the kgc block by requiring that
    kgc+kn parse exactly up to the start of the debug section.
    """
    end = p + length
    if end > len(data):
        return None
    pt = Proto()
    pt.index = index
    pt.chunkname = chunkname
    q = p
    pt.flags = data[q]; q += 1
    pt.numparams = data[q]; q += 1
    pt.framesize = data[q]; q += 1
    pt.sizeuv = data[q]; q += 1
    pt.sizekgc, q = uleb(data, q)
    pt.sizekn, q = uleb(data, q)
    nbc, q = uleb(data, q)
    pt.sizebc = nbc + 1
    sizedbg = 0
    pt.firstline = 0
    pt.numline = 0
    sizedbg, q = uleb(data, q)
    if sizedbg:
        pt.firstline, q = uleb(data, q)
        pt.numline, q = uleb(data, q)
    bc_end = q + (pt.sizebc - 1) * 4
    pt.bc_off = q
    debug_start = end - sizedbg
    if bc_end > debug_start:
        return None
    pt.bc = [struct.unpack_from("<I", data, bc_end - (pt.sizebc - 1 - i) * 4)[0]
             for i in range(pt.sizebc - 1)]

    # constants start: normally bc_end + 2*sizeuv, but this packer may add a
    # 2-byte pad. Try a small window and require exact end at debug_start.
    base = bc_end + pt.sizeuv * 2
    found = None
    for off in range(-2, 5):
        cs = base + off
        if cs < bc_end or cs > debug_start:
            continue
        try:
            r = parse_kgc_kn(data, cs, debug_start, pt, stack_len)
        except Exception:
            r = None
        if r is not None:
            found = (cs, r)
            break
    if found is None:
        return None
    cs, (kgc, kn, child_slots) = found
    pt.kgc = kgc
    pt.kn = kn
    pt._child_slots = child_slots
    pt._uv_raw = data[bc_end:cs]
    pt.lineinfo = data[debug_start:end]
    if pt.lineinfo:
        sizeli = (pt.sizebc - 1) << (0 if pt.numline < 256 else 1 if pt.numline < 65536 else 2)
        pt.lineinfo = pt.lineinfo[:sizeli]
        pt.varinfo = data[debug_start + sizeli:end]
    return pt


def parse_kgc_kn(data, q, debug_start, pt, stack_len):
    kgc = []
    child_slots = []
    for i in range(pt.sizekgc):
        tp, q = uleb(data, q)
        if tp >= KGC_STR:
            ln = tp - KGC_STR
            if q + ln > debug_start:
                return None
            kgc.append(data[q:q + ln].decode("utf-8", "replace"))
            q += ln
        elif tp == KGC_TAB:
            tab, q = ktab(data, q)
            kgc.append(tab)
        elif tp == KGC_CHILD:
            child_slots.append(len(kgc))
            kgc.append(None)
            if len(child_slots) > stack_len:
                if os.environ.get("LJPARSE_DEBUG"):
                    sys.stderr.write("LJPARSE_DEBUG: child slots %d > stack %d at q=%d\n" %
                                     (len(child_slots), stack_len, q))
                return None
        else:
            lo, q = uleb(data, q)
            hi, q = uleb(data, q)
            if tp == KGC_COMPLEX:
                lo2, q = uleb(data, q)
                hi2, q = uleb(data, q)
            kgc.append(("cdata", tp, lo, hi))
    kn = []
    for i in range(pt.sizekn):
        if q >= debug_start:
            return None
        isnum = data[q] & 1
        lo, q = uleb33(data, q)
        if isnum:
            if q >= debug_start:
                return None
            hi, q = uleb(data, q)
            kn.append(struct.unpack("<d", struct.pack("<II", lo, hi))[0])
        else:
            if lo >= 0x80000000:
                lo -= 0x100000000
            kn.append(lo)
    if q != debug_start:
        return None
    return kgc, kn, child_slots


def decode_cesu(data):
    """Undo the asset pipeline's CESU-8 wrapping of bytes >= 0x80.

    U+DC80..U+DCFF is encoded as ED B2/B3 xx (3 bytes); map it back to the
    single original byte.  Bytes < 0x80 pass through unchanged.
    """
    out = bytearray()
    i = 0
    n = len(data)
    while i < n:
        if (i + 2 < n and data[i] == 0xED and data[i + 1] in (0xB2, 0xB3)
                and (data[i + 2] & 0xC0) == 0x80):
            v = (((data[i + 1] & 0x3F) << 6) | (data[i + 2] & 0x3F)) - 0xC00
            out.append(v & 0xFF)
            i += 3
        else:
            out.append(data[i])
            i += 1
    return bytes(out)


def parse(data):
    data = decode_cesu(data)
    if len(data) < 5 or data[0] != 0x1B or data[1:4] != b"LJ\x02":
        raise ValueError("not a LuaJIT v2 bcdump")
    flags = data[4]
    strip = bool(flags & 0x02)
    return _parse_with_header(data, 5, strip)


def _parse_with_header(data, p, strip):
    chunkname = ""
    if not strip:
        ln, p = uleb(data, p)
        if ln > len(data) - p:
            raise ValueError("chunk name length overflow")
        chunkname = data[p:p + ln].decode("utf-8", "replace")
        if not chunkname.startswith("@"):
            raise ValueError("chunk name does not start with @")
        p += ln

    res = _parse_protos(data, p, chunkname, [], [], 0)
    if res is None:
        raise ValueError("proto parse failed (no consistent segmentation)")
    endp, protos, _ = res
    if any(b != 0 for b in data[endp:]):
        raise ValueError("trailing bytes after footer")
    return chunkname, protos


def _parse_protos(data, p, chunkname, protos, stack, depth):
    if depth > 4096:
        return None
    if p >= len(data):
        return None
    if data[p] == 0:
        # footer; allow zero padding only
        if all(b == 0 for b in data[p + 1:]):
            return p + 1, protos, stack
        return None
    try:
        length, body = uleb(data, p)
    except IndexError:
        return None
    if body + length > len(data):
        return None
    pt = try_parse_proto(data, body, length, len(protos), chunkname, len(stack))
    if pt is None:
        if os.environ.get("LJPARSE_DEBUG"):
            sys.stderr.write("LJPARSE_DEBUG: proto %d parse fail at %d len %d\n" %
                             (len(protos), p, length))
        return None
    saved = list(stack)
    for slot in pt._child_slots:
        if not stack:
            if os.environ.get("LJPARSE_DEBUG"):
                sys.stderr.write("LJPARSE_DEBUG: proto %d child underflow\n" % len(protos))
            stack[:] = saved
            return None
        ch = stack.pop()
        pt.kgc[slot] = ch
        pt.children.append(ch)
    stack.append(pt)
    nprotos = protos + [pt]
    r = _parse_protos(data, body + length, chunkname, nprotos, stack, depth + 1)
    if r is not None:
        return r
    stack[:] = saved
    return None


def fmt_const(pt, k):
    v = kgc_at(pt, k)
    if v is not None:
        if isinstance(v, Proto):
            return "<proto #%d line %d>" % (v.index, v.firstline)
        if isinstance(v, dict):
            return "<table>"
        return repr(v)
    return None


def kgc_at(pt, idx):
    """Bytecode constant index -> dumped kgc list position.

    LuaJIT stores kgc as k[-(D+1)] (see lj_meta.c: proto_kgc(..., ~bc_d(ins))).
    The dump writes them from k[-sizekgc] to k[-1], so bytecode D maps to the
    (sizekgc-1-D)-th entry of our parsed list.
    """
    if idx < 0 or idx >= pt.sizekgc:
        return None
    return pt.kgc[pt.sizekgc - 1 - idx]


def kstr(pt, idx):
    v = kgc_at(pt, idx)
    if isinstance(v, str):
        return v
    return None


def knum(pt, idx):
    if 0 <= idx < len(pt.kn):
        return pt.kn[idx]
    return None


def disasm(pt):
    out = []
    out.append("# proto %d  firstline=%d numline=%d params=%d framesize=%d uv=%d kgc=%d kn=%d bc=%d" % (
        pt.index, pt.firstline, pt.numline, pt.numparams, pt.framesize,
        pt.sizeuv, pt.sizekgc, pt.sizekn, pt.sizebc))
    for i, ins in enumerate(pt.bc):
        op = ins & 0xFF
        a = (ins >> 8) & 0xFF
        c = (ins >> 16) & 0xFF
        b = (ins >> 24) & 0xFF
        d = (ins >> 16) & 0xFFFF
        name = OPS[op] if op < len(OPS) else "OP%d" % op
        extra = ""
        if name in ("KSTR", "GGET", "GSET"):
            extra = "  ; %r" % kstr(pt, d)
        elif name in ("TGETS", "TSETS", "USETS"):
            extra = "  ; %r" % kstr(pt, c)
        elif name in ("KNUM",):
            extra = "  ; %r" % knum(pt, d)
        elif name in ("KSHORT",):
            sd = d if d < 0x8000 else d - 0x10000
            extra = "  ; %d" % sd
        elif name == "TDUP":
            v = kgc_at(pt, d)
            extra = "  ; table"
        elif name == "FNEW":
            v = kgc_at(pt, d)
            extra = "  ; %s" % (("<proto #%d>" % v.index) if isinstance(v, Proto) else "")
        elif name in ("JMP", "FORI", "FORL", "ITERL", "LOOP", "UCLO"):
            extra = "  ; -> %d" % (i + 1 + (d - 0x8000))
        out.append("%5d %-8s A=%3d B=%3d C=%3d D=%5d%s" % (i, name, a, b, c, d, extra))
    return "\n".join(out)


def load(path):
    return parse(open(path, "rb").read())


def cmd_list(path):
    chunk, protos = load(path)
    print("chunk=%s protos=%d" % (chunk, len(protos)))
    for pt in protos:
        strs = [v for v in pt.kgc if isinstance(v, str)]
        print("[%d] line=%d params=%d bc=%d kgc=%d kn=%d uv=%d children=%s" % (
            pt.index, pt.firstline, pt.numparams, pt.sizebc, pt.sizekgc,
            pt.sizekn, pt.sizeuv, [c.index for c in pt.children]))
        if strs:
            print("    strs: " + ", ".join(repr(s) for s in strs[:40]))
        if pt.kn:
            print("    nums: " + ", ".join(repr(x) for x in pt.kn[:30]))


def cmd_consts(path):
    chunk, protos = load(path)
    seen = []
    for pt in protos:
        for v in pt.kgc:
            if isinstance(v, str) and v not in seen:
                seen.append(v)
    for s in seen:
        print(s)


def cmd_disasm(path, proto_idx):
    chunk, protos = load(path)
    idx = len(protos) - 1 if proto_idx is None else proto_idx
    print("chunk=%s" % chunk)
    print(disasm(protos[idx]))


def walk(d):
    for root, _, files in os.walk(d):
        for f in files:
            yield os.path.join(root, f)


def cmd_search(d, pattern, ignore_case):
    rx = re.compile(pattern, re.I if ignore_case else 0)
    hits = 0
    for path in walk(d):
        try:
            chunk, protos = load(path)
        except Exception:
            continue
        for pt in protos:
            for v in pt.kgc:
                if isinstance(v, str) and rx.search(v):
                    print("%s\tproto=%d\tline=%d\t%s" % (os.path.basename(path), pt.index, pt.firstline, v))
                    hits += 1
    print("hits=%d" % hits)


def cmd_refs(d, name):
    for path in walk(d):
        try:
            chunk, protos = load(path)
        except Exception:
            continue
        for pt in protos:
            if any(isinstance(v, str) and v == name for v in pt.kgc):
                print("%s\tproto=%d\tline=%d" % (os.path.basename(path), pt.index, pt.firstline))


def cmd_find(path, name):
    chunk, protos = load(path)
    for pt in protos:
        idxs = [i for i, v in enumerate(pt.kgc) if isinstance(v, str) and v == name]
        # table constants whose keys equal name
        tab_idxs = []
        for i, v in enumerate(pt.kgc):
            if isinstance(v, dict):
                for k, _ in v["hash"]:
                    if k == name:
                        tab_idxs.append(i)
        if not idxs and not tab_idxs:
            continue
        print("proto %d line=%d kgc=%s tables=%s" % (pt.index, pt.firstline, idxs, tab_idxs))
        for i, ins in enumerate(pt.bc):
            op = ins & 0xFF
            a = (ins >> 8) & 0xFF
            c = (ins >> 16) & 0xFF
            b = (ins >> 24) & 0xFF
            d = (ins >> 16) & 0xFFFF
            nm = OPS[op] if op < len(OPS) else "OP%d" % op
            hit = None
            posd = pt.sizekgc - 1 - d
            posc = pt.sizekgc - 1 - c
            if nm in ("KSTR", "GGET", "GSET") and posd in idxs:
                hit = "D=%d" % d
            elif nm in ("TGETS", "TSETS", "USETS") and posc in idxs:
                hit = "C=%d" % c
            elif nm in ("TDUP",) and posd in tab_idxs:
                hit = "D=%d" % d
            if hit:
                print("  %5d %-8s A=%3d B=%3d C=%3d D=%5d  ; %s" % (i, nm, a, b, c, d, hit))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    cmd = sys.argv[1]
    if cmd == "list":
        cmd_list(sys.argv[2])
    elif cmd == "consts":
        cmd_consts(sys.argv[2])
    elif cmd == "disasm":
        idx = None
        if "--proto" in sys.argv:
            idx = int(sys.argv[sys.argv.index("--proto") + 1])
        cmd_disasm(sys.argv[2], idx)
    elif cmd == "search":
        cmd_search(sys.argv[2], sys.argv[3], "--ignore-case" in sys.argv)
    elif cmd == "refs":
        cmd_refs(sys.argv[2], sys.argv[3])
    elif cmd == "find":
        cmd_find(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
