/* ================================================================
 *  追迹迷城 1.0.20261127 / vc106103（TapTap）
 *  RVA 来自官方包 Il2CppDumper（2026-12-01 重 dump：
 *  libil2cpp md5 4aba6932714c90b5543b8cc790431320，metadata md5 7277d0ebc8438fdc3aef737bdf035790）。
 *  17 个目标按「命名空间.类.方法」全名重新命中（04_scripts/追迹迷城/find_rva_zjmc.py），
 *  并由 verify_rva_zjmc.py 做起点/签名/调用关系的代码反推验证（17/17 PASS）。
 *  跨版本恒定间距逐条相等（LP Dodge-Check2 +0x2C、Attack +0x1C、Partner +0x34、
 *  ATGameManager +0x17C/+0x24）⇒ 同源代码线性位移，Hook 语义原样复用。
 *  本版函数体长度：LP Check1→Check2 0xA8、Monster PDH→HP 0xB68、LP PDH→HP 0x1FC（与 11-11 相同）、
 *  BM Update→GetAlive 0x40F8（11-11 为 0x3B0C，BattleManager 有改动）。
 *  免广告：ShowRewardADS 会内联计算 3 - GetFreeSkipAdsUsedCount()，因此同时 hook
 *  UsedCount / UseFreeSkipAds / RemainingCount 三个底层入口，持续复用官方免费跳过分发。
 *  ELF bias +0x4000（RX LOAD vaddr-file = 0x4000，本版实测不变），运行时用 maps file_off。
 * ================================================================ */

#include "ZjmcMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "GameConfig.h"

enum : uintptr_t {
    ELF_BIAS = 0x4000,
    // —— 1.0.20261127 / vc106103 重定位（2026-12-01 dump，旧值全部作废）——
    RVA_BM_UPDATE              = 0x312FD70,  // BattleManager$$FixedUpdate（AOE 用）
    RVA_BM_GET_ALIVE           = 0x3133E68,  // BattleManager$$GetCurWaveAliveEnemyList
    RVA_ATK_CAN_USE            = 0x3187050,  // AttackBattleData$$CheckCurrentIsCanUse
    RVA_ATK_CUR_SP             = 0x318706C,  // AttackBattleData$$CheckCurSp
    RVA_PARTNER_CAN_USE        = 0x31874A4,  // MonsterPartnerSkillBattleData$$CheckCurrentIsCanUse
    RVA_PARTNER_CUR_SP         = 0x31874D8,  // MonsterPartnerSkillBattleData$$CheckCurSp
    RVA_LP_CHECK_1             = 0x3201F70,  // LocalPlayer$$CheckSkillUse_1
    RVA_LP_CHECK_2             = 0x3202018,  // LocalPlayer$$CheckSkillUse_2
    RVA_LP_CHECK_DODGE         = 0x3202044,  // LocalPlayer$$CheckSkillUse_Dodge（4B 跳板 → ActionState）
    RVA_LP_PROCESS_DMG         = 0x320245C,  // LocalPlayer$$ProcessDamageOrHeal
    RVA_LP_CHANGE_HP           = 0x3202658,  // LocalPlayer$$ChangeHP（非 DisplayClass 闭包）
    RVA_LP_CHECK_ACTION        = 0x3203754,  // LocalPlayer$$CheckSkillUse_ActionState
    RVA_MONSTER_PROCESS_DMG    = 0x32068F0,  // Monster$$ProcessDamageOrHeal
    RVA_MONSTER_CHANGE_HP      = 0x3207458,  // Monster$$ChangeHP
    RVA_GET_FREE_SKIP_ADS      = 0x2E798FC,  // ATGameManager$$GetFreeSkipAdsRemainingCount
    RVA_GET_FREE_SKIP_ADS_USED = 0x2E79A78,  // ATGameManager$$GetFreeSkipAdsUsedCount
    RVA_USE_FREE_SKIP_ADS      = 0x2E79A9C,  // ATGameManager$$UseFreeSkipAds
};


static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_seckill{false};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_aoe{false};
static std::atomic<bool> g_nocd{false};
static std::atomic<bool> g_noad{false};
static std::atomic<bool> g_aoeReenter{false};
static std::atomic<bool> g_noAdHitLogged{false};

typedef float (*ChangeHP_t)(void* thiz, float hp, bool showText, void* method);
typedef bool (*BoolFn_t)(void* thiz, void* method);
typedef void (*Update_t)(void* thiz, void* method);
typedef void* (*GetList_t)(void* thiz, void* method);
typedef bool (*ProcessDmg_t)(void* thiz, void* attacker, void* resultData, void* method);
typedef int (*IntReturnFn_t)(void* thiz, void* method);
typedef void (*VoidFn_t)(void* thiz, void* method);

static ChangeHP_t g_origMonsterHp = nullptr;
static ChangeHP_t g_origPlayerHp = nullptr;
static ChangeHP_t g_monsterHpAbs = nullptr;
static Update_t g_origBmUpdate = nullptr;
static GetList_t g_getAlive = nullptr;
static ProcessDmg_t g_origMonsterPdh = nullptr;
static ProcessDmg_t g_origPlayerPdh = nullptr;

static BoolFn_t g_origAtkCan = nullptr;
static BoolFn_t g_origAtkSp = nullptr;
static BoolFn_t g_origPartnerCan = nullptr;
static BoolFn_t g_origPartnerSp = nullptr;
static BoolFn_t g_origLp1 = nullptr;
static BoolFn_t g_origLp2 = nullptr;
static BoolFn_t g_origLpDodge = nullptr;
static BoolFn_t g_origLpAction = nullptr;
static IntReturnFn_t g_origFreeSkipAds = nullptr;
static IntReturnFn_t g_origFreeSkipAdsUsed = nullptr;
static VoidFn_t g_origUseFreeSkipAds = nullptr;

/** maps：file_off → VA。libil2cpp RX 可能分段，禁止 ELF base+RVA。 */
static void* FileOffToVa(const char* lib, uintptr_t fileOff) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return nullptr;
    char line[768];
    void* found = nullptr;
    while (fgets(line, sizeof(line), fp)) {
        if (!strstr(line, lib)) continue;
        unsigned long start = 0, end = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (!strchr(perm, 'x')) continue;
        if (end <= start) continue;
        if (fileOff >= off && fileOff < off + (end - start)) {
            found = (void*)(start + (fileOff - off));
            break;
        }
    }
    fclose(fp);
    return found;
}

static void* Abs(uintptr_t rva) {
    void* va = FileOffToVa(GameUnity::TARGET_LIB, rva - ELF_BIAS);
    if (va) return va;
    char buf[32];
    snprintf(buf, sizeof(buf), "0x%lX", (unsigned long)rva);
    return getAbsoluteAddress(GameUnity::TARGET_LIB, buf);
}

static bool HookOne(const char* tag, uintptr_t rva, void* hook, void** orig, bool required) {
    void* addr = Abs(rva);
    if (!addr) {
        LOGE("[Zjmc] %s resolve failed (0x%lX)", tag, (unsigned long)rva);
        return !required;
    }
    if (*orig) return true;
    if (DobbyHook(addr, hook, orig) != 0) {
        LOGE("[Zjmc] DobbyHook %s failed @ %p", tag, addr);
        return !required;
    }
    LOGI("[Zjmc] hooked %s @ %p (0x%lX)", tag, addr, (unsigned long)rva);
    return true;
}

static float Hooked_MonsterChangeHP(void* thiz, float hp, bool showText, void* method) {
    if (g_seckill.load() && hp < 0.f) {
        hp = -999999.f;
    }
    return g_origMonsterHp ? g_origMonsterHp(thiz, hp, showText, method) : hp;
}

static float Hooked_PlayerChangeHP(void* thiz, float hp, bool showText, void* method) {
    if (g_inv.load() && hp < 0.f) {
        hp = 0.f;
    }
    return g_origPlayerHp ? g_origPlayerHp(thiz, hp, showText, method) : hp;
}

/** 普攻常走 ProcessDamageOrHeal，不一定先到 ChangeHP；秒杀在此补一刀。 */
static bool Hooked_MonsterPdh(void* thiz, void* attacker, void* resultData, void* method) {
    if (g_seckill.load() && g_origMonsterHp) {
        g_origMonsterHp(thiz, -999999.f, false, nullptr);
        return true;
    }
    return g_origMonsterPdh ? g_origMonsterPdh(thiz, attacker, resultData, method) : true;
}

/** 无敌：拒收伤害处理（ChangeHP 钩仍作兜底）。 */
static bool Hooked_PlayerPdh(void* thiz, void* attacker, void* resultData, void* method) {
    if (g_inv.load()) {
        return false;
    }
    return g_origPlayerPdh ? g_origPlayerPdh(thiz, attacker, resultData, method) : true;
}

/* 无限技能：闸门开时强制 true，不调 orig（语义就是放行，0.9 已验）。 */
static bool PassTrue(BoolFn_t orig, void* thiz, void* method) {
    if (g_nocd.load()) return true;
    return orig ? orig(thiz, method) : true;
}

static bool Hooked_AtkCan(void* thiz, void* method) { return PassTrue(g_origAtkCan, thiz, method); }
static bool Hooked_AtkSp(void* thiz, void* method) { return PassTrue(g_origAtkSp, thiz, method); }
static bool Hooked_PartnerCan(void* thiz, void* method) { return PassTrue(g_origPartnerCan, thiz, method); }
static bool Hooked_PartnerSp(void* thiz, void* method) { return PassTrue(g_origPartnerSp, thiz, method); }
static bool Hooked_Lp1(void* thiz, void* method) { return PassTrue(g_origLp1, thiz, method); }
static bool Hooked_Lp2(void* thiz, void* method) { return PassTrue(g_origLp2, thiz, method); }
static bool Hooked_LpDodge(void* thiz, void* method) { return PassTrue(g_origLpDodge, thiz, method); }
static bool Hooked_LpAction(void* thiz, void* method) { return PassTrue(g_origLpAction, thiz, method); }

/** ShowRewardADS 内联调用 UsedCount，拦截它才能让免费跳过额度持续为 3。 */
static int Hooked_FreeSkipAdsUsed(void* thiz, void* method) {
    if (g_noad.load()) {
        if (!g_noAdHitLogged.exchange(true)) LOGI("[Zjmc] no-ad bypass active");
        return 0;
    }
    return g_origFreeSkipAdsUsed ? g_origFreeSkipAdsUsed(thiz, method) : 0;
}

/** 开启免广告时不再递增已用次数；关闭后完整恢复原逻辑。 */
static void Hooked_UseFreeSkipAds(void* thiz, void* method) {
    if (g_noad.load()) return;
    if (g_origUseFreeSkipAds) g_origUseFreeSkipAds(thiz, method);
}

/** 兼容未内联的 RemainingCount 调用点。 */
static int Hooked_FreeSkipAds(void* thiz, void* method) {
    if (g_noad.load()) return 3;
    return g_origFreeSkipAds ? g_origFreeSkipAds(thiz, method) : 0;
}

/** Il2Cpp List`1：_items@0x10, _size@0x18；Array max_length@0x18, data@0x20 */
static void AoeKillFromList(void* list) {
    if (!list || !g_origMonsterHp) return;
    void** items = *reinterpret_cast<void***>(reinterpret_cast<uintptr_t>(list) + 0x10);
    int32_t size = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(list) + 0x18);
    if (!items || size <= 0 || size > 512) return;
    void** vec = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(items) + 0x20);
    for (int i = 0; i < size; i++) {
        void* mon = vec[i];
        if (!mon) continue;
        /* 走 orig，避免再进 Hooked_MonsterChangeHP / Update 重入 */
        g_origMonsterHp(mon, -999999.f, false, nullptr);
    }
}

static void Hooked_BmUpdate(void* thiz, void* method) {
    if (g_aoe.load() && g_getAlive && g_origMonsterHp && !g_aoeReenter.load()) {
        g_aoeReenter.store(true);
        void* list = g_getAlive(thiz, nullptr);
        AoeKillFromList(list);
        g_aoeReenter.store(false);
    }
    if (g_origBmUpdate) g_origBmUpdate(thiz, method);
}

bool Zjmc_TryInit() {
    if (g_ready.load()) return true;
    if (!isLibraryLoaded(GameUnity::TARGET_LIB)) return false;

    g_monsterHpAbs = reinterpret_cast<ChangeHP_t>(Abs(RVA_MONSTER_CHANGE_HP));
    g_getAlive = reinterpret_cast<GetList_t>(Abs(RVA_BM_GET_ALIVE));

    bool ok = true;
    ok &= HookOne("Monster.ChangeHP", RVA_MONSTER_CHANGE_HP, (void*)Hooked_MonsterChangeHP,
                  (void**)&g_origMonsterHp, true);
    ok &= HookOne("LocalPlayer.ChangeHP", RVA_LP_CHANGE_HP, (void*)Hooked_PlayerChangeHP,
                  (void**)&g_origPlayerHp, true);
    ok &= HookOne("Monster.PDH", RVA_MONSTER_PROCESS_DMG, (void*)Hooked_MonsterPdh,
                  (void**)&g_origMonsterPdh, true);
    ok &= HookOne("LocalPlayer.PDH", RVA_LP_PROCESS_DMG, (void*)Hooked_PlayerPdh,
                  (void**)&g_origPlayerPdh, true);
    ok &= HookOne("BattleManager.FixedUpdate", RVA_BM_UPDATE, (void*)Hooked_BmUpdate,
                  (void**)&g_origBmUpdate, true);
    ok &= HookOne("Atk.CanUse", RVA_ATK_CAN_USE, (void*)Hooked_AtkCan, (void**)&g_origAtkCan, true);
    ok &= HookOne("Atk.CurSp", RVA_ATK_CUR_SP, (void*)Hooked_AtkSp, (void**)&g_origAtkSp, true);
    ok &= HookOne("Partner.CanUse", RVA_PARTNER_CAN_USE, (void*)Hooked_PartnerCan,
                  (void**)&g_origPartnerCan, true);
    ok &= HookOne("Partner.CurSp", RVA_PARTNER_CUR_SP, (void*)Hooked_PartnerSp,
                  (void**)&g_origPartnerSp, true);
    ok &= HookOne("LP.Check1", RVA_LP_CHECK_1, (void*)Hooked_Lp1, (void**)&g_origLp1, true);
    ok &= HookOne("LP.Check2", RVA_LP_CHECK_2, (void*)Hooked_Lp2, (void**)&g_origLp2, true);
    /* Dodge 是 B 到 ActionState 的 4 字节跳板，Dobby 可能失败；Action 已覆盖 */
    HookOne("LP.Dodge", RVA_LP_CHECK_DODGE, (void*)Hooked_LpDodge, (void**)&g_origLpDodge, false);
    ok &= HookOne("LP.Action", RVA_LP_CHECK_ACTION, (void*)Hooked_LpAction, (void**)&g_origLpAction,
                  true);
    HookOne("AT.GetFreeSkipAdsUsed", RVA_GET_FREE_SKIP_ADS_USED, (void*)Hooked_FreeSkipAdsUsed,
            (void**)&g_origFreeSkipAdsUsed, false);
    HookOne("AT.UseFreeSkipAds", RVA_USE_FREE_SKIP_ADS, (void*)Hooked_UseFreeSkipAds,
            (void**)&g_origUseFreeSkipAds, false);
    HookOne("AT.GetFreeSkipAds", RVA_GET_FREE_SKIP_ADS, (void*)Hooked_FreeSkipAds,
            (void**)&g_origFreeSkipAds, false);
 
    if (ok) {
        g_ready.store(true);
        LOGI("[Zjmc] 初始化成功");
    }
    return ok;
}

bool Zjmc_IsReady() { return g_ready.load(); }

void Zjmc_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case ZJMC_FEAT_SECKILL: g_seckill.store(enabled); break;
        case ZJMC_FEAT_INVINCIBLE: g_inv.store(enabled); break;
        case ZJMC_FEAT_AOE_KILL: g_aoe.store(enabled); break;
        case ZJMC_FEAT_NO_CD: g_nocd.store(enabled); break;
        case ZJMC_FEAT_NO_AD: g_noad.store(enabled); break;
        default: break;
    }
    LOGI("[Zjmc] feat %d -> %d", featNum, enabled ? 1 : 0);
}

void Zjmc_OnValueChanged(int featNum, int value) {
    (void)featNum;
    (void)value;
}

void Zjmc_Tick(const bool* features) {
    if (!features) return;
    g_seckill.store(features[ZJMC_FEAT_SECKILL]);
    g_inv.store(features[ZJMC_FEAT_INVINCIBLE]);
    g_aoe.store(features[ZJMC_FEAT_AOE_KILL]);
    g_nocd.store(features[ZJMC_FEAT_NO_CD]);
    g_noad.store(features[ZJMC_FEAT_NO_AD]);
}

void Zjmc_ForceClear() {
    g_seckill.store(false);
    g_inv.store(false);
    g_aoe.store(false);
    g_nocd.store(false);
    g_noad.store(false);
    LOGI("[Zjmc] ForceClear");
}
