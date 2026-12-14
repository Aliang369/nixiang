// ============================================================================
//  星光菜单游戏模块 — 封神阿拉德 (com.achao.ald.dev, Unity 5.6.3f1 Mono, v7a)
//
//  当前状态：【配置接入层 v1】—— 只做菜单/配置状态，玩法挂点全部未实现。
//      · 不装任何 hook、不读写任何游戏内存、不做任何判定改写；
//      · 保留 dlopen(RTLD_NOLOAD) 探测 waitLib（加载时机接线，v7a 冒烟已验）；
//      · 本层职责：三项配置（无敌 / 无限技能 / 伤害倍率）的类型/范围检查、
//        线程可见性（std::atomic）与默认值（全关、倍率中性 1）；
//      · 玩法挂点未达运行计数门禁，全部未实现（见 10_docs/封神阿拉德/…§12.2）。
//
//  v7a 已知阻塞（2026-12-13 实测，非推测）：
//    Unity/Il2CppApi.cpp:205 与 :667 把 dl_iterate_phdr 的 phdr 直接当
//    const Elf64_Phdr* 收下，v7a 下是 Elf32_Phdr ⇒ clang 报 incompatible
//    pointer types，v7a so 构建直接失败。故本文件的构建不引用该 TU
//    （见 Android_fsald.mk 差异区），且本文件不得调用 Il2Cpp:: 任何接口。
// ============================================================================

#include "FsaldMod.h"

#include <atomic>
#include <dlfcn.h>

#include "Includes/Logger.h"

#define TPL_LOG "[Fsald]"

// ── 链接活动保险（只取地址、永不调用）─────────────────────────────────────
// 目的：让 Dobby 静态库在 v7a 真的被链进来。若 Dobby/armeabi-v7a/libdobby.a 缺失
// 或不匹配 ABI，这里会直接 ld 失败；只装 hook 的骨架在占位阶段不会被 gc-sections 拉入。
// 取地址并过 Logger 的可变参（地址外泄，编译器/--gc-sections 无法消除），
// 从而保证 Dobby 静态库真的被链进 v7a so；本占位不调用它们。
extern "C" int DobbyHook(void* address, void* replace, void** origin);
extern "C" int DobbyInstrument(void* address, void* handler, void** origin);

static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_tickLogged{false};
static std::atomic<bool> g_cfgLogged{false};

// ── 配置状态（本轮唯一职责；线程可见性=std::atomic 默认 seq_cst）──────
static std::atomic<bool> g_inv{false};      // FSALD_FEAT_INV
static std::atomic<bool> g_infSkill{false};// FSALD_FEAT_INF_SKILL
static std::atomic<int>  g_dmgMul{1};       // FSALD_FEAT_DMG（中性 1）
static constexpr int kDmgMin = 1;
static constexpr int kDmgMax = 100;         // SeekBar_伤害倍率_1_100_1

// waitLib 与 Entry 的 .waitLib 保持一致；换 Mono/xLua 路线时同步改两处。
static const char* kWaitLib = "libmono.so";

bool Fsald_TryInit(JavaVM* /*vm*/) {
    if (g_ready.load()) return true;
    // RTLD_NOLOAD：只探测「是否已映射」，绝不主动加载游戏库（避免抢跑初始化）。
    void* h = dlopen(kWaitLib, RTLD_NOW | RTLD_NOLOAD);
    if (!h) {
        LOGI(TPL_LOG " placeholder: %s not mapped yet", kWaitLib);
        return false;
    }
    dlclose(h);
    g_ready.store(true);
    LOGI(TPL_LOG " placeholder ready: %s mapped (no hook installed)", kWaitLib);
    LOGI(TPL_LOG " link-probe dobby_hook=%p dobby_instrument=%p (never called)",
         (void*)&DobbyHook, (void*)&DobbyInstrument);
    return true;
}

bool Fsald_IsReady() { return g_ready.load(); }

void Fsald_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
    case FSALD_FEAT_INV:       g_inv.store(enabled);     break;
    case FSALD_FEAT_INF_SKILL: g_infSkill.store(enabled); break;
    default:
        LOGW(TPL_LOG " cfg reject: unknown feature#%d", featNum);
        return;
    }
    LOGI(TPL_LOG " cfg toggle #%d -> %d", featNum, (int)enabled);
}

void Fsald_OnValueChanged(int featNum, int value) {
    if (featNum != FSALD_FEAT_DMG) {
        LOGW(TPL_LOG " cfg reject: value for unknown feature#%d", featNum);
        return;
    }
    if (value < kDmgMin || value > kDmgMax) {
        LOGW(TPL_LOG " cfg reject: dmg=%d out of [%d,%d], keep %d",
             value, kDmgMin, kDmgMax, g_dmgMul.load());
        return;  // 非法输入：拒绝并保留原值
    }
    g_dmgMul.store(value);
    LOGI(TPL_LOG " cfg dmg -> %d", value);
}

void Fsald_Tick(const bool* /*features*/, const int* /*values*/) {
    if (g_tickLogged.exchange(true)) return;
    LOGI(TPL_LOG " config-layer tick alive (no hooks)");
    if (g_ready.load() && !g_cfgLogged.exchange(true)) {
        LOGI(TPL_LOG " cfg snapshot inv=%d inf=%d mul=%d",
             g_inv.load(), g_infSkill.load(), g_dmgMul.load());
    }
}

// ── 配置快照 C ABI（只读实现）────────────────────────────────────────
//  说明：inv/inf/mul 各自独立 atomic load，三次读取之间可能被其他线程更新，
//  故本快照**非事务性一致**；如需强一致，后续须引入统一锁/版本序号（本轮不做）。
__attribute__((visibility("default"))) unsigned int Fsald_ConfigSnapshotBits(void) {
    const unsigned int inv = g_inv.load() ? 1u : 0u;
    const unsigned int inf = g_infSkill.load() ? 1u : 0u;
    const unsigned int mul = (unsigned)g_dmgMul.load() & 0xFFu;
    return (FSALD_CFG_ABI_VERSION << 16) | (mul << 8) | (inf << 1) | inv;
}

__attribute__((visibility("default"))) int Fsald_ConfigSnapshotStruct(unsigned int expect_size, struct FsaldCfgSnapshot* out) {
    if (out == nullptr || expect_size != sizeof(struct FsaldCfgSnapshot)) return -1;
    out->magic    = FSALD_CFG_MAGIC;
    out->size     = expect_size;
    out->version  = FSALD_CFG_ABI_VERSION;
    out->dmg      = g_dmgMul.load();
    out->inv      = g_inv.load() ? 1 : 0;
    out->inf      = g_infSkill.load() ? 1 : 0;
    return 0;
}

#ifdef FSALD_CFG_TEST
// 仅测试编译（-DFSALD_CFG_TEST）时暴露只读口；正式 ABI 不定义该宏 ⇒ 不进发布 so。
extern "C" void Fsald_TestGetState(int* inv, int* inf, int* mul) {
    if (inv) *inv = g_inv.load();
    if (inf) *inf = g_infSkill.load();
    if (mul) *mul = g_dmgMul.load();
}
#endif

void Fsald_ForceClear() {
    g_ready.store(false);
    g_tickLogged.store(false);
    g_cfgLogged.store(false);
    g_inv.store(false);          // 默认全关
    g_infSkill.store(false);
    g_dmgMul.store(1);           // 倍率回中性 1
    LOGI(TPL_LOG " config cleared to defaults");
}
