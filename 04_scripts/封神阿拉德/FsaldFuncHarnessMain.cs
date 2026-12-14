// ================================================================
//  FsaldFuncHarnessMain.cs — 真值表启动器：用本地 CLR 实际执行克隆出的
//  FsaldBridge IL，验证三条功能的判定矩阵（不依赖 Unity / 不依赖设备）。
//
//  编译：csc /r:FsaldFuncTest.dll /out:FsaldFuncRun.exe FsaldFuncHarnessMain.cs
//  退出码：0 全部通过 / 1 有 FAIL
// ================================================================
using System;
using System.Reflection;

public static class FsaldFuncHarnessMain
{
    static int pass = 0, fail = 0;
    const uint V = 1u << 16;

    static void Eq(string what, object got, object want)
    {
        bool ok = (got == null && want == null) || (got != null && got.Equals(want));
        if (ok) pass++;
        else { fail++; Console.WriteLine("FAIL " + what + " got=" + got + " want=" + want); }
    }

    static void SetPriv(string name, object v)
    {
        var f = typeof(FsaldBridge).GetField(name, BindingFlags.NonPublic | BindingFlags.Static);
        if (f == null) { Console.WriteLine("FAIL field " + name + " missing"); fail++; return; }
        f.SetValue(null, v);
    }
    static void ResetCache()
    {
        SetPriv("s_init", false);
        SetPriv("s_broken", false);
        SetPriv("s_mult", 1);
        SetPriv("s_inv", false);
        SetPriv("s_inf", false);
        FakeCfg.Calls = 0;
    }
    static void SetCfg(uint raw) { FakeCfg.Raw = raw; ResetCache(); }

    public static int Main()
    {
        // ── 角色 ──
        var local = new BeActor();
        var other = new BeActor();
        var pet = new BeActor(); pet.owner = local;              // 本机玩家的宠物（BeActor）
        var projLocal = new BeEntity(); projLocal.owner = local; // 本机玩家的投射物（非 BeActor）
        var projOther = new BeEntity(); projOther.owner = other;
        var bp = new BattlePlayer(); bp.playerActor = local;
        var bm = new BattleMain(); bm.localPlayer = bp;
        BattleMain.instance = bm;

        var skillLocal = new BeSkill(); skillLocal.owner = local;
        var skillOther = new BeSkill(); skillOther.owner = other;
        var skillNoOwner = new BeSkill();

        const uint C0 = 0u;
        const uint C1 = V | (1u << 8);
        const uint C2 = V | (5u << 8);
        const uint C3 = V | (100u << 8);
        const uint C4 = V | (5u << 8) | 1u;
        const uint C5 = V | (1u << 8) | 1u;
        const uint C6 = V | (1u << 8) | 2u;
        const uint C7 = V | (7u << 8) | 3u;
        const uint C8 = (2u << 16) | (50u << 8);
        const uint C9 = V;
        const uint C10 = V | (101u << 8);
        const uint C11 = V | (10u << 8) | 4u;

        // ── 伤害倍率 / 无敌（DoHurt 头部变换）──
        SetCfg(C2);
        Eq("C2 dmg local attacker 100 -> 500", FsaldBridge.ScaleHurt(other, 100, local), 500);
        Eq("C2 other attacker 100 -> 100", FsaldBridge.ScaleHurt(other, 100, other), 100);
        Eq("C2 local projectile 100 -> 500", FsaldBridge.ScaleHurt(other, 100, projLocal), 500);
        Eq("C2 remote projectile 100 -> 100", FsaldBridge.ScaleHurt(other, 100, projOther), 100);
        Eq("C2 local pet(BeActor) 100 -> 100 (宠物不纳入)", FsaldBridge.ScaleHurt(other, 100, pet), 100);
        Eq("C2 null attacker 100 -> 100", FsaldBridge.ScaleHurt(other, 100, null), 100);
        Eq("C2 value 0 -> 0", FsaldBridge.ScaleHurt(other, 0, local), 0);
        Eq("C2 value -30 -> -30 (非正向不改写)", FsaldBridge.ScaleHurt(other, -30, local), -30);
        Eq("C2 int.MaxValue -> clamp 2000000000", FsaldBridge.ScaleHurt(other, int.MaxValue, local), 2000000000);

        SetCfg(C3);
        Eq("C3 mult100 * 30e6 -> clamp 2000000000", FsaldBridge.ScaleHurt(other, 30000000, local), 2000000000);

        SetCfg(C5);
        Eq("C5 inv self=local 100 -> 0", FsaldBridge.ScaleHurt(local, 100, other), 0);
        Eq("C5 inv self=other 100 -> 100", FsaldBridge.ScaleHurt(other, 100, other), 100);
        Eq("C5 inv self=local -30 -> -30 (治疗不误伤)", FsaldBridge.ScaleHurt(local, -30, local), -30);

        SetCfg(C4);
        Eq("C4 inv优先：self=local 100 -> 0", FsaldBridge.ScaleHurt(local, 100, local), 0);
        Eq("C4 self=other 100 -> 500", FsaldBridge.ScaleHurt(other, 100, local), 500);

        SetCfg(C7);
        Eq("C7 inv self=local -> 0", FsaldBridge.ScaleHurt(local, 100, local), 0);
        Eq("C7 mult7 self=other -> 700", FsaldBridge.ScaleHurt(other, 100, local), 700);

        SetCfg(C1);
        Eq("C1 mult=1 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);

        SetCfg(C0);
        Eq("C0 raw=0 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        SetCfg(C8);
        Eq("C8 版本!=1 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        SetCfg(C9);
        Eq("C9 mult=0 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        SetCfg(C10);
        Eq("C10 mult=101 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        SetCfg(C11);
        Eq("C11 保留位非0 中性 -> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);

        // ── 无敌旁路（OnHPChange 负 delta 拦截）──
        SetCfg(C5);
        Eq("C5 BlockHpLoss(local) = true", FsaldBridge.BlockHpLoss(local), true);
        Eq("C5 BlockHpLoss(other) = false", FsaldBridge.BlockHpLoss(other), false);
        Eq("C5 BlockHpLoss(null) = false", FsaldBridge.BlockHpLoss(null), false);
        SetCfg(C2);
        Eq("C2 inv off BlockHpLoss(local) = false", FsaldBridge.BlockHpLoss(local), false);

        // ── 无限技能（无CD/无限蓝同一开关）──
        SetCfg(C6);
        Eq("C6 SkillLocal(local skill) = true", FsaldBridge.SkillLocal(skillLocal), true);
        Eq("C6 SkillLocal(other skill) = false", FsaldBridge.SkillLocal(skillOther), false);
        Eq("C6 SkillLocal(no owner) = false", FsaldBridge.SkillLocal(skillNoOwner), false);
        Eq("C6 SkillLocal(null) = false", FsaldBridge.SkillLocal(null), false);
        SetCfg(C1);
        Eq("C1 inf off SkillLocal(local) = false", FsaldBridge.SkillLocal(skillLocal), false);
        SetCfg(C7);
        Eq("C7 inf on SkillLocal(local) = true", FsaldBridge.SkillLocal(skillLocal), true);
        SetCfg(C8);
        Eq("C8 版本不符 SkillLocal(local) = false", FsaldBridge.SkillLocal(skillLocal), false);

        // ── null 安全（BattleMain 缺失/局部链断裂）──
        SetCfg(C2);
        BattleMain.instance = null;
        Eq("no BattleMain -> ScaleHurt 不变", FsaldBridge.ScaleHurt(other, 100, local), 100);
        Eq("no BattleMain -> SkillLocal false", FsaldBridge.SkillLocal(skillLocal), false);
        BattleMain.instance = bm;
        bm.localPlayer = null;
        ResetCache();
        Eq("no localPlayer -> ScaleHurt 不变", FsaldBridge.ScaleHurt(other, 100, local), 100);
        bm.localPlayer = bp;
        bp.playerActor = null;
        ResetCache();
        Eq("playerActor null -> ScaleHurt 不变", FsaldBridge.ScaleHurt(other, 100, local), 100);
        bp.playerActor = local;

        // ── 200ms 缓存：热路径不反复 P/Invoke ──
        SetCfg(C2);
        int acc = 0;
        for (int i = 0; i < 5000; i++) acc += FsaldBridge.ScaleHurt(other, 1, local);
        Eq("cache: 5000 次调用 native 读取次数 <=2", FakeCfg.Calls <= 2, true);
        Eq("cache: 5000 次结果全部 =5", acc, 25000);
        Console.WriteLine("INFO native_reads_for_5000_calls=" + FakeCfg.Calls);

        // ── 缺库/抛异常：探测一次即永久中性，不反复抛 ──
        ResetCache();
        FakeCfg.ThrowOnRead = true;
        FakeCfg.Raw = C2;
        Eq("native 抛异常 -> 中性 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        Eq("native 抛异常 -> 只探测 1 次", FakeCfg.Calls, 1);
        FakeCfg.ThrowOnRead = false;
        FakeCfg.Calls = 0;
        Eq("恢复正常后仍中性（不重探）-> 100", FsaldBridge.ScaleHurt(other, 100, local), 100);
        Eq("恢复正常后 native 读取次数 = 0", FakeCfg.Calls, 0);
        Eq("broken 状态下 SkillLocal = false", FsaldBridge.SkillLocal(skillLocal), false);

        Console.WriteLine("HARNESS_RUN pass=" + pass + " fail=" + fail);
        return fail == 0 ? 0 : 1;
    }
}
