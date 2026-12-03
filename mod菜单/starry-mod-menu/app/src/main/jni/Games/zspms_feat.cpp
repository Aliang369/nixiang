/* ================================================================
 *  战双帕弥什 4.9.1（com.kurogame.haru.hero）— 功能 so（热装载版 · 第十四轮 v19 生命抬升版）
 *
 *  装载链：Cargo -> System.load(libstarry_magic.so 净底座) -> 命令通道 ->
 *          load /data/data/<pkg>/code_cache/starry/zspms_feat_vN.so
 *          -> dlopen + dlsym(zspms_patch_entry) -> 装钩
 *
 *  第六轮两条硬结论（本轮实现依据）：
 *    1) 净底座后，APK 内不再装任何钩子 —— 本 so 是唯一实现，probe 模式即真装钩；
 *    2) 无敌主路径换实现：不再默认钩 XDamageManager.ProcessDamage/20。
 *       boss 关崩溃（pc 落在 NpcManager.Hash 遍历循环内）与本钩同现，且本钩在
 *       houdini 上属于高频路径写入，先摘掉止损。
 *
 *  挂点（默认装载，随 200ms tick 读取文件开关）：
 *    XDamageManager.CheckDamageValid/3   ← 无敌主路径：受击方为我方 ⇒ 伤害数值写 0 后走原函数
 *    XNpc.OnLifeChange/2                 ← 无敌兜底（源头拦截，不调原函数）+ 秒杀 + 生命快照
 *    XNpc.TryDie/3                       ← 无敌：不让我方进入死亡流程
 *    XFightResultDataFormatter.Serialize/4 ← 结算上报体对齐（满血时才清承伤三项）
 *  可选（仅 feat_mode 含 pd 时装载，用于 A/B 复现崩溃）：
 *    XDamageManager.ProcessDamage/20     ← 第三/四轮主路径，已降级为可选
 *
 *  开关（files/zspms/）：
 *    imm_on / kill_on / energy_on = 1 开、0 关（净底座同一份文件互写）
 *    feat_mode = off | probe（默认）| force | force:A,B | 追加标记 pd / nocdv
 *                pd    = 额外装 ProcessDamage（A/B）
 *                nocdv = 不装 CheckDamageValid（对照）
 *    feat_unload = 存在即卸钩退出（换版本前写）
 *
 *  第七轮 v9 新增（只加取证，不改任何游戏状态）：
 *    XFight.RecordHashCode/0       ← 逐帧摘要调用计数（两关对比"帧序列长度"）
 *    XFightOnlineManager.DoCheck/2 ← 上行 (frame,hash) 计数（离线关恒 0 即为判定依据）
 *    HookResultSerialize 内无条件 dump：XFightResultData 前 0x180 字节 + @0xd0 帧哈希容器
 *      （list.size / items.length / 前若干条 entry），两关各抓一份做对比。
 *  用法：feat_mode=probe 即可拿到结算 dump（只在 Serialize 里跑，一局一次）；
 *        要额外拿「逐帧摘要/上行计数」再加 ev 标记（feat_mode=probe:ev）——
 *        RecordHashCode 在每帧热路径上，houdini 下有崩溃史，故默认不装。
 *
 *  第八轮 v10（甲方案：判我方后不再返回 false，改为把伤害数值写 0 再走原函数）：
 *    原因：CDV 的 false 出口只有 a3@0x60==0 一条，false 之后调用方 6 个点全跳纯尾块；
 *          v8 直接 return false 把 CDV 自带的无效收尾（清 ctx+0x18 / 两次分发 / 0x656d968）
 *          也跳过了，与游戏自判无效的行为不同，boss 关结算仍弹 (0)。
 *    改法：命中我方受击时，把 XDamageMagicContext 的 RealDamage/DamageNormal/
 *          DamageMagic 写 0（偏移由 metadata 按名解析；Additive 实测类型是
 *          XAttribAdditive[] 引用，不碰；解析不到或非数值类型的字段一律不清零），
 *          然后照常调用原函数 —— 管线按"0 伤害"产出合法记录；原函数自己判无效时，
 *          它自己的收尾也照常跑完。
 *    日志：CDV清零 行，前 10 次详细（含各字段旧值 + 原函数返回值），之后每 50 次一行计数。
 *
 *  第十二轮 v17（怪不攻击 / 定怪，两个独立开关）：
 *    XSkillGroupComponent.CastSkill/3   RVA 0x6441c50  ← 技能施放执行层（行为节点 DoCastSkill* 直接 BL 它）
 *    XSkillGroupComponent.CastSkill/5   RVA 0x644461c  ← 另一条施放执行层（DoCastSkillByNpc* 走它）
 *    XNpc.DoMove/5                      RVA 0x44b15d8  ← 移动指令唯一汇合点（行为节点 DoMove* + MoveToPosition 都 BL 它）
 *    XNpc.SetFightTarget/1              RVA 0x44ad3f0  ← 索敌写入点（仅 feat_mode 含 tgt 时装，默认不装）
 *    四个挂点都按「self 上的阵营位」（XNpc.Camp@0x54 & 2）过滤，只拦敌方；返回值按反汇编：全是 bool，
 *    拒绝即 return false（未施放/未移动），我方与友军原样透传。
 *    开关：stopatk_on（只禁攻击） / freeze_on（攻击+移动+可选索敌）互不依赖，可同时开。
 *  日志纪律：所有计数型日志都限频（前 N 条 + 每 100/200 条一条），心跳 5s 一条。
 *
 *  第十四轮 v19（本轮唯一变量：生命抬升 lifeboost）：
 *    做法：每 200ms 在已锁定的我方 Life 元素上，把 max(+0x1c) 与 value(+0x18) 一起抬到
 *          999999（先 max 后 value，避免 value>max 的中间态）。
 *    依据：Life = Attrib[0]，**不在 XNpc.Hash 内**（静态实证 0x44bc82c 跳过 Attrib[0]）
 *          ⇒ 改生命不破逐帧哈希；剩余唯一风险＝服务端对我方生命的独立对账 ⇒ 只能实测结算裁决。
 *    开关：lifeboost_on（文件缺失＝默认开）且 inv_on=1 才执行；不改任何其它行为。
 *    v14 的负向写入拦截（SetValue）本轮改为 lifeblock_on 显式开启，默认关 ——
 *    否则"抬生命"与"拦负向写入"两个变量叠加，结算结果无法归因。
 *    日志：首次抬升一条、之后每 50 次一条；被游戏写回（同一元素第二次抬升）单独计数并告警。
 * ================================================================ */
#include <android/log.h>
#include <dirent.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <string>

#include "Dobby/dobby.h"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

#define TAG "ZSPMS"
#ifndef ZSPMS_FV
#define ZSPMS_FV "FV1"
#endif
#define FV ZSPMS_FV
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

namespace fv {

const char* kVer = FV;
const char* kDefaultPkg = "com.kurogame.haru.hero";

std::atomic<bool> g_loaded{false};
/* 本进程是否已经跑过 entry：dlopen 同路径只会得到同一个实例，卸载后再 entry
 * 会往已 DobbyDestroy 的入口上二次装钩（2026-12-02 实测直接 SIGSEGV），
 * 因此换版本一律「卸钩 → 重启游戏 → 再 load」。 */
std::atomic<bool> g_everLoaded{false};
std::atomic<bool> g_unloadReq{false};
std::atomic<bool> g_inv{false};
std::atomic<bool> g_kill{false};
std::atomic<bool> g_energy{false};
std::atomic<uint64_t> g_player{0};
std::atomic<uint64_t> g_life{0};
std::atomic<int32_t> g_lifeVal{0};
std::atomic<int32_t> g_lifeMax{0};
/* v14：生命写入拦截（XAttrib.SetValue/1） */
std::atomic<uint64_t> g_lifeElem{0};       /* 我方 Life 元素 = [XNpc+0x168] + 0x20 + 1*0x24 */
std::atomic<uint64_t> g_writeLife{0};      /* 命中我方生命元素且值变了的写入次数 */
std::atomic<uint64_t> g_writeNeg{0};       /* 其中"负向"（新值 < 旧值）次数 */
std::atomic<uint64_t> g_writeBlocked{0};   /* 其中被源头拦截掉的次数 */
std::atomic<uint64_t> g_writeMissDrop{0};  /* 心跳发现"生命掉了但钩子没被调用"的次数 */
std::atomic<int32_t> g_prevLife{-1};       /* 上一次心跳采到的生命值 */
std::atomic<uint64_t> g_prevSeenWrites{0};
std::atomic<int32_t> g_hbLife{0};
std::atomic<int32_t> g_hbLifeMax{0};
std::atomic<uint64_t> g_dmgZeroHits{0};
std::atomic<uint64_t> g_pdCalls{0};
std::atomic<uint64_t> g_lifeBlocked{0};
std::atomic<uint64_t> g_cdvCalls{0};
std::atomic<uint64_t> g_cdvZeroed{0};     /* v10：命中我方且已把伤害数值写 0 的次数 */
std::atomic<uint64_t> g_cdvTruePass{0};   /* v10：清零后原函数返回 true（伤害管线继续）的次数 */
std::atomic<uint64_t> g_cdvCtxMiss{0};    /* v10：命中我方但找不到伤害上下文的次数 */
std::atomic<uint64_t> g_tickCount{0};
std::atomic<uint64_t> g_serDumps{0};
std::atomic<uint64_t> g_rcCalls{0};
std::atomic<uint64_t> g_doCheckCalls{0};
/* v18：操作校验上行取证（XFightOnlineManager.SendOperationCheck/0） */
std::atomic<uint64_t> g_socCalls{0};
/* v11：受击事件源头拦截（XHitComponent.CheckImmuneBeHit） */
std::atomic<bool> g_hitblock{false};
std::atomic<uint64_t> g_immuneCalls{0};
std::atomic<uint64_t> g_immuneTrue{0};
std::atomic<uint64_t> g_immuneOurs{0};
std::atomic<uint64_t> g_immuneBlocked{0};
/* v17：定怪 / 怪不攻击 */
std::atomic<bool> g_stopatk{false};
std::atomic<bool> g_freeze{false};
std::atomic<uint64_t> g_cast3Calls{0};
std::atomic<uint64_t> g_cast3Enemy{0};
std::atomic<uint64_t> g_cast3Blocked{0};
std::atomic<uint64_t> g_cast5Calls{0};
std::atomic<uint64_t> g_cast5Enemy{0};
std::atomic<uint64_t> g_cast5Blocked{0};
std::atomic<uint64_t> g_moveCalls{0};
std::atomic<uint64_t> g_moveEnemy{0};
std::atomic<uint64_t> g_moveBlocked{0};
std::atomic<uint64_t> g_tgtCalls{0};
std::atomic<uint64_t> g_tgtEnemy{0};
std::atomic<uint64_t> g_tgtBlocked{0};
/* v19：生命抬升（lifeboost）——本轮唯一变量。
 * 把 Life 元素的 value(+0x18) / max(+0x1c) 同步抬到 999999，让"我方生命被击穿"在数值上
 * 不可能发生。Life = Attrib[0] 不在 XNpc.Hash 内 ⇒ 不破逐帧哈希；唯一剩余风险是服务端
 * 对我方生命的独立对账，只能实测结算裁决。 */
const int32_t kBoostVal = 999999;
std::atomic<bool> g_boostOn{true};        /* lifeboost_on（文件缺失＝开；仍需 inv_on） */
std::atomic<bool> g_lifeBlock{false};     /* lifeblock_on：v14 负向写入拦截，本轮默认关 */
std::atomic<uint64_t> g_boostElem{0};     /* 已抬升的元素（换关即重置序号） */
std::atomic<uint32_t> g_boostSeq{0};      /* 同一元素被抬升的次数；>1 ⇒ 游戏回写过 max */
std::atomic<uint64_t> g_boostWrites{0};   /* 累计抬升写入次数 */
std::atomic<uint64_t> g_boostReverts{0};  /* 其中"被游戏写回后又抬"的次数 */
bool (*g_origCast3)(void*, void*, void*, void*) = nullptr;
bool (*g_origCast5)(void*, void*, void*, void*, void*, void*, void*) = nullptr;
bool (*g_origDoMove)(void*, void*, void*, void*, void*, void*) = nullptr;
bool (*g_origSetTgt)(void*, void*) = nullptr;
/* v15：OnLifeChange 现场补位（player / elem）与 SetValue 自举 */
std::atomic<uint64_t> g_lcCalls{0};
std::atomic<uint64_t> g_lcFixes{0};        /* elem 补位成功次数 */
std::atomic<uint64_t> g_playerFixes{0};    /* player 补位成功次数 */
std::atomic<uint64_t> g_elemReject{0};     /* elem 候选被合理性闸拒掉的次数 */
std::atomic<int64_t> g_lastNpcFailMs{0};   /* PlayerNpc 链解析失败日志限速（1 次/分钟） */
std::atomic<int64_t> g_bootMs{0};          /* 装钩时刻（NowMs）：SetValue 自举的 3 秒判据 */
std::atomic<uint32_t> g_bootSeen{0};
std::atomic<uint32_t> g_bootLogs{0};
std::atomic<uint32_t> g_bootLock{0};       /* 自举候选表的自旋锁（只在自举分支里用） */
uint64_t g_bootSelf[16] = {0};
uint8_t g_bootNeg[16] = {0};

void* g_kFight = nullptr;
void* g_clsNpc = nullptr;
void* g_packCls[3] = {nullptr, nullptr, nullptr};
size_t g_packTargetOff[3] = {0, 0, 0};
size_t g_packValOff[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

void (*g_origLife)(void*, void*, int32_t) = nullptr;
/* XAttrib.SetValue/1：x0 = XAttrib 元素地址（this），w1 = 目标值，返回 void */
void (*g_origSetValue)(void*, int32_t) = nullptr;
void (*g_origResultSer)(void*, void*, void*, void*, void*) = nullptr;
void (*g_origTryDie)(void*, void*, void*, void*) = nullptr;
/* CheckDamageValid/3 是实例方法：寄存器实参 = (this=XDamageManager, XNpc,
 * XMagicBehaviorContext, XDamageMagicContext)，共 4 个。声明成 3 个会把第 4 个
 * 实参丢掉（callee 读 x3 垃圾 ⇒ 崩），2026-12-02 v6 实测参数表见日志。 */
bool (*g_origCDV)(void*, void*, void*, void*) = nullptr;
/* v11 受击闸门：XHitComponent.CheckImmuneBeHit(self, ctx) -> bool
 * 游戏自带的"本次受击是否免疫"查询（无敌帧/免疫 buff 走同一分支）：
 * 返回 true => 游戏自己走免疫分支：不产生伤害、不产生受击计数。
 * 我方 npc 上恒返回 true = 受击事件根本不发生，且不改任何状态字段。 */
bool (*g_origImmune)(void*, int32_t, void*) = nullptr;
void* g_clsHitComp = nullptr;
void* g_mImmune = nullptr;
size_t g_offHitNpc = 0;
const char* g_hitNpcField = "?";
/* v9 取证钩：只计数/只读，不改行为 */
void (*g_origRC)(void*) = nullptr;
void (*g_origDC)(void*, void*) = nullptr;
void (*g_origSOC)() = nullptr;
typedef void (*ProcessDamageFn)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*,
                                void*, void*, void*, void*, void*, void*, void*, void*);
ProcessDamageFn g_origPD = nullptr;

std::string g_baseDir;
std::string g_mode;
pthread_t g_tickThread;
bool g_tickRunning = false;

/* ---------------- 挂点登记 ---------------- */
struct HookSlot {
    const char* name;
    void* target;
    void* repl;
    void** orig;
    bool preHooked;
    void* prevJump;
    bool installed;
};

const int kMaxHooks = 14;
HookSlot g_hooks[kMaxHooks];
int g_hookCount = 0;

/* ---------------- 基础读写 ---------------- */
inline bool HeapPtr(uint64_t p) {
    return (p & 3) == 0 && Il2Cpp::IsValidHeapPtr(reinterpret_cast<void*>(p));
}
inline int32_t Rd32(const void* o, size_t off) {
    int32_t v = 0;
    if (o) memcpy(&v, static_cast<const uint8_t*>(o) + off, 4);
    return v;
}
inline void Wr32(void* o, size_t off, int32_t v) {
    if (o) memcpy(static_cast<uint8_t*>(o) + off, &v, 4);
}
inline uint64_t Rd64(const void* o, size_t off) {
    uint64_t v = 0;
    if (o) memcpy(&v, static_cast<const uint8_t*>(o) + off, 8);
    return v;
}
inline void Wr64z(void* o, size_t off) {
    uint64_t z = 0;
    if (o) memcpy(static_cast<uint8_t*>(o) + off, &z, 8);
}

/* v15：单调毫秒（只用于「装载后 N 秒」「1 次/分钟」这类限速判据，不做时间戳） */
inline int64_t NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

/* ---------------- 路径 / 开关 ---------------- */
std::string SelfPkg() {
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (!f) return kDefaultPkg;
    char buf[256];
    memset(buf, 0, sizeof(buf));
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0) return kDefaultPkg;
    std::string s(buf);
    size_t colon = s.find(':');
    if (colon != std::string::npos) s = s.substr(0, colon);
    if (s.empty() || s[0] != 'c') return kDefaultPkg;
    return s;
}

std::string BaseDir() {
    if (!g_baseDir.empty()) return g_baseDir;
    g_baseDir = "/storage/emulated/0/Android/data/" + SelfPkg() + "/files/zspms";
    return g_baseDir;
}

bool ReadFlag(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    char b[32];
    memset(b, 0, sizeof(b));
    size_t n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    if (n == 0) return false;
    std::string v;
    for (size_t i = 0; i < n; ++i) {
        char c = b[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        v.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
    }
    if (v.empty()) return false;
    if (v[0] == '1') return true;
    if (v == "on" || v == "true" || v == "yes") return true;
    return false;
}

/* v19：三态开关 —— 文件存在则按内容，缺失则按默认值（lifeboost_on 缺省开） */
bool ReadFlagEx(const std::string& path, bool def) {
    if (access(path.c_str(), F_OK) != 0) return def;
    return ReadFlag(path);
}

void RefreshSwitches() {
    const std::string base = BaseDir();
    const bool inv = ReadFlag(base + "/imm_on") || ReadFlag(base + "/inv_on");
    g_inv.store(inv, std::memory_order_relaxed);
    g_hitblock.store(ReadFlag(base + "/hitblock_on"), std::memory_order_relaxed);
    g_kill.store(ReadFlag(base + "/kill_on"), std::memory_order_relaxed);
    g_energy.store(ReadFlag(base + "/energy_on"), std::memory_order_relaxed);
    g_stopatk.store(ReadFlag(base + "/stopatk_on"), std::memory_order_relaxed);
    g_freeze.store(ReadFlag(base + "/freeze_on"), std::memory_order_relaxed);
    g_boostOn.store(ReadFlagEx(base + "/lifeboost_on", true), std::memory_order_relaxed);
    g_lifeBlock.store(ReadFlag(base + "/lifeblock_on"), std::memory_order_relaxed);
}

/* feat_mode 标记解析：mode 串按 ':' ',' 切分，任一段等于 tok 即命中 */
bool TokenHas(const char* tok) {
    const size_t n = g_mode.size();
    std::string cur;
    for (size_t i = 0; i <= n; ++i) {
        if (i == n || g_mode[i] == ':' || g_mode[i] == ',') {
            if (cur == tok) return true;
            cur.clear();
        } else {
            cur.push_back(g_mode[i]);
        }
    }
    return false;
}

/* ---------------- 入口跳转探测（判断是否已被他人 hook） ---------------- */
struct JumpInfo {
    bool isJump = false;
    void* target = nullptr;
    unsigned insn = 0;
    bool isThunk = false;   /* adrp/add/br 三连 = 方法指针转发桩（未打补丁的原貌） */
};

bool LooksLikeThunk(const void* p) {
#if defined(__aarch64__)
    uint32_t w[3] = {0, 0, 0};
    memcpy(w, p, 12);
    const bool adrp = (w[0] & 0x9F000000u) == 0x90000000u;
    const bool add = (w[1] & 0xFF800000u) == 0x91000000u;
    const bool br = (w[2] & 0xFFFFFC1Fu) == 0xD61F0000u;
    return adrp && add && br;
#else
    (void)p;
    return false;
#endif
}

JumpInfo ProbeEntry(void* p) {
    JumpInfo ji;
    if (!p) return ji;
    uint32_t w = 0;
    memcpy(&w, p, 4);
    ji.insn = w;
    ji.isThunk = LooksLikeThunk(p);
#if defined(__aarch64__)
    const uintptr_t ip = reinterpret_cast<uintptr_t>(p);
    if ((w & 0xFC000000u) == 0x14000000u) {  /* b imm26 */
        int32_t imm = static_cast<int32_t>(w & 0x03FFFFFFu);
        if (imm & 0x02000000) imm |= static_cast<int32_t>(0xFC000000u);
        ji.isJump = true;
        ji.target = reinterpret_cast<void*>(ip + static_cast<intptr_t>(imm) * 4);
        return ji;
    }
    if ((w & 0xFF000010u) == 0x54000000u) {  /* b.cond imm19 */
        int32_t imm = static_cast<int32_t>((w >> 5) & 0x7FFFF);
        if (imm & 0x40000) imm |= static_cast<int32_t>(0xFFF80000u);
        ji.isJump = true;
        ji.target = reinterpret_cast<void*>(ip + static_cast<intptr_t>(imm) * 4);
        return ji;
    }
    if ((w & 0xFF000000u) == 0x58000000u) {  /* ldr xN,#imm19（A64 veneer 头） */
        int32_t imm = static_cast<int32_t>((w >> 5) & 0x7FFFF);
        if (imm & 0x40000) imm |= static_cast<int32_t>(0xFFF80000u);
        ji.isJump = true;
        void* lit = reinterpret_cast<void*>(ip + static_cast<intptr_t>(imm) * 4);
        if (Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(lit), 8)) {
            uint64_t t = 0;
            memcpy(&t, lit, 8);
            ji.target = reinterpret_cast<void*>(t);
        }
        return ji;
    }
    if ((w & 0xFFFFFC1Fu) == 0xD61F0000u) {  /* br xN */
        ji.isJump = true;
        return ji;
    }
#elif defined(__x86_64__)
    if ((w & 0xFF) == 0xE9) {
        int32_t rel = 0;
        memcpy(&rel, reinterpret_cast<uint8_t*>(p) + 1, 4);
        ji.isJump = true;
        ji.target = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(p) + 5 + rel);
        return ji;
    }
    if ((w & 0xFFFF) == 0x25FF) ji.isJump = true;
#endif
    return ji;
}

bool ModeForces(const char* name) {
    if (g_mode == "force") return true;
    if (g_mode.rfind("force:", 0) == 0) {
        const std::string list = g_mode.substr(6);
        std::string cur;
        for (size_t i = 0; i <= list.size(); ++i) {
            if (i == list.size() || list[i] == ',') {
                if (cur == name) return true;
                cur.clear();
            } else {
                cur.push_back(list[i]);
            }
        }
        return false;
    }
    return false;
}

/* ---------------- 对象/方法诊断（只读，全部带守卫） ---------------- */
void ObjectDesc(void* o, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!o) { snprintf(out, cap, "null"); return; }
    const uint64_t p = reinterpret_cast<uint64_t>(o);
    if (!HeapPtr(p)) { snprintf(out, cap, "非堆"); return; }
    if (!Il2Cpp::IsReadableRange(static_cast<uintptr_t>(p), 0x10)) { snprintf(out, cap, "不可读"); return; }
    const char* cn = Il2Cpp::GetApi().ClassName(o);
    snprintf(out, cap, "%s", cn && cn[0] ? cn : "?");
}

/* 参数签名：argc/static/前若干参数类型名（Il2CppApi 的类型 API 可能为空 ⇒ 只打 argc） */
void DumpMethodSig(const char* what, void* m) {
    if (!m) { LOGE(FV "| %s 方法未解析到", what); return; }
    Il2Cpp::Api& api = Il2Cpp::GetApi();
    int argc = -1;
    if (api.method_param_count) argc = static_cast<int>(api.method_param_count(m));
    uint32_t flags = 0;
    int isStatic = -1;
    if (api.method_flags) {
        flags = api.method_flags(m, nullptr);
        isStatic = (flags & 0x10u) ? 1 : 0;
    }
    /* ★2026-12-02 事故（v5 首装崩）：il2cpp_type_get_name 返回的字符串由游戏侧分配器
     * 管理，在本 so 里 free 会跨堆释放 ⇒ 崩在 libc je_free（tombstone：
     * pc=libc je_free <- libtcb.so <- 匿名执行页）。这里一律**不 free**（最多 6 个
     * 小串，一次装钩泄漏，可接受）。 */
    char params[192];
    params[0] = '\0';
    if (api.method_param && api.type_name) {
        for (int i = 0; i < argc && i < 6; ++i) {
            void* ty = api.method_param(m, static_cast<uint32_t>(i));
            if (!ty) continue;
            const char* nm = api.type_name(ty);
            const size_t used = strlen(params);
            if (used + 6 < sizeof(params)) {
                snprintf(params + used, sizeof(params) - used, "%s%s", used ? "," : "",
                         nm && nm[0] ? nm : "?");
            }
        }
    }
    LOGI(FV "| %s argc=%d static=%d 参数=[%s]", what, argc, isStatic, params);
}

/* ---------------- 功能实现 ---------------- */
/* v15：链断在哪一跳要说出来（玩家侧链路解析失败时 player 只能靠 OnLifeChange 补位），
 * 日志限 1 次/分钟——tick 每 200ms 调一次，不限速会刷屏。 */
uint64_t NpcFail(const char* why) {
    const int64_t now = NowMs();
    int64_t last = g_lastNpcFailMs.load(std::memory_order_relaxed);
    if (now - last >= 60000 &&
        g_lastNpcFailMs.compare_exchange_strong(last, now, std::memory_order_relaxed)) {
        LOGW(FV "| PlayerNpc 链解析失败（%s）—— Instance/RoleManager 空？（player 补位只能靠 OnLifeChange）", why);
    }
    return 0;
}

uint64_t PlayerNpc() {
    if (!g_kFight) return NpcFail("XFight 类未解析");
    void* inst = Il2Cpp::GetApi().StaticRefField(g_kFight, "<Instance>k__BackingField");
    if (!HeapPtr(reinterpret_cast<uint64_t>(inst))) return NpcFail("Instance 空");
    uint64_t roleMgr = Rd64(inst, 0x50);
    if (!HeapPtr(roleMgr)) return NpcFail("RoleManager(+0x50) 空");
    uint64_t arr = Rd64(reinterpret_cast<void*>(roleMgr), 0x28);
    if (!HeapPtr(arr)) return NpcFail("角色数组(+0x28) 空");
    if (Rd32(reinterpret_cast<void*>(arr), 0x18) <= 0) return NpcFail("角色数组长度<=0");
    uint64_t role = Rd64(reinterpret_cast<void*>(arr), 0x20);
    if (!HeapPtr(role)) return NpcFail("Role(+0x20) 空");
    uint64_t npc = Rd64(reinterpret_cast<void*>(role), 0x58);
    if (!HeapPtr(npc)) return NpcFail("Npc(+0x58) 空");
    return npc;
}

inline bool PlayerSidePtr(uint64_t p) {
    if (!HeapPtr(p)) return false;
    if (p == g_player.load(std::memory_order_relaxed)) return true;
    if (!Il2Cpp::IsReadableRange(static_cast<uintptr_t>(p), 0x58)) return false;
    void* cls = nullptr;
    memcpy(&cls, reinterpret_cast<void*>(p), 8);
    if (g_clsNpc && cls != g_clsNpc) {
        const char* cn = Il2Cpp::GetApi().ClassName(reinterpret_cast<void*>(p));
        if (!cn || strcmp(cn, "XNpc") != 0) return false;
    }
    return (Rd32(reinterpret_cast<void*>(p), 0x54) & 1) != 0;
}

/* 严格版：类必须等于 metadata 里的 XNpc（CheckDamageValid 的入参类型不可预期，
 * 不能像 OnLifeChange 那样靠"self 就是 XNpc"的上下文兜底） */
/* ---- v10：XDamageMagicContext 伤害数值字段（按名解析，off=0 表示本字段不清零） ---- */
struct DmgNumField {
    const char* name;
    size_t off;
    int width;   /* 4 = Wr32 / 8 = Wr64；0 = 未解析到 */
};
DmgNumField g_dmgNum[4] = {{"RealDamage", 0, 0}, {"DamageNormal", 0, 0},
                           {"DamageMagic", 0, 0}, {"Additive", 0, 0}};
int g_dmgNumCount = 0;
void* g_clsDmgCtx = nullptr;

inline bool ObjIsCls(void* o, void* k) {
    if (!o || !k) return false;
    const uint64_t a = reinterpret_cast<uint64_t>(o);
    if (!HeapPtr(a) || !Il2Cpp::IsReadableRange(static_cast<uintptr_t>(a), 8)) return false;
    void* c = nullptr;
    memcpy(&c, o, 8);
    return c == k;
}

/* 字段类型宽度：只认确定能安全写 0 的数值类型；认不出返回 0（调用方按 32 位口径兜底） */
int WidthFromTypeName(const char* tn) {
    if (!tn || !tn[0]) return 0;
    if (strstr(tn, "Int64") || strstr(tn, "UInt64") || strstr(tn, "Double")) return 8;
    if (strstr(tn, "Int32") || strstr(tn, "UInt32") || strstr(tn, "Single")) return 4;
    return 0;
}

/* 装钩时一次性解析：类 = XDamageMagicContext，字段名先按原名、再按属性 backing 名。
 * 拿不到偏移 / 偏移 < 0x10 的字段一律保持 off=0（hook 内跳过），不猜。 */
int ResolveDmgNumFields(Il2Cpp::Api& api) {
    g_dmgNumCount = 0;
    if (!api.class_get_field) {
        LOGE(FV "| CDV字段 跳过：class_get 不可用（本版不做清零）");
        return 0;
    }
    void* k = api.FindClassByShortName("XDamageMagicContext");
    if (!k) {
        LOGE(FV "| CDV字段 跳过：XDamageMagicContext 未找到（本版不做清零）");
        return 0;
    }
    g_clsDmgCtx = k;
    LOGI(FV "| XDamageMagicContext=%p", k);
    for (int i = 0; i < 4; ++i) {
        g_dmgNum[i].off = 0;
        g_dmgNum[i].width = 0;
        const char* nm = g_dmgNum[i].name;
        void* fld = api.class_get_field(k, nm);
        const char* used = nm;
        char backing[96];
        if (!fld) {
            snprintf(backing, sizeof(backing), "<%s>k__BackingField", nm);
            fld = api.class_get_field(k, backing);
            used = backing;
        }
        if (!fld || !api.field_offset) {
            LOGW(FV "| CDV字段 %s 未解析到（不清零该字段）", nm);
            continue;
        }
        const size_t off = api.field_offset(fld);
        if (off < 0x10) {
            LOGW(FV "| CDV字段 %s off=0x%zx 异常（不清零该字段）", nm, off);
            continue;
        }
        int w = 0;
        const char* tn = "?";
        if (api.field_type && api.type_name) {
            void* ty = api.field_type(fld);
            const char* t = ty ? api.type_name(ty) : nullptr;
            if (t && t[0]) {
                tn = t;
                w = WidthFromTypeName(t);
            }
        }
        if (w == 0) {
            /* 只有确定是 32/64 位数值类型才写 0。引用/数组/结构/枚举一律原样保留：
             * v10 首编实测 Additive 的类型是 XAttribAdditive[]（引用），按 32 位写 0
             * 会打断对象引用且有写屏障问题 —— 这类字段必须不碰。 */
            g_dmgNum[i].off = 0;
            g_dmgNum[i].width = 0;
            LOGW(FV "| CDV字段 %s(%s) off=0x%zx type=%s 非32/64位数值 => 不清零该字段", nm, used, off, tn);
            continue;
        }
        LOGI(FV "| CDV字段 %s(%s) off=0x%zx type=%s width=%d", nm, used, off, tn, w);
        g_dmgNum[i].off = off;
        g_dmgNum[i].width = w;
        ++g_dmgNumCount;
    }
    LOGI(FV "| CDV 清零模式 字段=%d/4（0 个 => 本版不清零，只调用原函数）", g_dmgNumCount);
    return g_dmgNumCount;
}

bool IsOursNpcStrict(void* p) {
    if (!p) return false;
    const uint64_t a = reinterpret_cast<uint64_t>(p);
    if (!HeapPtr(a) || !Il2Cpp::IsReadableRange(static_cast<uintptr_t>(a), 0x58)) return false;
    void* cls = nullptr;
    memcpy(&cls, p, 8);
    if (!cls) return false;
    if (g_clsNpc && cls != g_clsNpc) return false;
    if (g_player.load(std::memory_order_relaxed) == a) return true;
    return (Rd32(p, 0x54) & 1) != 0;
}

/* ================================================================
 *  v17：定怪 / 怪不攻击 —— 四个挂点的公共设施
 *
 *  阵营：XNpc.Camp@0x54 是位掩码（Camp1=1 我方 / Camp2=2 敌方），用 &2 判敌。
 *  返回值：四个目标方法反汇编均以 bool 收尾（DoMove 的 ret 前 mov w0,wzr；
 *          CastSkill/5 的 ret@+0x21ec 前 and w0,w0,#1），故"拒绝"一律 return false。
 *  短函数风险：四者函数体都 >0x180 B，不属 <64B 短函数。
 * ================================================================ */
/* 前置声明（这两个定义在本段之后） */
void* MethodPtr(void* methodInfo);
uintptr_t LibBase(const char* key);

inline int32_t CampOf(const void* p) {
    const uint64_t a = reinterpret_cast<uint64_t>(p);
    if (!HeapPtr(a) || !Il2Cpp::IsReadableRange(static_cast<uintptr_t>(a), 0x58)) return 0;
    return Rd32(p, 0x54);
}
inline bool IsEnemyNpc(const void* p) { return (CampOf(p) & 2) != 0; }

/* 按「类 + 方法名(+期望 RVA)」取 MethodInfo：同名重载（CastSkill 有 3/4/5/5 四个）
 * 不能靠 argc 唯一确定，故以 RVA 精确匹配；匹配不到回落到第一个同名方法并把实际 RVA 打日志。 */
void* FindMethodByRva(void* klass, const char* name, uintptr_t expectRva, uintptr_t* outRva) {
    if (outRva) *outRva = 0;
    if (!klass) return nullptr;
    Il2Cpp::Api& api = Il2Cpp::GetApi();
    if (!api.class_methods || !api.method_get_name) return nullptr;
    const uintptr_t lb = LibBase("libil2cpp.so");
    void* iter = nullptr;
    void* first = nullptr;
    void* hit = nullptr;
    uintptr_t firstRva = 0;
    while (void* m = api.class_methods(klass, &iter)) {
        const char* mn = api.method_get_name(m);
        if (!mn || strcmp(mn, name) != 0) continue;
        void* p = MethodPtr(m);
        const uintptr_t rva = (lb && p && reinterpret_cast<uintptr_t>(p) > lb)
                                  ? (reinterpret_cast<uintptr_t>(p) - lb) : 0;
        if (!first) { first = m; firstRva = rva; }
        if (expectRva && rva == expectRva) { hit = m; firstRva = rva; break; }
    }
    if (!hit) hit = first;
    if (outRva) *outRva = firstRva;
    return hit;
}

/* ---- 攻击执行层 ①：XSkillGroupComponent.CastSkill/3（self=技能组组件，Npc@0x30） ---- */
bool HookCastSkill3(void* self, void* a1, void* a2, void* a3) {
    g_cast3Calls.fetch_add(1, std::memory_order_relaxed);
    void* npc = (self && HeapPtr(reinterpret_cast<uint64_t>(self))) ? reinterpret_cast<void*>(Rd64(self, 0x30)) : nullptr;
    if (IsEnemyNpc(npc)) {
        const uint64_t e = g_cast3Enemy.fetch_add(1, std::memory_order_relaxed) + 1;
        if (g_stopatk.load(std::memory_order_relaxed) || g_freeze.load(std::memory_order_relaxed)) {
            const uint64_t b = g_cast3Blocked.fetch_add(1, std::memory_order_relaxed) + 1;
            if (b <= 10 || (b % 50) == 0) {
                LOGI(FV "| 攻击拒绝 #%llu CastSkill/3 npc=%llx camp=%d skill=%d（敌方目标=我方，拒绝施放）",
                     static_cast<unsigned long long>(b), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(npc)),
                     static_cast<int>(CampOf(npc)), static_cast<int>(reinterpret_cast<intptr_t>(a1)));
            }
            return false;
        }
        if (e <= 3) {
            LOGI(FV "| CastSkill/3 敌方施放（开关未开）npc=%llx camp=%d",
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(npc)), static_cast<int>(CampOf(npc)));
        }
    }
    return g_origCast3 ? g_origCast3(self, a1, a2, a3) : false;
}

/* ---- 攻击执行层 ②：XSkillGroupComponent.CastSkill/5（6 个形参，见 0x644461c 序言） ---- */
bool HookCastSkill5(void* self, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
    g_cast5Calls.fetch_add(1, std::memory_order_relaxed);
    void* npc = (self && HeapPtr(reinterpret_cast<uint64_t>(self))) ? reinterpret_cast<void*>(Rd64(self, 0x30)) : nullptr;
    if (IsEnemyNpc(npc)) {
        const uint64_t e = g_cast5Enemy.fetch_add(1, std::memory_order_relaxed) + 1;
        if (g_stopatk.load(std::memory_order_relaxed) || g_freeze.load(std::memory_order_relaxed)) {
            const uint64_t b = g_cast5Blocked.fetch_add(1, std::memory_order_relaxed) + 1;
            if (b <= 10 || (b % 50) == 0) {
                LOGI(FV "| 攻击拒绝 #%llu CastSkill/5 npc=%llx camp=%d skill=%d",
                     static_cast<unsigned long long>(b), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(npc)),
                     static_cast<int>(CampOf(npc)), static_cast<int>(reinterpret_cast<intptr_t>(a1)));
            }
            return false;
        }
        if (e <= 3) {
            LOGI(FV "| CastSkill/5 敌方施放（开关未开）npc=%llx camp=%d",
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(npc)), static_cast<int>(CampOf(npc)));
        }
    }
    return g_origCast5 ? g_origCast5(self, a1, a2, a3, a4, a5, a6) : false;
}

/* ---- 移动指令汇合点：XNpc.DoMove/5（self=XNpc；行为节点 DoMove* 与 XMoveToPosition 都走这里） ---- */
bool HookDoMove(void* self, void* a1, void* a2, void* a3, void* a4, void* a5) {
    g_moveCalls.fetch_add(1, std::memory_order_relaxed);
    if (IsEnemyNpc(self)) {
        g_moveEnemy.fetch_add(1, std::memory_order_relaxed);
        if (g_freeze.load(std::memory_order_relaxed)) {
            const uint64_t b = g_moveBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
            if (b <= 10 || (b % 50) == 0) {
                LOGI(FV "| 移动冻结 #%llu DoMove npc=%llx camp=%d（拒绝新移动指令）",
                     static_cast<unsigned long long>(b), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self)),
                     static_cast<int>(CampOf(self)));
            }
            return false;
        }
    }
    return g_origDoMove ? g_origDoMove(self, a1, a2, a3, a4, a5) : false;
}

/* ---- 索敌写入点：XNpc.SetFightTarget/1（仅 feat_mode 含 tgt 时安装） ---- */
bool HookSetFightTarget(void* self, void* target) {
    g_tgtCalls.fetch_add(1, std::memory_order_relaxed);
    if (IsEnemyNpc(self)) {
        g_tgtEnemy.fetch_add(1, std::memory_order_relaxed);
        if (g_freeze.load(std::memory_order_relaxed)) {
            const uint64_t b = g_tgtBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
            if (b <= 10 || (b % 50) == 0) {
                LOGI(FV "| 索敌冻结 #%llu SetFightTarget npc=%llx camp=%d target=%llx",
                     static_cast<unsigned long long>(b), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self)),
                     static_cast<int>(CampOf(self)), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(target)));
            }
            return false;
        }
    }
    return g_origSetTgt ? g_origSetTgt(self, target) : false;
}

/* ---------------- v11：受击事件源头拦截 ---------------- */
void* MethodPtr(void* methodInfo);

/* libil2cpp 模块基址（把运行时方法指针换算成文件内 RVA，供离线反汇编取证） */
uintptr_t LibBase(const char* key) {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    char line[512];
    uintptr_t lo = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, key)) {
            lo = static_cast<uintptr_t>(strtoull(line, nullptr, 16));
            break;
        }
    }
    fclose(f);
    return lo;
}

/* XHitComponent 里指向所属 XNpc 的字段：按名解析，取不到就保持 off=0（钩子退化为只读探针） */
void ResolveImmuneGate(Il2Cpp::Api& api) {
    g_clsHitComp = api.FindClassByShortName("XHitComponent");
    if (!g_clsHitComp) {
        LOGE(FV "| XHitComponent 未找到（受击闸门不可用）");
        return;
    }
    const char* cands[] = {"Npc", "<Npc>k__BackingField", "Owner", "<Owner>k__BackingField",
                           "m_Npc", "_npc", "Host", "<Host>k__BackingField"};
    g_offHitNpc = 0;
    if (api.class_get_field && api.field_offset) {
        for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); ++i) {
            void* fld = api.class_get_field(g_clsHitComp, cands[i]);
            if (!fld) continue;
            const size_t off = api.field_offset(fld);
            if (off >= 0x10 && off < 0x400) {
                g_offHitNpc = off;
                g_hitNpcField = cands[i];
                LOGI(FV "| XHitComponent.%s off=0x%zx", cands[i], off);
                break;
            }
        }
    }
    if (!g_offHitNpc) LOGW(FV "| XHitComponent 宿主字段未解析到 => 钩子只记录不拦截");

    g_mImmune = api.GetMethod(g_clsHitComp, "CheckImmuneBeHit", 2);
    if (!g_mImmune) {
        LOGE(FV "| CheckImmuneBeHit/2 未解析到（受击闸门不可用）");
        return;
    }
    void* p = MethodPtr(g_mImmune);
    const uintptr_t base = LibBase("libil2cpp.so");
    const uintptr_t rva = (base && p && reinterpret_cast<uintptr_t>(p) > base)
                              ? (reinterpret_cast<uintptr_t>(p) - base)
                              : 0;
    LOGI(FV "| CheckImmuneBeHit/2 m=%p target=%p libbase=0x%zx rva=0x%zx", g_mImmune, p,
         static_cast<size_t>(base), static_cast<size_t>(rva));
    DumpMethodSig("CheckImmuneBeHit", g_mImmune);
    if (api.method_ret_type && api.type_name) {
        void* rt = api.method_ret_type(g_mImmune);
        const char* rn = rt ? api.type_name(rt) : nullptr;
        LOGI(FV "| CheckImmuneBeHit 返回类型=%s", rn && rn[0] ? rn : "?");
    }

    /* 仅取证：受击链上另外两个候选点（本轮不装钩，只把地址打进日志） */
    void* mBeHit = api.GetMethod(g_clsNpc, "NpcBeHit", 7);
    if (mBeHit) {
        void* q = MethodPtr(mBeHit);
        LOGI(FV "| 参考 XNpc.NpcBeHit/7 target=%p rva=0x%zx", q,
             static_cast<size_t>(base && q && reinterpret_cast<uintptr_t>(q) > base
                                     ? (reinterpret_cast<uintptr_t>(q) - base) : 0));
    }
    void* mBefore = api.GetMethod(g_clsNpc, "OnBeforeDamage", 2);
    if (mBefore) {
        void* q = MethodPtr(mBefore);
        LOGI(FV "| 参考 XNpc.OnBeforeDamage/2 target=%p rva=0x%zx", q,
             static_cast<size_t>(base && q && reinterpret_cast<uintptr_t>(q) > base
                                     ? (reinterpret_cast<uintptr_t>(q) - base) : 0));
    }
}

/* 实参（反汇编实证：入口字节 fe57bea9… 与 metadata argc=2/static=0 一致）：
 *   x0 = this(XHitComponent)  x1 = System.Int32（免疫等级/命中类型）  x2 = StatusSyncFight.XNpc
 *   x2 在函数体里从未被读取（只有 w1 与 x0 参与），但为不破坏调用约定必须原样透传，
 *   所以本钩子按 3 个实参声明。返回值由 cset w0, eq 产出 => 布尔量，true = 免疫。 */
bool HookCheckImmune(void* self, int32_t lvl, void* npcArg) {
    const uint64_t n = g_immuneCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    uint64_t npc = 0;
    int32_t camp = 0;
    if (self && g_offHitNpc && HeapPtr(reinterpret_cast<uint64_t>(self))) {
        npc = Rd64(self, g_offHitNpc);
    }
    if (!HeapPtr(npc) && npcArg && HeapPtr(reinterpret_cast<uint64_t>(npcArg))) {
        npc = reinterpret_cast<uint64_t>(npcArg);
    }
    if (HeapPtr(npc)) camp = Rd32(reinterpret_cast<void*>(npc), 0x54);
    /* 阵营位序在历史记录里出现过矛盾（1 敌 2 我 / 1 我 2 敌），这里改成自校准：
     * 以"我方 npc 自己的 Camp 值"为基准，同值即我方；player 指针直接命中时无条件算我方。
     * 未取到 player 时退回 camp&1（与 v10 的 PlayerSidePtr 同口径）。 */
    const uint64_t pl = g_player.load(std::memory_order_relaxed);
    const int32_t pcamp = (pl && Il2Cpp::IsReadableRange(static_cast<uintptr_t>(pl), 0x58))
                              ? Rd32(reinterpret_cast<void*>(pl), 0x54)
                              : -1;
    const bool ours = (npc && npc == pl) || (pcamp >= 0 ? camp == pcamp : ((camp & 1) != 0));
    if (ours) g_immuneOurs.fetch_add(1, std::memory_order_relaxed);

    if (g_hitblock.load(std::memory_order_relaxed) && ours) {
        const uint64_t b = g_immuneBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
        if (b <= 10 || (b % 20) == 0) {
            LOGI(FV "| 受击拦截 #%llu self=%llx npc=%llx camp=%d lvl=%d",
                 static_cast<unsigned long long>(b),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self)),
                 static_cast<unsigned long long>(npc), camp, lvl);
        }
        return true;   /* 事件源头：游戏自走免疫分支，伤害/受击计数都不产生 */
    }
    const bool r = g_origImmune ? g_origImmune(self, lvl, npcArg) : false;
    if (r) g_immuneTrue.fetch_add(1, std::memory_order_relaxed);
    if (n <= 12 || (n % 100) == 0) {
        LOGI(FV "| 免疫查询 #%llu npc=%llx camp=%d 我方camp=%d 原返回值=%d 拦截=%d",
             static_cast<unsigned long long>(n), static_cast<unsigned long long>(npc), camp,
             static_cast<int>(pcamp), r ? 1 : 0, g_hitblock.load() ? 1 : 0);
    }
    return r;
}

/* ================================================================
 *  v14：生命写入拦截 —— XAttrib.SetValue/1
 *
 *  静态结论（第十轮，文件 libil2cpp.so / global-metadata 双证）：
 *    1) XAttrib 是 0x24 字节的值对象；value@+0x18、max@+0x1c，元素数组挂在
 *       [XNpc+0x168]，下标 XNpcAttribType（Life=1 → 0x20+1*0x24 = 0x44）。
 *    2) XAttrib 方法族（19 个：get_Value/SetValue/AddValue/SetMax/Correct/
 *       AddAdditive/SetBaseAdditive/Refresh/Hash…）里，唯一写 +0x18 的指令位于
 *       0x4395e84（str w20,[x19,#0x18]），所在函数入口 0x4395e0c = SetValue/1。
 *    3) AddValue/1 在 0x4395ef0 以"取旧值 + 加增量 + 尾跳转"进入同一函数；
 *       Refresh/SetMax/AddAdditive/SetBaseAdditive 亦全部尾跳转进它。
 *       ⇒ 值写入只有这一个物理落点，钩它就等于钩住"属性值变化"本身。
 *    4) 函数体 0x4395e0c..0x4395e90（0x84 = 132 B）> 64 B，Dobby 短函数自跳风险不适用。
 *
 *  语义与拦截：
 *    x0 = 我方 Life 元素（心跳锁定后与 g_lifeElem 比对，不相等即刻透传，热路径只多一次
 *    relaxed 原子读 + 比较）；新值 < 旧值 = 负向写入 ⇒ imm_on 打开时直接 return，
 *    不写值、不产生 OnLifeChange、不改 max，与"伤害从未发生"等价。
 *    正向写入（治疗/初始化）一律透传，避免影响结算自洽。
 * ================================================================ */
/* ================================================================
 *  v15：SetValue 自举兜底（纯日志）
 *
 *  v14 boss 关实测：player=0 / elem=0 / 写入=0 —— 钩子在工作，但没有任何一次写入
 *  能与 g_lifeElem 对上。既然"我方 Life 元素"反推不出来，就让它自己浮出来：
 *  装载 3 秒后 elem 仍为 0 时，对每个首次见到的 self 打一行候选（限 10 个），
 *  并对同一 self 的首次**负向写入**再打一行——掉血的那个元素会反复负向写入。
 *  不改变任何写入行为（一律透传原函数）。
 * ================================================================ */
void BootstrapCandidate(void* self, int32_t v) {
    const int64_t boot = g_bootMs.load(std::memory_order_relaxed);
    if (boot == 0) return;
    if (NowMs() - boot < 3000) return;   /* 给 OnLifeChange/tick 3 秒补位窗口 */
    const uint64_t s = reinterpret_cast<uint64_t>(self);
    if (!HeapPtr(s) || !Il2Cpp::IsReadableRange(static_cast<uintptr_t>(s), 0x20)) return;

    uint32_t idx = 0xFFFFFFFFu;
    bool isNew = false;
    bool firstNeg = false;
    int32_t old = 0;
    while (g_bootLock.exchange(1, std::memory_order_acquire) != 0) { }
    const uint32_t n = g_bootSeen.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < n; ++i) {
        if (g_bootSelf[i] == s) { idx = i; break; }
    }
    if (idx == 0xFFFFFFFFu && n < 16) {
        g_bootSelf[n] = s;
        g_bootNeg[n] = 0;
        g_bootSeen.store(n + 1, std::memory_order_relaxed);
        idx = n;
        isNew = true;
    }
    old = Rd32(self, 0x18);
    if (!isNew && idx != 0xFFFFFFFFu && v < old && g_bootNeg[idx] == 0) {
        g_bootNeg[idx] = 1;
        firstNeg = true;
    }
    g_bootLock.store(0, std::memory_order_release);

    if (isNew) {
        const uint32_t k = g_bootLogs.fetch_add(1, std::memory_order_relaxed) + 1;
        if (k <= 10) {
            LOGI(FV "| SetValue 自举候选 #%u self=%llx cur=%d max=%d 本次=%d（elem 仍为 0）", k,
                 static_cast<unsigned long long>(s), old, Rd32(self, 0x1c), v);
        }
    } else if (firstNeg) {
        LOGI(FV "| SetValue 自举负向 self=%llx %d->%d（反复负向写入的候选就是我方生命元素）",
             static_cast<unsigned long long>(s), old, v);
    }
}

void HookSetValue(void* self, int32_t v) {
    const uint64_t s = reinterpret_cast<uint64_t>(self);
    const uint64_t elem = g_lifeElem.load(std::memory_order_relaxed);
    if (!elem || s != elem) {
        if (!elem) BootstrapCandidate(self, v);   /* v15：elem 没锁上时只记账候选，不改行为 */
        if (g_origSetValue) g_origSetValue(self, v);
        return;
    }
    const int32_t old = Rd32(self, 0x18);
    if (old == v) {
        if (g_origSetValue) g_origSetValue(self, v);
        return;
    }
    const uint64_t n = g_writeLife.fetch_add(1, std::memory_order_relaxed) + 1;
    const bool neg = v < old;
    if (neg) g_writeNeg.fetch_add(1, std::memory_order_relaxed);
    /* 限频：前 20 次逐条（旧值->新值 + 调用来源前 8 位），之后每 50 次一行 */
    if (n <= 20 || (n % 50) == 0) {
        LOGI(FV "| 生命写入 #%llu %d->%d %s src=%llx inv=%d",
             static_cast<unsigned long long>(n), old, v, neg ? "负向" : "正向",
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(__builtin_return_address(0))),
             g_inv.load(std::memory_order_relaxed) ? 1 : 0);
    }
    /* v19：负向写入拦截改由 lifeblock_on 显式开启（默认关）。
     * 本轮测"抬生命"，若同时拦负向写入，结算结果无法归因到抬升本身。 */
    if (neg && g_inv.load(std::memory_order_relaxed) && g_lifeBlock.load(std::memory_order_relaxed)) {
        const uint64_t b = g_writeBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
        if (b <= 5 || (b % 100) == 0) {
            LOGI(FV "| 无敌(写入侧) 拦截 #%llu %d->%d 保持 %d", static_cast<unsigned long long>(b), old, v, old);
        }
        return;   /* 源头拦截：值根本不写进去 */
    }
    if (g_origSetValue) g_origSetValue(self, v);
}

/* ================================================================
 *  v15：OnLifeChange 观察钩（默认装载，不再依赖 lc 标记）
 *
 *  实参（argc=2 / static=0）：x0 = this(XNpc)，x1 = XAttrib&（**就是 Life 元素本身**），
 *  x2 = Int32 diff。x1 与 [XNpc+0x168]+0x20+1*0x24 指向同一个 0x24 字节元素。
 *
 *  为什么必须装：v14 只留 SetValue 钩，而 tick 里的 PlayerNpc() 在本进程解析不出
 *  （player 恒 0），g_lifeElem 恒 0 ⇒ 钩内 s != elem 恒成立 ⇒ 我方生命写入全部透传。
 *  受击现场一次调用即可把两条链补上，比 tick 轮询快一个数量级：
 *    ① camp&1（或 self==g_player）且 g_player==0 ⇒ g_player = self（player 补位）
 *    ② g_lifeElem = x1（elem 补位；带 max 合理性闸，防实参顺序不符时锁进垃圾指针）
 *
 *  纪律：**只观察，不拦截、不改值**（v14 的生命侧兜底与 kill 归零都不在本钩内），
 *        原函数照常调用，行为与未装钩完全一致。
 * ================================================================ */
void HookLifeChange(void* self, void* life, int32_t diff) {
    const uint64_t s = reinterpret_cast<uint64_t>(self);
    const uint64_t lp = reinterpret_cast<uint64_t>(life);
    const uint64_t n = g_lcCalls.fetch_add(1, std::memory_order_relaxed) + 1;

    int32_t camp = 0;
    if (HeapPtr(s) && Il2Cpp::IsReadableRange(static_cast<uintptr_t>(s), 0x58)) camp = Rd32(self, 0x54);
    uint64_t pl = g_player.load(std::memory_order_relaxed);
    const bool isPlayer = ((camp & 1) != 0) || (s != 0 && s == pl);
    const bool readable = HeapPtr(lp) && Il2Cpp::IsReadableRange(static_cast<uintptr_t>(lp), 0x20);

    /* ① player 补位：与 tick 的 PlayerNpc() 无关，现场拿到就用 */
    if (isPlayer && HeapPtr(s) && pl == 0) {
        uint64_t expect = 0;
        if (g_player.compare_exchange_strong(expect, s, std::memory_order_relaxed)) {
            const uint64_t k = g_playerFixes.fetch_add(1, std::memory_order_relaxed) + 1;
            LOGI(FV "| player 补位 self=%llx camp=%d（OnLifeChange 现场 第%llu 次）",
                 static_cast<unsigned long long>(s), camp, static_cast<unsigned long long>(k));
        }
        pl = g_player.load(std::memory_order_relaxed);
    }

    /* ② elem 补位：x1 就是 Life 元素，直接锁 */
    if (readable && isPlayer) {   /* v15.1：只认我方；敌方(diff<0,camp!=1)不得覆盖 elem（02:25 日志实证 elem 在 boss/我方间来回跳，SetValue 拦的全是 boss 血） */
        const uint64_t cur = g_lifeElem.load(std::memory_order_relaxed);
        if (cur != lp) {
            const int32_t vl = Rd32(life, 0x18);
            const int32_t mx = Rd32(life, 0x1c);
            if (mx > 0 && mx <= 200000000 && vl >= 0) {
                g_lifeElem.store(lp, std::memory_order_relaxed);
                const uint64_t k = g_lcFixes.fetch_add(1, std::memory_order_relaxed) + 1;
                LOGI(FV "| elem 补位 elem=%llx self=%llx camp=%d diff=%d 当前=%d/%d 我方=%d（LC#%llu 第%llu 次）",
                     static_cast<unsigned long long>(lp), static_cast<unsigned long long>(s), camp, diff,
                     vl, mx, isPlayer ? 1 : 0, static_cast<unsigned long long>(n),
                     static_cast<unsigned long long>(k));
            } else {
                const uint64_t rj = g_elemReject.fetch_add(1, std::memory_order_relaxed) + 1;
                if (rj <= 3) {
                    LOGW(FV "| elem 候选被拒 elem=%llx self=%llx cur=%d max=%d diff=%d"
                            "（实参顺序可能不是 (this,XAttrib&,Int32)）",
                         static_cast<unsigned long long>(lp), static_cast<unsigned long long>(s), vl, mx, diff);
                }
            }
        }
    }

    /* 采样（只读，供心跳与结算侧判断） */
    if (isPlayer && readable) {
        g_life.store(lp, std::memory_order_relaxed);
        g_lifeVal.store(Rd32(life, 0x18), std::memory_order_relaxed);
        g_lifeMax.store(Rd32(life, 0x1c), std::memory_order_relaxed);
    }
    if (g_origLife) g_origLife(self, life, diff);   /* 纯观察：不改值、不拦截 */
}

/* ================================================================
 *  v9 取证：结算对比快照（只读，不改状态）
 *
 *  目标：把"小怪关(能过) vs boss 关(弹 (0))"两侧的结算上报体与逐帧摘要
 *  摆在同一张表上比较，回答"(0) 到底记的是哪一处不一致"。
 *  XFightResultData 关键偏移来自前几轮反汇编（XFightResult.Settle 写点）：
 *    0x19 IsWin(strb) 0x40 SettleFrame 0x4c SettleCode
 *    0x68 DamagedTimes 0x70 HighestDamage 0x78 TotalDamage 0x80 TotalDamaged
 *    0x84 TotalCure 0xfc DeathTotalEnemy 0x108 0x140
 *  未列出的字段用整段 hexdump 兜底（0x180 覆盖全部已知字段）。
 * ================================================================ */
void HexDump(const char* tag, const void* p, size_t len) {
    if (!p) { LOGI(FV "| %s null", tag); return; }
    if (!Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(p), len)) {
        LOGI(FV "| %s 不可读 len=%u", tag, static_cast<unsigned>(len));
        return;
    }
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t off = 0; off + 16 <= len; off += 16) {
        LOGI(FV "| %s +%03u  %08x %08x %08x %08x", tag, static_cast<unsigned>(off),
             static_cast<unsigned>(Rd32(b, off)), static_cast<unsigned>(Rd32(b, off + 4)),
             static_cast<unsigned>(Rd32(b, off + 8)), static_cast<unsigned>(Rd32(b, off + 12)));
    }
}

void DumpResultData(const char* why, void* rd) {
    const char* cn = Il2Cpp::GetApi().ClassName(rd);
    LOGI(FV "| [RD:%s] cls=%s ptr=%llx", why, cn && cn[0] ? cn : "?",
         static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(rd)));
    HexDump("RD", rd, 0x180);
    const uint64_t contU = Rd64(rd, 0xd0);
    if (!HeapPtr(contU)) {
        LOGI(FV "| [RD] +0xd0 非堆 ptr=%llx", static_cast<unsigned long long>(contU));
        return;
    }
    void* cont = reinterpret_cast<void*>(contU);
    void* items = reinterpret_cast<void*>(Rd64(cont, 0x10));
    const int32_t size = Rd32(cont, 0x18);
    const int32_t cap = items ? Rd32(items, 0x18) : -1;
    const char* ccn = Il2Cpp::GetApi().ClassName(cont);
    LOGI(FV "| [RD] 帧哈希容器 cls=%s size=%d items.len=%d items=%p", ccn && ccn[0] ? ccn : "?", size, cap, items);
    if (items && cap > 0) HexDump("RDH", static_cast<const uint8_t*>(items) + 0x20, 0x80);
}

void HookResultSerialize(void* self, void* a1, void* a2, void* a3, void* a4) {
    /* v9：无条件取证（每局前 3 次序列化各 dump 一遍；小怪关/boss 关各打一份即可对比） */
    {
        const uint64_t n = g_serDumps.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 3) {
            void* cands[4] = {a1, a2, a3, a4};
            LOGI(FV "| [Ser#%llu] 帧哈希调用=%llu DoCheck=%llu 序列化次数=%llu",
                 static_cast<unsigned long long>(n), static_cast<unsigned long long>(g_rcCalls.load()),
                 static_cast<unsigned long long>(g_doCheckCalls.load()),
                 static_cast<unsigned long long>(g_serDumps.load()));
            for (int i = 0; i < 4; ++i) {
                void* c = cands[i];
                if (!c || !Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(c), 0x140)) continue;
                const char* cn = Il2Cpp::GetApi().ClassName(c);
                if (!cn || !cn[0]) continue;
                LOGI(FV "| [Ser#%llu] arg%d cls=%s ptr=%llx", static_cast<unsigned long long>(n), i, cn,
                     static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(c)));
                if (strcmp(cn, "XFightResultData") == 0) DumpResultData("Serialize", c);
            }
        }
    }
    if (g_inv.load(std::memory_order_relaxed)) {
        const int32_t v = g_lifeVal.load(std::memory_order_relaxed);
        const int32_t mx = g_lifeMax.load(std::memory_order_relaxed);
        if (v > 0 && mx > 0 && v >= mx) {
            void* cands[4] = {a1, a2, a3, a4};
            for (int i = 0; i < 4; ++i) {
                void* c = cands[i];
                if (!c || !Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(c), 0x160)) continue;
                const char* cn = Il2Cpp::GetApi().ClassName(c);
                if (!cn || strcmp(cn, "XFightResultData") != 0) continue;
                Wr32(c, 0x80, 0);
                Wr32(c, 0x68, 0);
                Wr32(c, 0x84, 0);
                break;
            }
        }
    }
    if (g_origResultSer) g_origResultSer(self, a1, a2, a3, a4);
}

/* ---- v9 取证：逐帧摘要调用计数（XFight.RecordHashCode/0，只读 this@0x14 帧号） ---- */
void HookRecordHashCode(void* self) {
    const uint64_t n = g_rcCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    const int32_t fr = Rd32(self, 0x14);
    if (n <= 3 || (n % 300) == 0) {
        LOGI(FV "| 帧哈希 #%llu frame=%d", static_cast<unsigned long long>(n), fr);
    }
    if (g_origRC) g_origRC(self);
}

/* ---- v9 取证：联网上行 (frame,hash) 计数（离线关卡应恒 0） ---- */
void HookDoCheck(void* a0, void* a1) {
    const uint64_t n = g_doCheckCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 6 || (n % 200) == 0) {
        LOGI(FV "| DoCheck #%llu a0=%llx a1=%llx", static_cast<unsigned long long>(n),
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(a0)),
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(a1)));
    }
    if (g_origDC) g_origDC(a0, a1);
}

/* ---- v18 取证：把 hook 拿到的 lr 换算回文件内 RVA，便于与静态地址对照 ---- */
uintptr_t CallerRva(uintptr_t ra) {
    const uintptr_t lb = LibBase("libil2cpp.so");
    return (lb && ra > lb) ? (ra - lb) : 0;
}

/* v18：读两个"这局到底联不联网"的门控位（只读，不改）
 *   XFight+0xb0  = XFightOnlineManager 实例（null ⇒ 逐帧 DoCheck 不会发）
 *   XFight+0x288 = 操作校验开关（0 ⇒ CheckActivate 不会发 SendOperationCheck） */
void LogFightGates(const char* tag) {
    if (!g_kFight) return;
    Il2Cpp::Api& api = Il2Cpp::GetApi();
    void* inst = api.StaticRefField(g_kFight, "<Instance>k__BackingField");
    if (!inst || !Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(inst), 0x290)) {
        LOGW(FV "| [NET] %s 取 XFight 实例失败 inst=%p", tag, inst);
        return;
    }
    void* mgr = *reinterpret_cast<void**>(reinterpret_cast<char*>(inst) + 0xb0);
    const int32_t opChk =
        static_cast<int32_t>(*reinterpret_cast<uint8_t*>(reinterpret_cast<char*>(inst) + 0x288));
    LOGI(FV "| [NET] %s XFight+0xb0(onlineMgr)=%p +0x288(opCheck)=%d", tag, mgr, opChk);
}

/* ---- v18 取证：操作校验上行（XFight.CheckActivate 里 frame%N==0 时调用） ---- */
void HookSendOperationCheck() {
    const uint64_t n = g_socCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 6 || (n % 100) == 0) {
        const uintptr_t ra = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
        LOGI(FV "| [NET] SendOperationCheck #%llu 调用方 rva=0x%zx",
             static_cast<unsigned long long>(n), static_cast<size_t>(CallerRva(ra)));
        if (n == 1) LogFightGates("首次上行");
    }
    if (g_origSOC) g_origSOC();
}

void HookTryDie(void* self, void* ctx, void* atk, void* hit) {
    const uint64_t s = reinterpret_cast<uint64_t>(self);
    if (g_inv.load(std::memory_order_relaxed) &&
        ((Rd32(self, 0x54) & 1) != 0 || (s != 0 && s == g_player.load(std::memory_order_relaxed)))) {
        return;
    }
    if (g_origTryDie) g_origTryDie(self, ctx, atk, hit);
}

/* ================================================================
 *  无敌主路径（第六轮换实现）：XDamageManager.CheckDamageValid/3 => false
 *
 *  语义（v10 已实证修正）：该方法是"这次伤害是否成立"的判定，返回 false
 *  ⇒ 调用方 6 个点全部跳到纯返回尾块（伤害施加与记录整段被跳过），且 false 只有
 *  a3@0x60==0 一个出口。v8 直接 return false 仍弹 (0)：跳过了 CDV 自带的无效收尾。
 *  v10 改为写 0 后走原函数（见下方 HookCheckDamageValid）。
 *
 *  入参类型不可凭猜：装钩时打印 argc/static/参数类型名；运行前 4 次调用打印
 *  实参类名，命中时打印第几个实参是我方 Npc。static/实例两种形态都兼容
 *  （只在 3 个实参里找"严格意义上的我方 XNpc"，不假定参数顺序）。
 * ================================================================ */
bool HookCheckDamageValid(void* self, void* a1, void* a2, void* a3) {
    const uint64_t call = g_cdvCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (call <= 4) {
        char d0[40], d1[40], d2[40], d3[40];
        ObjectDesc(self, d0, sizeof(d0));
        ObjectDesc(a1, d1, sizeof(d1));
        ObjectDesc(a2, d2, sizeof(d2));
        ObjectDesc(a3, d3, sizeof(d3));
        LOGI(FV "| CDV 调用 #%llu 实参=[this:%s npc:%s ctx:%s dmg:%s]", static_cast<unsigned long long>(call), d0,
             d1, d2, d3);
        /* v9/v10：把第 4 个实参（XDamageMagicContext）前 0x80 打出来，与
         * CDV字段 解析出的偏移对账（CDV.ctx.after 是清零后的同一段）。 */
        if (call <= 2 && Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(a3), 0x80)) {
            HexDump("CDV.ctx", a3, 0x80);
        }
    }
    /* v10 甲方案：不再 return false。
     *   return false 会跳过 CDV 自带的无效收尾（清 ctx+0x18 + 两次分发 + 0x656d968），
     *   与"游戏自己判无效"差一层行为；改为把伤害数值写 0 后照常调用原函数：
     *   原函数判有效 => 管线按 0 伤害产出合法记录；原函数判无效 => 它自己的收尾照常跑。 */
    void* args[3] = {a1, a2, a3};
    int hitArg = -1;
    void* hitCtx = nullptr;
    if (g_inv.load(std::memory_order_relaxed)) {
        for (int i = 0; i < 3; ++i) {
            if (!IsOursNpcStrict(args[i])) continue;
            hitArg = i + 1;
            /* 伤害上下文按类指纹找：先看第 4 实参，再看另外两个（不假定参数位置） */
            if (g_clsDmgCtx) {
                if (ObjIsCls(a3, g_clsDmgCtx)) {
                    hitCtx = a3;
                } else {
                    for (int j = 0; j < 3; ++j) {
                        if (j == i) continue;
                        if (ObjIsCls(args[j], g_clsDmgCtx)) {
                            hitCtx = args[j];
                            break;
                        }
                    }
                }
            }
            break;
        }
    }
    uint64_t zn = 0;
    int applied = 0;
    if (hitArg > 0 && !hitCtx) {
        const uint64_t miss = g_cdvCtxMiss.fetch_add(1, std::memory_order_relaxed) + 1;
        if (miss <= 3 || (miss % 100) == 0) {
            LOGW(FV "| CDV清零 跳过 #%llu arg=%d：伤害上下文未命中（类=%s）",
                 static_cast<unsigned long long>(miss), hitArg, g_clsDmgCtx ? "已解析" : "未解析");
        }
    }
    if (hitCtx) {
        zn = g_cdvZeroed.fetch_add(1, std::memory_order_relaxed) + 1;
        char det[256];
        det[0] = 0;
        int dk = 0;
        for (int f = 0; f < 4; ++f) {
            if (!g_dmgNum[f].off) continue;
            const int cap = static_cast<int>(sizeof(det)) - dk;
            if (cap <= 1) break;
            if (g_dmgNum[f].width == 8) {
                const int64_t ov = static_cast<int64_t>(Rd64(hitCtx, g_dmgNum[f].off));
                Wr64z(hitCtx, g_dmgNum[f].off);
                dk += snprintf(det + dk, static_cast<size_t>(cap), "%s%s@0x%zx(w8)=%lld", dk ? " " : "",
                               g_dmgNum[f].name, g_dmgNum[f].off, static_cast<long long>(ov));
            } else {
                const int32_t ov = Rd32(hitCtx, g_dmgNum[f].off);
                Wr32(hitCtx, g_dmgNum[f].off, 0);
                dk += snprintf(det + dk, static_cast<size_t>(cap), "%s%s@0x%zx(w4)=%d", dk ? " " : "",
                               g_dmgNum[f].name, g_dmgNum[f].off, ov);
            }
            ++applied;
        }
        if (zn <= 10) {
            LOGI(FV "| CDV清零 #%llu arg=%d npc=%llx ctx=%llx 字段=%d/%d 旧值[%s]",
                 static_cast<unsigned long long>(zn), hitArg,
                 static_cast<unsigned long long>(reinterpret_cast<uint64_t>(args[hitArg - 1])),
                 static_cast<unsigned long long>(reinterpret_cast<uint64_t>(hitCtx)), applied,
                 g_dmgNumCount, det);
            if (zn <= 2 && Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(hitCtx), 0x80)) {
                HexDump("CDV.ctx.after", hitCtx, 0x80);
            }
        } else if ((zn % 50) == 0) {
            LOGI(FV "| CDV清零 #%llu 累计清零=%llu 走true=%llu 字段=%d/%d",
                 static_cast<unsigned long long>(zn),
                 static_cast<unsigned long long>(g_cdvZeroed.load()),
                 static_cast<unsigned long long>(g_cdvTruePass.load()), applied, g_dmgNumCount);
        }
    }
    const bool ret = g_origCDV ? g_origCDV(self, a1, a2, a3) : false;
    if (hitCtx) {
        if (ret) g_cdvTruePass.fetch_add(1, std::memory_order_relaxed);
        if (zn <= 10) {
            LOGI(FV "| CDV清零 #%llu 原函数返回=%d", static_cast<unsigned long long>(zn), ret ? 1 : 0);
        }
    }
    return ret;
}

/* ---- 可选：ProcessDamage 置 0（A/B 用，默认不装） ---- */
void ZeroDamagePacks(void** args, uint64_t* hitTarget) {
    for (int i = 0; i < 20; ++i) {
        void* o = args[i];
        if (!o || !HeapPtr(reinterpret_cast<uint64_t>(o))) continue;
        if (!Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(o), 8)) continue;
        void* cls = nullptr;
        memcpy(&cls, o, 8);
        int k = -1;
        for (int c = 0; c < 3; ++c) {
            if (g_packCls[c] && cls == g_packCls[c]) { k = c; break; }
        }
        if (k < 0) continue;
        if (g_packTargetOff[k] == 0) continue;
        const uint64_t tgt = Rd64(o, g_packTargetOff[k]);
        if (!PlayerSidePtr(tgt)) continue;
        for (int v = 0; v < 3; ++v) {
            if (g_packValOff[k][v]) Wr32(o, g_packValOff[k][v], 0);
        }
        *hitTarget = tgt;
        return;
    }
}

void HookProcessDamage(void* a0, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8,
                       void* a9, void* a10, void* a11, void* a12, void* a13, void* a14, void* a15, void* a16,
                       void* a17, void* a18, void* a19) {
    const uint64_t call = g_pdCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((call % 200) == 0) {
        LOGI(FV "| PD 调用 #%llu inv=%d", static_cast<unsigned long long>(call), g_inv.load() ? 1 : 0);
    }
    if (g_inv.load(std::memory_order_relaxed)) {
        void* args[20] = {a0, a1, a2,  a3,  a4,  a5,  a6,  a7,  a8,  a9,
                          a10, a11, a12, a13, a14, a15, a16, a17, a18, a19};
        uint64_t tgt = 0;
        ZeroDamagePacks(args, &tgt);
        if (tgt) {
            const uint64_t n = g_dmgZeroHits.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n <= 10 || (n % 100) == 0) {
                LOGI(FV "| 伤害置0 命中 #%llu target=%llx", static_cast<unsigned long long>(n),
                     static_cast<unsigned long long>(tgt));
            }
        }
    }
    if (g_origPD) {
        g_origPD(a0, a1, a2,  a3,  a4,  a5,  a6,  a7,  a8,  a9,
                 a10, a11, a12, a13, a14, a15, a16, a17, a18, a19);
    }
}

/* ---------------- 卸载（可被 tick 线程自触发） ---------------- */
int UnloadInternal(bool joinSelf);

/* ---------------- 定时线程：开关轮询 + 能量回填 ---------------- */
void* TickThread(void*) {
    LOGI(FV "| tick 线程启动 间隔=200ms");
    while (!g_unloadReq.load(std::memory_order_relaxed)) {
        /* 卸钩标记：必须带内容且与本实例版本不同才卸。
         *   "unload"            → 无条件卸（调试用）
         *   "zspms_feat_vN.so"  → 只有 N 与本实例不同才卸（换版本）
         *   空 / 相同版本        → 忽略并删掉（2026-12-02 实测：无内容判据的裸标记
         *                        会在装载后十几秒误触发，把刚装好的钩全卸掉） */
        const std::string mk = BaseDir() + "/feat_unload";
        if (access(mk.c_str(), F_OK) == 0) {
            char buf[96];
            memset(buf, 0, sizeof(buf));
            FILE* f = fopen(mk.c_str(), "r");
            size_t n = 0;
            if (f) {
                n = fread(buf, 1, sizeof(buf) - 1, f);
                fclose(f);
            }
            unlink(mk.c_str());
            std::string body(buf, n);
            bool wantUnload = body.find("unload") != std::string::npos;
            if (!wantUnload) {
                int mine = 0, theirs = -1;
                for (const char* p = kVer; *p; ++p) {
                    if (*p >= '0' && *p <= '9') mine = mine * 10 + (*p - '0');
                }
                for (char c : body) {
                    if (c >= '0' && c <= '9') theirs = (theirs < 0 ? 0 : theirs * 10) + (c - '0');
                }
                if (theirs >= 0 && theirs != mine) wantUnload = true;
            }
            if (!wantUnload) {
                LOGI(FV "| feat_unload 标记内容与本版本无关（%s），忽略", body.c_str());
            } else {
                LOGW(FV "| 收到 feat_unload（%s），卸载本实例；注意 houdini 转译缓存可能仍指向已释放跳板，"
                        "随后的战斗内调用可能崩溃 ⇒ 卸钩后请重启游戏",
                     body.c_str());
                UnloadInternal(false);
                return nullptr;
            }
        }
        RefreshSwitches();
        const uint64_t npc = PlayerNpc();
        if (npc) g_player.store(npc, std::memory_order_relaxed);
        /* v14：锁定我方 Life 元素（[XNpc+0x168] + 0x20 + 1*0x24），并周期采样。
         * 写入钩子靠这个指针判断"是不是我方生命"，漏拦截检测也靠它。 */
        uint64_t lifeElem = 0;
        if (npc) {
            const uint64_t attribs = Rd64(reinterpret_cast<void*>(npc), 0x168);
            if (HeapPtr(attribs)) {
                const uint64_t e = attribs + 0x20 + 0x24;
                if (Il2Cpp::IsReadableRange(static_cast<uintptr_t>(e), 0x24)) lifeElem = e;
            }
        }
        if (lifeElem) {
            if (g_lifeElem.load(std::memory_order_relaxed) != lifeElem) {
                g_lifeElem.store(lifeElem, std::memory_order_relaxed);
                LOGI(FV "| 生命元素锁定 elem=%llx npc=%llx 当前=%d/%d",
                     static_cast<unsigned long long>(lifeElem), static_cast<unsigned long long>(npc),
                     Rd32(reinterpret_cast<void*>(lifeElem), 0x18), Rd32(reinterpret_cast<void*>(lifeElem), 0x1c));
            } else {
                const int32_t lv = Rd32(reinterpret_cast<void*>(lifeElem), 0x18);
                const int32_t lm = Rd32(reinterpret_cast<void*>(lifeElem), 0x1c);
                g_hbLife.store(lv, std::memory_order_relaxed);
                g_hbLifeMax.store(lm, std::memory_order_relaxed);
                const int32_t prev = g_prevLife.exchange(lv, std::memory_order_relaxed);
                const uint64_t wl = g_writeLife.load(std::memory_order_relaxed);
                if (prev > 0 && lv < prev && wl == g_prevSeenWrites.load(std::memory_order_relaxed)) {
                    const uint64_t m = g_writeMissDrop.fetch_add(1, std::memory_order_relaxed) + 1;
                    if (m <= 10 || (m % 20) == 0) {
                        LOGW(FV "| 漏拦截 life %d->%d（SetValue 未被调用 ⇒ 存在直写路径）", prev, lv);
                    }
                }
                g_prevSeenWrites.store(wl, std::memory_order_relaxed);
            }
        }
        /* v19：生命抬升（lifeboost）——先 max 后 value，避免 value>max 的中间态。
         * 只在 inv_on=1 且 lifeboost_on!=0（缺省开）时执行。
         * 同一元素出现第二次抬升 ⇒ 游戏自己把 max 写回去了，单独计数告警（限频）。 */
        const uint64_t bElem = lifeElem ? lifeElem : g_lifeElem.load(std::memory_order_relaxed);
        if (bElem && g_boostOn.load(std::memory_order_relaxed) && g_inv.load(std::memory_order_relaxed) &&
            Il2Cpp::IsReadableRange(static_cast<uintptr_t>(bElem), 0x24)) {
            void* be = reinterpret_cast<void*>(bElem);
            const int32_t bv = Rd32(be, 0x18);
            const int32_t bm = Rd32(be, 0x1c);
            if (bm > 0 && bv >= 0 && bm < kBoostVal) {
                if (g_boostElem.load(std::memory_order_relaxed) != bElem) {
                    g_boostElem.store(bElem, std::memory_order_relaxed);
                    g_boostSeq.store(0, std::memory_order_relaxed);
                }
                Wr32(be, 0x1c, kBoostVal);
                Wr32(be, 0x18, kBoostVal);
                const uint32_t seq = g_boostSeq.fetch_add(1, std::memory_order_relaxed) + 1;
                g_boostWrites.fetch_add(1, std::memory_order_relaxed);
                if (seq == 1) {
                    LOGI(FV "| 生命抬升 #1 elem=%llx %d/%d → %d/%d（lifeboost 生效）",
                         static_cast<unsigned long long>(bElem), bv, bm, kBoostVal, kBoostVal);
                } else if (seq == 2 || (seq % 50) == 0) {
                    const uint64_t rv = g_boostReverts.fetch_add(1, std::memory_order_relaxed) + 1;
                    if (rv <= 5 || (rv % 50) == 0) {
                        LOGW(FV "| 生命抬升回退 #%llu elem=%llx 被写回 %d/%d → 再抬 %d/%d（本次第 %u 抬）",
                             static_cast<unsigned long long>(rv), static_cast<unsigned long long>(bElem),
                             bv, bm, kBoostVal, kBoostVal, seq);
                    }
                }
            }
        }
        const uint64_t n = g_tickCount.fetch_add(1, std::memory_order_relaxed) + 1;
        if (g_energy.load(std::memory_order_relaxed) && npc) {
            uint64_t attribs = Rd64(reinterpret_cast<void*>(npc), 0x168);
            if (HeapPtr(attribs)) {
                void* elem = reinterpret_cast<void*>(attribs + 0x20 + 2 * 0x24);
                const int32_t maxValue = Rd32(elem, 0x1c);
                if (maxValue > 0 && maxValue <= 1000000 && Rd32(elem, 0x18) < maxValue) {
                    Wr32(elem, 0x18, maxValue);
                }
            }
        }
        if ((n % 25) == 0) {
            LOGI(FV "| 心跳 tick=%llu inv=%d kill=%d energy=%d hitblock=%d 免疫=%llu/我方=%llu/拦截=%llu 原true=%llu player=%llx lc=%llu（elem补=%llu player补=%llu 拒绝=%llu 自举候选=%u） cdv清零=%llu/true=%llu/调用=%llu 生命(LC)=%d/%d 心跳采样=%d/%d 写入=%llu(负=%llu 拦截=%llu 漏=%llu) elem=%llx pd=%llu",
                 static_cast<unsigned long long>(n), g_inv.load() ? 1 : 0, g_kill.load() ? 1 : 0,
                 g_energy.load() ? 1 : 0, g_hitblock.load() ? 1 : 0,
                 static_cast<unsigned long long>(g_immuneCalls.load()),
                 static_cast<unsigned long long>(g_immuneOurs.load()),
                 static_cast<unsigned long long>(g_immuneBlocked.load()),
                 static_cast<unsigned long long>(g_immuneTrue.load()),
                 static_cast<unsigned long long>(g_player.load()),
                 static_cast<unsigned long long>(g_lcCalls.load()),
                 static_cast<unsigned long long>(g_lcFixes.load()),
                 static_cast<unsigned long long>(g_playerFixes.load()),
                 static_cast<unsigned long long>(g_elemReject.load()),
                 g_bootSeen.load(std::memory_order_relaxed),
                 static_cast<unsigned long long>(g_cdvZeroed.load()),
                 static_cast<unsigned long long>(g_cdvTruePass.load()),
                 static_cast<unsigned long long>(g_cdvCalls.load()),
                 static_cast<int>(g_lifeVal.load()), static_cast<int>(g_lifeMax.load()),
                 static_cast<int>(g_hbLife.load()), static_cast<int>(g_hbLifeMax.load()),
                 static_cast<unsigned long long>(g_writeLife.load()),
                 static_cast<unsigned long long>(g_writeNeg.load()),
                 static_cast<unsigned long long>(g_writeBlocked.load()),
                 static_cast<unsigned long long>(g_writeMissDrop.load()),
                 static_cast<unsigned long long>(g_lifeElem.load()),
                 static_cast<unsigned long long>(g_pdCalls.load()));
            LOGI(FV "| 定怪心跳 st=%d fz=%d 施放(3)=%llu/敌=%llu/拦=%llu 施放(5)=%llu/敌=%llu/拦=%llu "
                    "移动=%llu/敌=%llu/拦=%llu 索敌=%llu/敌=%llu/拦=%llu",
                 g_stopatk.load() ? 1 : 0, g_freeze.load() ? 1 : 0,
                 static_cast<unsigned long long>(g_cast3Calls.load()),
                 static_cast<unsigned long long>(g_cast3Enemy.load()),
                 static_cast<unsigned long long>(g_cast3Blocked.load()),
                 static_cast<unsigned long long>(g_cast5Calls.load()),
                 static_cast<unsigned long long>(g_cast5Enemy.load()),
                 static_cast<unsigned long long>(g_cast5Blocked.load()),
                 static_cast<unsigned long long>(g_moveCalls.load()),
                 static_cast<unsigned long long>(g_moveEnemy.load()),
                 static_cast<unsigned long long>(g_moveBlocked.load()),
                 static_cast<unsigned long long>(g_tgtCalls.load()),
                 static_cast<unsigned long long>(g_tgtEnemy.load()),
                 static_cast<unsigned long long>(g_tgtBlocked.load()));
        }
        if ((n % 25) == 0) {
            const uint64_t bhe = g_lifeElem.load(std::memory_order_relaxed);
            LOGI(FV "| 生命抬升 生效=%d block=%d 抬升=%llu 回退=%llu elem=%llx 实测=%d/%d",
                 (g_boostOn.load(std::memory_order_relaxed) && g_inv.load(std::memory_order_relaxed)) ? 1 : 0,
                 g_lifeBlock.load(std::memory_order_relaxed) ? 1 : 0,
                 static_cast<unsigned long long>(g_boostWrites.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(g_boostReverts.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(bhe),
                 bhe ? Rd32(reinterpret_cast<void*>(bhe), 0x18) : 0,
                 bhe ? Rd32(reinterpret_cast<void*>(bhe), 0x1c) : 0);
        }
        usleep(200 * 1000);
    }
    LOGI(FV "| tick 线程退出");
    return nullptr;
}

/* ---------------- 装钩 / 卸钩 ---------------- */
inline void* MethodPtr(void* methodInfo) {
    return methodInfo ? *reinterpret_cast<void**>(methodInfo) : nullptr;
}

bool InstallOne(HookSlot* h) {
    if (!h->target) {
        LOGE(FV "| 挂点 %s 未解析到", h->name);
        return false;
    }
    if (!Il2Cpp::IsExecutableRange(reinterpret_cast<uintptr_t>(h->target), 16)) {
        LOGE(FV "| 挂点 %s 不在可执行页 %p", h->name, h->target);
        return false;
    }
    {
        const int nbytes = (strcmp(h->name, "CheckDamageValid") == 0) ? 48 : 16;
        char hex[128];
        int k = 0;
        for (int i = 0; i < nbytes; ++i) {
            unsigned b = 0;
            memcpy(&b, reinterpret_cast<const uint8_t*>(h->target) + i, 1);
            k += snprintf(hex + k, sizeof(hex) - k, "%02x", b);
            if ((i % 4) == 3 && i + 1 < nbytes) hex[k++] = ' ';
        }
        hex[k] = 0;
        LOGI(FV "| 入口字节 %s(%dB) = %s", h->name, nbytes, hex);
    }
    if (g_mode == "off") {
        LOGI(FV "| 挂点 %s 跳过（off 模式）", h->name);
        return false;
    }
    const JumpInfo ji = ProbeEntry(h->target);
    if (ji.isThunk) {
        LOGI(FV "| 挂点 %s 入口是转发桩(adrp/add/br)，字节未被改写 => 之前那层钩没落到入口", h->name);
    }
    h->preHooked = ji.isJump;
    h->prevJump = ji.target;
    if (ji.isJump) {
        LOGW(FV "| 挂点 %s 入口已是跳转 insn=%08x -> %p（疑似既有钩）", h->name, ji.insn, ji.target);
        if (!ModeForces(h->name)) {
            LOGW(FV "| 挂点 %s 跳过（%s 模式，避免二次 hook 破坏旧 trampoline）", h->name, g_mode.c_str());
            return false;
        }
        LOGW(FV "| 挂点 %s 强制二次 hook（force 模式）", h->name);
    }
    void* orig = nullptr;
    const int rc = DobbyHook(h->target, reinterpret_cast<void*>(h->repl), &orig);
    LOGI(FV "| 挂点 %s target=%p rc=%d orig=%p", h->name, h->target, rc, orig);
    if (rc != 0) return false;
    {
        uint32_t w0 = 0;
        memcpy(&w0, h->target, 4);
        const JumpInfo after = ProbeEntry(h->target);
        LOGI(FV "| 装钩后入口 %s = %08x 跳转=%d -> %p", h->name, w0, after.isJump ? 1 : 0, after.target);
    }
    *h->orig = orig;
    h->installed = true;
    return true;
}

int UnloadInternal(bool joinSelf) {
    g_unloadReq.store(true, std::memory_order_relaxed);
    if (joinSelf && g_tickRunning) {
        pthread_join(g_tickThread, nullptr);
    }
    g_tickRunning = false;
    int destroyed = 0;
    for (int i = 0; i < g_hookCount; ++i) {
        HookSlot& h = g_hooks[i];
        if (!h.installed) continue;
        const int rc = DobbyDestroy(h.target);
        LOGI(FV "| 卸钩 %s rc=%d", h.name, rc);
        if (rc == 0) ++destroyed;
        h.installed = false;
        *h.orig = nullptr;
    }
    g_inv.store(false);
    g_kill.store(false);
    g_energy.store(false);
    g_loaded.store(false);
    LOGI(FV "| 已卸载 destroyed=%d 取证汇总 帧哈希=%llu DoCheck=%llu 序列化=%llu", destroyed,
         static_cast<unsigned long long>(g_rcCalls.load()),
         static_cast<unsigned long long>(g_doCheckCalls.load()),
         static_cast<unsigned long long>(g_serDumps.load()));
    return destroyed;
}

int Unload() { return UnloadInternal(true); }

/* ================================================================
 *  XNpcCalcDamageBefore 探测（只做发现，不改行为）
 *
 *  2026-12-02 实测（在线 metadata 查询）：全库只有
 *  StatusSyncFight.XNpcCalcDamageBeforeEventArgs —— 属于联机同步程序集，
 *  单机战斗路径不存在该事件。本函数把发现结果打进日志（含命名空间与
 *  方法签名），只有命中"非 StatusSyncFight 命名空间"的候选才提示可装钩，
 *  不做盲 hook（盲 hook 一个未知 argc 的方法 = 直接破坏游戏调用约定）。
 * ================================================================ */
void DiscoverCalcDamageBefore() {
    Il2Cpp::Api& api = Il2Cpp::GetApi();
    if (!api.image_class_count || !api.image_class || !api.class_name) {
        LOGE(FV "| CalcDamageBefore 探测跳过（类枚举 API 不可用）");
        return;
    }
    size_t asmCount = 0;
    void** asms = api.Assemblies(&asmCount);
    if (!asms) return;
    int found = 0;
    for (size_t a = 0; a < asmCount && found < 8; ++a) {
        void* img = api.ImageOf(asms[a]);
        if (!img) continue;
        const uint32_t n = api.image_class_count(img);
        for (uint32_t i = 0; i < n && found < 8; ++i) {
            void* k = api.image_class(img, i);
            if (!k) continue;
            const char* nm = api.class_name(k);
            if (!nm || !strstr(nm, "CalcDamageBefore")) continue;
            const char* ns = api.class_namespace ? api.class_namespace(k) : "";
            LOGI(FV "| CalcDamageBefore 候选: %s.%s", ns && ns[0] ? ns : "(global)", nm);
            ++found;
            if (api.class_methods && api.method_get_name) {
                void* iter = nullptr;
                int shown = 0;
                while (shown < 6) {
                    void* m = api.class_methods(k, &iter);
                    if (!m) break;
                    ++shown;
                    if (!Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(m), 16)) continue;
                    const char* mn = api.method_get_name(m);
                    if (!mn || !Il2Cpp::IsReadableRange(reinterpret_cast<uintptr_t>(mn), 1)) continue;
                    int argc = -1;
                    if (api.method_param_count) argc = static_cast<int>(api.method_param_count(m));
                    LOGI(FV "|   方法 %s/%d", mn, argc);
                }
            }
            (void)ns;
        }
    }
    if (found == 0) {
        LOGI(FV "| CalcDamageBefore 探测: metadata 无同名类/方法");
    } else {
        LOGI(FV "| CalcDamageBefore 探测: 命中 %d 个类（若命名空间为 StatusSyncFight 属联机同步，单机战斗不经过）",
             found);
    }
}

/* ---------------- 入口 ---------------- */
int Entry() {
    if (g_everLoaded.load(std::memory_order_relaxed)) {
        /* dlopen 同路径 = 同实例；卸载后再 entry 会在已还原的入口上二次装钩 ⇒ 崩。
         * 换版本流程：写 feat_unload → 重启游戏 → load 新版本。 */
        LOGI(FV "| 本进程已装载过本 so，拒绝重复 entry（换版本请重启游戏）");
        return 2;
    }
    g_everLoaded.store(true, std::memory_order_relaxed);
    LOGI(FV "| 装载 entry pid=%d pkg=%s", static_cast<int>(getpid()), SelfPkg().c_str());

    g_baseDir.clear();
    const std::string base = BaseDir();
    LOGI(FV "| 开关目录 %s", base.c_str());

    g_mode = "probe";
    {
        FILE* f = fopen((base + "/feat_mode").c_str(), "r");
        if (f) {
            char b[64];
            memset(b, 0, sizeof(b));
            size_t n = fread(b, 1, sizeof(b) - 1, f);
            fclose(f);
            std::string m;
            for (size_t i = 0; i < n; ++i) {
                char c = b[i];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
                m.push_back(c);
            }
            if (!m.empty()) g_mode = m;
        }
    }
    LOGI(FV "| 模式 %s", g_mode.c_str());

    RefreshSwitches();
    LOGI(FV "| 初始开关 inv=%d kill=%d energy=%d", g_inv.load() ? 1 : 0, g_kill.load() ? 1 : 0,
         g_energy.load() ? 1 : 0);

    Il2Cpp::Api& api = Il2Cpp::GetApi();
    if (!api.ready && !api.Load()) {
        LOGE(FV "| il2cpp 未就绪（Load 失败），本次装载中止");
        return 1;
    }
    size_t asmCount = 0;
    void** asms = api.Assemblies(&asmCount);
    LOGI(FV "| il2cpp ready assemblies=%zu", asmCount);
    if (!asms || !asmCount) {
        LOGE(FV "| 程序集为空，中止");
        return 1;
    }

    void* kNpc = nullptr;
    for (size_t i = 0; i < asmCount && !kNpc; ++i) {
        void* img = api.ImageOf(asms[i]);
        if (!img) continue;
        kNpc = api.ClassFromName(img, "", "XNpc");
    }
    if (g_kFight == nullptr) g_kFight = api.FindClassByShortName("XFight");
    if (!kNpc) {
        LOGE(FV "| XNpc 未找到，中止");
        return 1;
    }
    g_clsNpc = kNpc;
    LOGI(FV "| XNpc=%p XFight=%p", kNpc, g_kFight);

    /* 伤害包类只给 ProcessDamage（可选）用；默认路径不需要，取不到不报错 */
    void* kDmg = api.FindClassByShortName("XDamageManager");
    if (kDmg) {
        static const char* kPacks[3] = {"NormalDamagePack", "RealDamagePack", "SubMagicDamagePack"};
        static const char* kVals[3][3] = {{"normalValue", "magicValue", nullptr},
                                          {"realDamage", nullptr, nullptr},
                                          {"fixedValue", "damageMagnification", nullptr}};
        for (int c = 0; c < 3; ++c) {
            void* k = api.FindClassByShortName(kPacks[c]);
            if (!k) continue;
            g_packCls[c] = k;
            g_packTargetOff[c] = api.FieldOffset(k, "target");
            for (int v = 0; v < 3; ++v) {
                g_packValOff[c][v] = kVals[c][v] ? api.FieldOffset(k, kVals[c][v]) : 0;
            }
        }
    }

    /* 挂点方法解析 + 签名诊断（对 CheckDamageValid 是本轮最关键的证据） */
    void* mCDV = kDmg ? api.GetMethod(kDmg, "CheckDamageValid", 3) : nullptr;
    void* mLife = api.GetMethod(kNpc, "OnLifeChange", 2);
    void* mDie = api.GetMethod(kNpc, "TryDie", 3);
    void* kFmt = api.FindClassByShortName("XFightResultDataFormatter");
    void* mSer = kFmt ? api.GetMethod(kFmt, "Serialize", 4) : nullptr;
    void* mPD = kDmg ? api.GetMethod(kDmg, "ProcessDamage", 20) : nullptr;

    /* v14 主挂点：XAttrib.SetValue/1（静态定位 RVA 0x4395e0c）。
     * 运行时按名解析，把 rva 打进日志与静态值对照：相等 ⇒ 静态/运行时同一函数。 */
    void* kAttrib = api.FindClassByShortName("XAttrib");
    void* mSetValue = kAttrib ? api.GetMethod(kAttrib, "SetValue", 1) : nullptr;
    {
        void* p = mSetValue ? MethodPtr(mSetValue) : nullptr;
        const uintptr_t lb = LibBase("libil2cpp.so");
        const uintptr_t rva = (lb && p && reinterpret_cast<uintptr_t>(p) > lb)
                                  ? (reinterpret_cast<uintptr_t>(p) - lb) : 0;
        LOGI(FV "| XAttrib.SetValue/1 m=%p target=%p rva=0x%zx（静态结论 0x4395e0c）", mSetValue, p,
             static_cast<size_t>(rva));
        DumpMethodSig("SetValue", mSetValue);
    }

    /* v17：定怪/怪不攻击的四个挂点（按 RVA 精确挑选同名重载） */
    void* kSkillGroup = api.FindClassByShortName("XSkillGroupComponent");
    uintptr_t rvaC3 = 0, rvaC5 = 0, rvaDM = 0, rvaST = 0;
    void* mCast3 = FindMethodByRva(kSkillGroup, "CastSkill", 0x6441c50, &rvaC3);
    void* mCast5 = FindMethodByRva(kSkillGroup, "CastSkill", 0x644461c, &rvaC5);
    void* mDoMove = FindMethodByRva(kNpc, "DoMove", 0x44b15d8, &rvaDM);
    void* mSetTgt = FindMethodByRva(kNpc, "SetFightTarget", 0x44ad3f0, &rvaST);
    LOGI(FV "| v17 挂点解析 CastSkill/3 rva=0x%zx(期望 0x6441c50) CastSkill/5 rva=0x%zx(期望 0x644461c) "
            "DoMove rva=0x%zx(期望 0x44b15d8) SetFightTarget rva=0x%zx(期望 0x44ad3f0)",
         static_cast<size_t>(rvaC3), static_cast<size_t>(rvaC5), static_cast<size_t>(rvaDM), static_cast<size_t>(rvaST));
    if (rvaC3 != 0x6441c50 || rvaDM != 0x44b15d8) {
        LOGW(FV "| v17 RVA 与本包静态结论不一致（可能热更漂移）：按解析到的指针装钩，语义需复核");
    }

    DumpMethodSig("CheckDamageValid", mCDV);
    if (mCDV) ResolveDmgNumFields(api);
    DumpMethodSig("OnLifeChange", mLife);
    DiscoverCalcDamageBefore();

    /* v11：CDV 清零改 opt-in（cdv 标记）——上一轮 15 次受击/0 承伤就是它造成的，
     * 本轮归因必须从"零受击"重新开始，不叠加变量。 */
    const bool wantCDV = mCDV && TokenHas("cdv");
    /* v14：除主挂点外全部改为 opt-in（默认全关，避免多变量互相干扰）。
     *   imm = v11 免疫闸门   lc = OnLifeChange   ser = 结算 Serialize/RD 快照
     *   die = TryDie         cdv = CDV 清零      pd = ProcessDamage      ev = 帧摘要取证 */
    const bool wantImmune = TokenHas("imm");
    const bool wantSer = TokenHas("ser");
    const bool wantDie = TokenHas("die");
    const bool wantPD = mPD && TokenHas("pd");
    const bool wantEv = TokenHas("ev");
    const bool wantNet = TokenHas("net");   /* v18：操作校验上行取证（只读） */
    const bool wantTgt = TokenHas("tgt");   /* v17：额外装索敌冻结（定怪更彻底，默认关） */
    LOGI(FV "| v17 计划 怪不攻击=1(常装/由 stopatk_on 生效) 定怪=1(常装/由 freeze_on 生效) 索敌钩=%d stopatk_on=%d freeze_on=%d（mode=%s）",
         wantTgt ? 1 : 0, g_stopatk.load() ? 1 : 0, g_freeze.load() ? 1 : 0, g_mode.c_str());
    LOGI(FV "| 计划装载 生命写入=%d 免疫闸门=%d LC=1(默认) SER=%d DIE=%d CDV=%d PD=%d（mode=%s）",
         (mSetValue ? 1 : 0), wantImmune ? 1 : 0, wantSer ? 1 : 0, wantDie ? 1 : 0,
         wantCDV ? 1 : 0, wantPD ? 1 : 0, g_mode.c_str());

    void* kOn = api.FindClassByShortName("XFightOnlineManager");
    void* mRC = g_kFight ? api.GetMethod(g_kFight, "RecordHashCode", 0) : nullptr;
    void* mDC = kOn ? api.GetMethod(kOn, "DoCheck", 2) : nullptr;
    void* mSOC = kOn ? api.GetMethod(kOn, "SendOperationCheck", 0) : nullptr;
    DumpMethodSig("RecordHashCode", mRC);
    DumpMethodSig("DoCheck", mDC);
    DumpMethodSig("SendOperationCheck", mSOC);

    if (wantImmune) ResolveImmuneGate(api);

    g_hookCount = 0;
    /* v14 主挂点：生命写入（XAttrib.SetValue/1）——默认唯一装载的钩子 */
    if (mSetValue && MethodPtr(mSetValue)) {
        g_hooks[g_hookCount++] = {"SetValue", MethodPtr(mSetValue),
                                  reinterpret_cast<void*>(HookSetValue),
                                  reinterpret_cast<void**>(&g_origSetValue), false, nullptr, false};
    } else {
        LOGE(FV "| XAttrib.SetValue/1 未解析到 ⇒ 生命写入拦截不可用");
    }
    /* v17：四个挂点默认全部安装，行为由 stopatk_on / freeze_on 在钩内实时判定
     * （开关文件 200ms 轮询，改文件即生效，不需要重新装载） */
    if (mCast3 && MethodPtr(mCast3)) {
        g_hooks[g_hookCount++] = {"CastSkill3", MethodPtr(mCast3),
                                  reinterpret_cast<void*>(HookCastSkill3),
                                  reinterpret_cast<void**>(&g_origCast3), false, nullptr, false};
    } else {
        LOGE(FV "| CastSkill/3 未解析到 ⇒ 怪不攻击不可用");
    }
    if (mCast5 && MethodPtr(mCast5)) {
        g_hooks[g_hookCount++] = {"CastSkill5", MethodPtr(mCast5),
                                  reinterpret_cast<void*>(HookCastSkill5),
                                  reinterpret_cast<void**>(&g_origCast5), false, nullptr, false};
    }
    if (mDoMove && MethodPtr(mDoMove)) {
        g_hooks[g_hookCount++] = {"DoMove", MethodPtr(mDoMove),
                                  reinterpret_cast<void*>(HookDoMove),
                                  reinterpret_cast<void**>(&g_origDoMove), false, nullptr, false};
    } else {
        LOGE(FV "| XNpc.DoMove/5 未解析到 ⇒ 定怪的移动冻结不可用");
    }
    if (wantTgt && mSetTgt && MethodPtr(mSetTgt)) {
        g_hooks[g_hookCount++] = {"SetFightTarget", MethodPtr(mSetTgt),
                                  reinterpret_cast<void*>(HookSetFightTarget),
                                  reinterpret_cast<void**>(&g_origSetTgt), false, nullptr, false};
    }
    if (wantImmune && g_mImmune && MethodPtr(g_mImmune)) {
        g_hooks[g_hookCount++] = {"CheckImmuneBeHit", MethodPtr(g_mImmune),
                                  reinterpret_cast<void*>(HookCheckImmune),
                                  reinterpret_cast<void**>(&g_origImmune), false, nullptr, false};
    }
    if (wantCDV) {
        g_hooks[g_hookCount++] = {"CheckDamageValid", MethodPtr(mCDV),
                                  reinterpret_cast<void*>(HookCheckDamageValid),
                                  reinterpret_cast<void**>(&g_origCDV), false, nullptr, false};
    }
    /* v15：OnLifeChange 观察钩**默认装载**（player / elem 补位的唯一可靠来源），
     * 不再受 lc 标记控制；钩内只观察不改值，关闭它也换不来任何安全性。 */
    if (mLife && MethodPtr(mLife)) {
        g_hooks[g_hookCount++] = {"OnLifeChange", MethodPtr(mLife),
                                  reinterpret_cast<void*>(HookLifeChange),
                                  reinterpret_cast<void**>(&g_origLife), false, nullptr, false};
    } else {
        LOGE(FV "| OnLifeChange 未解析到 ⇒ player/elem 补位钩不可用（只剩 SetValue 自举候选）");
    }
    if (wantSer) {
        g_hooks[g_hookCount++] = {"ResultSerialize", MethodPtr(mSer),
                                  reinterpret_cast<void*>(HookResultSerialize),
                                  reinterpret_cast<void**>(&g_origResultSer), false, nullptr, false};
    }
    if (wantDie) {
        g_hooks[g_hookCount++] = {"TryDie", MethodPtr(mDie), reinterpret_cast<void*>(HookTryDie),
                                  reinterpret_cast<void**>(&g_origTryDie), false, nullptr, false};
    }
    if (wantPD) {
        g_hooks[g_hookCount++] = {"ProcessDamage", MethodPtr(mPD),
                                  reinterpret_cast<void*>(HookProcessDamage),
                                  reinterpret_cast<void**>(&g_origPD), false, nullptr, false};
    }

    /* 取证两钩默认不装：RecordHashCode 在每帧热路径上，houdini 高频写入口有崩溃史
     * （第六轮 ProcessDamage 同因摘除）。要取证时 feat_mode 追加 ev 标记显式开启。 */
    if (wantEv) {
        if (mRC) {
            g_hooks[g_hookCount++] = {"RecordHashCode", MethodPtr(mRC),
                                      reinterpret_cast<void*>(HookRecordHashCode),
                                      reinterpret_cast<void**>(&g_origRC), false, nullptr, false};
        }
        if (mDC) {
            g_hooks[g_hookCount++] = {"DoCheck", MethodPtr(mDC), reinterpret_cast<void*>(HookDoCheck),
                                      reinterpret_cast<void**>(&g_origDC), false, nullptr, false};
        }
    }

    /* v18：net 标记 → 操作校验上行钩（只读计数 + 调用方 RVA）。
     * 该钩回答一问：这局到底有没有把操作流交上去。有 ⇒ 判定在服务端，客户端减法必被抓。 */
    if (wantNet) {
        if (mSOC && MethodPtr(mSOC)) {
            g_hooks[g_hookCount++] = {"SendOperationCheck", MethodPtr(mSOC),
                                      reinterpret_cast<void*>(HookSendOperationCheck),
                                      reinterpret_cast<void**>(&g_origSOC), false, nullptr, false};
        } else {
            LOGE(FV "| [NET] SendOperationCheck/0 未解析到 ⇒ 上行取证不可用（只留门控读数）");
        }
        LogFightGates("装钩时");
    }

    g_bootMs.store(NowMs(), std::memory_order_relaxed);   /* SetValue 自举的 3 秒起点 */
    int installed = 0, skipped = 0;
    for (int i = 0; i < g_hookCount; ++i) {
        if (InstallOne(&g_hooks[i])) {
            ++installed;
        } else {
            ++skipped;
        }
    }

    g_player.store(PlayerNpc(), std::memory_order_relaxed);
    g_unloadReq.store(false, std::memory_order_relaxed);
    g_loaded.store(true, std::memory_order_relaxed);
    if (pthread_create(&g_tickThread, nullptr, TickThread, nullptr) == 0) {
        g_tickRunning = true;
    } else {
        LOGE(FV "| tick 线程创建失败");
    }
    LOGI(FV "| OnLifeChange 补位钩已装载=%d（player 补位 + elem 补位，纯观察）；"
            "SetValue 自举在装载 3 秒后、elem 仍为 0 时生效",
         (mLife && MethodPtr(mLife)) ? 1 : 0);
    LOGI(FV "| 就绪 " FV " ver=%s hooks=%d skipped=%d player=%llx st=%d fz=%d cast3=%d cast5=%d move=%d tgt=%d",
         kVer, installed, skipped, static_cast<unsigned long long>(g_player.load()),
         g_stopatk.load() ? 1 : 0, g_freeze.load() ? 1 : 0,
         (mCast3 && MethodPtr(mCast3)) ? 1 : 0, (mCast5 && MethodPtr(mCast5)) ? 1 : 0,
         (mDoMove && MethodPtr(mDoMove)) ? 1 : 0, (wantTgt && mSetTgt) ? 1 : 0);
    LOGI(FV "| 就绪 " FV " ver=%s hooks=%d skipped=%d player=%llx hitblock=%d 免疫钩=%d 宿主字段=%s/0x%zx cdv清零=%d/4",
         kVer, installed, skipped, static_cast<unsigned long long>(g_player.load()),
         g_hitblock.load() ? 1 : 0, g_mImmune ? 1 : 0, g_hitNpcField, g_offHitNpc, g_dmgNumCount);
    return 0;
}

}  /* namespace fv */

/* agent 的 load 命令走 dlsym(zspms_patch_entry)，两个名字都导出 */
extern "C" __attribute__((visibility("default"))) int zspms_feat_entry(void) { return fv::Entry(); }
extern "C" __attribute__((visibility("default"))) int zspms_patch_entry(void) { return fv::Entry(); }
extern "C" __attribute__((visibility("default"))) int zspms_feat_unload(void) { return fv::Unload(); }
extern "C" __attribute__((visibility("default"))) int zspms_patch_unload(void) { return fv::Unload(); }
