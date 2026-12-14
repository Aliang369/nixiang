#!/usr/bin/env python3
"""蛋壳战机 国服 1.6.0 (vc71, taptap) 锚点归档。

从 02_apks/蛋壳战机/蛋壳战机_1.6.0_official_vc71_from_emulator.apk 与
06_dumped/蛋壳战机/il2cpp_dump_1.6.0/dump.cs 现场解析方法 RVA / 字段偏移 / 序言，
生成 10_docs/蛋壳战机/抓点_锚点_1.6.0_CN_20261214.json。

不手抄 RVA：全部按「命名空间 + 类 + 方法名 + 参数个数」从 dump.cs 取，命中必须唯一。

用法：python 04_scripts/蛋壳战机/dkzj_anchor_1.6.0.py
"""
import hashlib
import json
import re
import struct
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAME = "蛋壳战机"
APK = ROOT / "02_apks" / GAME / "蛋壳战机_1.6.0_official_vc71_from_emulator.apk"
STATIC = ROOT / "06_dumped" / GAME / "static_inspect_1.6.0" / "key_files"
SO = STATIC / "libil2cpp.so"
DUMP = ROOT / "06_dumped" / GAME / "il2cpp_dump_1.6.0" / "dump.cs"
OUT = ROOT / "10_docs" / GAME / "抓点_锚点_1.6.0_CN_20261214.json"
DELTA = 0x4000

# (用途键, 命名空间, 类, 方法, argc, 说明)
TARGETS = [
    ("change_hp", "HotFix.BattleLogic", "EntityCharacter", "ChangeHp", 2,
     "攻击倍率兜底 / 上帝模式扣血入口（1.6.0 增加 HurtAttackerType）"),
    ("finalize_attack", "HotFix.BattleLogic", "HurtBase", "FinalizeAttackResult", 1,
     "攻击倍率主挂点：FP 16.16 攻击结算 ×N"),
    ("hero_set_hp", "HotFix.BattleLogic", "EntityHero", "set_CurrentHp", 1,
     "上帝模式补刀：拒绝向下写 CurrentHp"),
    ("ads_framework", "Framework", "GameAdsManager", "CheckAndPlayVideo", 4,
     "免广告框架层：不播广告，反射调 onShow/onClose(true)"),
    ("ads_legacy", "HotFix", "ADModuleMgr", "CheckAndPlayVideo", 2,
     "免广告旧层兜底：直接回调 onClose(true)"),
    ("post_skill", "HotFix.BattleLogic", "BattleWorldContext", "PostProcessLearnedSkill", 5,
     "偷盗技能：三选一后补授其余候选"),
    ("show_random", "HotFix.BattleLogic", "RandomSkillResult", "set_ShowSkills", 1,
     "偷盗技能候选快照：普通三选一"),
    ("show_angle", "HotFix", "AngleViewData", "set_ShowSkills", 1,
     "偷盗技能候选快照：角度选择"),
    ("show_contract", "HotFix", "ContractDevilData", "set_ShowSkills", 1,
     "偷盗技能候选快照：契约恶魔"),
    ("show_punch", "HotFix", "PunchboardViewData", "set_ShowSkills", 1,
     "偷盗技能候选快照：弹珠板"),
    ("block_report", "HotFix", "BattleRecordManager", "IsNeedUploadSaveData", 0,
     "拦截上报常开：返回 false"),
]

AUX = [
    ("add_skill", "HotFix.BattleLogic", "BattleWorldContext", "AddSkillToCharacter", 3,
     "偷盗技能回灌入口"),
    ("get_skill_main", "LocalModels", "LocalModelManager", "GetSkill_Main", 1,
     "读 Skill_Main 升级链"),
    ("game_table", "HotFix", "Game", "get_Table", 0,
     "取 LocalModelManager 表入口"),
]

FIELDS = {
    "EntityCharacter": ["_currentHp"],
    "HurtBase": ["Entity"],
    "HeroComponentRandomSkill": ["_allSkills", "_randomSkillResult"],
    "RandomSkillResult": ["<ShowSkills>k__BackingField", "AllSkills",
                          "<OwnSkills>k__BackingField", "<SkillType>k__BackingField",
                          "<LastSkillSelectCount>k__BackingField", "NeedSelectCount"],
    "Skill_Main": ["<IsUpgrade>k__BackingField", "<UpgradeSkillId>k__BackingField",
                   "<SkillStar>k__BackingField", "<MaxStar>k__BackingField",
                   "<CoverSkill>k__BackingField", "<NextSkill>k__BackingField",
                   "<IsUpgrade_B>k__BackingField", "<UpgradeSkillId_B>k__BackingField",
                   "<UnlockUpgradeId>k__BackingField", "<RepeatSkills>k__BackingField"],
}

RVA_RE = re.compile(r"// RVA: (0x[0-9A-Fa-f]+) Offset: (0x[0-9A-Fa-f]+) VA: (0x[0-9A-Fa-f]+)")
NS_RE = re.compile(r"^// Namespace:\s*(.*)$")
CLS_RE = re.compile(
    r"^\s*(?:public|internal|private|protected)?\s*"
    r"(?:sealed\s+|abstract\s+|static\s+|partial\s+)*"
    r"(?:class|struct|interface)\s+([\w\.<>`]+)")


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def md5_file(p: Path) -> str:
    h = hashlib.md5()
    with p.open("rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def word_at(so: Path, off: int) -> int:
    with so.open("rb") as f:
        f.seek(off)
        return struct.unpack("<I", f.read(4))[0]


def argc_of(decl: str) -> int:
    l = decl.find("(")
    r = decl.rfind(")")
    if l < 0 or r < l:
        return -1
    inner = decl[l + 1:r].strip()
    if not inner:
        return 0
    depth = 0
    n = 1
    for ch in inner:
        if ch in "<[(":
            depth += 1
        elif ch in ">])":
            depth -= 1
        elif ch == "," and depth == 0:
            n += 1
    return n


def parse_dump(path: Path):
    methods = {}
    fields = {}
    cur_cls = None
    cur_ns = ""
    pending_ns = ""
    pending_rva = None
    in_target_fields = False
    field_names = set()
    with path.open(encoding="utf-8", errors="replace") as f:
        for line in f:
            m = NS_RE.match(line.rstrip("\n"))
            if m:
                pending_ns = m.group(1).strip()
                continue
            c = CLS_RE.match(line)
            if c and not line.lstrip().startswith("//"):
                cur_cls = c.group(1)
                cur_ns = pending_ns
                pending_rva = None
                field_names = set(FIELDS.get(cur_cls, []))
                in_target_fields = bool(field_names)
                if in_target_fields:
                    fields.setdefault(cur_cls, {})
                continue
            if cur_cls and line.startswith("}"):
                in_target_fields = False
                cur_cls = None
                continue
            m = RVA_RE.search(line)
            if m:
                pending_rva = (int(m.group(1), 16), int(m.group(2), 16))
                continue
            if in_target_fields and "// 0x" in line and ";" in line:
                fm = re.search(r"([\w<>`]+);\s*//\s*(0x[0-9A-Fa-f]+)", line)
                if fm and fm.group(1) in field_names:
                    fields[cur_cls][fm.group(1)] = fm.group(2)
                continue
            if pending_rva and line.strip() and not line.lstrip().startswith("//") and "(" in line:
                mm = re.search(r"\b([\w<>]+)\s*\(", line)
                if mm:
                    key = (cur_ns, cur_cls, mm.group(1), argc_of(line))
                    methods.setdefault(key, []).append({
                        "rva": pending_rva[0],
                        "offset": pending_rva[1],
                        "decl": line.strip(),
                    })
                pending_rva = None
    return methods, fields


def text_segment(so: Path):
    with so.open("rb") as f:
        f.seek(0x20)
        phoff = struct.unpack("<Q", f.read(8))[0]
        f.seek(0x36)
        phentsize, phnum = struct.unpack("<HH", f.read(4))
        segs = []
        for _ in range(phnum):
            f.seek(phoff)
            p_type, p_flags = struct.unpack("<II", f.read(8))
            p_offset, p_vaddr = struct.unpack("<QQ", f.read(16))
            _p_paddr, p_filesz = struct.unpack("<QQ", f.read(16))
            if p_type == 1:
                segs.append({"file_offset": hex(p_offset), "va": hex(p_vaddr),
                             "size": hex(p_filesz), "flags": hex(p_flags)})
            phoff += phentsize
    return segs


def main():
    for p in (APK, SO, DUMP):
        if not p.is_file():
            raise SystemExit(f"缺少输入：{p}")

    methods, fields = parse_dump(DUMP)

    def lookup(ns, cls, method, argc, purpose):
        key = (ns, cls, method, argc)
        hits = methods.get(key, [])
        if len(hits) != 1:
            raise SystemExit(f"{purpose}: {ns}.{cls}.{method}/{argc} 命中 {len(hits)} 次（必须唯一）")
        h = hits[0]
        if h["rva"] - h["offset"] != DELTA:
            raise SystemExit(f"{purpose}: RVA/Offset 差不等于 {DELTA:#x}（{h['rva']:#x}/{h['offset']:#x}）")
        fo = h["rva"] - DELTA
        return h, fo, word_at(SO, fo)

    hooks = []
    for key, ns, cls, method, argc, purpose in TARGETS:
        h, fo, w = lookup(ns, cls, method, argc, purpose)
        hooks.append({
            "key": key,
            "method": f"{ns}.{cls}.{method}",
            "argc": argc,
            "rva": hex(h["rva"]),
            "file_offset": hex(fo),
            "prologue_word": f"0x{w:08X}",
            "purpose": purpose,
            "source": "1.6.0(vc71) dump.cs 现场解析",
        })

    aux = []
    for key, ns, cls, method, argc, purpose in AUX:
        h, fo, w = lookup(ns, cls, method, argc, purpose)
        aux.append({
            "key": key,
            "method": f"{ns}.{cls}.{method}",
            "argc": argc,
            "rva": hex(h["rva"]),
            "file_offset": hex(fo),
            "prologue_word": f"0x{w:08X}",
            "purpose": purpose,
        })

    with zipfile.ZipFile(APK) as z:
        names = z.namelist()
        core = {}
        for n in ["lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so",
                  "lib/arm64-v8a/libmain.so",
                  "assets/bin/Data/Managed/Metadata/global-metadata.dat",
                  "classes.dex", "classes2.dex", "classes3.dex", "classes4.dex",
                  "resources.arsc"]:
            core[n] = hashlib.sha256(z.read(n)).hexdigest()
        dex_entries = sorted(n for n in names if n.startswith("classes") and n.endswith(".dex"))

    doc = {
        "game": GAME,
        "actual_app_label": "蛋壳战机",
        "package": "com.survivor.acecn",
        "channel": "taptap",
        "version_name": "1.6.0",
        "version_code": 71,
        "engine": "Unity IL2CPP",
        "date": "2026-12-14",
        "device": "emulator-5554 (雷电 LDPlayer，x86_64 + libhoudini arm64 转译)",
        "note": "国服 1.6.0/vc71 底包（自模拟器 /data/app 只读拉取）锚点全量重定位；"
                "旧版本 file offset 全部作废。1.6.0 的 EntityCharacter.ChangeHp 增加 "
                "HurtAttackerType 参数，EntityHero 不再 override ChangeHp。",
        "apk": {
            "path": "02_apks/蛋壳战机/蛋壳战机_1.6.0_official_vc71_from_emulator.apk",
            "size": APK.stat().st_size,
            "md5": md5_file(APK),
            "sha256": sha256_file(APK),
            "signer": "O=gorilla",
            "signature_sha1_prefix": "89279fb3",
            "app_component_factory": "androidx.core.app.CoreComponentFactory",
            "dex_entries": dex_entries,
            "free_dex_slot": "classes5.dex",
        },
        "elf": {
            "file": "lib/arm64-v8a/libil2cpp.so",
            "sha256": core["lib/arm64-v8a/libil2cpp.so"],
            "rva_to_file_offset_delta": hex(DELTA),
            "program_headers": text_segment(SO),
        },
        "metadata": {
            "sha256": core["assets/bin/Data/Managed/Metadata/global-metadata.dat"],
            "version": 31,
        },
        "core_entry_sha256": core,
        "hooks": hooks,
        "resolved_by_name": aux,
        "field_offsets_verified_1_6_0_cn": {
            cls: fields.get(cls, {}) for cls in FIELDS
        },
        "menu": {
            "template": "10_docs/蛋壳战机/dkzj_menu_template.json",
            "features": [
                {"button": "Slider_攻击倍率", "feature": 1, "name": "攻击倍率",
                 "type": "range", "range": "1-100"},
                {"button": "Toggle_上帝模式", "feature": 2, "name": "上帝模式", "type": "toggle"},
                {"button": "Toggle_偷盗技能", "feature": 3, "name": "偷盗技能", "type": "toggle"},
                {"button": "Toggle_免广告", "feature": 4, "name": "免广告", "type": "toggle"},
            ],
        },
        "dump": {
            "dir": "06_dumped/蛋壳战机/il2cpp_dump_1.6.0",
            "dump_cs": "06_dumped/蛋壳战机/il2cpp_dump_1.6.0/dump.cs",
            "dump_cs_bytes": DUMP.stat().st_size,
            "metadata_version": 31,
        },
        "build": {"mk": "Android_dkzj160.mk", "define": "-DDKZJ_TARGET_1_6_0",
                  "game_id": "dkzj"},
        "status": "锚点由 dump.cs 现场解析并回读序言；构建/组装/签名/装机见 星空落地_1.6.0_CN_20261214.md",
    }
    OUT.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"written {OUT}")
    for h in hooks:
        print(f"  {h['key']:16s} {h['file_offset']:>10s} {h['prologue_word']}  {h['method']}")
    for a in aux:
        print(f"  aux {a['key']:12s} {a['file_offset']:>10s} {a['prologue_word']}  {a['method']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
