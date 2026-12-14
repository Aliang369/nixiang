// ================================================================
//  FsaldBridgeReference.cs — 封神阿拉德 功能补丁「桥接语义参考实现」
//
//  用途：这是 FsaldFuncPatcher.cs 用 Cecil 手写 IL 的**语义权威**（单一事实来源）。
//        本文件不参与装机、不引用游戏程序集；只描述三条功能的判定策略，
//        供人工评审与 FsaldBridgeRefTest.cs 的离线真值表测试使用。
//
//  与注入 IL 的对应关系（方法名一一对应）：
//      Decode          ↔ FsaldBridge.Refresh 的位解码段
//      Normalize       ↔ FsaldBridge.Refresh 的中性回退段
//      ScaleDamage     ↔ FsaldBridge.ScaleHurt
//      ShouldBlockHp   ↔ FsaldBridge.BlockHpLoss（是否拦截负 delta）
//      SkillOverride   ↔ FsaldBridge.SkillLocal（无CD/无限蓝是否生效）
//
//  位编码（与 mod菜单/.../jni/Games/FsaldMod.h 的 FSALD_CFG_ABI_VERSION=1 对齐）：
//      bits[31:16] = 接口版本（必须 == 1）
//      bits[15:8]  = 伤害倍率（1..100；1 = 中性）
//      bit0        = 无敌
//      bit1        = 无限技能（无CD + 无限蓝 同一开关）
//      bits[7:2]   = 保留（必须 0，非 0 视为未知版本 → 中性）
//
//  任何异常字段 → 中性默认（倍率 1、两开关关）。缺库/缺符号同样中性。
// ================================================================
using System;

namespace FsaldBridgeSpec
{
    public struct Cfg
    {
        public bool Ok;      // false = 未连接/异常字段 → 中性默认
        public int  Mult;    // 1..100
        public bool Inv;
        public bool Inf;
        public uint Raw;
        public uint Version;
    }

    public static class Spec
    {
        public const uint AbiVersion = 1u;
        public const uint ReservedMask = 0x000000FCu; // bits[7:2]
        public const int  MaxScaled  = 2000000000;    // int32 安全上限

        public static Cfg Decode(uint raw)
        {
            var c = new Cfg();
            c.Raw = raw;
            c.Version = raw >> 16;
            c.Mult = (int)((raw >> 8) & 0xFFu);
            c.Inv = (raw & 1u) != 0u;
            c.Inf = ((raw >> 1) & 1u) != 0u;
            c.Ok = true;
            return c;
        }

        // 异常字段判定 + 中性回退（与注入 IL 的 Refresh 一致）
        public static Cfg Normalize(Cfg c)
        {
            if (c.Version != AbiVersion) return Neutral();
            if (c.Mult < 1 || c.Mult > 100) return Neutral();
            if ((c.Raw & ReservedMask) != 0u) return Neutral();
            return c;
        }

        public static Cfg Neutral()
        {
            var n = new Cfg();
            n.Ok = false; n.Mult = 1; n.Inv = false; n.Inf = false; n.Version = 0; n.Raw = 0;
            return n;
        }

        public static Cfg FromRaw(uint raw)
        {
            return Normalize(Decode(raw));
        }

        // 伤害倍率 + 无敌（DoHurt 头部的 value 变换）
        //   inv  && this 是本机玩家          -> 0        （正向伤害归零）
        //   mult > 1 && value > 0 && 攻击者归属本机 -> min(value*mult, MaxScaled)
        //   否则                              -> value 不变
        public static int ScaleDamage(Cfg c, bool selfIsLocal, bool attackerIsLocal, int value)
        {
            if (value <= 0) return value;             // 非正向（0/治疗/负值）一律不改写
            if (c.Inv && selfIsLocal) return 0;
            if (c.Mult > 1 && value > 0 && attackerIsLocal)
            {
                long v = (long)value * (long)c.Mult;
                if (v > MaxScaled) return MaxScaled;
                return (int)v;
            }
            return value;
        }

        // 无敌旁路：OnHPChange 收到负 delta 时是否丢弃
        public static bool ShouldBlockHp(Cfg c, bool ownerIsLocal, int delta)
        {
            return c.Inv && ownerIsLocal && delta < 0;
        }

        // 无限技能：无CD + 无限蓝（同一开关）
        public static bool SkillOverride(Cfg c, bool skillOwnerIsLocal)
        {
            return c.Inf && skillOwnerIsLocal;
        }
    }
}
