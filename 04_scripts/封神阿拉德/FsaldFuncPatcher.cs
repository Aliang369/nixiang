// ================================================================
//  FsaldFuncPatcher.cs — 封神阿拉德 功能性 IL 补丁（离线产物，不装机）
//
//  输入：原版 Assembly-CSharp.dll（Mono/Unity 5.6.3f1，sha256 ae2130eb…）
//  输出：打过功能补丁的同名程序集（新文件名，绝不覆盖输入）
//
//  做法（合并进 Assembly-CSharp.dll，不新增 DLL、不新增 AssemblyRef）：
//    1) 新建 TypeDefinition "FsaldBridge"（static class 形态），内嵌 C ABI 桥接：
//         [DllImport("libstarry_magic.so", EntryPoint="Fsald_ConfigSnapshotBits")]
//         uint Fsald_ConfigSnapshotBits(void);
//       P/Invoke 用 ImplMap（PInvokeInfo）+ 1 条 ModuleRef 表达，**不引入任何
//       DllImportAttribute MemberRef**；仅新增 ModuleRef(libstarry_magic.so)。
//    2) 五个挂点注入（形态见各 Patch* 的注释）：
//         a) BeEntity.DoHurt            ：value 变换（伤害倍率 / 无敌归零）
//         b) BeEntityData.OnHPChange     ：负 delta 且本机玩家且无敌 → 不改血
//         c) BeSkill.StartCoolDown       ：无限技能且 owner 本机 → early-return
//         d) BeSkill.get_isCooldown      ：同上 → 恒 false
//         e) BeSkill.GetMPCost           ：同上 → 0
//    3) 其余方法体一字不动；除上述 5 个方法与新增类型外不新增/删除成员。
//
//  幂等：若已存在 FsaldBridge 类型 → rc=5（ALREADY_PATCHED），不重复注入。
//
//  用法：FsaldFuncPatcher.exe <in.dll> <out.dll> <refsdir>
//  退出码：0 成功 / 2 参数错 / 3 异常 / 4 结构缺失 / 5 已注入
// ================================================================
using System;
using System.Collections.Generic;
using System.Linq;
using Mono.Cecil;
using Mono.Cecil.Cil;

public static class FsaldFuncPatcher
{
    const string BridgeName = "FsaldBridge";
    const string LibName    = "libstarry_magic.so";
    const string EntryName  = "Fsald_ConfigSnapshotBits";
    const uint   AbiVersion = 1u;
    const int    CacheMs    = 200;
    const int    MaxScaled  = 2000000000;
    const int    ReservedMask = 0xFC; // bits[7:2]

    static ModuleDefinition mod;
    static TypeDefinition bridge;
    static FieldDefinition fBroken, fInit, fNext, fRaw, fMult, fInv, fInf;
    static MethodDefinition mNative, mRefresh, mScale, mBlockHp, mSkillLocal, mIsSelf, mIsAttack, mLocalActor;
    static MethodReference mTick;          // System.Environment::get_TickCount
    static TypeReference tExc;             // System.Exception
    static TypeDefinition tBeEntity, tBeActor, tBeSkill, tBattleMain;
    static FieldDefinition fPlayerActor;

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
        if (a.Length != 3) { Console.Error.WriteLine("usage: <in.dll> <out.dll> <refsdir>"); return 2; }

        var resolver = new DefaultAssemblyResolver();
        resolver.AddSearchDirectory(a[2]);
        mod = ModuleDefinition.ReadModule(a[0], new ReaderParameters { AssemblyResolver = resolver });

        if (FindType(mod, BridgeName) != null)
        {
            Console.Error.WriteLine("ALREADY_PATCHED: " + BridgeName + " exists");
            return 5;
        }

        tBeEntity = FindType(mod, "BeEntity");
        tBeActor  = FindType(mod, "BeActor");
        tBeSkill  = FindType(mod, "BeSkill");
        tBattleMain = FindType(mod, "BattleMain");
        var tBattlePlayer = FindType(mod, "BattlePlayer");
        if (tBeEntity == null || tBeActor == null || tBeSkill == null || tBattleMain == null || tBattlePlayer == null)
        { Console.Error.WriteLine("MISS core type"); return 4; }
        fPlayerActor = tBattlePlayer.Fields.FirstOrDefault(f => f.Name == "playerActor");
        if (fPlayerActor == null) { Console.Error.WriteLine("MISS BattlePlayer.playerActor"); return 4; }

        var coreRef = mod.AssemblyReferences.FirstOrDefault(r => r.Name == "mscorlib");
        if (coreRef == null) { Console.Error.WriteLine("MISS mscorlib ref"); return 4; }
        var core = mod.AssemblyResolver.Resolve(coreRef);
        var excDef = core.MainModule.GetType("System.Exception");
        var envDef = core.MainModule.GetType("System.Environment");
        if (excDef == null || envDef == null) { Console.Error.WriteLine("MISS mscorlib System.Exception/Environment"); return 4; }
        var tickDef = envDef.Methods.FirstOrDefault(m => m.Name == "get_TickCount" && m.Parameters.Count == 0 && m.IsStatic);
        if (tickDef == null) { Console.Error.WriteLine("MISS Environment.get_TickCount"); return 4; }
        tExc  = mod.ImportReference(excDef);
        mTick = mod.ImportReference(tickDef);

        var asmRefsBefore = mod.AssemblyReferences.Count;

        BuildBridge();
        int sites = 0;
        if (!PatchDoHurt())       return 4; else sites++;
        if (!PatchOnHPChange())   return 4; else sites++;
        if (!PatchStartCoolDown())return 4; else sites++;
        if (!PatchIsCooldown())   return 4; else sites++;
        if (!PatchGetMPCost())    return 4; else sites++;

        if (mod.AssemblyReferences.Count != asmRefsBefore)
        {
            Console.Error.WriteLine("UNEXPECTED new AssemblyRef: " + mod.AssemblyReferences.Count + " vs " + asmRefsBefore);
            return 4;
        }

        mod.Write(a[1]);
        Console.WriteLine("PATCHED sites=" + sites + " bridge_methods=" + bridge.Methods.Count + " bridge_fields=" + bridge.Fields.Count);
        Console.WriteLine("MODREFS=" + mod.ModuleReferences.Count + " new_assemblyrefs=0");
        return 0;
    }

    // ────────────────────────────────────────────────────────────
    //  桥接类型
    // ────────────────────────────────────────────────────────────
    static void BuildBridge()
    {
        var ts = mod.TypeSystem;
        bridge = new TypeDefinition("", BridgeName,
            TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit,
            ts.Object);
        mod.Types.Add(bridge);

        fBroken = AddField("s_broken", ts.Boolean);
        fInit   = AddField("s_init",   ts.Boolean);
        fNext   = AddField("s_next",   ts.Int32);
        fRaw    = AddField("s_raw",    ts.UInt32);
        fMult   = AddField("s_mult",   ts.Int32);
        fInv    = AddField("s_inv",    ts.Boolean);
        fInf    = AddField("s_inf",    ts.Boolean);

        BuildNative();
        BuildRefresh();
        BuildLocalActor();
        BuildIsLocalSelf();
        BuildIsLocalAttack();
        BuildScaleHurt();
        BuildBlockHpLoss();
        BuildSkillLocal();
    }

    static FieldDefinition AddField(string name, TypeReference type)
    {
        var f = new FieldDefinition(name, FieldAttributes.Private | FieldAttributes.Static, type);
        bridge.Fields.Add(f);
        return f;
    }

    static MethodDefinition NewMethod(string name, MethodAttributes attrs, TypeReference ret)
    {
        var m = new MethodDefinition(name, attrs, ret);
        bridge.Methods.Add(m);
        return m;
    }

    // [DllImport("libstarry_magic.so", EntryPoint="Fsald_ConfigSnapshotBits", CallingConvention=Cdecl)]
    // private static extern uint NativeCfg();
    //   —— 只用 ImplMap（PInvokeInfo）+ ModuleRef 表达，不加 DllImportAttribute 伪特性。
    static void BuildNative()
    {
        var moduleRef = new ModuleReference(LibName);
        mod.ModuleReferences.Add(moduleRef);
        mNative = NewMethod("NativeCfg",
            MethodAttributes.Private | MethodAttributes.Static | MethodAttributes.HideBySig | MethodAttributes.PInvokeImpl,
            mod.TypeSystem.UInt32);
        mNative.ImplAttributes = MethodImplAttributes.PreserveSig;
        mNative.PInvokeInfo = new PInvokeInfo(PInvokeAttributes.CallConvCdecl, EntryName, moduleRef);
    }

    // private static void Refresh()
    // {
    //     if (s_broken) return;                                  // 探测失败一次即永久中性，不反复抛异常
    //     int now = Environment.TickCount;
    //     if (s_init && (now - s_next) < 0) return;              // 200ms 缓存窗口（减法比较，回绕安全）
    //     s_next = now + 200; s_init = true;
    //     uint raw = 0;
    //     try { raw = NativeCfg(); }
    //     catch (Exception) { s_broken = true; s_raw=0; s_mult=1; s_inv=false; s_inf=false; return; }
    //     s_raw = raw;
    //     if ((raw >> 16) != 1) { neutral; return; }              // 版本
    //     int mult = (int)((raw >> 8) & 0xFF);
    //     if (mult < 1 || mult > 100) { neutral; return; }        // 倍率域
    //     if ((raw & 0xFC) != 0) { neutral; return; }             // 保留位
    //     s_mult = mult; s_inv = (raw & 1) != 0; s_inf = (raw & 2) != 0;
    // }
    static void BuildRefresh()
    {
        var ts = mod.TypeSystem;
        mRefresh = NewMethod("Refresh", MethodAttributes.Private | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Void);
        var now  = new VariableDefinition(ts.Int32);
        var raw  = new VariableDefinition(ts.UInt32);
        var mult = new VariableDefinition(ts.Int32);
        var b = mRefresh.Body;
        b.MaxStackSize = 8;
        b.InitLocals = true;
        b.Variables.Add(now); b.Variables.Add(raw); b.Variables.Add(mult);
        var il = b.GetILProcessor();

        var Lprobe = Instruction.Create(OpCodes.Nop);
        var Ldo    = Instruction.Create(OpCodes.Nop);
        var Ltry   = Instruction.Create(OpCodes.Nop);
        var Lneutral = Instruction.Create(OpCodes.Nop);
        var Lend   = Instruction.Create(OpCodes.Nop);
        var handler = Instruction.Create(OpCodes.Pop);

        il.Append(Instruction.Create(OpCodes.Ldsfld, fBroken));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lprobe));
        il.Append(Instruction.Create(OpCodes.Ret));
        il.Append(Lprobe);

        il.Append(Instruction.Create(OpCodes.Call, mTick));
        il.Append(Instruction.Create(OpCodes.Stloc, now));
        il.Append(Instruction.Create(OpCodes.Ldsfld, fInit));
        il.Append(Instruction.Create(OpCodes.Brfalse, Ldo));
        il.Append(Instruction.Create(OpCodes.Ldloc, now));
        il.Append(Instruction.Create(OpCodes.Ldsfld, fNext));
        il.Append(Instruction.Create(OpCodes.Sub));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Bge, Ldo));
        il.Append(Instruction.Create(OpCodes.Ret));
        il.Append(Ldo);

        il.Append(Instruction.Create(OpCodes.Ldloc, now));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, CacheMs));
        il.Append(Instruction.Create(OpCodes.Add));
        il.Append(Instruction.Create(OpCodes.Stsfld, fNext));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Stsfld, fInit));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, raw));

        // EH 形态铁律（实测踩过）：保护区只能以 leave 离开，且 handler 区间内不得
        // 出现正常路径代码（否则 leave 会跳进 handler 区间 → InvalidProgramException）。
        // 因此把「native 读取 + 全部解析」放进同一个 try，handler 紧跟其后，末尾统一 ret。
        il.Append(Ltry);
        il.Append(Instruction.Create(OpCodes.Call, mNative));
        il.Append(Instruction.Create(OpCodes.Stloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Stsfld, fRaw));

        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, 16));
        il.Append(Instruction.Create(OpCodes.Shr_Un));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, (int)AbiVersion));
        il.Append(Instruction.Create(OpCodes.Bne_Un, Lneutral));

        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_8));
        il.Append(Instruction.Create(OpCodes.Shr_Un));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, 255));
        il.Append(Instruction.Create(OpCodes.And));
        il.Append(Instruction.Create(OpCodes.Conv_I4));
        il.Append(Instruction.Create(OpCodes.Stloc, mult));
        il.Append(Instruction.Create(OpCodes.Ldloc, mult));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Blt, Lneutral));
        il.Append(Instruction.Create(OpCodes.Ldloc, mult));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, 100));
        il.Append(Instruction.Create(OpCodes.Bgt, Lneutral));

        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4, ReservedMask));
        il.Append(Instruction.Create(OpCodes.And));
        il.Append(Instruction.Create(OpCodes.Brtrue, Lneutral));

        il.Append(Instruction.Create(OpCodes.Ldloc, mult));
        il.Append(Instruction.Create(OpCodes.Stsfld, fMult));
        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.And));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Cgt_Un));
        il.Append(Instruction.Create(OpCodes.Stsfld, fInv));
        il.Append(Instruction.Create(OpCodes.Ldloc, raw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_2));
        il.Append(Instruction.Create(OpCodes.And));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Cgt_Un));
        il.Append(Instruction.Create(OpCodes.Stsfld, fInf));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lneutral);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1)); il.Append(Instruction.Create(OpCodes.Stsfld, fMult));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0)); il.Append(Instruction.Create(OpCodes.Stsfld, fInv));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0)); il.Append(Instruction.Create(OpCodes.Stsfld, fInf));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(handler);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1)); il.Append(Instruction.Create(OpCodes.Stsfld, fBroken));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0)); il.Append(Instruction.Create(OpCodes.Stsfld, fRaw));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1)); il.Append(Instruction.Create(OpCodes.Stsfld, fMult));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0)); il.Append(Instruction.Create(OpCodes.Stsfld, fInv));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0)); il.Append(Instruction.Create(OpCodes.Stsfld, fInf));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lend);
        il.Append(Instruction.Create(OpCodes.Ret));

        b.ExceptionHandlers.Add(new ExceptionHandler(ExceptionHandlerType.Catch)
        {
            CatchType = tExc, TryStart = Ltry, TryEnd = handler, HandlerStart = handler, HandlerEnd = Lend
        });
    }

    static MethodDefinition GetInstanceGetter()
    {
        var m = tBattleMain.Methods.FirstOrDefault(x => x.Name == "get_instance" && x.Parameters.Count == 0 && x.IsStatic);
        if (m == null) throw new Exception("MISS BattleMain.get_instance");
        return m;
    }
    static MethodDefinition GetLocalPlayerMethod()
    {
        var m = tBattleMain.Methods.FirstOrDefault(x => x.Name == "GetLocalPlayer" && x.Parameters.Count == 1 && !x.IsStatic);
        if (m == null) throw new Exception("MISS BattleMain.GetLocalPlayer");
        return m;
    }
    static MethodDefinition GetTopOwnerMethod()
    {
        var m = tBeEntity.Methods.FirstOrDefault(x => x.Name == "GetTopOwner" && x.Parameters.Count == 1 && !x.IsStatic);
        if (m == null) throw new Exception("MISS BeEntity.GetTopOwner");
        return m;
    }
    static MethodDefinition GetSkillOwnerGetter()
    {
        var m = tBeSkill.Methods.FirstOrDefault(x => x.Name == "get_owner" && x.Parameters.Count == 0 && !x.IsStatic);
        if (m == null) throw new Exception("MISS BeSkill.get_owner");
        return m;
    }

    // private static BeActor LocalActor()
    // {
    //     try {
    //         BattleMain bm = BattleMain.instance;
    //         if (bm == null) return null;
    //         BattlePlayer bp = bm.GetLocalPlayer(0UL);
    //         if (bp == null) return null;
    //         return bp.playerActor;
    //     } catch (Exception) { return null; }
    // }
    static void BuildLocalActor()
    {
        var ts = mod.TypeSystem;
        var tBattlePlayer = FindType(mod, "BattlePlayer");
        mLocalActor = NewMethod("LocalActor", MethodAttributes.Private | MethodAttributes.Static | MethodAttributes.HideBySig, tBeActor);
        var bm = new VariableDefinition(tBattleMain);
        var bp = new VariableDefinition(tBattlePlayer);
        var la = new VariableDefinition(tBeActor);
        var b = mLocalActor.Body;
        b.MaxStackSize = 8; b.InitLocals = true;
        b.Variables.Add(bm); b.Variables.Add(bp); b.Variables.Add(la);
        var il = b.GetILProcessor();

        var Ltry = Instruction.Create(OpCodes.Nop);
        var Lnull = Instruction.Create(OpCodes.Nop);
        var Lend = Instruction.Create(OpCodes.Nop);
        var handler = Instruction.Create(OpCodes.Pop);

        // 保护区内的空值分支必须跳到保护区内的标签（再 leave），不能用 br 跳出保护区。
        il.Append(Ltry);
        il.Append(Instruction.Create(OpCodes.Call, GetInstanceGetter()));
        il.Append(Instruction.Create(OpCodes.Stloc, bm));
        il.Append(Instruction.Create(OpCodes.Ldloc, bm));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lnull));
        il.Append(Instruction.Create(OpCodes.Ldloc, bm));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Conv_I8));
        il.Append(Instruction.Create(OpCodes.Call, GetLocalPlayerMethod()));
        il.Append(Instruction.Create(OpCodes.Stloc, bp));
        il.Append(Instruction.Create(OpCodes.Ldloc, bp));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lnull));
        il.Append(Instruction.Create(OpCodes.Ldloc, bp));
        il.Append(Instruction.Create(OpCodes.Ldfld, fPlayerActor));
        il.Append(Instruction.Create(OpCodes.Stloc, la));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lnull);
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(handler);
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lend);
        il.Append(Instruction.Create(OpCodes.Ldloc, la));
        il.Append(Instruction.Create(OpCodes.Ret));

        b.ExceptionHandlers.Add(new ExceptionHandler(ExceptionHandlerType.Catch)
        { CatchType = tExc, TryStart = Ltry, TryEnd = handler, HandlerStart = handler, HandlerEnd = Lend });
    }

    // private static bool IsLocalSelf(BeEntity e) { if (e == null) return false; return e == LocalActor(); }
    static void BuildIsLocalSelf()
    {
        var ts = mod.TypeSystem;
        mIsSelf = NewMethod("IsLocalSelf", MethodAttributes.Private | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Boolean);
        mIsSelf.Parameters.Add(new ParameterDefinition("e", ParameterAttributes.None, tBeEntity));
        var b = mIsSelf.Body; b.MaxStackSize = 8;
        var il = b.GetILProcessor();
        var Lf = Instruction.Create(OpCodes.Nop);
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, mLocalActor));
        il.Append(Instruction.Create(OpCodes.Ceq));
        il.Append(Instruction.Create(OpCodes.Ret));
        il.Append(Lf);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Ret));
    }

    // private static bool IsLocalAttack(BeEntity a)
    // {
    //     if (a == null) return false;
    //     BeActor la = LocalActor(); if (la == null) return false;
    //     if (a == la) return true;                    // 本机玩家本体
    //     if (a is BeActor) return false;              // 其他玩家/宠物/召唤：非本机玩家本体，排除
    //     BeEntity top = a.GetTopOwner(a);             // 投射物/机制体：按 owner 链归属
    //     return top != null && top == la;
    // }
    static void BuildIsLocalAttack()
    {
        var ts = mod.TypeSystem;
        mIsAttack = NewMethod("IsLocalAttack", MethodAttributes.Private | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Boolean);
        mIsAttack.Parameters.Add(new ParameterDefinition("a", ParameterAttributes.None, tBeEntity));
        var la = new VariableDefinition(tBeActor);
        var top = new VariableDefinition(tBeEntity);
        var b = mIsAttack.Body; b.MaxStackSize = 8; b.InitLocals = true;
        b.Variables.Add(la); b.Variables.Add(top);
        var il = b.GetILProcessor();
        var Lnext = Instruction.Create(OpCodes.Nop);
        var Lf = Instruction.Create(OpCodes.Nop);

        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Call, mLocalActor));
        il.Append(Instruction.Create(OpCodes.Stloc, la));
        il.Append(Instruction.Create(OpCodes.Ldloc, la));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Ldloc, la));
        il.Append(Instruction.Create(OpCodes.Ceq));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lnext));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Ret));
        il.Append(Lnext);
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Isinst, tBeActor));
        il.Append(Instruction.Create(OpCodes.Brtrue, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, GetTopOwnerMethod()));
        il.Append(Instruction.Create(OpCodes.Stloc, top));
        il.Append(Instruction.Create(OpCodes.Ldloc, top));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldloc, top));
        il.Append(Instruction.Create(OpCodes.Ldloc, la));
        il.Append(Instruction.Create(OpCodes.Ceq));
        il.Append(Instruction.Create(OpCodes.Ret));
        il.Append(Lf);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Ret));
    }

    // public static int ScaleHurt(BeEntity self, int value, BeEntity attacker)
    //   try {
    //     Refresh();
    //     if (s_inv && IsLocalSelf(self)) return 0;                       // 无敌：正向伤害归零
    //     if (s_mult > 1 && value > 0 && IsLocalAttack(attacker)) {
    //        long v = (long)value * s_mult;
    //        if (v > 2000000000L) v = 2000000000;                        // long 防溢出
    //        return (int)v;
    //     }
    //     return value;
    //   } catch (Exception) { return value; }
    static void BuildScaleHurt()
    {
        var ts = mod.TypeSystem;
        mScale = NewMethod("ScaleHurt", MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Int32);
        mScale.Parameters.Add(new ParameterDefinition("self", ParameterAttributes.None, tBeEntity));
        mScale.Parameters.Add(new ParameterDefinition("value", ParameterAttributes.None, ts.Int32));
        mScale.Parameters.Add(new ParameterDefinition("attacker", ParameterAttributes.None, tBeEntity));
        var result = new VariableDefinition(ts.Int32);
        var prod = new VariableDefinition(ts.Int64);
        var b = mScale.Body; b.MaxStackSize = 8; b.InitLocals = true;
        b.Variables.Add(result); b.Variables.Add(prod);
        var il = b.GetILProcessor();

        var Lchk = Instruction.Create(OpCodes.Nop);
        var Lret = Instruction.Create(OpCodes.Nop);
        var Lcap = Instruction.Create(OpCodes.Nop);
        var Lend = Instruction.Create(OpCodes.Nop);
        var Ltry = Instruction.Create(OpCodes.Nop);
        var handler = Instruction.Create(OpCodes.Pop);

        il.Append(Ltry);
        il.Append(Instruction.Create(OpCodes.Call, mRefresh));
        il.Append(Instruction.Create(OpCodes.Ldarg_1));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Blt, Lret));   // value <= 0：非正向伤害不参与改写
        il.Append(Instruction.Create(OpCodes.Ldsfld, fInv));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lchk));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, mIsSelf));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lchk));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lchk);
        il.Append(Instruction.Create(OpCodes.Ldsfld, fMult));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Ble, Lret));
        il.Append(Instruction.Create(OpCodes.Ldarg_1));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Blt, Lret));
        il.Append(Instruction.Create(OpCodes.Ldarg_2));
        il.Append(Instruction.Create(OpCodes.Call, mIsAttack));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lret));
        il.Append(Instruction.Create(OpCodes.Ldarg_1));
        il.Append(Instruction.Create(OpCodes.Conv_I8));
        il.Append(Instruction.Create(OpCodes.Ldsfld, fMult));
        il.Append(Instruction.Create(OpCodes.Conv_I8));
        il.Append(Instruction.Create(OpCodes.Mul));
        il.Append(Instruction.Create(OpCodes.Stloc, prod));
        il.Append(Instruction.Create(OpCodes.Ldloc, prod));
        il.Append(Instruction.Create(OpCodes.Ldc_I8, (long)MaxScaled));
        il.Append(Instruction.Create(OpCodes.Bgt, Lcap));
        il.Append(Instruction.Create(OpCodes.Ldloc, prod));
        il.Append(Instruction.Create(OpCodes.Conv_I4));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lcap);
        il.Append(Instruction.Create(OpCodes.Ldc_I4, MaxScaled));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lret);
        il.Append(Instruction.Create(OpCodes.Ldarg_1));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(handler);
        il.Append(Instruction.Create(OpCodes.Ldarg_1));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));

        il.Append(Lend);
        il.Append(Instruction.Create(OpCodes.Ldloc, result));
        il.Append(Instruction.Create(OpCodes.Ret));

        b.ExceptionHandlers.Add(new ExceptionHandler(ExceptionHandlerType.Catch)
        { CatchType = tExc, TryStart = Ltry, TryEnd = handler, HandlerStart = handler, HandlerEnd = Lend });
    }

    // public static bool BlockHpLoss(BeEntity e)  → s_inv && IsLocalSelf(e)
    static void BuildBlockHpLoss()
    {
        var ts = mod.TypeSystem;
        mBlockHp = NewMethod("BlockHpLoss", MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Boolean);
        mBlockHp.Parameters.Add(new ParameterDefinition("e", ParameterAttributes.None, tBeEntity));
        var result = new VariableDefinition(ts.Boolean);
        var b = mBlockHp.Body; b.MaxStackSize = 8; b.InitLocals = true;
        b.Variables.Add(result);
        var il = b.GetILProcessor();
        var Lf = Instruction.Create(OpCodes.Nop);
        var Lend = Instruction.Create(OpCodes.Nop);
        var Ltry = Instruction.Create(OpCodes.Nop);
        var handler = Instruction.Create(OpCodes.Pop);

        il.Append(Ltry);
        il.Append(Instruction.Create(OpCodes.Call, mRefresh));
        il.Append(Instruction.Create(OpCodes.Ldsfld, fInv));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, mIsSelf));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(Lf);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(handler);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(Lend);
        il.Append(Instruction.Create(OpCodes.Ldloc, result));
        il.Append(Instruction.Create(OpCodes.Ret));

        b.ExceptionHandlers.Add(new ExceptionHandler(ExceptionHandlerType.Catch)
        { CatchType = tExc, TryStart = Ltry, TryEnd = handler, HandlerStart = handler, HandlerEnd = Lend });
    }

    // public static bool SkillLocal(BeSkill s)
    //   → s_inf && s != null && s.owner != null && IsLocalSelf(s.owner)
    static void BuildSkillLocal()
    {
        var ts = mod.TypeSystem;
        mSkillLocal = NewMethod("SkillLocal", MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig, ts.Boolean);
        mSkillLocal.Parameters.Add(new ParameterDefinition("s", ParameterAttributes.None, tBeSkill));
        var result = new VariableDefinition(ts.Boolean);
        var o = new VariableDefinition(tBeActor);
        var b = mSkillLocal.Body; b.MaxStackSize = 8; b.InitLocals = true;
        b.Variables.Add(result); b.Variables.Add(o);
        var il = b.GetILProcessor();
        var Lf = Instruction.Create(OpCodes.Nop);
        var Lend = Instruction.Create(OpCodes.Nop);
        var Ltry = Instruction.Create(OpCodes.Nop);
        var handler = Instruction.Create(OpCodes.Pop);

        il.Append(Ltry);
        il.Append(Instruction.Create(OpCodes.Call, mRefresh));
        il.Append(Instruction.Create(OpCodes.Ldsfld, fInf));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldarg_0));
        il.Append(Instruction.Create(OpCodes.Call, GetSkillOwnerGetter()));
        il.Append(Instruction.Create(OpCodes.Stloc, o));
        il.Append(Instruction.Create(OpCodes.Ldloc, o));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldloc, o));
        il.Append(Instruction.Create(OpCodes.Call, mIsSelf));
        il.Append(Instruction.Create(OpCodes.Brfalse, Lf));
        il.Append(Instruction.Create(OpCodes.Ldc_I4_1));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(Lf);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(handler);
        il.Append(Instruction.Create(OpCodes.Ldc_I4_0));
        il.Append(Instruction.Create(OpCodes.Stloc, result));
        il.Append(Instruction.Create(OpCodes.Leave, Lend));
        il.Append(Lend);
        il.Append(Instruction.Create(OpCodes.Ldloc, result));
        il.Append(Instruction.Create(OpCodes.Ret));

        b.ExceptionHandlers.Add(new ExceptionHandler(ExceptionHandlerType.Catch)
        { CatchType = tExc, TryStart = Ltry, TryEnd = handler, HandlerStart = handler, HandlerEnd = Lend });
    }

    // ────────────────────────────────────────────────────────────
    //  挂点
    // ────────────────────────────────────────────────────────────

    // a) BeEntity.DoHurt：方法头（attribute==null 检查之前；int num=value 之前）
    //    value = ScaleHurt(this, value, attacker)
    //      ldarg.0 / ldarg.1 / ldarg attacker / call ScaleHurt / starg value
    static bool PatchDoHurt()
    {
        var md = tBeEntity.Methods.FirstOrDefault(x => x.Name == "DoHurt" && x.Parameters.Count == 6 && x.HasThis);
        if (md == null || !md.HasBody) { Console.Error.WriteLine("MISS BeEntity.DoHurt(6)"); return false; }
        var valueParam = md.Parameters[0];
        var attackerParam = md.Parameters[3];
        var il = md.Body.GetILProcessor();
        var first = md.Body.Instructions[0];
        il.InsertBefore(first, Instruction.Create(OpCodes.Ldarg_0));
        il.InsertBefore(first, Instruction.Create(OpCodes.Ldarg_1));
        il.InsertBefore(first, Instruction.Create(OpCodes.Ldarg, attackerParam));
        il.InsertBefore(first, Instruction.Create(OpCodes.Call, mScale));
        il.InsertBefore(first, Instruction.Create(OpCodes.Starg, valueParam));
        Console.WriteLine("SITE BeEntity.DoHurt value=param0 attacker=param3 (+5 insns)");
        return true;
    }

    // b) BeEntityData.OnHPChange：方法头
    //      if (value < 0 && BlockHpLoss(owner)) return;
    //      ldarg.1 / ldc.i4.0 / bge CONT / ldarg.0 / call get_owner / call BlockHpLoss / brfalse CONT / ret
    //    选 OnHPChange 而非 DoHPChange 的理由：DoHurt 直接调 attribute.OnHPChange(-num)
    //      （BeEntity.cs:4178）**不经过** DoHPChange；DoReduce 走 DoHPChange（BeEntity.cs:4524）。
    //      OnHPChange 是唯一同时覆盖这两条路径的收敛点。
    static bool PatchOnHPChange()
    {
        var t = FindType(mod, "BeEntityData");
        if (t == null) { Console.Error.WriteLine("MISS BeEntityData"); return false; }
        var md = t.Methods.FirstOrDefault(x => x.Name == "OnHPChange" && x.Parameters.Count == 1 && x.HasThis);
        if (md == null || !md.HasBody) { Console.Error.WriteLine("MISS BeEntityData.OnHPChange(1)"); return false; }
        var getOwner = t.Methods.FirstOrDefault(x => x.Name == "get_owner" && x.Parameters.Count == 0 && !x.IsStatic);
        if (getOwner == null) { Console.Error.WriteLine("MISS BeEntityData.get_owner"); return false; }
        var il = md.Body.GetILProcessor();
        var cont = md.Body.Instructions[0];
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldarg_1));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldc_I4_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Bge, cont));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldarg_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Call, getOwner));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Call, mBlockHp));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Brfalse, cont));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ret));
        Console.WriteLine("SITE BeEntityData.OnHPChange (+7 insns)");
        return true;
    }

    // c) BeSkill.StartCoolDown：方法头 → SkillLocal(this) 时 early-return
    static bool PatchStartCoolDown()
    {
        var md = tBeSkill.Methods.FirstOrDefault(x => x.Name == "StartCoolDown" && x.Parameters.Count == 0 && x.HasThis);
        if (md == null || !md.HasBody) { Console.Error.WriteLine("MISS BeSkill.StartCoolDown"); return false; }
        var il = md.Body.GetILProcessor();
        var cont = md.Body.Instructions[0];
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldarg_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Call, mSkillLocal));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Brfalse, cont));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ret));
        Console.WriteLine("SITE BeSkill.StartCoolDown (+4 insns)");
        return true;
    }

    // d) BeSkill.get_isCooldown：方法头 → SkillLocal(this) 时恒 false
    static bool PatchIsCooldown()
    {
        var md = tBeSkill.Methods.FirstOrDefault(x => x.Name == "get_isCooldown" && x.Parameters.Count == 0 && x.HasThis);
        if (md == null || !md.HasBody) { Console.Error.WriteLine("MISS BeSkill.get_isCooldown"); return false; }
        var il = md.Body.GetILProcessor();
        var cont = md.Body.Instructions[0];
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldarg_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Call, mSkillLocal));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Brfalse, cont));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldc_I4_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ret));
        Console.WriteLine("SITE BeSkill.get_isCooldown (+5 insns)");
        return true;
    }

    // e) BeSkill.GetMPCost：方法头 → SkillLocal(this) 时返回 0（覆盖 NO_MP 门控与扣蓝）
    static bool PatchGetMPCost()
    {
        var md = tBeSkill.Methods.FirstOrDefault(x => x.Name == "GetMPCost" && x.Parameters.Count == 0 && x.HasThis);
        if (md == null || !md.HasBody) { Console.Error.WriteLine("MISS BeSkill.GetMPCost"); return false; }
        var il = md.Body.GetILProcessor();
        var cont = md.Body.Instructions[0];
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldarg_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Call, mSkillLocal));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Brfalse, cont));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ldc_I4_0));
        il.InsertBefore(cont, Instruction.Create(OpCodes.Ret));
        Console.WriteLine("SITE BeSkill.GetMPCost (+5 insns)");
        return true;
    }

    static TypeDefinition FindType(ModuleDefinition m, string name)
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
