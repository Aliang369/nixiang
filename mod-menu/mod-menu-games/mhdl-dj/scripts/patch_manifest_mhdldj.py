#!/usr/bin/env python3
# 蛮荒大陆（mhdldj）— binary AndroidManifest.xml 补丁（纯 stdlib）。
# 新菜单 provider-only：只新增第一个 InitProvider，不改 application@name / appComponentFactory。
# 用法: python patch_mhdldj_manifest.py <in:AndroidManifest.xml> <out:AndroidManifest.xml>
import struct
import sys

ANDROID_NS = "http://schemas.android.com/apk/res/android"
PKG = "com.hegu.dnf.test"
APP_NAME_KEEP = "com.etond.utility.so.SoApplication"
APP_FACTORY_KEEP = None
INIT_PROVIDER = "com.starry.magic.mhdldj.MhdlDjInitProvider"
PROVIDER_AUTHORITY = PKG + ".starryinit"
INIT_ORDER = 2147483647
OLD_MARKERS = ["com.starry.magic.StarryInitProvider", "com.starry.magic.menu.MenuService"]

CHUNK_START_ELEMENT = 0x0102
CHUNK_END_ELEMENT = 0x0103
CHUNK_RESOURCE_MAP = 0x0180
VAL_STRING = 0x03
VAL_INT_DEC = 0x10
VAL_BOOLEAN = 0x12
ANDROID_ATTR_RES_IDS = {
    "name": 0x01010003,
    "enabled": 0x0101000e,
    "exported": 0x01010010,
    "authorities": 0x01010018,
    "initOrder": 0x0101001a,
}


def fail(msg):
    raise SystemExit("ERROR: " + msg)


class Pool:
    def __init__(self, data, sp, sp_size, count, flags, str_start):
        self.data = data; self.sp = sp; self.size = sp_size
        self.count = count; self.flags = flags; self.str_start = str_start

    def read(self, idx):
        off = struct.unpack_from("<I", self.data, self.sp + 28 + 4 * idx)[0]
        p = self.sp + self.str_start + off
        length = struct.unpack_from("<H", self.data, p)[0]
        p += 2
        if length & 0x8000:
            length2 = struct.unpack_from("<H", self.data, p)[0]
            p += 2
            length = ((length & 0x7FFF) << 16) | length2
        return self.data[p:p + 2 * length].decode("utf-16-le")


def main():
    if len(sys.argv) != 3:
        fail("usage: patch_mhdldj_manifest.py <in.xml> <out.xml>")
    data = bytearray(open(sys.argv[1], "rb").read())
    sp = 8
    sp_type, _sp_hdrsz, sp_size = struct.unpack_from("<HHI", data, sp)
    if sp_type != 0x0001: fail("chunk@8 type=0x%X, expected string pool" % sp_type)
    count, style_count, flags, str_start, _style_start = struct.unpack_from("<IIIII", data, sp + 8)
    if style_count: fail("string pool has styles; unsupported")
    if flags & 0x100: fail("utf-8 pool; this script targets utf-16 pools")
    pool = Pool(data, sp, sp_size, count, flags, str_start)
    strings = [pool.read(i) for i in range(count)]
    print("[pool] count=%d flags=0x%X" % (count, flags))

    def ensure(text):
        if text in strings: return strings.index(text)
        strings.append(text); return len(strings) - 1

    idx_ns = ensure(ANDROID_NS)
    idx_name = ensure("name")
    idx_exported = ensure("exported")
    idx_enabled = ensure("enabled")
    idx_authorities = ensure("authorities")
    idx_init_order = ensure("initOrder")
    idx_provider = ensure("provider")
    idx_application = ensure("application")
    idx_prov_name = ensure(INIT_PROVIDER)
    idx_authority = ensure(PROVIDER_AUTHORITY)

    offsets = []
    blob = bytearray()
    for text in strings:
        offsets.append(len(blob))
        blob += struct.pack("<H", len(text)) + text.encode("utf-16-le") + b"\x00\x00"
    while len(blob) % 4: blob += b"\x00\x00"
    str_start_new = 28 + 4 * len(strings)
    new_pool = bytearray()
    new_pool += struct.pack("<HHI", 0x0001, 28, str_start_new + len(blob))
    new_pool += struct.pack("<IIIII", len(strings), 0, flags, str_start_new, 0)
    new_pool += b"".join(struct.pack("<I", off) for off in offsets)
    new_pool += blob
    delta = len(new_pool) - sp_size
    data[sp:sp + sp_size] = new_pool
    struct.pack_into("<I", data, 4, struct.unpack_from("<I", data, 4)[0] + delta)
    print("[pool] rebuilt %d->%d strings, chunk %d->%d B" % (count, len(strings), sp_size, len(new_pool)))

    p = sp + len(new_pool)
    t, _hs, sz = struct.unpack_from("<HHI", data, p)
    if t != CHUNK_RESOURCE_MAP: fail("chunk after pool type=0x%X, expected resource map" % t)
    old_map = bytearray(data[p:p + sz])
    if sz < 8 or (sz - 8) % 4: fail("resource map size invalid")
    map_count = (sz - 8) // 4
    if len(strings) > map_count:
        new_map = old_map + bytearray(4 * (len(strings) - map_count))
    else:
        new_map = old_map
    for key, rid in ANDROID_ATTR_RES_IDS.items():
        if key in strings:
            struct.pack_into("<I", new_map, 8 + 4 * strings.index(key), rid)
    struct.pack_into("<I", new_map, 4, len(new_map))
    data[p:p + sz] = new_map
    if len(new_map) != sz:
        struct.pack_into("<I", data, 4, struct.unpack_from("<I", data, 4)[0] + len(new_map) - sz)
    xml_start = p + len(new_map)

    def elem_attr_count(pos): return struct.unpack_from("<H", data, pos + 16 + 12)[0]
    def elem_attrs(pos):
        cnt = elem_attr_count(pos)
        attr_start, attr_size = struct.unpack_from("<HH", data, pos + 16 + 8)
        arr = pos + 16 + attr_start
        out = []
        for i in range(cnt):
            ns_i, name_i, raw_i, _s, _r, dtype, ddata = struct.unpack_from("<IIIHBBI", data, arr + i * attr_size)
            out.append((ns_i, name_i, raw_i, dtype, ddata))
        return out
    def find_string_attr(pos, name_idx):
        for _ns, an, raw_i, dtype, _d in elem_attrs(pos):
            if an == name_idx:
                if dtype != VAL_STRING: return None
                return strings[raw_i] if raw_i < len(strings) else None
        return None
    def walk():
        pos = xml_start
        while pos + 8 <= len(data):
            t, _hs, sz = struct.unpack_from("<HHI", data, pos)
            if sz <= 0: break
            if t in (CHUNK_START_ELEMENT, CHUNK_END_ELEMENT):
                _ns, elem_name = struct.unpack_from("<II", data, pos + 16)
                yield pos, t, elem_name
            pos += sz
    def find_element(name_idx, nth=0):
        seen = 0
        for pos, t, en in walk():
            if t == CHUNK_START_ELEMENT and en == name_idx:
                if seen == nth: return pos
                seen += 1
        return None
    def app_end_pos():
        start = find_element(idx_application)
        if start is None: fail("application element not found")
        depth = 0
        for pos, t, en in walk():
            if pos < start: continue
            if t == CHUNK_START_ELEMENT and en == idx_application: depth += 1
            elif t == CHUNK_END_ELEMENT and en == idx_application:
                depth -= 1
                if depth == 0: return pos
        fail("</application> not found")
    def insert_bytes(pos, chunk):
        data[pos:pos] = chunk
        struct.pack_into("<I", data, 4, struct.unpack_from("<I", data, 4)[0] + len(chunk))
        return len(chunk)
    def start_elem(name_idx, attrs):
        size = 16 + 20 + 20 * len(attrs)
        chunk = bytearray(struct.pack("<HHIIIIIHHHHHH", CHUNK_START_ELEMENT, 16, size, 1, 0xFFFFFFFF,
                                      0xFFFFFFFF, name_idx, 20, 20, len(attrs), 0, 0, 0))
        for an, raw_i, dtype, ddata in attrs:
            chunk += struct.pack("<IIIHBBI", idx_ns, an, raw_i, 8, 0, dtype, ddata)
        return bytes(chunk)
    def end_elem(name_idx):
        return struct.pack("<HHIIIII", CHUNK_END_ELEMENT, 16, 24, 1, 0xFFFFFFFF, 0xFFFFFFFF, name_idx)

    for pos, t, en in walk():
        if t == CHUNK_START_ELEMENT and en == idx_provider:
            nm = find_string_attr(pos, idx_name)
            if nm in OLD_MARKERS + [INIT_PROVIDER]: fail("manifest already patched (found %s)" % nm)

    provider_xml = start_elem(idx_provider, [
        (idx_name, idx_prov_name, VAL_STRING, idx_prov_name),
        (idx_authorities, idx_authority, VAL_STRING, idx_authority),
        (idx_enabled, 0xFFFFFFFF, VAL_BOOLEAN, 1),
        (idx_exported, 0xFFFFFFFF, VAL_BOOLEAN, 0),
        (idx_init_order, 0xFFFFFFFF, VAL_INT_DEC, INIT_ORDER),
    ]) + end_elem(idx_provider)
    end_app = app_end_pos()
    insert_bytes(end_app, provider_xml)
    print("[axml] +<provider %s> (%d B)" % (INIT_PROVIDER, len(provider_xml)))

    errs = []
    # \u4fdd\u7559\u8bcd\u6761\u68c0\u67e5
    return_none = None
    def start_positions(name_idx):
        return [pos for pos, t, en in walk() if t == CHUNK_START_ELEMENT and en == name_idx]
    prov = [p for p in start_positions(idx_provider) if find_string_attr(p, idx_name) == INIT_PROVIDER]
    if not prov: errs.append("MhdlDjInitProvider element missing after patch")
    else:
        if find_string_attr(prov[0], idx_authorities) != PROVIDER_AUTHORITY:
            errs.append("MhdlDjInitProvider authorities mismatch")
        if "initOrder" not in [strings[an] for _ns, an, *_ in elem_attrs(prov[0])]:
            errs.append("MhdlDjInitProvider missing initOrder")
    if not find_string_attr(find_element(idx_application), idx_name) == APP_NAME_KEEP:
        errs.append("application@name changed (must keep %s)" % APP_NAME_KEEP)
    idx_factory = strings.index("appComponentFactory") if "appComponentFactory" in strings else None
    if idx_factory is not None and find_string_attr(find_element(idx_application), idx_factory) != APP_FACTORY_KEEP:
        errs.append("appComponentFactory changed (must keep %s)" % APP_FACTORY_KEEP)
    for pos, t, en in walk():
        if t == CHUNK_START_ELEMENT and en in (idx_provider,):
            nm = find_string_attr(pos, idx_name)
            if nm in OLD_MARKERS: errs.append("old menu marker present: " + str(nm))
    if errs:
        for e in errs: print("  FAIL " + e)
        fail("%d self-check failures; file not written" % len(errs))
    print("[selfcheck] application@name/appComponentFactory kept; provider ok")
    open(sys.argv[2], "wb").write(data)
    print("[done] %s (%d B)" % (sys.argv[2], len(data)))


if __name__ == "__main__":
    main()