// ================================================================
//  FsaldFuncHarness.cs — 把 FsaldFuncPatcher 生成的 FsaldBridge 真实 IL 克隆到
//  最小测试程序集（伪游戏类型 + 可控 native 读数），用于本地 CLR 实际执行验证。
//
//  克隆方式：逐条复制指令 opcode 与操作数，并把对外引用重映射到伪实现：
//    BeEntity/BeActor/BeSkill/BattleMain/BattlePlayer → 伪类型（同名字段/方法）
//    FsaldBridge.NativeCfg                            → FakeCfg.Read（可控：成功/抛异常/计数）
//    mscorlib Environment.get_TickCount / Exception   → ImportReference 到测试程序集
//  克隆后逐方法比对 opcode 序列与 EH 结构；并断言测试程序集只引用 mscorlib。
//
//  用法：FsaldFuncHarness.exe <patched.dll> <outdir> <refsdir>
//  退出码：0 成功 / 2 参数 / 3 异常 / 4 缺类型 / 6 克隆不一致
// ================================================================
using System;
using System.Collections.Generic;
using System.Linq;
using Mono.Cecil;
using Mono.Cecil.Cil;

public static class FsaldFuncHarness
{
    static ModuleDefinition src, dst;
    static TypeReference tExc;
    static TypeDefinition fakeBeEntity, fakeBeActor, fakeBeSkill, fakeBattleMain, fakeBattlePlayer, fakeCfg;
    static FieldDefinition fOwnerEntity, fSkillOwner, fBattleInstance, fLocalPlayer, fPlayerActor;
    static FieldDefinition fRaw, fCalls, fThrow;
    static MethodDefinition mGetTopOwner, mSkillOwnerGetter, mInstanceGetter, mGetLocalPlayer, mRead;
    static readonly Dictionary<string, FieldDefinition> clonedFields = new Dictionary<string, FieldDefinition>();
    static readonly Dictionary<string, MethodDefinition> clonedMethods = new Dictionary<string, MethodDefinition>();
    static int parityErrs = 0;

    public static int Main(string[] args)
    {
        try { return Run(args); }
        catch (Exception e)
        {
            Console.Error.WriteLine("EX " + e.GetType().FullName + ": " + e.Message);
            Console.Error.WriteLine(e.StackTrace);
            return 3;
        }
    }

    static int Run(string[] a)
    {
        if (a.Length != 3) { Console.Error.WriteLine("usage: <patched.dll> <outdir> <refsdir>"); return 2; }
        var res = new DefaultAssemblyResolver(); res.AddSearchDirectory(a[2]);
        src = ModuleDefinition.ReadModule(a[0], new ReaderParameters { AssemblyResolver = res });
        var bridge = Find(src, "FsaldBridge");
        if (bridge == null) { Console.Error.WriteLine("MISS FsaldBridge"); return 4; }

        dst = ModuleDefinition.CreateModule("FsaldFuncTest", ModuleKind.Dll);
        dst.Assembly.Name.Version = new Version(1, 0, 0, 0);
        dst.RuntimeVersion = src.RuntimeVersion;
        var core = src.AssemblyResolver.Resolve(src.AssemblyReferences.First(r => r.Name == "mscorlib"));
        tExc = dst.ImportReference(core.MainModule.GetType("System.Exception"));

        BuildFakeTypes();
        CloneBridge(bridge);

        var refs = dst.AssemblyReferences.Select(r => r.Name).ToList();
        if (refs.Count != 1 || refs[0] != "mscorlib")
        {
            Console.Error.WriteLine("UNEXPECTED test-assembly refs = [" + string.Join(",", refs.ToArray()) + "]");
            return 4;
        }

        dst.Write(System.IO.Path.Combine(a[1], "FsaldFuncTest.dll"));
        Console.WriteLine("HARNESS_WRITTEN dst_types=" + dst.Types.Count + " cloned_methods=" + clonedMethods.Count + " parity_errors=" + parityErrs + " refs=[" + string.Join(",", refs.ToArray()) + "]");
        return parityErrs == 0 ? 0 : 6;
    }

    static void BuildFakeTypes()
    {
        var ts = dst.TypeSystem;
        fakeBeEntity = NewType("BeEntity", ts.Object, false);
        fOwnerEntity = NewPublicField(fakeBeEntity, "owner", fakeBeEntity);
        NewCtor(fakeBeEntity);
        mGetTopOwner = NewMethod(fakeBeEntity, "GetTopOwner", fakeBeEntity, new[] { new ParameterDefinition("parent", ParameterAttributes.None, fakeBeEntity) });
        {
            var il = mGetTopOwner.Body.GetILProcessor();
            var L1 = Instruction.Create(OpCodes.Nop);
            il.Append(Instruction.Create(OpCodes.Ldarg_1));
            il.Append(Instruction.Create(OpCodes.Brtrue, L1));
            il.Append(Instruction.Create(OpCodes.Ldnull));
            il.Append(Instruction.Create(OpCodes.Ret));
            il.Append(L1);
            il.Append(Instruction.Create(OpCodes.Ldarg_1));
            il.Append(Instruction.Create(OpCodes.Ldfld, fOwnerEntity));
            il.Append(Instruction.Create(OpCodes.Ret));
        }

        fakeBeActor = NewType("BeActor", fakeBeEntity, false);
        NewCtor(fakeBeActor);

        fakeBeSkill = NewType("BeSkill", ts.Object, false);
        fSkillOwner = NewPublicField(fakeBeSkill, "owner", fakeBeActor);
        NewCtor(fakeBeSkill);
        mSkillOwnerGetter = NewMethod(fakeBeSkill, "get_owner", fakeBeActor, new ParameterDefinition[0]);
        {
            var il = mSkillOwnerGetter.Body.GetILProcessor();
            il.Append(Instruction.Create(OpCodes.Ldarg_0));
            il.Append(Instruction.Create(OpCodes.Ldfld, fSkillOwner));
            il.Append(Instruction.Create(OpCodes.Ret));
        }

        fakeBattlePlayer = NewType("BattlePlayer", ts.Object, false);
        fPlayerActor = NewPublicField(fakeBattlePlayer, "playerActor", fakeBeActor);
        NewCtor(fakeBattlePlayer);

        fakeBattleMain = NewType("BattleMain", ts.Object, false);
        fBattleInstance = new FieldDefinition("instance", FieldAttributes.Public | FieldAttributes.Static, fakeBattleMain);
        fakeBattleMain.Fields.Add(fBattleInstance);
        fLocalPlayer = NewPublicField(fakeBattleMain, "localPlayer", fakeBattlePlayer);
        NewCtor(fakeBattleMain);
        mInstanceGetter = NewMethod(fakeBattleMain, "get_instance", MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig, fakeBattleMain, new ParameterDefinition[0]);
        {
            var il = mInstanceGetter.Body.GetILProcessor();
            il.Append(Instruction.Create(OpCodes.Ldsfld, fBattleInstance));
            il.Append(Instruction.Create(OpCodes.Ret));
        }
        mGetLocalPlayer = NewMethod(fakeBattleMain, "GetLocalPlayer", fakeBattlePlayer,
            new[] { new ParameterDefinition("id", ParameterAttributes.None, ts.UInt64) });
        {
            var il = mGetLocalPlayer.Body.GetILProcessor();
            il.Append(Instruction.Create(OpCodes.Ldarg_0));
            il.Append(Instruction.Create(OpCodes.Ldfld, fLocalPlayer));
            il.Append(Instruction.Create(OpCodes.Ret));
        }

        fakeCfg = NewType("FakeCfg", ts.Object, false);
        fRaw = new FieldDefinition("Raw", FieldAttributes.Public | FieldAttributes.Static, ts.UInt32); fakeCfg.Fields.Add(fRaw);
        fCalls = new FieldDefinition("Calls", FieldAttributes.Public | FieldAttributes.Static, ts.Int32); fakeCfg.Fields.Add(fCalls);
        fThrow = new FieldDefinition("ThrowOnRead", FieldAttributes.Public | FieldAttributes.Static, ts.Boolean); fakeCfg.Fields.Add(fThrow);
        mRead = NewMethod(fakeCfg, "Read", MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig, ts.UInt32, new ParameterDefinition[0]);
        {
            var il = mRead.Body.GetILProcessor();
            var Lok = Instruction.Create(OpCodes.Nop);
            il.Append(Instruction.Create(OpCodes.Ldsfld, fCalls));
            il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
            il.Append(Instruction.Create(OpCodes.Add));
            il.Append(Instruction.Create(OpCodes.Stsfld, fCalls));
            il.Append(Instruction.Create(OpCodes.Ldsfld, fThrow));
            il.Append(Instruction.Create(OpCodes.Brfalse, Lok));
            il.Append(Instruction.Create(OpCodes.Ldstr, "fake native read failed"));
            var excCtor = new MethodReference(".ctor", dst.TypeSystem.Void, tExc) { HasThis = true };
            excCtor.Parameters.Add(new ParameterDefinition(dst.TypeSystem.String));
            il.Append(Instruction.Create(OpCodes.Newobj, excCtor));
            il.Append(Instruction.Create(OpCodes.Throw));
            il.Append(Lok);
            il.Append(Instruction.Create(OpCodes.Ldsfld, fRaw));
            il.Append(Instruction.Create(OpCodes.Ret));
        }
    }

    static TypeDefinition NewType(string name, TypeReference baseType, bool isStatic)
    {
        var attrs = TypeAttributes.Public | TypeAttributes.Class | TypeAttributes.BeforeFieldInit;
        if (isStatic) attrs |= TypeAttributes.Abstract | TypeAttributes.Sealed;
        var t = new TypeDefinition("", name, attrs, baseType);
        dst.Types.Add(t);
        return t;
    }
    static FieldDefinition NewPublicField(TypeDefinition t, string name, TypeReference type)
    {
        var f = new FieldDefinition(name, FieldAttributes.Public, type);
        t.Fields.Add(f);
        return f;
    }
    static MethodDefinition NewMethod(TypeDefinition t, string name, TypeReference ret, ParameterDefinition[] ps)
    {
        return NewMethod(t, name, MethodAttributes.Public | MethodAttributes.HideBySig, ret, ps);
    }
    // 注意：Static 标志必须在构造时确定——Cecil 会在首次访问 Body/签名时缓存方法签名，
    // 事后 Attributes |= Static 会得到「签名不正确（BadSignature）」的无效元数据（已实测）。
    static MethodDefinition NewMethod(TypeDefinition t, string name, MethodAttributes attrs, TypeReference ret, ParameterDefinition[] ps)
    {
        var m = new MethodDefinition(name, attrs, ret);
        foreach (var p in ps) m.Parameters.Add(p);
        t.Methods.Add(m);
        return m;
    }
    static void NewCtor(TypeDefinition t)
    {
        var c = new MethodDefinition(".ctor", MethodAttributes.Public | MethodAttributes.HideBySig | MethodAttributes.SpecialName | MethodAttributes.RTSpecialName, dst.TypeSystem.Void);
        t.Methods.Add(c);
        var il = c.Body.GetILProcessor();
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, new MethodReference(".ctor", dst.TypeSystem.Void, dst.TypeSystem.Object) { HasThis = true }));
        il.Append(Instruction.Create(OpCodes.Ret));
    }

    static TypeReference MapType(TypeReference t)
    {
        if (t == null) return null;
        switch (t.Name)
        {
            case "Void": return dst.TypeSystem.Void;
            case "Boolean": return dst.TypeSystem.Boolean;
            case "Int32": return dst.TypeSystem.Int32;
            case "UInt32": return dst.TypeSystem.UInt32;
            case "Int64": return dst.TypeSystem.Int64;
            case "UInt64": return dst.TypeSystem.UInt64;
            case "Object": return dst.TypeSystem.Object;
            case "String": return dst.TypeSystem.String;
            case "BeEntity": return fakeBeEntity;
            case "BeActor": return fakeBeActor;
            case "BeSkill": return fakeBeSkill;
            case "BattleMain": return fakeBattleMain;
            case "BattlePlayer": return fakeBattlePlayer;
        }
        return t;
    }

    static void CloneBridge(TypeDefinition bridge)
    {
        var nb = NewType("FsaldBridge", dst.TypeSystem.Object, true);
        foreach (var f in bridge.Fields)
        {
            var nf = new FieldDefinition(f.Name, f.Attributes, MapType(f.FieldType));
            nb.Fields.Add(nf);
            clonedFields[f.Name] = nf;
        }
        foreach (var m in bridge.Methods)
        {
            if (!m.HasBody) continue;
            var nm = new MethodDefinition(m.Name, m.Attributes, MapType(m.ReturnType));
            foreach (var p in m.Parameters) nm.Parameters.Add(new ParameterDefinition(p.Name, p.Attributes, MapType(p.ParameterType)));
            nb.Methods.Add(nm);
            clonedMethods[m.Name] = nm;
        }
        foreach (var m in bridge.Methods)
        {
            if (!m.HasBody) continue;
            CloneBody(m, clonedMethods[m.Name]);
        }
    }

    static void CloneBody(MethodDefinition m, MethodDefinition nm)
    {
        var b = nm.Body;
        b.MaxStackSize = 8;
        b.InitLocals = m.Body.InitLocals;
        var vmap = new Dictionary<VariableDefinition, VariableDefinition>();
        foreach (var v in m.Body.Variables)
        {
            var nv = new VariableDefinition(MapType(v.VariableType));
            b.Variables.Add(nv);
            vmap[v] = nv;
        }
        var pmap = new Dictionary<ParameterDefinition, ParameterDefinition>();
        for (int i = 0; i < m.Parameters.Count; i++) pmap[m.Parameters[i]] = nm.Parameters[i];

        var imap = new Dictionary<Instruction, Instruction>();
        foreach (var i in m.Body.Instructions)
        {
            var ni = Instruction.Create(OpCodes.Nop);
            ni.OpCode = i.OpCode;
            imap[i] = ni;
        }
        var il = b.GetILProcessor();
        foreach (var i in m.Body.Instructions)
        {
            var ni = imap[i];
            ni.Operand = Remap(i.Operand, imap, pmap, vmap);
            il.Append(ni);
        }
        foreach (var h in m.Body.ExceptionHandlers)
        {
            b.ExceptionHandlers.Add(new ExceptionHandler(h.HandlerType)
            {
                CatchType = h.CatchType == null ? null : dst.ImportReference(h.CatchType),
                TryStart = imap[h.TryStart],
                TryEnd = imap[h.TryEnd],
                HandlerStart = imap[h.HandlerStart],
                HandlerEnd = h.HandlerEnd != null && imap.ContainsKey(h.HandlerEnd) ? imap[h.HandlerEnd] : null
            });
        }

        // 克隆一致性：opcode 序列 + EH 结构
        var oIns = m.Body.Instructions;
        var nIns = b.Instructions;
        if (oIns.Count != nIns.Count) { Console.Error.WriteLine("PARITY len " + m.Name); parityErrs++; }
        else
        {
            for (int i = 0; i < oIns.Count; i++)
            {
                if (oIns[i].OpCode != nIns[i].OpCode) { Console.Error.WriteLine("PARITY opcode " + m.Name + " #" + i); parityErrs++; break; }
                bool oBranch = oIns[i].Operand is Instruction;
                bool nBranch = nIns[i].Operand is Instruction;
                if (oBranch != nBranch) { Console.Error.WriteLine("PARITY operand-kind " + m.Name + " #" + i); parityErrs++; break; }
            }
        }
        if (m.Body.ExceptionHandlers.Count != b.ExceptionHandlers.Count) { Console.Error.WriteLine("PARITY eh " + m.Name); parityErrs++; }
        if (b.MaxStackSize < m.Body.MaxStackSize) b.MaxStackSize = m.Body.MaxStackSize;
    }

    static object Remap(object op, Dictionary<Instruction, Instruction> imap,
                        Dictionary<ParameterDefinition, ParameterDefinition> pmap,
                        Dictionary<VariableDefinition, VariableDefinition> vmap)
    {
        if (op == null) return null;
        if (op is Instruction) return imap[(Instruction)op];
        if (op is Instruction[])
        {
            var a = (Instruction[])op;
            var r = new Instruction[a.Length];
            for (int i = 0; i < a.Length; i++) r[i] = imap[a[i]];
            return r;
        }
        if (op is ParameterDefinition)
        {
            ParameterDefinition p;
            return pmap.TryGetValue((ParameterDefinition)op, out p) ? (object)p : op;
        }
        if (op is VariableDefinition)
        {
            VariableDefinition v;
            return vmap.TryGetValue((VariableDefinition)op, out v) ? (object)v : op;
        }
        if (op is FieldReference)
        {
            var f = (FieldReference)op;
            var dn = f.DeclaringType == null ? "" : f.DeclaringType.Name;
            if (dn == "FsaldBridge") { FieldDefinition cf; if (clonedFields.TryGetValue(f.Name, out cf)) return cf; }
            if (dn == "BattlePlayer" && f.Name == "playerActor") return fPlayerActor;
            return dst.ImportReference(f);
        }
        if (op is MethodReference)
        {
            var mm = (MethodReference)op;
            var dn = mm.DeclaringType == null ? "" : mm.DeclaringType.Name;
            if (dn == "FsaldBridge")
            {
                if (mm.Name == "NativeCfg") return mRead;
                MethodDefinition cm;
                if (clonedMethods.TryGetValue(mm.Name, out cm)) return cm;
            }
            if (dn == "BeSkill" && mm.Name == "get_owner") return mSkillOwnerGetter;
            if (dn == "BattleMain" && mm.Name == "get_instance") return mInstanceGetter;
            if (dn == "BattleMain" && mm.Name == "GetLocalPlayer") return mGetLocalPlayer;
            if (dn == "BeEntity" && mm.Name == "GetTopOwner") return mGetTopOwner;
            return dst.ImportReference(mm);
        }
        if (op is TypeReference) return MapType((TypeReference)op);
        return op;
    }

    static TypeDefinition Find(ModuleDefinition m, string name)
    {
        for (int i = 0; i < m.Types.Count; i++)
        {
            var t = m.Types[i];
            if (t.Name == name) return t;
            for (int j = 0; j < t.NestedTypes.Count; j++)
                if (t.NestedTypes[j].Name == name) return t.NestedTypes[j];
        }
        return null;
    }
}
