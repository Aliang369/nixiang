// FsaldCfgReader — 封神阿拉德 native 配置快照 只读托管读取层（v1）
//
// 合同（与 native C ABI 对齐：FsaldMod.h FSALD_CFG_ABI_VERSION=1）：
//   native: uint32_t Fsald_ConfigSnapshotBits(void)  [cdecl, "libstarry_magic.so"]
//   位编码：bits[31:16]=接口版本(=1)；bits[15:8]=伤害倍率(1..100)；
//           bit0=无敌；bit1=无限技能；bits[7:2]=保留(必须 0)
//
// 边界（如实）：
//   * 只读；不改配置、不读游戏内存、不触授权状态、不绕过功能锁；
//   * 未接入任何游戏业务方法（本轮无调用点）；
//   * "未连接"= 缺库/缺符号/版本不匹配/保留位非零/倍率越界 → 返回中性默认
//     （倍率 1、两开关关），并保留 Raw 便于诊断；
//   * 不在每帧刷日志；本层无日志输出（调用方自行决定）。
using System;
using System.Runtime.InteropServices;

namespace FsaldBridge
{
    public static class FsaldCfgSnapshot
    {
        public const uint CfgVersion = 1u;
        public const uint NativeLibVersionExpect = 1u; // 与 FSALD_CFG_ABI_VERSION 对齐
        public const uint ReservedMask = 0x000000FCu;  // bits[7:2]

        [DllImport("libstarry_magic.so", EntryPoint = "Fsald_ConfigSnapshotBits",
                   CallingConvention = CallingConvention.Cdecl)]
        private static extern uint Native_ConfigSnapshotBits();

        public sealed class Snapshot
        {
            public bool Connected;      // false = 未连接（异常字段 → 中性默认）
            public bool UsedNeutral;    // true = 因异常字段回退中性默认
            public uint Raw;            // 原始位编码（未连接时 0）
            public uint Version;
            public int  Dmg;            // 1..100（中性 1）
            public bool Inv;
            public bool Inf;
            public bool UnknownVersion;
            public bool InvalidMult;
            public bool UnknownRetained;
        }

        // 纯解析：只做位解码与异常字段标记，不改状态、不做中性回退。
        public static Snapshot Parse(uint raw)
        {
            var s = new Snapshot();
            s.Raw = raw;
            s.Version = raw >> 16;
            s.Dmg = (int)((raw >> 8) & 0xFFu);
            s.Inv = (raw & 1u) != 0u;
            s.Inf = ((raw >> 1) & 1u) != 0u;
            s.UnknownVersion = s.Version != NativeLibVersionExpect;
            s.InvalidMult = s.Dmg < 1 || s.Dmg > 100;
            s.UnknownRetained = (raw & ReservedMask) != 0u;
            return s;
        }

        // 策略：任一异常字段 → 未连接 + 中性默认；否则透传解析结果。
        public static Snapshot Normalize(Snapshot s)
        {
            bool bad = s.UnknownVersion || s.InvalidMult || s.UnknownRetained;
            if (!bad) { s.Connected = true; s.UsedNeutral = false; return s; }
            var n = new Snapshot();
            n.Connected = false; n.UsedNeutral = true;
            n.Raw = s.Raw; n.Version = s.Version;
            n.UnknownVersion = s.UnknownVersion; n.InvalidMult = s.InvalidMult; n.UnknownRetained = s.UnknownRetained;
            n.Dmg = 1; n.Inv = false; n.Inf = false;
            return n;
        }

        // 实际 P/Invoke 读取 + 解析 + 策略。缺库/缺符号 → 未连接 + 中性默认。
        public static Snapshot Read()
        {
            uint raw;
            try { raw = Native_ConfigSnapshotBits(); }
            catch (DllNotFoundException) { return Neutral(0); }
            catch (EntryPointNotFoundException) { return Neutral(0); }
            return Normalize(Parse(raw));
        }

        private static Snapshot Neutral(uint raw)
        {
            var s = new Snapshot();
            s.Connected = false; s.UsedNeutral = true; s.Raw = raw;
            s.Version = 0; s.Dmg = 1; s.Inv = false; s.Inf = false;
            return s;
        }
    }
}
