#!/usr/bin/env python3
# 魂坠深境 1.2.0（TapTap 官方原版）— binary AndroidManifest.xml 补丁（新 mod-menu 私有工程）
# 纯 stdlib：保持官方 BasePlayerApplication 与原厂 androidx CoreComponentFactory 的委托链，
# appComponentFactory 改为私有 StarryAppComponentFactory；首个 provider 改为
# com.starry.magic.yimo.HzsjInitProvider。不增加旧 MenuService 或额外权限。
import struct
import sys

ANDROID_NS = "http://schemas.android.com/apk/res/android"
PKG = "com.chillyroom.containerofsoul.yw"
APP_NAME_KEEP = "com.chillyroomsdk.sdkbridge.BasePlayerApplication"
APP_FACTORY_NEW = "com.starry.magic.sign.StarryAppComponentFactory"
MENU_SERVICE = "com.starry.magic.menu.MenuService"
INIT_PROVIDER = "com.starry.magic.hzsj.HzsjInitProvider"
PROVIDER_AUTHORITY = PKG + ".starryinit"
PERM_WANTED = [
    "android.permission.SYSTEM_ALERT_WINDOW",
    "android.permission.FOREGROUND_SERVICE",
    "android.permission.FOREGROUND_SERVICE_SPECIAL_USE",
]
FGS_TYPE_DATA = 0x40000000          # FOREGROUND_SERVICE_TYPE_SPECIAL_USE
ATTR_RES_IDS = {"foregroundServiceType": 0x01010599}

CHUNK_START_ELEMENT = 0x0102
CHUNK_END_ELEMENT = 0x0103
CHUNK_RESOURCE_MAP = 0x0180
VAL_STRING = 0x03
VAL_INT_HEX = 0x11
VAL_BOOLEAN = 0x12


def fail(msg):
    raise SystemExit("ERROR: " + msg)


class Pool:
    def __init__(self, data, sp, sp_size, count, flags, str_start):
        self.data = data
        self.sp = sp
        self.size = sp_size
        self.count = count
        self.flags = flags
        self.str_start = str_start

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
        fail("usage: patch_yimo_manifest_120.py <in.xml> <out.xml>")
    data = bytearray(open(sys.argv[1], "rb").read())

    sp = 8
    sp_type, _sp_hdrsz, sp_size = struct.unpack_from("<HHI", data, sp)
    if sp_type != 0x0001:
        fail("chunk@8 type=0x%X, expected string pool" % sp_type)
    count, style_count, flags, str_start, _style_start = struct.unpack_from("<IIIII", data, sp + 8)
    if style_count:
        fail("string pool has styles; unsupported")
    if flags & 0x100:
        fail("utf-8 pool; this script targets utf-16 pools")

    pool = Pool(data, sp, sp_size, count, flags, str_start)
    strings = [pool.read(i) for i in range(count)]
    print("[pool] count=%d flags=0x%X" % (count, flags))

    def ensure(text):
        if text in strings:
            return strings.index(text)
        strings.append(text)
        return len(strings) - 1

    idx_ns = ensure(ANDROID_NS)
    idx_name = ensure("name")
    idx_value = ensure("value")
    idx_exported = ensure("exported")
    idx_enabled = ensure("enabled")
    idx_authorities = ensure("authorities")
    idx_provider = ensure("provider")
    idx_application = ensure("application")
    idx_prov_name = ensure(INIT_PROVIDER)
    idx_authority = ensure(PROVIDER_AUTHORITY)
    # ★必须在这里 ensure：字符串池是**在下面一次性序列化**的，之后再 ensure 的新串不会进池
    #   （2026-10-29 踩过：appComponentFactory 写成池外索引 ⇒ aapt2 复读成 ""）
    idx_factory = ensure("appComponentFactory")
    idx_factory_new = ensure(APP_FACTORY_NEW)

    # ---- 字符串池重建（旧索引不变，新串追加）--------------------------------
    offsets = []
    blob = bytearray()
    for text in strings:
        offsets.append(len(blob))
        blob += struct.pack("<H", len(text)) + text.encode("utf-16-le") + b"\x00\x00"
    while len(blob) % 4:
        blob += b"\x00\x00"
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

    # ---- resource map 追加（新属性名 → android attr res id）-----------------
    p = sp + len(new_pool)
    t, _hs, sz = struct.unpack_from("<HHI", data, p)
    if t == CHUNK_RESOURCE_MAP:
        n_ids = (sz - 16) // 4
        extra_ids = [ATTR_RES_IDS.get(strings[i], 0) for i in range(n_ids, len(strings))]
        if any(extra_ids):
            chunk = b"".join(struct.pack("<I", v) for v in extra_ids)
            data[p + sz:p + sz] = chunk
            struct.pack_into("<I", data, 4, struct.unpack_from("<I", data, 4)[0] + len(chunk))
            struct.pack_into("<I", data, p + 4, sz + len(chunk))
            named = {strings[n_ids + k]: hex(v) for k, v in enumerate(extra_ids) if v}
            print("[map] resource map +%d entries: %s" % (len(extra_ids), named))
        else:
            print("[map] no new attr names with res ids, map untouched")
    else:
        fail("chunk after pool type=0x%X, expected resource map" % t)

    xml_start = sp + len(new_pool)

    def elem_attr_count(pos):
        return struct.unpack_from("<H", data, pos + 16 + 12)[0]

    def elem_attrs(pos):
        cnt = elem_attr_count(pos)
        attr_start, attr_size = struct.unpack_from("<HH", data, pos + 16 + 8)
        arr = pos + 16 + attr_start
        out = []
        for i in range(cnt):
            ns_i, name_i, raw_i, _s, _r, dtype, ddata = struct.unpack_from(
                "<IIIHBBI", data, arr + i * attr_size)
            out.append((ns_i, name_i, raw_i, dtype, ddata, arr + i * attr_size))
        return out

    def find_string_attr(pos, name_idx):
        for _ns, an, raw_i, dtype, _d, _off in elem_attrs(pos):
            if an == name_idx:
                if dtype != VAL_STRING:
                    return None
                return strings[raw_i] if raw_i < len(strings) else None
        return None

    def set_string_attr(pos, name_idx, str_idx):
        """把已存在属性的值改成字符串池第 str_idx 条（原地改，不动 chunk 长度）。"""
        for _ns, an, _raw, dtype, _d, off in elem_attrs(pos):
            if an == name_idx:
                if dtype != VAL_STRING:
                    fail("属性 %r 不是字符串类型，拒绝原地改" % strings[name_idx])
                struct.pack_into("<I", data, off + 8, str_idx)    # rawValue
                struct.pack_into("<I", data, off + 16, str_idx)   # typed data
                return True
        return False

    def walk():
        pos = xml_start
        while pos + 8 <= len(data):
            t, _hs, sz = struct.unpack_from("<HHI", data, pos)
            if sz <= 0:
                break
            if t in (CHUNK_START_ELEMENT, CHUNK_END_ELEMENT):
                _ns, elem_name = struct.unpack_from("<II", data, pos + 16)
                yield pos, t, elem_name
            pos += sz

    def find_element(name_idx, nth=0):
        seen = 0
        for pos, t, en in walk():
            if t == CHUNK_START_ELEMENT and en == name_idx:
                if seen == nth:
                    return pos
                seen += 1
        return None

    def app_end_pos():
        start = find_element(idx_application)
        if start is None:
            fail("application element not found")
        depth = 0
        for pos, t, en in walk():
            if pos < start:
                continue
            if t == CHUNK_START_ELEMENT and en == idx_application:
                depth += 1
            elif t == CHUNK_END_ELEMENT and en == idx_application:
                depth -= 1
                if depth == 0:
                    return pos
        fail("</application> not found")

    def insert_bytes(pos, chunk):
        data[pos:pos] = chunk
        struct.pack_into("<I", data, 4, struct.unpack_from("<I", data, 4)[0] + len(chunk))
        return len(chunk)

    def start_elem(name_idx, attrs):
        size = 16 + 20 + 20 * len(attrs)
        chunk = bytearray(struct.pack("<HHIIIIIHHHHHH",
                                      CHUNK_START_ELEMENT, 16, size,
                                      1, 0xFFFFFFFF,
                                      0xFFFFFFFF, name_idx,
                                      20, 20, len(attrs), 0, 0, 0))
        for an, raw_i, dtype, ddata in attrs:
            chunk += struct.pack("<IIIHBBI", idx_ns, an, raw_i, 8, 0, dtype, ddata)
        return bytes(chunk)

    def end_elem(name_idx):
        return struct.pack("<HHIIIII", CHUNK_END_ELEMENT, 16, 24, 1,
                           0xFFFFFFFF, 0xFFFFFFFF, name_idx)

    # ---- 幂等：已打过补丁 ⇒ 拒绝 ------------------------------------------
    for pos, t, en in walk():
        if t == CHUNK_START_ELEMENT and en == idx_provider:
            nm = find_string_attr(pos, idx_name)
            if nm == INIT_PROVIDER:
                fail("manifest already patched (found %s); 请从官方底包重新解 Manifest" % nm)

    # ---- 0) 前置断言：Application 必须是官方 BasePlayerApplication --------------
    app_start = find_element(idx_application)
    if app_start is None:
        fail("application element not found")
    if find_string_attr(app_start, idx_name) != APP_NAME_KEEP:
        fail("application@name != %s（不是官方包，需人工确认）" % APP_NAME_KEEP)

    # ---- 1) appComponentFactory → 早启动工厂 -------------------------------
    if not set_string_attr(app_start, idx_factory, idx_factory_new):
        fail("application 缺 appComponentFactory 属性（基座结构漂移）")
    print("[axml] appComponentFactory -> %s" % APP_FACTORY_NEW)

    # ---- 2) <provider> 插到 <application> 第一个子元素位（顺序铁律）---------
    app_start = find_element(idx_application)
    hdr_sz = struct.unpack_from("<H", data, app_start + 2)[0]
    insert_at = app_start + hdr_sz + 20 + 20 * elem_attr_count(app_start)
    provider_xml = start_elem(idx_provider, [
        (idx_name, idx_prov_name, VAL_STRING, idx_prov_name),
        (idx_authorities, idx_authority, VAL_STRING, idx_authority),
        (idx_exported, 0xFFFFFFFF, VAL_BOOLEAN, 0),
    ]) + end_elem(idx_provider)
    insert_bytes(insert_at, provider_xml)
    print("[axml] +<provider %s> (%d B, 位于 application 首个子元素)" % (INIT_PROVIDER, len(provider_xml)))

    # ---- 3) 自检（改完立刻复读；失败不落盘）--------------------------------
    errs = []
    app_now = find_element(idx_application)
    if app_now is None:
        errs.append("application 元素丢失")
    else:
        if find_string_attr(app_now, idx_name) != APP_NAME_KEEP:
            errs.append("application@name 被改动（必须保持 %s）" % APP_NAME_KEEP)
        if find_string_attr(app_now, idx_factory) != APP_FACTORY_NEW:
            errs.append("appComponentFactory 未改成 %s" % APP_FACTORY_NEW)

    provs = [pos for pos, t, en in walk()
             if t == CHUNK_START_ELEMENT and en == idx_provider
             and find_string_attr(pos, idx_name) == INIT_PROVIDER]
    if not provs:
        errs.append("HzsjInitProvider 缺失")
    else:
        if find_string_attr(provs[0], idx_authorities) != PROVIDER_AUTHORITY:
            errs.append("HzsjInitProvider authorities 不等于 " + PROVIDER_AUTHORITY)
        # 顺序：本 provider 必须是第一个出现的 <provider>
        first_prov = next((pos for pos, t, en in walk()
                           if t == CHUNK_START_ELEMENT and en == idx_provider), None)
        if first_prov != provs[0]:
            errs.append("HzsjInitProvider 不是第一个 provider（顺序铁律）")

    if errs:
        for e in errs:
            print("  FAIL " + e)
        fail("%d 处自检失败，未写出文件" % len(errs))
    print("[selfcheck] Application 未改；appComponentFactory/HzsjInitProvider(首位) 齐备")

    open(sys.argv[2], "wb").write(data)
    print("[done] %s (%d B)" % (sys.argv[2], len(data)))


if __name__ == "__main__":
    main()
