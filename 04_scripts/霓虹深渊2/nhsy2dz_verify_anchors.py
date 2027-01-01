#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""霓虹深渊2（定制）nhsy2-dz 私有挂点与字段静态复核（vc1128）。

输入：global-metadata.dat（本游戏 vc1042 起磁盘文件直接按 IL2CPP v31 可读；调用方每次从当前底包重新提取）。
判据：
  1. Nhsy2DzMod.cpp 的 kSlots 必须解析出且仅解析出 20 项（解析为 0 或数量不符直接 exit 1，防空表假 PASS）；
  2. kSlots 20 项 + ResolveOffsetsAndEnums 额外 GetMethod 2 项（GetAffixTargetWeapon / get_GunCore）
     在 metadata 中按「命名空间+类名 + 方法名 + parameterCount」全部命中；
  3. 四项功能依赖的 6 个字段（Hearts.isInvincible/UnKillable、StandardEditionAccessResult.Allowed、
     LoginService._isFullGameUnlocked/_legacyStandardOwned/_standardDlcOwned）按类+字段名全部命中。
任何一项缺失均 exit 1。

用法：python3 04_scripts/霓虹深渊2/nhsy2dz_verify_anchors.py <metadata.bin>
"""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CPP = ROOT / "mod-menu/mod-menu-games/nhsy2-dz/native/Nhsy2DzMod.cpp"
EXPECTED_KSLOTS = 20
EXTRA_METHODS = [
    ("Wlv_AffixWeapon", "NEON.Game.Managers", "NEONPlayerState", "GetAffixTargetWeapon", 0),
    ("Wlv_GunCore", "NEON.Game.Managers", "NEONPlayerState", "get_GunCore", 0),
]
REQUIRED_FIELDS = [
    ("Inv_isInvincible", "NEON.Game", "Hearts", "isInvincible"),
    ("Inv_UnKillable", "NEON.Game", "Hearts", "UnKillable"),
    ("Std_Allowed", "NEON.Framework.Login", "StandardEditionAccessResult", "Allowed"),
    ("Char_fullGame", "NEON.Framework.Login", "LoginService", "_isFullGameUnlocked"),
    ("Char_legacyStd", "NEON.Framework.Login", "LoginService", "_legacyStandardOwned"),
    ("Char_stdDlc", "NEON.Framework.Login", "LoginService", "_standardDlcOwned"),
]


class Meta:
    def __init__(self, path):
        self.d = Path(path).read_bytes()
        h = struct.unpack_from("<64I", self.d, 0)
        assert h[0] == 0xFAB11BAF, "metadata magic 不符: %#x" % h[0]
        self.string_off, self.string_size = h[6], h[7]
        self.methods_off, self.methods_size = h[12], h[13]
        self.params_off, self.params_size = h[22], h[23]
        self.fields_off, self.fields_size = h[24], h[25]
        self.td_off, self.td_size = h[40], h[41]
        self.TD_STRIDE = 88
        self.MD_STRIDE = 36
        self.PD_STRIDE = 12
        self.FD_STRIDE = 12
        self.n_types = self.td_size // self.TD_STRIDE
        self.n_methods = self.methods_size // self.MD_STRIDE
        self.n_params = self.params_size // self.PD_STRIDE
        self.n_fields = self.fields_size // self.FD_STRIDE
        self.types = []
        self.by_full = {}
        for k in range(self.n_types):
            off = self.td_off + k * self.TD_STRIDE
            v = struct.unpack_from("<16i8H2I", self.d, off)
            t = dict(idx=k, name=self.s(v[0]), ns=self.s(v[1]),
                     fieldStart=v[8], methodStart=v[9],
                     method_count=v[16], field_count=v[18])
            self.types.append(t)
            full = (t["ns"] + "." if t["ns"] else "") + (t["name"] or "")
            self.by_full.setdefault(full, []).append(k)

    def s(self, i):
        if i < 0 or i >= self.string_size:
            return None
        j = self.d.find(b"\0", self.string_off + i)
        return self.d[self.string_off + i:j].decode("utf-8", "replace")

    def methods(self, ti):
        t = self.types[ti]
        out = []
        for j in range(t["method_count"]):
            off = self.methods_off + (t["methodStart"] + j) * self.MD_STRIDE
            name = self.s(struct.unpack_from("<i", self.d, off)[0])
            pstart = struct.unpack_from("<i", self.d, off + 16)[0]
            token = struct.unpack_from("<I", self.d, off + 24)[0]
            flags, iflags, slot, argc = struct.unpack_from("<4H", self.d, off + 28)
            out.append(dict(name=name, parameterStart=pstart, token=token,
                            flags=flags, iflags=iflags, slot=slot, argc=argc))
        return out

    def params(self, m):
        out = []
        for j in range(m["argc"]):
            off = self.params_off + (m["parameterStart"] + j) * self.PD_STRIDE
            out.append(self.s(struct.unpack_from("<i", self.d, off)[0]))
        return out

    def fields(self, ti):
        t = self.types[ti]
        out = []
        for j in range(t["field_count"]):
            off = self.fields_off + (t["fieldStart"] + j) * self.FD_STRIDE
            out.append(self.s(struct.unpack_from("<i", self.d, off)[0]))
        return out

    def find_type(self, ns, name):
        return self.by_full.get((ns + "." if ns else "") + name, [])


def slots(cpp, sec):
    cpp = re.sub(r"/\*.*?\*/", "", cpp, flags=re.S)
    cpp = re.sub(r"//[^\n]*", "", cpp)
    i = cpp.find(sec)
    if i < 0:
        return []
    j = cpp.find("};", i)
    return re.findall(
        r'\{\s*"([^"]+)"\s*,\s*0\s*,\s*0\s*,\s*"([^"]*)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*(\d+)',
        cpp[i:j])


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    m = Meta(sys.argv[1])
    cpp = CPP.read_text(encoding="utf-8")
    print("types=%d methods=%d params=%d fields=%d"
          % (m.n_types, m.n_methods, m.n_params, m.n_fields))
    slot_defs = slots(cpp, "static const HookSlot kSlots[] = {")
    if len(slot_defs) != EXPECTED_KSLOTS:
        print("ERROR: kSlots 解析数量异常: got %d expect %d（拒绝空表/漏表放行）"
              % (len(slot_defs), EXPECTED_KSLOTS))
        return 1

    method_items = [(tag, ns, cls, meth, int(argc))
                    for tag, ns, cls, meth, argc in slot_defs] + EXTRA_METHODS
    rows = []
    for tag, ns, cls, meth, argc in method_items:
        hit = None
        alt = []
        for ti in m.find_type(ns, cls):
            for mm in m.methods(ti):
                if mm["name"] == meth:
                    alt.append(mm["argc"])
                    if mm["argc"] == argc and hit is None:
                        hit = (ti, mm)
        if hit:
            ti, mm = hit
            rows.append((tag, cls, meth, argc, "OK", mm["token"],
                         mm["flags"], mm["slot"], ",".join(m.params(mm))))
        else:
            rows.append((tag, cls, meth, argc, "MISSING", 0, 0, 0,
                         "alt_argc=%s" % alt))

    frows = []
    for tag, ns, cls, fld in REQUIRED_FIELDS:
        found = any(fld in m.fields(ti) for ti in m.find_type(ns, cls))
        frows.append((tag, cls, fld, "OK" if found else "MISSING"))

    print("|tag|class|method|argc|state|token|flags|slot|params|")
    print("|---|---|---|---|---|---|---|---|---|")
    for r in rows:
        print("|%s|%s|%s|%d|%s|%s|%s|%s|%s|"
              % (r[0], r[1], r[2], r[3], r[4],
                 ("0x%08X" % r[5]) if r[4] == "OK" else "",
                 ("0x%04X" % r[6]) if r[4] == "OK" else "",
                 r[7] if r[4] == "OK" else "", r[8]))
    print("|tag|class|field|state|")
    print("|---|---|---|---|")
    for r in frows:
        print("|%s|%s|%s|%s|" % r)

    mok = sum(1 for r in rows if r[4] == "OK")
    fok = sum(1 for r in frows if r[3] == "OK")
    mbad = [r[0] for r in rows if r[4] != "OK"]
    fbad = [r[0] for r in frows if r[3] != "OK"]
    print("TOTAL_METHODS %d OK %d MISSING %d | TOTAL_FIELDS %d OK %d MISSING %d"
          % (len(rows), mok, len(mbad), len(frows), fok, len(fbad)))
    if mbad or fbad:
        print("MISSING_ITEMS: %s" % ",".join(mbad + fbad))
    return 1 if (mbad or fbad) else 0


if __name__ == "__main__":
    sys.exit(main())
