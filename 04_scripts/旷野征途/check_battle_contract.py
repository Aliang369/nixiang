#!/usr/bin/env python3
"""战斗合同检查：① 源码常量/字段名/地址口径；② 纯计算边界 fixture。

3.2（2026-11-24）新增段：ApplyHp 的 argBase 五槽 +0/+8/+16/+24/+32、argc 双口径（4=不含 this
的 metadata 口径 / 5=含 this 的槽位口径）、3.2 IL 锚点（rva 0xFF20C / body 1594B / get_isGod
IL_021C / 首次 set_curHp IL_0249）。2.4 的旧值（body 1265B / IL_0173 / IL_0197）作为历史分支
必须继续留在注释里 —— 两个版本门限不同，删掉就丢了对照。

3.3（2026-11-25）新增段：挂点常量 show 0x1CFF134 / interp 0x19F8A30 / size 66,297,952、探针表 {33, kOff33Show}
与三点取二分支、两处版本门放行 33、ApplyHp 3.3 锚点（rva 0x104200 / body 1610B / isGod IL_021E /
首次 set_curHp IL_024B）、argBase 五槽不变；3.2 与 2.4 的旧值整段保留作历史分支。

3.5（2026-11-28）新增段：挂点常量 show 0x1D04B30 / interp 0x19FE258 / timescale 0x37CA8F0 /
size 66,377,504（sha256 26d210e1…4f6c）、探针**表首**插 {35, kOff35Show}、两处版本门放行 35、
ApplyHp 3.5 锚点（rva 0x10B848 / body 1610B / fat 12 / maxstack 5 / locals 8 / 首个 set_curHp IL_024B /
第三处 IL_042C / OnDie.Invoke IL_0542 / blt IL_0282）、IL_04BE 的 neg 只属训练假人（不在 curHp 路径）、
访问器 RVA 四行、反篡改第三方法名 **VerifyPackageContents**（file 0x2B7C680）。

注意 3.5 与 3.3 的 show/interp 首字**完全相同**：首字判据已无区分力，只有「地址表 + size」能定版本
⇒ 本脚本同时断言 3.3 分支仍在（删掉 3.3 就丢了 size 66,297,952 那一侧的证据）。
「审计/特权未调用」一项按**调用形态**判（不出现 "get_isGod" 字符串字面量、不出现 get_isGod( 调用），
注释里记录访问器名字（合同需要）不算调用。

3.6（2026-11-28）新增段：ET.AndroidPackageIntegrity 反篡改两挂点 —— VerifyPackageContents
（file 0x2B7DD40 / RVA 0x2B81D40 / 序言 0xD10203FF）与 VerifyCurrentSigner（file 0x2B7D518 /
RVA 0x2B81518 / 序言 0xD10183FF），两者都恒返回 true；另锁 ver==36 版本门、独立槽表
kIntegritySlots、幂等标记、TryInit 里装在 SyncHooks 之前、size 66,383,744、探针表 36 在 33 前。

5.0（2026-12-13）与 5.2（2026-12-16）沿用同一套合同结构：挂点常量/三点取二探针/三处版本门/
完整性双挂点成对取/ApplyHp argv 槽与 by-name 口径。5.2 的 HotUpdate 明文 sha256、ApplyHp
RVA 0x13F230/body 2026 B/fat 12/maxstack 6/locals 7/argc 4、IL 锚点与访问器 RVA、RotateKey
RVAs 以及经济字段名，固化在下方 HOTUPDATE_52 表；它们只用于防回归，C++ 仍按名解析、
不把 HotUpdate RVA 写进源码。完整取证命令与判据见 13_scratch/kyzt_52_probe/EVIDENCE_5.2.md
（临时证据文件；本脚本运行时不读取它，不依赖任何临时路径）。

注意边界：①是静态文本约束（防"改一处忘一处"），②是规则级 fixture；
两者都**不能**替代运行时验证（真机未测）。
"""
import math
import pathlib
import sys

CPP = pathlib.Path("mod菜单/starry-mod-menu/app/src/main/jni/Games/旷野征途Mod.cpp")
t = CPP.read_text(encoding="utf-8")
# 3.5（2026-11-28）：早期装钩靠 Entry 的 .onLoad 接线，一并纳入断言（缺文件则判失败）
ENTRY = pathlib.Path("mod菜单/starry-mod-menu/app/src/main/jni/Games/旷野征途Entry.cpp")
e = ENTRY.read_text(encoding="utf-8") if ENTRY.exists() else ""

# 5.2 HotUpdate 合同（2026-12-16 dnfile/IL 静态实测；明文 DLL sha256 见 dll_sha256）。
# 仅供本静态检查脚本防回归；不把 HotUpdate RVA 写进 C++（运行时仍 by-name）。
HOTUPDATE_52 = {
    "dll_sha256": "19c685eeed4a4a4abfe7578cf154e1ae207808e3cb1dd9bbfb07436778729be5",
    "dll_size": 4502912,
    "apply_hp": {
        "rva": 0x13F230, "body": 2026, "fat_hdr": 12, "maxstack": 6, "locals": 7, "argc": 4,
        "get_intDmg": "IL_0274", "hasDamageProtection": "IL_02AA",
        "first_set_curHp": "IL_02CA", "invoke": ("IL_06CB", "IL_06E0"),
        "get_curHp_offsets": ("IL_0288", "IL_02C3", "IL_0303", "IL_0362", "IL_045F", "IL_04CF",
                               "IL_04F3", "IL_04FC", "IL_0535", "IL_054C", "IL_057F", "IL_0691",
                               "IL_06A5", "IL_071A"),
    },
    "accessors": {
        "get_curHp": (0x1429BA, 7), "set_curHp": (0x1429C2, 29),
        "get_isGod": (0x141CAD, 7), "get_maxHp": (0x142856, 15),
    },
    "rotate_key": {"int": (0x591B4, 26), "long": (0x591CF, 37)},
    "economy_fields": ("encodedGold", "goldKey", "encodedPoints", "pointsKey", "hasSharedGold",
                        "encodedCount", "countKey", "baseItemid"),
}


# ---- 5.2 辅助：从 Mod.cpp 解析 5.2 数值常量，与合同表交叉核对（防“只改注释/字面量”） ----
import re as _re
def _cpp52_matches_table():
    def num(name):
        m = _re.search(r'\b' + name + r'\s*=\s*(0x[0-9A-Fa-f]+|\d+)[uUlL]*', t)
        return int(m.group(1), 0) if m else None
    hp = HOTUPDATE_52['apply_hp']
    return (num('kOff52Show') == 0x1E45C74 and num('kOff52HandleNative') == 0x1E459EC
            and num('kOff52Timescale') == 0x3A04504 and num('kOff52Interp') == 0x1B38530
            and num('kSize52Lib') == 68848376
            and num('kOff52IntegrityContents') == 0x2DAC4C4 and num('kOff52IntegritySigner') == 0x2DAD2EC
            and num('kInsn52IntegrityContents') == 0xD10283FF and num('kInsn52IntegritySigner') == 0xD10183FF
            and HOTUPDATE_52['accessors']['get_curHp'][0] > hp['rva'])

def verify_hotupdate(path):
    """可选：用 dnfile + 既有 IL 反汇编器核对真实 HotUpdate.dll 与本表。
    默认不传 --dll 时不读任何文件；传入后逐项核对并打印 PASS/FAIL。"""
    import hashlib, struct, sys as _sys
    import dnfile
    helper_dir = str(pathlib.Path(__file__).resolve().parents[1] / '月圆之夜')
    if helper_dir not in _sys.path:
        _sys.path.insert(0, helper_dir)
    import il_disasm_pe as ild
    dll = pathlib.Path(path)
    raw = dll.read_bytes()
    out = []
    hp = HOTUPDATE_52['apply_hp']
    out.append(('HotUpdate 文件 sha256/大小', hashlib.sha256(raw).hexdigest() == HOTUPDATE_52['dll_sha256'] and len(raw) == HOTUPDATE_52['dll_size']))
    pe = dnfile.dnPE(str(dll)); tbl = pe.net.mdtables
    def methods_of(tname, mname):
        res = []
        for td in tbl.TypeDef.rows:
            if str(td.TypeNamespace) + '.' + str(td.TypeName) == tname:
                for mi in td.MethodList:
                    if str(mi.row.Name) == mname: res.append(mi.row)
        return res
    def header(md):
        off = pe.get_offset_from_rva(md.Rva); b = pe.__data__; h0 = b[off]
        if h0 & 3 == 2: return ('tiny', 1, h0 >> 2, None, 0)
        w = struct.unpack_from('<H', b, off)[0]; hsz = (w >> 12) * 4
        mst = struct.unpack_from('<H', b, off + 2)[0]; cs = struct.unpack_from('<I', b, off + 4)[0]
        lv = struct.unpack_from('<I', b, off + 8)[0]; nl = 0
        if lv:
            sig = bytes(tbl.StandAloneSig.rows[(lv & 0xFFFFFF) - 1].Signature.value)
            x = sig[0]
            if x & 0x80 == 0: nl = x
            elif x & 0xC0 == 0x80: nl = ((x & 0x3F) << 8) | sig[1]
            else: nl = ((x & 0x1F) << 24) | (sig[1] << 16) | (sig[2] << 8) | sig[3]
        return ('fat', hsz, cs, mst, nl)
    ahp = methods_of('Battle.BattleRoleActor', 'ApplyHp')
    ok_hp = False; anchors = []
    if len(ahp) == 1:
        md = ahp[0]; kind, hsz, cs, mst, nl = header(md)
        ok_hp = (kind == 'fat' and md.Rva == hp['rva'] and cs == hp['body'] and hsz == hp['fat_hdr']
                 and mst == hp['maxstack'] and nl == hp['locals'] and len(md.ParamList) == hp['argc'])
        il, _ = ild.read_body(pe, md.Rva)
        for line in ild.disasm(pe, il):
            m = _re.match(r'\s+IL_([0-9a-fA-F]{4}):\s+(\S+)\s+(.*)$', line)
            if not m: continue
            iloff = 'IL_' + m.group(1).upper(); op = m.group(2); rest = m.group(3).strip()
            anchors.append((iloff, op, rest))
        cur = [il for il, op, rest in anchors if op in ('call', 'callvirt') and rest.endswith(' get_curHp')]
        sets = [il for il, op, rest in anchors if op == 'call' and rest.endswith(' set_curHp')]
        intd = [il for il, op, rest in anchors if 'get_intDmg' in rest]
        hdp = [il for il, op, rest in anchors if 'HasDamageProtection' in rest]
        inv = [il for il, op, rest in anchors if 'Invoke' in rest]
        out.append(('HotUpdate ApplyHp 头部/RVA/argc', ok_hp))
        out.append(('HotUpdate ApplyHp IL 锚点（get_intDmg/HasDamageProtection/首个set_curHp/get_curHp×14/Invoke×2）',
                    hp['get_intDmg'] in intd and hp['hasDamageProtection'] in hdp
                    and hp['first_set_curHp'] in sets and tuple(cur) == tuple(hp['get_curHp_offsets'])
                    and tuple(inv) == tuple(hp['invoke'])))
    else:
        out.append(('HotUpdate ApplyHp 唯一命中', False))
    acc_ok = True
    for tname, mname, (want_rva, want_sz) in (('Battle.BattleRoleActor', n, v) for n, v in HOTUPDATE_52['accessors'].items()):
        ms = methods_of(tname, mname)
        if len(ms) != 1: acc_ok = False; continue
        md = ms[0]; il, _ = ild.read_body(pe, md.Rva)
        if md.Rva != want_rva or len(il) != want_sz: acc_ok = False
    out.append(('HotUpdate 访问器 RVA/体长（get_curHp/set_curHp/get_isGod/get_maxHp）', acc_ok))
    rk = methods_of('.MemoryValueEncoding', 'RotateKey')
    rk_sizes = sorted(len(ild.read_body(pe, m.Rva)[0]) for m in rk)
    rk_rvas = sorted(m.Rva for m in rk)
    want = HOTUPDATE_52['rotate_key']
    out.append(('HotUpdate RotateKey(int/long) RVA 与体长', rk_sizes == sorted([want['int'][1], want['long'][1]])
                and rk_rvas == sorted([want['int'][0], want['long'][0]])))
    all_fields = set()
    for td in tbl.TypeDef.rows:
        if str(td.TypeNamespace) + '.' + str(td.TypeName) in ('.AccountInfo', '.ItemSaveData'):
            for fi in td.FieldList: all_fields.add(str(fi.row.Name))
    out.append(('HotUpdate 经济字段名齐备（8 个）', all(f in all_fields for f in HOTUPDATE_52['economy_fields'])))
    return out

# ---- end 5.2 helpers ----

checks = [
  ("param 索引常量", "constexpr int kIdxAtker = 0;" in t and "constexpr int kIdxDmg   = 2;" in t),
  ("槽位常量", "constexpr int kSlotDmg  = 24;" in t and "constexpr int kSlotThis = 0;" in t),
  ("调用 get_param 用常量", "p_mgetParam(mi, kIdxAtker)" in t and "p_mgetParam(mi, kIdxDmg)" in t),
  ("读槽用常量", "(char*)argBase + kSlotDmg" in t and "(char*)argBase + kSlotThis" in t),
  ("无裸索引残留", "p_mgetParam(mi, 1)" not in t and "p_mgetParam(mi, 3)" not in t),
  ("player backing field", "<player>k__BackingField" in t),
  ("Instance 静态字段", 'class_get_field(mgr, "Instance")' in t),
  ("hook 用 file offset", "0x19a5004u" in t and "0x19a9004u" not in t),
  # 「不调用」按调用形态判：字符串字面量（按名解析）与调用括号都不得出现；注释里写名字不算调用。
  ("审计/特权未调用", "CombatDamageAudit::" not in t and "PrivilegeService::" not in t
                      and '"get_isGod"' not in t and "get_isGod(" not in t),
  # ---- 3.3 合同（2026-11-25；底包 libil2cpp 66,297,952 B / HotUpdate sha256 3c21663c…34280）----
  ("3.3 挂点常量", "kOff33Show   = 0x1CFF134u" in t and "kOff33Interp = 0x19F8A30u" in t
                   and "kSize33Lib = 66297952ull" in t),
  # 3.5/3.6 都在 33 之前插表首 ⇒ 3.3 不再首插，只断言 3.3 仍在探针表里且分支还在。
  ("3.3 探针表（36/35 之后）+ 分支", "{33, kOff33Show}" in t and "if (pr.ver == 33) {" in t
                          and "verprobe 3.3 cond" in t),
  ("3.3 版本门放行", "verHook == 33" in t and "g_libVer.load() == 33" in t
                    and "(ver == 33) ? kOff33Timescale" in t),
  ("3.3 ApplyHp 合同锚点", "0x104200" in t and "body 1610 B" in t
                           and "IL_021E" in t and "IL_024B" in t),
  ("3.3 argBase 五槽不变", "argBase 五槽 +0/+8/+16/+24/+32" in t),
  # ---- 3.5 合同（2026-11-28 静态实测；底包 libil2cpp 66,377,504 B / sha256 26d210e1…4f6c）----
  ("3.5 挂点常量", "kOff35Show   = 0x1D04B30u" in t and "kOff35Interp = 0x19FE258u" in t
                   and "kOff35Timescale = 0x37CA8F0u" in t and "kSize35Lib = 66377504ull" in t),
  ("3.5 探针表（36 之后）+ 分支", "{35, kOff35Show}" in t and "if (pr.ver == 35) {" in t
                          and "verprobe 3.5 cond show=%d interp=%d size=%d/%llu" in t
                          and "fsz35 == kSize35Lib" in t),
  ("3.5 两处版本门放行", "verHook == 35" in t and "g_libVer.load() == 35" in t
                        and "(ver == 35) ? kOff35Timescale" in t
                        and "(ver == 35) ? kOff35Interp" in t
                        and "(ver == 35) ? kOff35Show" in t
                        and "(ver == 35) ? 0x1D048A8u" in t),
  ("3.5 ApplyHp 合同锚点", "rva 0x10B848" in t and "body 1610 B" in t and "fat 头 12 B" in t
                           and "maxstack 5" in t and "locals 8" in t and "argc 4" in t
                           and "IL_024B" in t and "IL_0265" in t and "IL_042C" in t
                           and "IL_0542" in t and "IL_0282" in t),
  ("3.5 neg 只属训练假人", "IL_04BE" in t and "不在 curHp 路径上" in t),
  ("3.5 访问器 RVA", "get_curHp 0x10EA86/7" in t and "set_curHp 0x10EA8E/8" in t
                     and "get_isGod 0x10DE1D/24" in t and "get_maxHp 0x10E920/15" in t),
  ("3.5 反篡改方法名", "VerifyPackageContents" in t and "0x2B7C680" in t
                       and "VerifyReleaseManifest" in t),
  # 3.5 反篡改绕行钩（2026-11-28）：冷启 ~1.4s 自杀 ⇒ 两个 bool 判定点无条件钉 true
  ("3.5 反篡改绕行钩常量/序言", "kOff35VerifySigner   = 0x2B7BE58u" in t
                                and "kOff35VerifyContents = 0x2B7C680u" in t
                                and "kInsn35VerifySigner   = 0xD10183FFu" in t
                                and "kInsn35VerifyContents = 0xD101C3FFu" in t),
  ("3.5 反篡改两钩都装", 'HookAtRva("AntiTamper"' in t and "Hooked_VerifyCurrentSigner" in t
                        and "Hooked_VerifyPackageContents" in t
                        and "antitamper: skip ver=%d" in t
                        and "MODHIT tag=AntiTamper which=%s" in t),
  ("反篡改/退出探针都装在 lib ready、不在懒装门内（verGate==35 分支）",
   "if (verGate == 35) {\n        InstallAntiTamperHooks();" in t
   and "InstallExitProbeHooks();" in t
   and t.count("InstallAntiTamperHooks()") == 2 and t.count("InstallExitProbeHooks()") == 2
   and t.index("InstallExitProbeHooks();")
       < t.index("    SyncHooks();", t.index("InstallExitProbeHooks();"))),
  # 3.5 退出探针（2026-11-28）：反篡改两钩 MODHIT=0 ⇒ 抓真正发起退出的方法（Application.Quit 路径）
  ("3.5 退出探针常量/序言", "kOff35RequestExit  = 0x2B8E1DCu" in t
                            and "kOff35RevConfirm   = 0x2B8E620u" in t
                            and "kInsn35RequestExit = 0xD10183FFu" in t
                            and "kInsn35RevConfirm  = 0xD10143FFu" in t),
  ("3.5 退出探针日志格式", r'exit-probe RequestExit reason=\"%s\"' in t
                          and "exit-probe caller rva=0x%llX" in t
                          and "MODHIT tag=ExitProbe which=%s" in t
                          and "exit-probe RecordRevisionConfirmation stage=" in t),
  ("退出探针 RequestExit 不调 orig / RevConfirm 照调",
   "if (g_origRequestExit)" not in t
   and "if (g_origRevConfirm) g_origRevConfirm(stage, details, mi);" in t),
  # 第二轮退出探针（2026-11-28）：RequestExit 也 MODHIT=0 ⇒ 主嫌 ExitModifiedPackage(killProcess)
  ("3.5 killProcess/失败阶段探针常量", "kOff35ExitModified  = 0x2B7BB58u" in t
                                       and "kOff35ShowPkgErr    = 0x2BB5020u" in t
                                       and "kOff35ShowBlocking  = 0x2BBCD00u" in t
                                       and "kInsn35ExitModified = 0xF81D0FFEu" in t),
  ("3.5 退出探针七钩都装", t.count('HookAtRva("ExitProbe"') == 7
                           and "Hooked_ExitModifiedPackage" in t
                           and "Hooked_ShowPackageIntegrityError" in t
                           and "Hooked_ShowBlockingError" in t
                           and "Hooked_ReadInstalledIdentity" in t
                           and "Hooked_LambdaB0" in t),
  # 返回值探针（2026-11-28 第三轮）：ReadInstalledIdentity 自身调 VerifyCurrentSigner(@+0x580)
  # ⇒ 两钩 0 命中说明它提前 return false，必须看它的 ret/out 参数
  ("3.5 返回值探针常量/序言", "kOff35ReadIdentity = 0x2B7ABF8u" in t
                              and "kInsn35ReadIdentity = 0xD10243FFu" in t
                              and "kOff35LambdaB0   = 0x2B7D9A8u" in t
                              and "kInsn35LambdaB0  = 0xA9410408u" in t),
  ("3.5 返回值探针先调 orig",
   "const bool ret = g_origReadIdentity(pApk, pVc, mi);" in t
   and "const bool ret = g_origLambdaB0(self, mi);" in t
   and "exit-probe ReadInstalledIdentity ret=%d apk=" in t
   and "exit-probe lambda b__0 ret=%d" in t),
  # 2026-11-28 第五轮：时序（钩子晚于校验）+ 根因（ReadInstalledIdentity 直接 false）双修
  ("early-init 线程（5ms 轮询，抢在 <Start> 前）",
   "KyztEarlyInitThread" in t and "usleep(5000);" in t
   and "for (int i = 0; i < 2000; ++i)" in t
   and "early-init: lib appeared after %lld ms" in t
   and "isLibraryLoaded(TPL_TARGET_LIB)" in t),
  ("TryInit 防重入 CAS", "g_initStarted.compare_exchange_strong" in t
                          and "g_initStarted.store(false);" in t),
  ("Entry 接上 onLoad", ".onLoad = 旷野征途_OnLoad" in e
                         and "void 旷野征途_OnLoad(JavaVM* vm)" in t),
  ("ReadInstalledIdentity 强制通过", "FORCE-PASS" in t and "force=%d" in t
                                     and 'Il2Cpp::ResolveExport(\"il2cpp_string_new\")' in t
                                     and "*(long long*)pVc = 35;" in t),
  ("killProcess 钩不调 orig、另两钩照调", "if (g_origExitModified)" not in t
                                          and "if (g_origShowPkgErr) g_origShowPkgErr(ex, mi);" in t
                                          and "if (g_origShowBlocking) g_origShowBlocking(stage, ex, mi);" in t),
  ("3.5 killProcess/阶段日志格式", "exit-probe ExitModifiedPackage caller rva=0x%llX" in t
                                   and "exit-probe ShowBlockingError stage=" in t
                                   and "exit-probe: skip ver=%d" in t),
  ("3.3/3.2/2.4/1.8 历史分支未删", "{33, kOff33Show}" in t and "{32, kOff32Show}" in t
                                   and "{24, 0x1CCE6CCu}" in t and "{18, 0x1C8A9ACu}" in t
                                   and "body 1594 B" in t and "body=1265 B" in t
                                   and "kOff33Timescale = 0x37B9344u" in t),
  ("3.2 历史分支保留", "body 1594 B" in t and "IL_021C" in t and "IL_0249" in t),
  # ---- 3.2 合同（2026-11-24 从 HotUpdate.decrypted.dll 反推；sha256 812e6563…d551b0）----
  ("3.2 argBase 五槽", "constexpr int kSlotSeat = 16;" in t and "constexpr int kSlotOnDie= 32;" in t),
  ("3.2 argc 双口径放行", "constexpr int kApplyHpArgc = 4;" in t
                          and "kApplyHpArgcWithThis = 5;" in t),
  ("argc 无字面量硬编码", "argc == 4" not in t and "argc == 5" not in t),
  ("3.2 ApplyHp 合同锚点", "0x0FF20C" in t and "body 1594 B" in t
                           and "IL_021C" in t and "IL_0249" in t),
  ("2.4 历史合同保留", "body=1265 B" in t and "IL_0173" in t and "IL_0197" in t),
  ("落血语义注释", "set_curHp(curHp + intDmg)" in t),
  # ---- 3.6 合同（2026-11-28；底包 libil2cpp 66,383,744 B / vc36；ET.AndroidPackageIntegrity）----
  # 反篡改两挂点：VerifyPackageContents（内容校验）+ VerifyCurrentSigner（签名校验），双双恒返回 true。
  # 约束的是「地址口径 + 序言校验字 + 只改内存不 patch 磁盘」这条实现路线，不是运行时效果（真机未测）。
  ("3.6 反篡改挂点（file offset + 序言）",
   "kOff36IntegrityContents = 0x2B7DD40u" in t
   and "kOff36IntegritySigner   = 0x2B7D518u" in t
   and "kInsnIntegrityContents  = 0xD10203FFu" in t
   and "kInsnIntegritySigner    = 0xD10183FFu" in t
   and "0x2B81D40" in t and "0x2B81518" in t),          # RVA 对照（file = RVA - 0x4000）
  ("3.6 反篡改版本门 + 无门控安装",
   "} else if (ver == 36) {" in t                         # 4.2 在前、3.6 在后：地址与序言成对取，禁跨版本借用
   and "if (ver == 42) {" in t
   and "static HookSlot kIntegritySlots[] = {" in t       # 独立槽表，未混入 kSlots[]
   and "if (g_integrityDone.load()) return 0;" in t       # 幂等标记
   and 'LOGI(TPL_LOG " integrity hooks: ok=%d dead=%d ver=%d"' in t
   and "if (verGate == 36 || verGate == 42 || verGate == 50 || verGate == 52) {" in t  # 3.6/4.2/5.0/5.2 共用「延迟 2s 再装」分支（与 3.5 的 35 分支互斥）
   and t.index("        InstallIntegrityHooks();") < t.index("    SyncHooks();")  # 装在 SyncHooks 之前（绕开 AnyFeatureOn）
   and "kSize36Lib = 66383744ull" in t
   and t.index("{42, kOff42Show}") < t.index("{36, kOff36Show}")
   and t.index("{36, kOff36Show}") < t.index("{35, kOff35Show}")
   and t.index("{35, kOff35Show}") < t.index("{33, kOff33Show}")
   and t.index("{33, kOff33Show}") < t.index("{32, kOff32Show}")),

  # ---- 4.2 合同（2026-12-01 静态实测；底包 旷野征途_4.2_taptap_official.apk / vc42 / libil2cpp 66,399,256 B）----
  ("4.2 挂点常量", "kOff42Show   = 0x1D06290u" in t and "kOff42Interp = 0x19FF9C0u" in t
                   and "kOff42Timescale = 0x37CF9C8u" in t and "kOff42HandleNative = 0x1D06008u" in t
                   and "kSize42Lib = 66399256ull" in t),
  ("4.2 探针表首 + 分支", "{42, kOff42Show}" in t and "if (pr.ver == 42) {" in t
                          and "verprobe 4.2 cond show=%d interp=%d size=%d/%llu" in t
                          and "fsz42 == kSize42Lib" in t),
  ("4.2 三处版本门放行", "verHook == 42" in t and "g_libVer.load() == 42" in t
                        and "(ver == 42) ? kOff42Timescale" in t
                        and "(ver == 42) ? kOff42Interp" in t
                        and "(ver == 42) ? kOff42Show" in t
                        and "(ver == 42) ? kOff42HandleNative" in t),
  ("4.2 反篡改挂点（file + 序言成对）", "kOff42IntegrityContents = 0x2B7F374u" in t
                        and "kOff42IntegritySigner   = 0x2B80850u" in t
                        and "kInsn42IntegrityContents = 0xD10283FFu" in t
                        and "kInsn42IntegritySigner   = 0xD10183FFu" in t
                        and "0x2B83374" in t and "0x2B84850" in t),
  ("4.2 与 3.6 序言不混用", "if (ver == 42) {" in t and "} else if (ver == 36) {" in t
                        and "kInsnIntegrityContents  = 0xD10203FFu" in t),
  ("4.2 ApplyHp 合同锚点", "rva 0x119394" in t and "body 1768 B" in t
                        and "IL_0290" in t and "IL_02BD" in t and "IL_05E0" in t
                        and "get_curHp 0x11C66E/7" in t and "set_curHp 0x11C676/8" in t
                        and "get_isGod 0x11BA05/24" in t),
  ("4.2 经济编码未变", "RotateKey(int) 0x4B5F0/26" in t and "RotateKey(long) 0x4B60B/37" in t),

  # ---- 5.0 合同（2026-12-13 静态实测；底包 旷野征途_5.0_taptap_official.apk / vc50 / libil2cpp 68,802,792 B）----
  ("5.0 挂点常量", "kOff50Show   = 0x1E41EBCu" in t and "kOff50Interp = 0x1B34858u" in t
                   and "kOff50Timescale = 0x39F9F94u" in t and "kOff50HandleNative = 0x1E41C34u" in t
                   and "kSize50Lib = 68802792ull" in t),
  ("5.0 探针表首 + 分支", "{50, kOff50Show}" in t and "if (pr.ver == 50) {" in t
                          and "verprobe 5.0 cond show=%d interp=%d size=%d/%llu" in t
                          and "fsz50 == kSize50Lib" in t),
  ("5.0 三处版本门放行", "verHook == 50" in t and "g_libVer.load() == 50" in t
                        and "(ver == 50) ? kOff50Timescale" in t
                        and "(ver == 50) ? kOff50Interp" in t
                        and "(ver == 50) ? kOff50Show" in t
                        and "(ver == 50) ? kOff50HandleNative" in t),
  ("5.0 反篡改挂点（file + 序言成对）", "kOff50IntegrityContents = 0x2DA49D4u" in t
                        and "kOff50IntegritySigner   = 0x2DA57FCu" in t
                        and "kInsn50IntegrityContents = 0xD10283FFu" in t
                        and "kInsn50IntegritySigner   = 0xD10183FFu" in t
                        and "0x2DA89D4" in t and "0x2DA97FC" in t),
  ("5.0 反篡改版本门", "if (ver == 50) {" in t and "} else if (ver == 42) {" in t
                        and "verGate == 36 || verGate == 42 || verGate == 50" in t),
  ("5.0 ApplyHp 合同锚点", "rva 0x13A200" in t and "body 1821 B" in t
                        and "IL_0236" in t and "IL_0285" in t and "IL_05FE" in t
                        and "get_curHp 0x13D832/7" in t and "set_curHp 0x13D83A/29" in t
                        and "get_isGod 0x13CB39/7" in t),
  ("5.0 经济编码未变", "RotateKey(int) 0x52920/26" in t and "RotateKey(long) 0x5293B/37" in t),

  # ---- 5.2 合同（2026-12-16 静态实测；底包 旷野征途_5.2_taptap_official.apk / vc52 / libil2cpp 68,848,376 B）----
  #    HotUpdate 明文 4,502,912 B / sha256 19c685ee…9be5；ApplyHp rva 0x13F230 / body 2026 B / fat 12 /
  #    maxstack 6 / locals 7 / argc 4；访问器与经济 RotateKey 值见 HOTUPDATE_52 表。
  ("5.2 挂点常量", "kOff52Show   = 0x1E45C74u" in t and "kOff52Interp = 0x1B38530u" in t
                   and "kOff52Timescale = 0x3A04504u" in t and "kOff52HandleNative = 0x1E459ECu" in t
                   and "kSize52Lib = 68848376ull" in t),
  ("5.2 探针表首 + 分支", "{52, kOff52Show}" in t and "if (pr.ver == 52) {" in t
                          and "verprobe 5.2 cond show=%d interp=%d size=%d/%llu" in t
                          and "fsz52 == kSize52Lib" in t
                          and t.index("{52, kOff52Show}") < t.index("{50, kOff50Show}")
                          and t.index("if (pr.ver == 52) {") < t.index("if (pr.ver == 50) {")),
  ("5.2 三处版本门放行", "verHook == 52" in t and "g_libVer.load() == 52" in t
                        and "(ver == 52) ? kOff52Timescale" in t
                        and "(ver == 52) ? kOff52Interp" in t
                        and "(ver == 52) ? kOff52Show" in t
                        and "(ver == 52) ? kOff52HandleNative" in t),
  ("5.2 反篡改挂点（file + 序言成对）", "kOff52IntegrityContents = 0x2DAC4C4u" in t
                        and "kOff52IntegritySigner   = 0x2DAD2ECu" in t
                        and "kInsn52IntegrityContents = 0xD10283FFu" in t
                        and "kInsn52IntegritySigner   = 0xD10183FFu" in t
                        and "0x2DB04C4" in t and "0x2DB12EC" in t),
  ("5.2 反篡改版本门 + 成对写入",
   "if (ver == 52) {" in t and "} else if (ver == 50) {" in t
   and t.index("if (ver == 52) {") < t.index("} else if (ver == 50) {")
   and "kIntegritySlots[0].rva = kOff52IntegrityContents" in t
   and "kIntegritySlots[0].expectInsn = kInsn52IntegrityContents" in t
   and "kIntegritySlots[1].rva = kOff52IntegritySigner" in t
   and "kIntegritySlots[1].expectInsn = kInsn52IntegritySigner" in t),
  ("5.2 TryInit 延迟装钩版本门",
   "verGate == 36 || verGate == 42 || verGate == 50 || verGate == 52" in t),
  ("5.2 经济版本门",
   "g_libVer.load() == 42 || g_libVer.load() == 50 || g_libVer.load() == 52" in t),
  ("5.2 HotUpdate 合同表结构自洽",
   HOTUPDATE_52["apply_hp"]["rva"] == 0x13F230 and HOTUPDATE_52["apply_hp"]["body"] == 2026
   and HOTUPDATE_52["apply_hp"]["argc"] == 4
   and len(HOTUPDATE_52["apply_hp"]["get_curHp_offsets"]) == 14
   and len(set(HOTUPDATE_52["apply_hp"]["get_curHp_offsets"])) == 14
   and len(HOTUPDATE_52["economy_fields"]) == 8),
  ("5.2 C++ 常量与合同表一致（解析源码数值，非仅字面量）", _cpp52_matches_table()),
  ("5.2 by-name 战斗/经济接口未变（ApplyHp argc 4/5、BattleRoleActor/BattleDamageResult、Economy22 v6）",
   "constexpr int kApplyHpArgc = 4;" in t and "constexpr int kApplyHpArgcWithThis = 5;" in t
   and 'FindClassByShortName("BattleRoleActor")' in t and 'FindClassByShortName("BattleDamageResult")' in t
   and "KYZT_ECONOMY22_API_VERSION == 6" in t),
]


CLAMP = -2.1474835e9

def apply_x100(d):
    """镜像 cpp：仅当 d<0 时乘 100，结果 < CLAMP 则钳位；NaN/0/正数原样返回。"""
    if not (d < 0.0):
        return d
    m = d * 100.0
    return CLAMP if m < CLAMP else m

FIXTURES = [
    (-1.0, -100.0),
    (-0.5, -50.0),
    (-1.0e8, CLAMP),
    (-2.0e7, -2.0e9),   # -2e7*100 = -2e9 > CLAMP ⇒ 不钳位（边界外）
    (50.0, 50.0),
    (0.0, 0.0),
    (-0.0, -0.0),
]

def main():
    bad = [n for n, ok in checks if not ok]
    for n, ok in checks:
        print(("PASS " if ok else "FAIL ") + n)
    bad_fx = []
    for src, want in FIXTURES:
        got = apply_x100(src)
        if got != want:
            bad_fx.append((src, got, want))
    nan_out = apply_x100(float("nan"))
    if not math.isnan(nan_out):
        bad_fx.append(("NaN", nan_out, "NaN"))
    print(("PASS " if not bad_fx else "FAIL ") + "FIXTURE x100/clamp boundary (%d cases)" % (len(FIXTURES) + 1))
    if bad_fx:
        print("   mismatches:", bad_fx)
    ok = (not bad) and (not bad_fx)
    dll_arg = None
    if "--dll" in sys.argv[1:]:
        di = sys.argv.index("--dll")
        if di + 1 >= len(sys.argv):
            print("用法: check_battle_contract.py [--dll <HotUpdate.dll>]")
            return 2
        dll_arg = sys.argv[di + 1]
    if dll_arg:
        for n, v in verify_hotupdate(dll_arg):
            print(("PASS " if v else "FAIL ") + n)
            ok = ok and v
    else:
        print("SKIP HotUpdate 真实 DLL 校验（未传 --dll；默认只做源码/合同表静态检查）")
    print("结论：" + ("一致" if ok else "不一致"))
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
