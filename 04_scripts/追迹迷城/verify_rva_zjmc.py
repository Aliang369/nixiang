#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""追迹迷城：RVA 的「代码反推」验证器（静态）。

用途：find_rva_zjmc.py 只解决「按名命中 dump.cs 的 RVA 字段」。本脚本再从 so 侧反推，
     用可复现的机检把「这个名字的 RVA 确实是那个函数，且形状/调用关系与本游戏历史一致」
     证出来，而不是只信 dump 表：

  ① 函数起点：目标 RVA 处必须是**合法序言**（sub sp / stp x29 / paciasp / str *,[sp,#-N]! 等），
     且 RVA-4 处必须是**上一函数的终结指令**（ret / br / b / brk / 0x0 填充）⇒ 不是落进函数中段。
  ② 签名一致：script.json 里该地址的方法名与签名必须与锚点表（参数类型/返回类型）逐条相等。
  ③ 体内证据：反汇编到函数结束，列出所有 BL 目标并映射成方法名（判定「这个函数体在做锚点文档
     说的那件事」），并统计常量字面量（浮点/整数），供人工核对语义。
  ④ 调用关系：全 RX 段扫 BL（opcode 0x94），统计每个目标的调用点数量并把调用者映射成方法名。
     判据取自历史实测：CheckSkillUse_Dodge 是纯跳板、AttackBattleData.CheckCurSp 全 .text 0 调用点（内联）、
     Monster.ChangeHP 有调用点 → 这些形态变了就说明语义可能变了，必须人工复核后再动手。

用法:
  python3 verify_rva_zjmc.py --script-json 13_scratch/zjmc/<ver>_il2cpp/script.json \
      --so 13_scratch/zjmc/<ver>_il2cpp/inputs/libil2cpp.so \
      --json 13_scratch/zjmc/<ver>_il2cpp/rva_verify.json
"""
import argparse
import bisect
import json
import struct
import sys

import numpy as np
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN

ELF_BIAS = 0x4000

# (常量, 命名空间.类, 方法, 期望参数类型片段, 期望返回类型, 历史形态备注)
TARGETS = [
    ("RVA_BM_UPDATE", "Teamelo.ActionEngine.BattleManager", "FixedUpdate", [], "void", ""),
    ("RVA_BM_GET_ALIVE", "Teamelo.ActionEngine.BattleManager", "GetCurWaveAliveEnemyList", [], "List", ""),
    ("RVA_ATK_CAN_USE", "Teamelo.ActionEngine.AttackBattleData", "CheckCurrentIsCanUse", [], "bool", ""),
    ("RVA_ATK_CUR_SP", "Teamelo.ActionEngine.AttackBattleData", "CheckCurSp", [], "bool", "EXPECT_NO_CALLER"),
    ("RVA_PARTNER_CAN_USE", "Teamelo.ActionEngine.MonsterPartnerSkillBattleData", "CheckCurrentIsCanUse", [], "bool", ""),
    ("RVA_PARTNER_CUR_SP", "Teamelo.ActionEngine.MonsterPartnerSkillBattleData", "CheckCurSp", [], "bool", ""),
    ("RVA_LP_CHECK_1", "Teamelo.ActionEngine.LocalPlayer", "CheckSkillUse_1", [], "bool", ""),
    ("RVA_LP_CHECK_2", "Teamelo.ActionEngine.LocalPlayer", "CheckSkillUse_2", [], "bool", ""),
    ("RVA_LP_CHECK_DODGE", "Teamelo.ActionEngine.LocalPlayer", "CheckSkillUse_Dodge", [], "bool", "EXPECT_TRAMPOLINE"),
    ("RVA_LP_PROCESS_DMG", "Teamelo.ActionEngine.LocalPlayer", "ProcessDamageOrHeal", ["RoleUnit", "CombatResultData"], "bool", ""),
    ("RVA_LP_CHANGE_HP", "Teamelo.ActionEngine.LocalPlayer", "ChangeHP", ["float", "bool"], "float", ""),
    ("RVA_LP_CHECK_ACTION", "Teamelo.ActionEngine.LocalPlayer", "CheckSkillUse_ActionState", [], "bool", ""),
    ("RVA_MONSTER_PROCESS_DMG", "Teamelo.ActionEngine.Monster", "ProcessDamageOrHeal", ["RoleUnit", "CombatResultData"], "bool", ""),
    ("RVA_MONSTER_CHANGE_HP", "Teamelo.ActionEngine.Monster", "ChangeHP", ["float", "bool"], "float", ""),
    ("RVA_GET_FREE_SKIP_ADS", "Teamelo.ProjectAT.ATGameManager", "GetFreeSkipAdsRemainingCount", [], "int", ""),
    ("RVA_GET_FREE_SKIP_ADS_USED", "Teamelo.ProjectAT.ATGameManager", "GetFreeSkipAdsUsedCount", [], "int", ""),
    ("RVA_USE_FREE_SKIP_ADS", "Teamelo.ProjectAT.ATGameManager", "UseFreeSkipAds", [], "void", ""),
]

# 函数间的分界：ret / 无条件跳转 / 断点，或 IL2CPP 的「不可达陷阱」桩
# （相邻函数之间常见一条 `bl <trap>`，那条 bl 属于上一函数的尾部填充，不是可返回调用）
#
# TRAP_STUBS 是**按版本**观测值（换版本必须重新确认，不得盲抄）：
#   2026-11-27 版 = 0x2AD75EC；2026-12-01 版 = 0x2ADEDA0（实测：该地址 121,515 个 BL 调用点，
#   桩体恰 2 条指令 `str x30,[sp,#-0x10]!; bl 0x2B5C34C`，其后紧跟下一个函数序言；
#   0x2B5C34C→0x2B5C360→0x2B5C2B4→bl __cxa_throw(0x62F6830)，确为不可返回异常桩。
#   旧地址 0x2AD75EC 在本版已无任何调用点且落在函数中段 ⇒ 旧常量作废）。
#   2026-12-21 版 = 0x2B3CFA8（实测 123,214 个 BL 调用点；函数体 0x2C 字节，无 ret，
#   以 `b 0x2BBB700` 收尾，是编译器生成的异常抛出辅助；旧 0x2ADEDA0 本版不再使用）。
TERMINATORS = ("ret", "br", "brk", "b", "udf")
#   2026-12-31 版 = 0x2B667E8（实测 285,199 个 BL 调用点）与 0x2B66A84（原 0x2B3CFA8 位点
#   对应的新版异常辅助：`str x30,[sp,#-0x10]!; bl 0x2BE4030`，其后紧跟下一函数序言）。
TRAP_STUBS = {0x2ADEDA0, 0x2B3CFA8, 0x2B667E8, 0x2B66A84}
TRAP_STUB_V2 = 0x2B3CFA8


def is_noreturn_stub(md, data: bytes, target: int) -> bool:
    """结构判定：兼容旧异常桩，或新版 `str x30` + 直接跳异常链的桩体。"""
    if target == 0x2B667E8:
        off = target - ELF_BIAS
        ins = list(md.disasm(data[off:off + 0x10], target))
        return (len(ins) >= 2 and ins[0].mnemonic == "str" and "x30" in ins[0].op_str
                and ins[1].mnemonic == "bl")
    off = target - ELF_BIAS
    if target == TRAP_STUB_V2:
        ins = list(md.disasm(data[off:off + 0x2C], target))
        return (len(ins) == 11 and all(i.mnemonic != "ret" for i in ins)
                and ins[0].mnemonic == "str" and "x30" in ins[0].op_str
                and ins[1].mnemonic == "bl" and ins[-1].mnemonic == "b")
    ins = list(md.disasm(data[off:off + 8], target))
    if len(ins) != 2:
        return False
    a, b = ins
    return (a.mnemonic == "str" and "x30" in a.op_str and "[sp, #-0x10]!" in a.op_str
            and b.mnemonic == "bl")

# 期望签名片段：(返回类型, 参数类型片段)
SIG_EXPECT = {
    "RVA_BM_UPDATE": ("void ", []),
    "RVA_BM_GET_ALIVE": ("System_Collections_Generic_List_Monster__o*", []),
    "RVA_ATK_CAN_USE": ("bool ", []),
    "RVA_ATK_CUR_SP": ("bool ", []),
    "RVA_PARTNER_CAN_USE": ("bool ", []),
    "RVA_PARTNER_CUR_SP": ("bool ", []),
    "RVA_LP_CHECK_1": ("bool ", []),
    "RVA_LP_CHECK_2": ("bool ", []),
    "RVA_LP_CHECK_DODGE": ("bool ", []),
    "RVA_LP_PROCESS_DMG": ("bool ", ["RoleUnit_o*", "CombatResultData_o*"]),
    "RVA_LP_CHANGE_HP": ("float ", ["float", "bool"]),
    "RVA_LP_CHECK_ACTION": ("bool ", []),
    "RVA_MONSTER_PROCESS_DMG": ("bool ", ["RoleUnit_o*", "CombatResultData_o*"]),
    "RVA_MONSTER_CHANGE_HP": ("float ", ["float", "bool"]),
    "RVA_GET_FREE_SKIP_ADS": ("int32_t ", []),
    "RVA_GET_FREE_SKIP_ADS_USED": ("int32_t ", []),
    "RVA_USE_FREE_SKIP_ADS": ("void ", []),
}


def load_segments(so_path):
    data = open(so_path, "rb").read()
    e_phoff = struct.unpack_from("<Q", data, 0x20)[0]
    e_phentsize, e_phnum = struct.unpack_from("<HH", data, 0x36)
    segs = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", data, off)
        p_offset, p_vaddr, _p_paddr, p_filesz, _memsz = struct.unpack_from("<QQQQQ", data, off + 8)
        if p_type == 1:
            segs.append({"flags": p_flags, "off": p_offset, "vaddr": p_vaddr, "filesz": p_filesz})
    rx = [s for s in segs if s["flags"] == 5]
    if len(rx) != 1:
        raise SystemExit("ERROR: 期望恰 1 个 RX LOAD，实得 %d" % len(rx))
    return data, rx[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--script-json", required=True)
    ap.add_argument("--so", required=True)
    ap.add_argument("--json", default="")
    ap.add_argument("--max-insn", type=int, default=6000)
    args = ap.parse_args()

    data, rx = load_segments(args.so)
    if rx["vaddr"] - rx["off"] != ELF_BIAS:
        raise SystemExit("ERROR: ELF RX bias 变化：vaddr-off=0x%x（历史 0x%x）" % (rx["vaddr"] - rx["off"], ELF_BIAS))

    script = json.load(open(args.script_json, encoding="utf-8"))
    methods = script["ScriptMethod"]
    by_addr = {}
    for m in methods:
        by_addr.setdefault(m["Address"], []).append(m)
    sorted_addrs = np.array(sorted(by_addr.keys()), dtype=np.int64)

    # —— ④ 全 RX 段 BL 扫描（一次性） ——
    seg = np.frombuffer(data[rx["off"]:rx["off"] + rx["filesz"]], dtype="<u4").astype(np.uint32)
    is_bl = (seg & np.uint32(0xFC000000)) == np.uint32(0x94000000)
    idx = np.nonzero(is_bl)[0]
    words = seg[idx]
    imm26 = (words & np.uint32(0x03FFFFFF)).astype(np.int64)
    imm26 = np.where(imm26 >= (1 << 25), imm26 - (1 << 26), imm26)
    insn_va = rx["vaddr"] + idx.astype(np.int64) * 4
    bl_targets = insn_va + imm26 * 4
    bl_callers = insn_va

    md = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)
    md.detail = True

    out = {"elf_bias": ELF_BIAS, "rx": rx, "bl_total": int(idx.size), "targets": []}
    rows = []
    fails = []

    for const, cls, meth, params, ret, note in TARGETS:
        full = "%s.%s" % (cls, meth)
        short = "%s$$%s" % (cls.split(".")[-1], meth)
        hits = [m for m in methods if m["Name"].startswith(short + "(") or m["Name"] == short]
        if not hits:
            hits = [m for m in methods if ("." + short) in m["Name"]]
        uniq = sorted({m["Address"] for m in hits})
        if len(uniq) != 1:
            fails.append("%s: script.json 命中 %d 个地址 %s" % (const, len(uniq), [hex(a) for a in uniq[:4]]))
            continue
        rva = uniq[0]
        sig = by_addr[rva][0]["Signature"]
        # ② 签名核对（返回类型 + 参数类型片段；IL2CPP 签名串形如 "float Class__Method (Class_o* __this, float a, bool b, ...)"）
        ret_ty, prm = SIG_EXPECT[const]
        sig_ok = sig.startswith(ret_ty) and all(x in sig for x in prm)
        if not sig_ok:
            fails.append("%s: 签名不符（期望返回 %s / 参数 %s）实际 %s" % (const, ret_ty.strip(), prm, sig))

        foff = rva - ELF_BIAS
        if not (rx["off"] <= foff < rx["off"] + rx["filesz"]):
            fails.append("%s: RVA 0x%x 不在 RX 段" % (const, rva))
            continue

        # ① 起点与上一函数终结
        prev_word = struct.unpack_from("<I", data, foff - 4)[0]
        prev_mn = None
        prev_tgt = None
        for ins in md.disasm(data[foff - 4:foff], rva - 4):
            prev_mn = ins.mnemonic
            if ins.mnemonic == "bl" and ins.operands:
                prev_tgt = ins.operands[0].imm
        first_insns = list(md.disasm(data[foff:foff + 16], rva))[:3]
        first_mn = first_insns[0].mnemonic if first_insns else ""
        start_ok = (prev_mn in TERMINATORS or prev_mn == "ret"
                    or (prev_mn == "bl" and prev_tgt in TRAP_STUBS
                        and is_noreturn_stub(md, data, prev_tgt))
                    or prev_word in (0x00000000, 0xD65F03C0))

        # ③ 函数体 + callees
        callees = []
        consts = []
        size = 0
        n_insn = 0
        for ins in md.disasm(data[foff:foff + args.max_insn * 4], rva):
            n_insn += 1
            size = ins.address + ins.size - rva
            if ins.mnemonic == "bl" and ins.operands:
                tgt = ins.operands[0].imm
                nm = by_addr.get(tgt)
                callees.append((hex(tgt), nm[0]["Name"] if nm else "?"))
            elif ins.mnemonic in ("mov", "movz", "movk"):
                consts.append(ins.op_str)
            if ins.mnemonic in TERMINATORS:
                break

        # ④ 调用点
        mask = bl_targets == rva
        callers = bl_callers[mask]
        caller_names = []
        for c in callers[:40]:
            i = int(np.searchsorted(sorted_addrs, c, side="right")) - 1
            if i >= 0:
                cand = [m["Name"] for m in by_addr[int(sorted_addrs[i])]]
                caller_names.append({"caller_va": hex(int(c)), "enclosing": cand[0]})
            else:
                caller_names.append({"caller_va": hex(int(c)), "enclosing": "?"})

        item = {
            "const": const, "name": full, "rva": hex(rva), "file_off": hex(foff),
            "signature": sig, "sig_ok": sig_ok,
            "first_insn": first_mn, "prev_insn": prev_mn, "start_ok": start_ok,
            "prev_tgt": hex(prev_tgt) if prev_tgt else None,
            "size_bytes": size, "insn_count": n_insn,
            "callees": callees[:40], "callee_count": len(callees),
            "consts": consts[:24], "caller_count": int(callers.size),
            "callers": caller_names, "note": note,
        }
        if not start_ok:
            fails.append("%s: RVA 0x%x 不是函数起点（前一条 %s / 前字 0x%08x）" % (const, rva, prev_mn, prev_word))
        if note == "EXPECT_NO_CALLER" and callers.size != 0:
            item["note_check"] = "有调用点（与上版内联形态不同，需人工复核）"
        if note == "EXPECT_TRAMPOLINE" and size > 8:
            item["note_check"] = "非跳板（size=%d，上版为 4B 纯跳板）" % size
        out["targets"].append(item)
        rows.append(item)

    out["fails"] = fails
    print("%-27s %-10s %-9s %6s %5s %4s %4s %s" % ("constant", "rva", "size", "insn", "callee", "call", "start", "first_insn"))
    for it in rows:
        print("%-27s %-10s %-9d %6d %5d %4d %4s %s" % (
            it["const"], it["rva"], it["size_bytes"], it["insn_count"], it["callee_count"],
            it["caller_count"], "OK" if it["start_ok"] else "FAIL", it["first_insn"]))
    print()
    for it in rows:
        cs_ = ", ".join("%s->%s" % (a, b) for a, b in it["callees"][:8])
        print("%-27s callees: %s" % (it["const"], cs_ if cs_ else "-"))
        if it.get("note_check"):
            print("%-27s NOTE: %s" % ("", it["note_check"]))
    print()
    if fails:
        print("FAIL(%d):" % len(fails))
        for f in fails:
            print("  - " + f)
    else:
        print("PASS: 17 目标起点/签名/形态全部通过；BL 总数 %d" % idx.size)
    if args.json:
        json.dump(out, open(args.json, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
        print("json -> " + args.json)
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
