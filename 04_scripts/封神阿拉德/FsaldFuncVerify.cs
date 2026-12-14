// ================================================================
//  FsaldFuncVerify.cs — 功能补丁离线自检器（非完整 CLI 验证，覆盖见 COVERAGE 行）
//
//  用法：FsaldFuncVerify.exe <original.dll> <patched.dll> <refsdir>
//  退出码：0 全过 / 1 有 FAIL / 2 参数 / 3 异常
//
//  检查项：
//    V1 结构：新增类型仅 FsaldBridge；既有类型（含嵌套）未增删方法与字段；
//      AssemblyRef 数不变；新增 ModuleRef(libstarry_magic.so)；PInvokeInfo entry/调用约定正确
//    V2 方法体：逐方法比对「指令形态签名」（opcode + 操作数；分支用相对位移表达，与偏移无关）
//      · 5 个挂点方法：注入前缀精确匹配 + 其余指令与原文逐一相同
//      · 其余全部方法（含嵌套类型里的方法）：形态签名完全一致
//    V3 引用：桥接类型与注入区内所有 MethodRef/FieldRef/TypeRef 全部 Resolve 成功
//    V4 栈：自写 CFG 栈深度验证（Varpop/Varpush 按真实签名展开），
//      要求 5 个挂点方法 + 8 个桥接方法 0 错误，且全模块错误数与原版一致（差分检查）
//    V5 EH：5 个挂点方法原 EH 为 0，注入后仍为 0（注入区不在任何保护区）
// ================================================================
using System;
using System.Collections.Generic;
using System.Linq;
using Mono.Cecil;
using Mono.Cecil.Cil;

public static class FsaldFuncVerify
{
    const string BridgeName = "FsaldBridge";
    static int errs = 0;
    static ModuleDefinition orig, patched;
    static List<TypeDefinition> oAll, pAll;
    static Dictionary<string, TypeDefinition> oIdx, pIdx;
    static void Err(string s) { Console.WriteLine("FAIL " + s); errs++; }

    static readonly string[] SiteType = { "BeEntity", "BeEntityData", "BeSkill", "BeSkill", "BeSkill" };
    static readonly string[] SiteName = { "DoHurt", "OnHPChange", "StartCoolDown", "get_isCooldown", "GetMPCost" };
    static readonly int[]    SiteArgc = { 6, 1, 0, 0, 0 };
    static readonly int[]    SiteInject = { 5, 8, 4, 5, 5 };

    public static int Main(string[] a)
    {
        try { return Run(a); }
        catch (Exception e)
        {
            Console.Error.WriteLine("EX " + e.GetType().FullName + ": " + e.Message);
            Console.Error.WriteLine(e.StackTrace);
            return 3;
        }
    }

    static int Run(string[] a)
    {
        if (a.Length != 3) { Console.Error.WriteLine("usage: <original> <patched> <refs>"); return 2; }
        var res = new DefaultAssemblyResolver();
        res.AddSearchDirectory(a[2]);
        var rp = new ReaderParameters { AssemblyResolver = res };
        orig = ModuleDefinition.ReadModule(a[0], rp);
        patched = ModuleDefinition.ReadModule(a[1], rp);
        oAll = AllTypes(orig); pAll = AllTypes(patched);
        oIdx = oAll.ToDictionary(t => t.FullName);
        pIdx = pAll.ToDictionary(t => t.FullName);

        // ---------- V1 结构 ----------
        var newTypes = pIdx.Keys.Where(k => !oIdx.ContainsKey(k)).ToList();
        if (newTypes.Count != 1 || newTypes[0] != BridgeName) Err("V1 new types = [" + string.Join(",", newTypes.ToArray()) + "]");
        else Console.WriteLine("V1 new_types=1 (" + BridgeName + ")");
        if (pIdx.Count != oIdx.Count + 1) Err("V1 type count " + oIdx.Count + " -> " + pIdx.Count + " (expect +1)");

        if (orig.AssemblyReferences.Count != patched.AssemblyReferences.Count)
            Err("V1 AssemblyRef count " + orig.AssemblyReferences.Count + " -> " + patched.AssemblyReferences.Count);
        else Console.WriteLine("V1 assemblyrefs=" + patched.AssemblyReferences.Count + " (unchanged)");

        var modRefs = patched.ModuleReferences.Select(m => m.Name).ToList();
        if (!modRefs.Contains("libstarry_magic.so")) Err("V1 ModuleRef libstarry_magic.so missing");
        else Console.WriteLine("V1 modulerefs=" + modRefs.Count + " has_libstarry_magic=yes (orig " + orig.ModuleReferences.Count + ")");

        var bt = FindType(pIdx, BridgeName);
        if (bt == null) { Err("V1 " + BridgeName + " missing"); return 1; }
        if (bt.Fields.Count != 7) Err("V1 bridge fields=" + bt.Fields.Count);
        if (bt.Methods.Count != 8) Err("V1 bridge methods=" + bt.Methods.Count);
        var native = bt.Methods.FirstOrDefault(m => m.Name == "NativeCfg");
        if (native == null) Err("V1 NativeCfg missing");
        else if (!native.IsPInvokeImpl || native.PInvokeInfo == null) Err("V1 NativeCfg not pinvoke");
        else
        {
            if (native.PInvokeInfo.EntryPoint != "Fsald_ConfigSnapshotBits") Err("V1 entry=" + native.PInvokeInfo.EntryPoint);
            if (native.PInvokeInfo.Module == null || native.PInvokeInfo.Module.Name != "libstarry_magic.so") Err("V1 module=" + native.PInvokeInfo.Module);
            if ((native.PInvokeInfo.Attributes & PInvokeAttributes.CallConvMask) != PInvokeAttributes.CallConvCdecl) Err("V1 conv=" + native.PInvokeInfo.Attributes);
            if (native.ReturnType.FullName != "System.UInt32") Err("V1 ret=" + native.ReturnType.FullName);
            if (native.Parameters.Count != 0) Err("V1 argc=" + native.Parameters.Count);
            if (native.HasBody) Err("V1 pinvoke has body");
            Console.WriteLine("V1 pinvoke entry=" + native.PInvokeInfo.EntryPoint + " lib=" + native.PInvokeInfo.Module.Name + " conv=Cdecl ret=System.UInt32 argc=0 hasbody=" + native.HasBody);
        }

        int typeDelta = 0;
        foreach (var ot in oAll)
        {
            if (ot.Name == "<Module>") continue;
            var pt = FindType(pIdx, ot.FullName);
            if (pt == null) { Err("V1 type lost " + ot.FullName); continue; }
            if (ot.Methods.Count != pt.Methods.Count) { if (typeDelta < 5) Err("V1 method count " + ot.FullName + " " + ot.Methods.Count + " -> " + pt.Methods.Count); typeDelta++; }
            if (ot.Fields.Count != pt.Fields.Count) { if (typeDelta < 5) Err("V1 field count " + ot.FullName); typeDelta++; }
            if (ot.Properties.Count != pt.Properties.Count) { if (typeDelta < 5) Err("V1 property count " + ot.FullName); typeDelta++; }
        }
        if (typeDelta == 0) Console.WriteLine("V1 existing types: methods/fields/properties unchanged (all " + (oIdx.Count - 1) + " types incl. nested)");

        // ---------- V2 方法体 ----------
        int changed = 0, unchanged = 0, skipped = 0;
        foreach (var ot in oAll)
        {
            if (ot.Name == "<Module>") continue;
            var pt = FindType(pIdx, ot.FullName);
            if (pt == null) continue;
            var usedV2 = new HashSet<MethodDefinition>();
            foreach (var om in ot.Methods)
            {
                // 按出现顺序配对，处理「同签名重复方法」（本模块存在，如 StaticUtility.SafeSetVisible 两份）
                var pm = pt.Methods.FirstOrDefault(x => !usedV2.Contains(x) && x.Name == om.Name && SameSig(x, om));
                if (pm == null) { Err("V2 method lost " + ot.FullName + "." + om.Name); continue; }
                usedV2.Add(pm);
                if (!om.HasBody || !pm.HasBody) { skipped++; continue; }
                int site = SiteIndex(ot.Name, om.Name, om.Parameters.Count);
                if (site >= 0 && ot.FullName == SiteType[site])
                {
                    changed++;
                    CheckSite(site, ot.FullName, om, pm);
                }
                else
                {
                    if (ShapeAll(om).SequenceEqual(ShapeAll(pm))) unchanged++;
                    else { changed++; if (changed < 200) Err("V2 unexpected body change " + ot.FullName + "." + om.Name); }
                }
            }
        }
        Console.WriteLine("V2 methods: unchanged=" + unchanged + " expected_changed=" + changed + " no_body=" + skipped);
        if (changed != 5) Err("V2 changed=" + changed + " (expect 5)");

        // ---------- V3 引用 Resolve ----------
        int refs = 0, badrefs = 0;
        foreach (var m in bt.Methods)
        {
            if (!m.HasBody) continue;
            foreach (var i in m.Body.Instructions)
            {
                if (i.Operand is MethodReference) { refs++; if (!Resolves((MemberReference)i.Operand)) { badrefs++; Err("V3 resolve " + i.Operand); } }
                else if (i.Operand is FieldReference) { refs++; if (!Resolves((MemberReference)i.Operand)) { badrefs++; Err("V3 resolve " + i.Operand); } }
                else if (i.Operand is TypeReference) { refs++; if (((TypeReference)i.Operand).Resolve() == null) { badrefs++; Err("V3 resolve type " + i.Operand); } }
            }
        }
        int injRefs = 0;
        foreach (var spec in SiteSpecs())
        {
            var md = FindMethod(patched, spec.Item1, spec.Item2, spec.Item3);
            if (md == null || !md.HasBody) continue;
            foreach (var i in md.Body.Instructions.Take(spec.Item4))
            {
                if (i.Operand is MemberReference) { injRefs++; refs++; if (!Resolves((MemberReference)i.Operand)) { badrefs++; Err("V3 resolve(inj) " + i.Operand); } }
                else if (i.Operand is TypeReference) { injRefs++; refs++; if (((TypeReference)i.Operand).Resolve() == null) { badrefs++; Err("V3 resolve type(inj) " + i.Operand); } }
            }
        }
        Console.WriteLine("V3 resolves: checked=" + refs + " (injected-region " + injRefs + ") failed=" + badrefs);

        // ---------- V4 栈 ----------
        int errOrig = 0, errPatch = 0, maxOrig = 0, maxPatch = 0;
        foreach (var ot in oAll)
        {
            if (ot.Name == "<Module>") continue;
            var pt = FindType(pIdx, ot.FullName);
            var usedV4 = new HashSet<MethodDefinition>();
            foreach (var om in ot.Methods)
            {
                if (!om.HasBody) continue;
                var pm = pt == null ? null : pt.Methods.FirstOrDefault(x => !usedV4.Contains(x) && x.Name == om.Name && SameSig(x, om));
                if (pm != null) usedV4.Add(pm);
                int e1, m1; StackCheck(om, out e1, out m1);
                int e2 = 0, m2 = 0; if (pm != null && pm.HasBody) StackCheck(pm, out e2, out m2);
                errOrig += e1; errPatch += e2; maxOrig += m1; maxPatch += m2;
            }
        }
        Console.WriteLine("V4 stack: errors orig=" + errOrig + " patched=" + errPatch + " maxdepth_sum " + maxOrig + "->" + maxPatch);
        if (errPatch > errOrig) Err("V4 stack errors increased");
        int siteErr = 0;
        foreach (var spec in SiteSpecs())
        {
            var md = FindMethod(patched, spec.Item1, spec.Item2, spec.Item3);
            int e, mx; StackCheck(md, out e, out mx);
            siteErr += e;
            if (mx > md.Body.MaxStackSize) Err("V4 maxstack " + spec.Item2 + " depth=" + mx + " > declared=" + md.Body.MaxStackSize);
        }
        foreach (var m in bt.Methods)
        {
            if (!m.HasBody) continue;
            int e, mx; StackCheck(m, out e, out mx);
            siteErr += e;
            if (mx > m.Body.MaxStackSize) Err("V4 maxstack bridge " + m.Name + " depth=" + mx + " > declared=" + m.Body.MaxStackSize);
        }
        Console.WriteLine("V4 stack: patched-sites+bridge errors=" + siteErr + " (expect 0)");
        if (siteErr != 0) Err("V4 site stack errors=" + siteErr);

        // ---------- V5 EH ----------
        foreach (var spec in SiteSpecs())
        {
            var om = FindMethod(orig, spec.Item1, spec.Item2, spec.Item3);
            var pm = FindMethod(patched, spec.Item1, spec.Item2, spec.Item3);
            if (om.Body.ExceptionHandlers.Count != 0) Err("V5 orig EH nonzero " + spec.Item2);
            if (pm.Body.ExceptionHandlers.Count != 0) Err("V5 patched EH nonzero " + spec.Item2);
        }
        Console.WriteLine("V5 EH: 5 sites EH=0 before/after (injected region outside any protected block)");

        bool bridgeEH = true; int ehCount = 0;
        foreach (var m in bt.Methods)
        {
            if (!m.HasBody) continue;
            foreach (var h in m.Body.ExceptionHandlers)
            {
                ehCount++;
                if (h.HandlerType != ExceptionHandlerType.Catch) bridgeEH = false;
                if (h.CatchType == null || h.CatchType.FullName != "System.Exception") bridgeEH = false;
            }
        }
        Console.WriteLine("V5 bridge EH: handlers=" + ehCount + " all System.Exception catch = " + bridgeEH);
        if (!bridgeEH) Err("V5 bridge EH shape");

        // ---------- V6 EH 合法性（禁止跳入保护区/处理器区间）----------
        int ehIllegal = 0;
        foreach (var m in bt.Methods) { if (!m.HasBody) continue; ehIllegal += EhLegality(m, "bridge." + m.Name); }
        foreach (var spec in SiteSpecs())
            ehIllegal += EhLegality(FindMethod(patched, spec.Item1, spec.Item2, spec.Item3), spec.Item2);
        Console.WriteLine("V6 EH legality: illegal jumps into protected regions = " + ehIllegal);
        if (ehIllegal != 0) Err("V6 illegal jump into protected region");

        Console.WriteLine("VERIFY sites=5 errors=" + errs);
        Console.WriteLine("COVERAGE: 自写检查覆盖 结构/方法体形态签名/引用解析/CFG 栈深度/EH 形状；非完整 CLI 类型安全验证，非 Unity 运行时验证");
        return errs == 0 ? 0 : 1;
    }

    static List<TypeDefinition> AllTypes(ModuleDefinition m)
    {
        var list = new List<TypeDefinition>();
        foreach (var t in m.Types) Walk(list, t);
        return list;
    }
    static void Walk(List<TypeDefinition> list, TypeDefinition t)
    {
        list.Add(t);
        foreach (var n in t.NestedTypes) Walk(list, n);
    }
    static TypeDefinition FindType(Dictionary<string, TypeDefinition> idx, string fullName)
    {
        TypeDefinition t;
        return idx.TryGetValue(fullName, out t) ? t : null;
    }

    static IEnumerable<Tuple<string, string, int, int>> SiteSpecs()
    {
        for (int i = 0; i < SiteType.Length; i++) yield return Tuple.Create(SiteType[i], SiteName[i], SiteArgc[i], SiteInject[i]);
    }

    static int SiteIndex(string type, string name, int argc)
    {
        for (int i = 0; i < SiteType.Length; i++)
            if (SiteType[i] == type && SiteName[i] == name && SiteArgc[i] == argc) return i;
        return -1;
    }

    static void CheckSite(int site, string typeName, MethodDefinition om, MethodDefinition pm)
    {
        var o = om.Body.Instructions;
        var p = pm.Body.Instructions;
        int inj = SiteInject[site];
        if (p.Count != o.Count + inj) { Err("V2 len " + typeName + "." + om.Name + " " + o.Count + "+" + inj + " != " + p.Count); return; }

        bool ok = true;
        if (site == 0)
        {
            ok &= p[0].OpCode == OpCodes.Ldarg_0 && p[1].OpCode == OpCodes.Ldarg_1;
            var la = p[2].Operand as ParameterDefinition;
            ok &= p[2].OpCode == OpCodes.Ldarg && la != null && la.Name == "attacker";
            ok &= p[3].OpCode == OpCodes.Call && CallName(p[3]) == BridgeName + "::ScaleHurt";
            var sa = p[4].Operand as ParameterDefinition;
            ok &= p[4].OpCode == OpCodes.Starg && sa != null && sa.Name == "value";
            if (ok) Console.WriteLine("V2 site DoHurt prefix: ldarg.0 ldarg.1 ldarg attacker call FsaldBridge::ScaleHurt starg value");
        }
        else if (site == 1)
        {
            ok &= p[0].OpCode == OpCodes.Ldarg_1 && p[1].OpCode == OpCodes.Ldc_I4_0 && p[2].OpCode == OpCodes.Bge;
            ok &= p[3].OpCode == OpCodes.Ldarg_0 && p[4].OpCode == OpCodes.Call && CallName(p[4]) == "BeEntityData::get_owner";
            ok &= p[5].OpCode == OpCodes.Call && CallName(p[5]) == BridgeName + "::BlockHpLoss";
            ok &= p[6].OpCode == OpCodes.Brfalse && p[7].OpCode == OpCodes.Ret;
            ok &= (p[2].Operand as Instruction) == p[8] && (p[6].Operand as Instruction) == p[8];
            if (ok) Console.WriteLine("V2 site OnHPChange prefix: ldarg.1 ldc.i4.0 bge CONT ldarg.0 call get_owner call FsaldBridge::BlockHpLoss brfalse CONT ret");
        }
        else
        {
            ok &= p[0].OpCode == OpCodes.Ldarg_0 && p[1].OpCode == OpCodes.Call && CallName(p[1]) == BridgeName + "::SkillLocal";
            ok &= p[2].OpCode == OpCodes.Brfalse && (p[2].Operand as Instruction) == p[inj];
            if (site == 2) ok &= p[3].OpCode == OpCodes.Ret;
            else ok &= p[3].OpCode == OpCodes.Ldc_I4_0 && p[4].OpCode == OpCodes.Ret;
            if (ok) Console.WriteLine("V2 site " + om.Name + " prefix: ldarg.0 call FsaldBridge::SkillLocal brfalse CONT " + (site == 2 ? "ret" : "ldc.i4.0 ret"));
        }
        if (!ok) { Err("V2 prefix " + typeName + "." + om.Name); return; }

        var oShape = ShapeAll(om).ToList();
        var pShape = ShapeAll(pm).ToList();
        for (int i = 0; i < oShape.Count; i++)
        {
            if (oShape[i] != pShape[i + inj]) { Err("V2 tail mismatch " + typeName + "." + om.Name + " @" + i + " '" + oShape[i] + "' vs '" + pShape[i + inj] + "'"); return; }
        }
        if (pm.Body.Variables.Count != om.Body.Variables.Count) Err("V2 locals " + typeName + "." + om.Name);
        if (!string.Equals(LocalTypes(om), LocalTypes(pm))) Err("V2 local types " + typeName + "." + om.Name);
    }

    static string LocalTypes(MethodDefinition m)
    {
        return string.Join(";", m.Body.Variables.Select(v => v.VariableType.FullName).ToArray());
    }

    static string CallName(Instruction i)
    {
        var mr = i.Operand as MethodReference;
        if (mr == null) return "?";
        return mr.DeclaringType.Name + "::" + mr.Name;
    }

    static List<string> ShapeAll(MethodDefinition m)
    {
        var idx = new Dictionary<Instruction, int>();
        int n = 0;
        foreach (var i in m.Body.Instructions) idx[i] = n++;
        var list = new List<string>(n);
        foreach (var i in m.Body.Instructions) list.Add(Shape(i, idx));
        return list;
    }

    static string Shape(Instruction i, Dictionary<Instruction, int> idx)
    {
        string o;
        if (i.Operand == null) o = "";
        else if (i.Operand is Instruction) o = "->" + (idx[(Instruction)i.Operand] - idx[i]);
        else if (i.Operand is Instruction[])
        {
            var arr = (Instruction[])i.Operand;
            o = "->[" + string.Join(",", arr.Select(t => (idx[t] - idx[i]).ToString()).ToArray()) + "]";
        }
        else o = i.Operand.ToString();
        return i.OpCode.Name + " " + o;
    }

    static bool Resolves(MemberReference mr)
    {
        try
        {
            var m = mr as MethodReference;
            if (m != null) return m.Resolve() != null;
            var f = mr as FieldReference;
            if (f != null) return f.Resolve() != null;
        }
        catch (Exception) { return false; }
        return false;
    }

    static bool SameSig(MethodDefinition a, MethodDefinition b)
    {
        if (a.Name != b.Name) return false;
        if (a.ReturnType.FullName != b.ReturnType.FullName) return false;
        if (a.IsStatic != b.IsStatic) return false;
        if (a.Parameters.Count != b.Parameters.Count) return false;
        for (int i = 0; i < a.Parameters.Count; i++)
            if (a.Parameters[i].ParameterType.FullName != b.Parameters[i].ParameterType.FullName) return false;
        return true;
    }

    static MethodDefinition FindMethod(ModuleDefinition m, string type, string name, int argc)
    {
        var t = FindType(m == patched ? pIdx : oIdx, type);
        if (t == null) return null;
        return t.Methods.FirstOrDefault(x => x.Name == name && x.Parameters.Count == argc);
    }

    // ---------- CFG 栈深度 ----------
    static void StackCheck(MethodDefinition m, out int errors, out int maxDepth)
    {
        errors = 0; maxDepth = 0;
        if (m == null || !m.HasBody || m.Body.Instructions.Count == 0) return;
        var ins = m.Body.Instructions;
        var depth = new Dictionary<Instruction, int>();
        var work = new Queue<Instruction>();
        depth[ins[0]] = 0;
        work.Enqueue(ins[0]);
        foreach (var h in m.Body.ExceptionHandlers)
        {
            if (h.HandlerStart == null) continue;
            if (!depth.ContainsKey(h.HandlerStart)) { depth[h.HandlerStart] = 1; work.Enqueue(h.HandlerStart); }
        }
        int guard = 0;
        while (work.Count > 0)
        {
            if (++guard > 200000) { errors++; return; }
            var i = work.Dequeue();
            int d = depth[i];
            if (d > maxDepth) maxDepth = d;
            int pop, push;
            if (!StackDelta(m, i, out pop, out push)) { errors++; return; }
            int d2 = d - pop + push;
            if (d2 < 0) { errors++; return; }
            bool stop = false;
            switch (i.OpCode.FlowControl)
            {
                case FlowControl.Branch:
                    {
                        if (i.OpCode == OpCodes.Ret || i.OpCode == OpCodes.Throw || i.OpCode == OpCodes.Rethrow ||
                            i.OpCode == OpCodes.Endfinally || i.OpCode == OpCodes.Endfilter) { stop = true; break; }
                        int t = (i.OpCode == OpCodes.Leave || i.OpCode == OpCodes.Leave_S) ? 0 : d2;
                        var target = i.Operand as Instruction;
                        if (target != null) Merge(depth, work, target, t, ref errors);
                        stop = true;
                        break;
                    }
                case FlowControl.Cond_Branch:
                    {
                        var arr = i.Operand as Instruction[];
                        if (arr != null) { foreach (var t2 in arr) Merge(depth, work, t2, d2, ref errors); }
                        else
                        {
                            var target = i.Operand as Instruction;
                            if (target != null) Merge(depth, work, target, d2, ref errors);
                        }
                        break;
                    }
                case FlowControl.Return:
                    stop = true;
                    if (d2 != 0) errors++;
                    break;
                case FlowControl.Throw:
                    stop = true;
                    break;
            }
            if (stop) continue;
            var next = i.Next;
            if (next != null) Merge(depth, work, next, d2, ref errors);
        }
    }

    // 保护区/处理器区间跳转合法性：跳入 handler 区间、或从保护区外跳入 try 区间 → 非法 IL
    static int EhLegality(MethodDefinition m, string tag)
    {
        int bad = 0;
        if (m == null || !m.HasBody) return 0;
        var ins = m.Body.Instructions;
        var idx = new Dictionary<Instruction, int>();
        int n = 0;
        foreach (var i in ins) idx[i] = n++;
        foreach (var h in m.Body.ExceptionHandlers)
        {
            int ts = idx.ContainsKey(h.TryStart) ? idx[h.TryStart] : -1;
            int te = (h.TryEnd != null && idx.ContainsKey(h.TryEnd)) ? idx[h.TryEnd] : ins.Count;
            int hs = idx.ContainsKey(h.HandlerStart) ? idx[h.HandlerStart] : -1;
            int he = (h.HandlerEnd != null && idx.ContainsKey(h.HandlerEnd)) ? idx[h.HandlerEnd] : ins.Count;
            for (int i = 0; i < ins.Count; i++)
            {
                var t = ins[i].Operand as Instruction;
                if (t == null) continue;
                int ti = idx[t];
                if (hs >= 0 && ti >= hs && ti < he && ti != hs)
                {
                    Console.WriteLine("  EHJUMP " + tag + " #" + i + " -> #" + ti + " into handler [" + hs + "," + he + ")");
                    bad++;
                }
                if (ts >= 0 && !(i >= ts && i < te) && ti >= ts && ti < te)
                {
                    Console.WriteLine("  EHJUMP " + tag + " #" + i + " -> #" + ti + " into try [" + ts + "," + te + ")");
                    bad++;
                }
            }
        }
        return bad;
    }

    static void Merge(Dictionary<Instruction, int> depth, Queue<Instruction> work, Instruction at, int d, ref int errors)
    {
        if (at == null) return;
        int old;
        if (depth.TryGetValue(at, out old)) { if (old != d) errors++; return; }
        depth[at] = d;
        work.Enqueue(at);
    }

    static bool StackDelta(MethodDefinition m, Instruction i, out int pop, out int push)
    {
        pop = 0; push = 0;
        var sbp = i.OpCode.StackBehaviourPop;
        var sbq = i.OpCode.StackBehaviourPush;
        if (sbp == StackBehaviour.Varpop)
        {
            var mr = i.Operand as MethodReference;
            if (i.OpCode == OpCodes.Ret) { pop = m.ReturnType.FullName == "System.Void" ? 0 : 1; }
            else if (mr != null)
            {
                pop = mr.Parameters.Count + (mr.HasThis ? 1 : 0);
                if (i.OpCode == OpCodes.Newobj) pop = mr.Parameters.Count;
            }
            else return false;
        }
        else
        {
            switch (sbp)
            {
                case StackBehaviour.Pop0: pop = 0; break;
                case StackBehaviour.Pop1: case StackBehaviour.Popi: case StackBehaviour.Popref: pop = 1; break;
                case StackBehaviour.Pop1_pop1: case StackBehaviour.Popi_pop1: case StackBehaviour.Popi_popi:
                case StackBehaviour.Popi_popi8: case StackBehaviour.Popi_popr4: case StackBehaviour.Popi_popr8:
                case StackBehaviour.Popref_pop1: case StackBehaviour.Popref_popi: pop = 2; break;
                case StackBehaviour.Popi_popi_popi: case StackBehaviour.Popref_popi_popi: case StackBehaviour.Popref_popi_popi8:
                case StackBehaviour.Popref_popi_popr4: case StackBehaviour.Popref_popi_popr8: case StackBehaviour.Popref_popi_popref:
                    pop = 3; break;
                case StackBehaviour.PopAll: pop = 0; break;
                default: return false;
            }
        }
        if (sbq == StackBehaviour.Varpush)
        {
            var mr = i.Operand as MethodReference;
            if (i.OpCode == OpCodes.Ret) push = 0;
            else if (mr != null) push = mr.ReturnType.FullName == "System.Void" ? 0 : 1;
            else return false;
        }
        else
        {
            switch (sbq)
            {
                case StackBehaviour.Push0: push = 0; break;
                case StackBehaviour.Push1: case StackBehaviour.Pushi: case StackBehaviour.Pushi8:
                case StackBehaviour.Pushr4: case StackBehaviour.Pushr8: case StackBehaviour.Pushref: push = 1; break;
                case StackBehaviour.Push1_push1: push = 2; break;
                default: return false;
            }
        }
        return true;
    }
}
