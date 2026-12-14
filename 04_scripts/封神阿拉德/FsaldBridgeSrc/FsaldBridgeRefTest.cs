// ================================================================
//  FsaldBridgeRefTest.cs — FsaldBridgeReference 的真值表自测（离线，无游戏依赖）
//  用法：csc /out:FsaldBridgeRefTest.exe FsaldBridgeReference.cs FsaldBridgeRefTest.cs && FsaldBridgeRefTest.exe
//  退出码 0 = 全部通过。
// ================================================================
using System;
using FsaldBridgeSpec;

public static class FsaldBridgeRefTest
{
    static int fail = 0;

    static void Eq(string what, object got, object want)
    {
        bool ok = (got == null && want == null) || (got != null && got.Equals(want));
        if (ok) { Console.WriteLine("PASS " + what + " = " + got); }
        else { Console.WriteLine("FAIL " + what + " got=" + got + " want=" + want); fail++; }
    }

    public static int Main()
    {
        // ---------- 位解码 / 中性回退 ----------
        Eq("raw=0 -> neutral.mult", Spec.FromRaw(0u).Mult, 1);
        Eq("raw=0 -> neutral.ok", Spec.FromRaw(0u).Ok, false);

        uint good = (1u << 16) | (50u << 8) | 0x1u | 0x2u;
        var g = Spec.FromRaw(good);
        Eq("good.ok", g.Ok, true);
        Eq("good.version", g.Version, 1u);
        Eq("good.mult", g.Mult, 50);
        Eq("good.inv", g.Inv, true);
        Eq("good.inf", g.Inf, true);

        Eq("version!=1 -> neutral", Spec.FromRaw((2u << 16) | (50u << 8)).Ok, false);
        Eq("mult=0 -> neutral", Spec.FromRaw((1u << 16) | 0u << 8).Ok, false);
        Eq("mult=101 -> neutral", Spec.FromRaw((1u << 16) | (101u << 8)).Ok, false);
        Eq("reserved bit2 -> neutral", Spec.FromRaw((1u << 16) | (10u << 8) | 4u).Ok, false);

        // 倍率 1..100 × 开关 4 组合全枚举
        int cells = 0, bad = 0;
        for (int mult = 1; mult <= 100; mult++)
        {
            for (int sw = 0; sw < 4; sw++)
            {
                uint raw = (1u << 16) | ((uint)mult << 8) | (uint)sw;
                var c = Spec.FromRaw(raw);
                bool ok = c.Ok && c.Mult == mult && c.Inv == ((sw & 1) != 0) && c.Inf == ((sw & 2) != 0);
                cells++; if (!ok) bad++;
            }
        }
        Eq("matrix decode 400/400", bad, 0);
        Eq("matrix cells", cells, 400);

        // ---------- ScaleDamage ----------
        var on5 = Spec.FromRaw((1u << 16) | (5u << 8));
        var on5inv = Spec.FromRaw((1u << 16) | (5u << 8) | 1u);
        var invOnly = Spec.FromRaw((1u << 16) | (1u << 8) | 1u);

        Eq("dmg: local attacker x5", Spec.ScaleDamage(on5, false, true, 100), 500);
        Eq("dmg: remote attacker no change", Spec.ScaleDamage(on5, false, false, 100), 100);
        Eq("dmg: local self taken no change (mult on, inv off)", Spec.ScaleDamage(on5, true, false, 100), 100);
        Eq("dmg: inv on + self local -> 0", Spec.ScaleDamage(invOnly, true, true, 100), 0);
        Eq("dmg: inv on + self remote -> not zeroed (heals untouched)", Spec.ScaleDamage(invOnly, false, false, -30), -30);
        Eq("dmg: inv on + self local + negative -> 不改写（治疗不误伤）", Spec.ScaleDamage(invOnly, true, true, -30), -30);
        Eq("dmg: mult on + value 0 unchanged", Spec.ScaleDamage(on5inv, true, true, 0), 0);
        Eq("dmg: mult on + negative value unchanged", Spec.ScaleDamage(on5inv, false, true, -30), -30);
        Eq("dmg: inv on + self local + 0 -> 0（无伤害可归零）", Spec.ScaleDamage(invOnly, true, true, 0), 0);
        Eq("dmg: overflow clamp", Spec.ScaleDamage(Spec.FromRaw((1u << 16) | (100u << 8)), false, true, 1000000000), Spec.MaxScaled);
        Eq("dmg: 1e9*2 == MaxScaled 恰好不截断", Spec.ScaleDamage(Spec.FromRaw((1u << 16) | (2u << 8)), false, true, 1000000000), 2000000000);
        Eq("dmg: neutral cfg no change", Spec.ScaleDamage(Spec.Neutral(), false, true, 100), 100);

        // ---------- ShouldBlockHp ----------
        Eq("hp: inv + local + negative -> block", Spec.ShouldBlockHp(invOnly, true, -7), true);
        Eq("hp: inv + local + positive -> no block (heal)", Spec.ShouldBlockHp(invOnly, true, 7), false);
        Eq("hp: inv + local + zero -> no block", Spec.ShouldBlockHp(invOnly, true, 0), false);
        Eq("hp: inv + remote + negative -> no block", Spec.ShouldBlockHp(invOnly, false, -7), false);
        Eq("hp: inv off + local + negative -> no block", Spec.ShouldBlockHp(on5, true, -7), false);

        // ---------- SkillOverride ----------
        var infOn = Spec.FromRaw((1u << 16) | (1u << 8) | 2u);
        Eq("skill: inf + local -> override", Spec.SkillOverride(infOn, true), true);
        Eq("skill: inf + remote -> no override", Spec.SkillOverride(infOn, false), false);
        Eq("skill: inf off + local -> no override", Spec.SkillOverride(on5, true), false);
        Eq("skill: neutral -> no override", Spec.SkillOverride(Spec.Neutral(), true), false);

        Console.WriteLine(fail == 0 ? "REF_TEST PASS" : "REF_TEST FAIL errs=" + fail);
        return fail == 0 ? 0 : 1;
    }
}
