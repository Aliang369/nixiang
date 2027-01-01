#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""霓虹深渊2 新菜单私有挂点静态复核（vc1042/vc1128）。

输入：global-metadata.dat（本游戏 vc1042 起磁盘文件直接按 IL2CPP v31 可读）。
判据：mod-menu/mod-menu-games/nhsy2/native/Nhsy2Mod.cpp 的 kSlots/kLoginSlots/kLoginOptionalSlots
      全量槽位在 metadata 中按「命名空间+类名 + 方法名 + parameterCount」命中。
已知 fail-soft 例外：仅 Std_PatchEnergy（StandardEditionPatchAccess.get_CanProvisionEnergy）
      允许缺失（代码懒装降级，不影响其余槽位）；其余任何 MISSING 均 exit 1。

用法：python3 04_scripts/霓虹深渊2/nhsy2_verify_anchors.py <metadata.bin>
输出：逐槽表 + TOTAL/OK/MISSING/OPTIONAL_MISSING；非可选 MISSING 非 0 时 exit 1。
"""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CPP = ROOT / "mod-menu/mod-menu-games/nhsy2/native/Nhsy2Mod.cpp"
OPTIONAL_TAGS = {"Std_PatchEnergy"}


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
    rows = []
    for sec in ("static const HookSlot kSlots[] = {",
                "static const HookSlot kLoginSlots[] = {",
                "static const HookSlot kLoginOptionalSlots[] = {"):
        for tag, ns, cls, meth, argc in slots(cpp, sec):
            argc = int(argc)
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

    print("|tag|class|method|argc|state|token|flags|slot|params|")
    print("|---|---|---|---|---|---|---|---|---|")
    for r in rows:
        print("|%s|%s|%s|%d|%s|%s|%s|%s|%s|"
              % (r[0], r[1], r[2], r[3], r[4],
                 ("0x%08X" % r[5]) if r[4] == "OK" else "",
                 ("0x%04X" % r[6]) if r[4] == "OK" else "",
                 r[7] if r[4] == "OK" else "", r[8]))
    ok = sum(1 for r in rows if r[4] == "OK")
    missing_tags = [r[0] for r in rows if r[4] != "OK"]
    bad = [t for t in missing_tags if t not in OPTIONAL_TAGS]
    optional = [t for t in missing_tags if t in OPTIONAL_TAGS]
    print("TOTAL %d OK %d MISSING %d OPTIONAL_MISSING %s"
          % (len(rows), ok, len(missing_tags), ",".join(optional) or "-"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
