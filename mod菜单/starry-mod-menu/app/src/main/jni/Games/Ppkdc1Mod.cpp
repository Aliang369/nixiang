// ============================================================================
//  跑跑卡丁车 1.48.2 · 定制版（ppkdc1）— 游戏模块
//
//  独立于原版 PpkdcMod：
//    · 菜单去掉「提前跑」，换成「无限防御」（PPKDC1_FEAT_DEFENSE）
//    · 保留「速度倍率 / 集气速度 / 加速」（仍共用 Time.get_deltaTime → timeScale）
//    · game_id = ppkdc1（Ppkdc1Entry.cpp）
//
//  防闪退设施沿用标准骨架 v3.1：懒装 / 双路径挂点 / RVA 序言校验 /
//  orig 必调 / reenter 防递归 / SafeWrite / 并发装钩互斥 / 信号保护区 / 槽位熔断。
//
//  无限防御（静态证据见 10_docs/跑跑卡丁车/跑跑卡丁车_1.48.2_ppkdc1_定制无限防御.md）：
//
//  1) 本地服务器道具流程（离线 / 人机 PVP，ItemSyncLocalServerProxy）：
//     ItemSyncLocalServer.UseItemProcedure.CommonEffected 应用效果前调用
//       int TryReplaceEffect(KartBase roomMember, KartBase ownerMember, int itemType)
//     返回非 0 = 防御成功（原版返回被消耗的护盾道具 ID），随后走 OnItemDefenced
//     并直接返回，不落地该道具效果。
//     本定制挂钩 TryReplaceEffect：目标为本地玩家、来源不是本地玩家、且不是
//     护盾类道具时直接返回 SHIELD2(10007)，不消费任何原版 Buff。
//
//  2) 网络 / 服务器仲裁道具流程（ItemSyncNetProxy）以及所有客户端 Buff 落地：
//     服务器下发 / 客户端道具逻辑最终都经 EffectItemSys.AddCharaItemBuff /
//     ItemBuffMgrSys.AddCharaItemBuff 添加霸体状态。挂钩这两层：
//     · 本地玩家为目标时，攻击/负面 Buff（BUFF_WEAK=6006 飞碟、BUFF_MISSILE=6001
//       导弹、BUFF_BANANA 等，或来源非本地玩家的未知负面 Buff）不落地；
//     · 改为落地 BUFF_ANGEL_SHIELD(6009)（天使护盾，持续 600s），并记录日志；
//     · 自己使用的正面 Buff（护盾/天使/N2O 等）原样放行。
//
//  3) KartBase 状态 setter 兜底：SetUFOState / SetWeakState / ForceToAir /
//     SetBananaSkinState / LightningStroke 在本地玩家身上启用时强制改成关闭，
//     防止服务器状态同步（临时 Buff 的 HandleItemChangeBuffStatus）绕过 Buff 创建。
//
//  4) 保持天使道具效果：Time.get_deltaTime 钩子（Unity 主线程，每帧调用）里
//     每 500ms 检查一次本地玩家是否还有 BUFF_ANGEL_SHIELD(6009)，没有则补一个
//     600s 的天使护盾；无限防御关闭时移除我们补的那一个。
// ============================================================================

#include "Ppkdc1Mod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>

#include <mutex>
#include <setjmp.h>
#include <signal.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

#define TPL_LOG "[Ppkdc1]"
#define TPL_TARGET_LIB sec_lib_il2cpp()

// ============================================================================
//  ① 开关与 orig 指针
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<int>  g_spd{1};            // 速度档位 1–5
static std::atomic<bool> g_charge{false};     // 集气速度
static std::atomic<bool> g_defense{false};    // 无限防御
static std::atomic<bool> g_accel{false};      // 加速
static std::atomic<bool> g_reenter{false};

// UnityEngine.Time.get_deltaTime() —— 静态方法，末参 MethodInfo*
typedef float (*GetDeltaTime_t)(void* method);
static GetDeltaTime_t g_origGetDeltaTime = nullptr;

// UnityEngine.Time.set_timeScale(float) —— 静态方法；只解析不挂钩
typedef void (*SetTimeScale_t)(float value, void* method);
static SetTimeScale_t g_setTimeScale = nullptr;

// ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect(KartBase, KartBase, EFFECT_ITEM_TYPE) → int
typedef int (*TryReplaceEffect_t)(void* self, void* roomMember, void* ownerMember, int itemType);
static TryReplaceEffect_t g_origTryReplaceEffect = nullptr;

// EffectItemSys.AddCharaItemBuff(IBuffOwner, IItemUser, EFFECT_ITEM_TYPE, BUFF, float, ItemBuffExtraData)
typedef void* (*AddCharaItemBuff_t)(void* self, void* buffOwner, void* buffGiver,
                                    int itemType, int buffType, float duration, void* extraData);
static AddCharaItemBuff_t g_origAddCharaItemBuff = nullptr;
// ItemBuffMgrSys.AddCharaItemBuff —— 同一 ABI，self 为 buffMgr
static AddCharaItemBuff_t g_origBuffMgrAdd = nullptr;

// KartBase 状态 setter（防绕过 Buff 创建的服务器状态同步）
typedef void (*SetUFOState_t)(void* self, bool enable, float coeff);
static SetUFOState_t g_origSetUFOState = nullptr;
static SetUFOState_t g_origSetWeakState = nullptr;
static SetUFOState_t g_origNewNetSetUFOState = nullptr;

typedef void (*ForceToAir_t)(void* self, bool enable, float height,
                             float totalTime, float moveUpTime, bool calFalling);
static ForceToAir_t g_origForceToAir = nullptr;
static ForceToAir_t g_origNewNetForceToAir = nullptr;

typedef void (*SetBananaSkinState_t)(void* self, bool enable, float duration);
static SetBananaSkinState_t g_origSetBananaSkin = nullptr;
static SetBananaSkinState_t g_origNewNetSetBananaSkin = nullptr;

typedef void (*LightningStroke_t)(void* self, bool enable, float time, bool autoRecover);
static LightningStroke_t g_origLightningStroke = nullptr;
static LightningStroke_t g_origNewNetLightningStroke = nullptr;

// ItemSyncSys.SetItemSyncProxy(ItemSyncProxyType) —— 仅日志观测
typedef void (*SetItemSyncProxy_t)(void* self, int proxyType);
static SetItemSyncProxy_t g_origSetSyncProxy = nullptr;

// 直接调用辅助（保持天使护盾 / 关闭时清理）
typedef void* (*GetSystem_t)();
typedef bool (*HasCharaItemBuff_t)(void* self, void* buffOwner, int buffType);
typedef void (*RemoveCharaItemBuffs_t)(void* self, void* buffOwner, void* buffGiver, int buffType);
static GetSystem_t g_getEffectItemSys = nullptr;
static GetSystem_t g_getKartSys = nullptr;
static HasCharaItemBuff_t g_hasCharaItemBuff = nullptr;
static RemoveCharaItemBuffs_t g_removeCharaItemBuffs = nullptr;
static std::atomic<bool> g_directResolveDone{false};

// 时间缩放观测（沿用原版）
static std::atomic<int> g_appliedTsX10{0};
static std::atomic<uint32_t> g_tsForced{0};
static std::atomic<uint32_t> g_tsCalls{0};
static std::atomic<uint64_t> g_lastResolveMs{0};

// 无限防御观测计数（L2/L3 logcat 证据）
static std::atomic<uint32_t> g_defCalls{0};
static std::atomic<uint32_t> g_defBlocked{0};      // TryReplaceEffect 拦截
static std::atomic<uint32_t> g_buffBlocked{0};     // Buff 拦截（替换为天使）
static std::atomic<uint32_t> g_buffLocalLog{0};    // 本地相关 Buff 观测日志限额
static std::atomic<uint32_t> g_stateBlocked{0};    // 状态 setter 拦截
static std::atomic<uint32_t> g_shieldEnsure{0};    // 天使护盾保活次数
static std::atomic<uint64_t> g_lastShieldSyncMs{0};
static std::atomic<bool> g_shieldGranted{false};
static std::atomic<bool> g_needShieldCleanup{false};
static std::atomic<bool> g_maintainSeen{false};
static std::atomic<bool> g_maintainMissLogged{false};
static thread_local bool t_inMaintain = false;
static std::atomic<uint64_t> g_libSeenMs{0};
static std::atomic<uint64_t> g_lastDirectResolveMs{0};
static std::atomic<uint64_t> g_lastMaintainDiagMs{0};
static std::atomic<int> g_lastShieldHas{-1};
static std::atomic<uint32_t> g_buffCallLog{0};
static std::atomic<uint32_t> g_stateCallLog{0};
static std::atomic<uint32_t> g_statusCallLog{0};

// ItemSyncSys.OnItemChangeBuffStatus 的 buffInfo 是 16 B 值类型（4 个 4 B 字段，
// AAPCS64 经 x2/x3 两个通用寄存器传递）：buffType/buffID/elapsedTime/duration。
struct PpPropBuffInfo {
    int32_t buffType;
    int32_t buffID;
    float   elapsedTime;
    int32_t duration;
};
typedef void (*OnItemChangeBuffStatus_t)(void* self, int reason, PpPropBuffInfo info,
                                         int itemType, int reasonItemType,
                                         void* targetChara, void* itemOwner, bool cancel);
static OnItemChangeBuffStatus_t g_origOnItemChangeBuffStatus = nullptr;

static uint64_t Ppkdc1NowMs() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec / 1000000L);
}

// ============================================================================
//  ② 字段偏移、枚举与 RVA（仅 1.48.2 vc1608 / libil2cpp.so sha256 f58deb29…6bf9）
// ============================================================================
enum : size_t {
    // KartBase.data @0x238 : KartData；KartData.carType @0x14 : EKartType
    // EKartType（1.48.2 metadata 枚举默认值）: NONE=-1, MyKart=0, NetKart=1,
    // NetInvisibleKart=2, AIKart=3, AIInvisibleKart=4, GhostKart=5, ...
    kOffKartData = 0x238,
    kOffKartDataCarType = 0x14,
    kOffKartDataIndex = 0x1C,
    // KartSys.m_MainKart @0x70（KartSys.get_MainKart 原生实现直接返回该字段）
    kOffKartSysMainKart = 0x70,
    // KartSys._focusedKart @0x78（KartBase）/ _playerKarts @0x80（KartBase[]）
    kOffKartSysFocusedKart = 0x78,
    kOffKartSysPlayerKarts = 0x80,
    kOffIl2CppArrayMaxLen = 0x18,
    kOffIl2CppArrayElems = 0x20,
    // EffectItemSys.buffMgr @0x70（IItemBuffMgrSys，兜底直调时使用）
    kOffEffectItemSysBuffMgr = 0x70,
};
enum : int {
    kEKartTypeMyKart = 0,
    kBuffMissile = 6001,
    kBuffShield = 6005,          // 原版防御护盾（BUFF_SHIELD）
    kBuffWeak = 6006,            // 飞碟减速（BUFF_WEAK / UFOWeakBuff）
    kBuffAngelShield = 6009,     // 天使护盾（BUFF_ANGEL_SHIELD）
    kItemShield = 10002,         // EFFECT_ITEM_TYPE.SHIELD
    kItemShield2 = 10007,        // EFFECT_ITEM_TYPE.SHIELD2（防御护盾）
    kItemAngelShield = 10019,    // EFFECT_ITEM_TYPE.ANGELSHIELD（天使）
    kItemSuperShield = 10033,    // EFFECT_ITEM_TYPE.SUPER_SHIELD
    kItemGoldShield = 10077,     // EFFECT_ITEM_TYPE.GOLD_SHIELD
    kItemInvincible = 10072,     // EFFECT_ITEM_TYPE.DODYGEKART_INVINCIBLE
};
enum : uintptr_t {
    // UnityEngine.Time.get_deltaTime（原版同锚点，1.48.2）
    kRvaGetDeltaTime = 0x54484D0u,
    // ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect
    kRvaTryReplaceEffect = 0x4A15890u,
    // EffectItemSys.AddCharaItemBuff
    kRvaAddCharaItemBuff = 0x32A75D8u,
    // ItemBuffMgrSys.AddCharaItemBuff
    kRvaBuffMgrAdd = 0x355D484u,
    // KartBase 状态 setter
    kRvaSetUFOState = 0x203CB34u,
    kRvaSetWeakState = 0x203CDC0u,
    kRvaForceToAir = 0x203D344u,
    kRvaSetBananaSkin = 0x203DF20u,
    kRvaLightningStroke = 0x203DDB8u,
    // NewNetKart 的受击状态 override（会先调 KartBase，再把原始 enable 转发给
    // 另一个状态组件 [this+0x490]；只钩基类挡不住，必须同时钩 override）
    kRvaNewNetSetUFOState = 0x2582AF0u,
    kRvaNewNetForceToAir = 0x2582C1Cu,
    kRvaNewNetSetBananaSkin = 0x2582EC0u,
    kRvaNewNetLightningStroke = 0x2582D84u,
    // ItemSyncSys.SetItemSyncProxy（观测）
    kRvaSetSyncProxy = 0x3DD9E6Cu,
    // 直调辅助
    kRvaGetEffectItemSys = 0x1DD80C4u,
    kRvaGetKartSys = 0x1DD59F4u,
    kRvaHasCharaItemBuff = 0x32A7B58u,
    kRvaRemoveCharaItemBuffs = 0x32A803Cu,
};
enum : uint32_t {
    // 磁盘原序言：f3 0f 1e f8 fd 7b 01 a9 fd 43 00 91
    kInsnGetDeltaTime = 0xF81E0FF3u,       // str x19, [sp, #-0x20]!
    // 磁盘原序言：ff 43 02 d1 fc 6f 03 a9 …（sub sp, sp, #0x90）
    kInsnTryReplaceEffect = 0xD10243FFu,
    // str d8, [sp, #-0x50]!
    kInsnAddCharaItemBuff = 0xFC1B0FE8u,
    // str d8, [sp, #-0x60]!
    kInsnBuffMgrAdd = 0xFC1A0FE8u,
    // str d8, [sp, #-0x30]!（SetUFOState / SetWeakState / SetBananaSkinState）
    kInsnSetStateDF8 = 0xFC1D0FE8u,
    // str d10, [sp, #-0x50]!（ForceToAir）
    kInsnForceToAir = 0xFC1B0FEAu,
    // str d8, [sp, #-0x40]!（LightningStroke）
    kInsnLightningStroke = 0xFC1C0FE8u,
    // stp x22, x21, [sp, #-0x30]!（SetItemSyncProxy）
    kInsnSetSyncProxy = 0xA9BD57F6u,
    // stp x20, x19, [sp, #-0x20]!（三个直调辅助入口）
    kInsnGetSys = 0xA9BE4FF4u,
    // HasCharaItemBuff：stp x22, x21, [sp, #-0x30]!
    kInsnHasCharaItemBuff = 0xA9BD57F6u,
    // RemoveCharaItemBuffs：str x23, [sp, #-0x40]!
    kInsnRemoveCharaItemBuffs = 0xF81C0FF7u,
};
enum : int {
    kSpdMin = 1,
    kSpdMax = 5,
    kShieldDurationSec = 600,     // 保活补的天使护盾时长（秒）
    kShieldSyncIntervalMs = 500,  // 保活检查间隔
};

// ============================================================================
//  ③ 安全助手与状态分类
// ============================================================================
static bool OkPtr(void* p) { return p && Il2Cpp::IsValidHeapPtr(p); }

static const char* SafeClassName(void* obj, char* buf, size_t n) {
    if (!buf || n == 0) return "?";
    std::snprintf(buf, n, "?");
    if (!OkPtr(obj)) return buf;
    if (GetApi().ready && GetApi().object_class && GetApi().class_name) {
        void* k = GetApi().object_class(obj);
        if (k) {
            const char* nm = GetApi().class_name(k);
            if (nm) std::snprintf(buf, n, "%s", nm);
        }
    }
    return buf;
}

static void ResolveDirectHelpers();

// 仅本地玩家（KartData.carType == MyKart）算“自己”。挂点里 owner/giver 可能不是
// KartBase，先用类名（含子类）收窄，避免把别的 IBuffOwner 当 Kart 读 0x238。
static bool IsKartLike(void* obj) {
    if (!OkPtr(obj)) return false;
    if (GetApi().ready && GetApi().object_class && GetApi().class_name) {
        void* k = GetApi().object_class(obj);
        if (!k) return false;
        for (int i = 0; i < 6 && k; ++i) {
            const char* n = GetApi().class_name(k);
            if (n && std::strstr(n, "Kart") != nullptr) return true;
            void* par = GetApi().class_parent ? GetApi().class_parent(k) : nullptr;
            if (!par || par == k) break;
            k = par;
        }
        return false;
    }
    return true;
}

static bool IsKartWithData(void* kart) {
    if (!IsKartLike(kart)) return false;
    return OkPtr(Il2Cpp::ReadPtr(kart, kOffKartData));
}

static void* GetMainKartSafe() {
    if (!g_getKartSys) ResolveDirectHelpers();
    if (!g_getKartSys) return nullptr;
    void* ks = g_getKartSys();
    if (!OkPtr(ks)) return nullptr;
    void* mk = Il2Cpp::ReadPtr(ks, kOffKartSysMainKart);
    return IsKartWithData(mk) ? mk : nullptr;
}

static void* GetFocusedKartSafe() {
    if (!g_getKartSys) ResolveDirectHelpers();
    if (!g_getKartSys) return nullptr;
    void* ks = g_getKartSys();
    if (!OkPtr(ks)) return nullptr;
    void* fk = Il2Cpp::ReadPtr(ks, kOffKartSysFocusedKart);
    return IsKartWithData(fk) ? fk : nullptr;
}

// 本地玩家 KartBase：优先 KartSys._mainKart（CKartrideModel : KartBase，
// SceneMoveMgr.get_MyKart 也直接返回它）；再退化 _focusedKart / _playerKarts。
static void* FindLocalPlayerKart() {
    void* mk = GetMainKartSafe();
    if (mk) return mk;

    void* fk = GetFocusedKartSafe();
    if (fk) {
        void* fd = Il2Cpp::ReadPtr(fk, kOffKartData);
        if (OkPtr(fd) && Il2Cpp::ReadI32(fd, kOffKartDataCarType) == kEKartTypeMyKart) return fk;
    }

    if (!g_getKartSys) ResolveDirectHelpers();
    if (g_getKartSys) {
        void* ks = g_getKartSys();
        if (OkPtr(ks)) {
            void* arr = Il2Cpp::ReadPtr(ks, kOffKartSysPlayerKarts);
            if (OkPtr(arr)) {
                int len = Il2Cpp::ReadI32(arr, kOffIl2CppArrayMaxLen);
                if (len > 0 && len <= 16) {
                    for (int i = 0; i < len; ++i) {
                        void* k = Il2Cpp::ReadPtr(arr, kOffIl2CppArrayElems + (size_t)i * 8);
                        if (!IsKartWithData(k)) continue;
                        void* d = Il2Cpp::ReadPtr(k, kOffKartData);
                        if (OkPtr(d) && Il2Cpp::ReadI32(d, kOffKartDataCarType) == kEKartTypeMyKart)
                            return k;
                    }
                }
            }
        }
    }
    return fk;
}

static bool IsLocalPlayerKart(void* kart) {
    if (!IsKartLike(kart)) return false;
    void* data = Il2Cpp::ReadPtr(kart, kOffKartData);
    if (!OkPtr(data)) return false;
    if (Il2Cpp::ReadI32(data, kOffKartDataCarType) == kEKartTypeMyKart) return true;

    // 网络道具赛里本机车辆可能不是 MyKart：用 KartSys 本地主车指针/索引兜底
    void* mk = GetMainKartSafe();
    if (mk) {
        if (mk == kart) return true;
        void* md = Il2Cpp::ReadPtr(mk, kOffKartData);
        if (OkPtr(md) &&
            Il2Cpp::ReadI32(data, kOffKartDataIndex) == Il2Cpp::ReadI32(md, kOffKartDataIndex))
            return true;
    }
    void* fk = GetFocusedKartSafe();
    if (fk && fk == kart) return true;

    if (g_getKartSys) {
        void* ks = g_getKartSys();
        if (OkPtr(ks)) {
            void* arr = Il2Cpp::ReadPtr(ks, kOffKartSysPlayerKarts);
            if (OkPtr(arr)) {
                int len = Il2Cpp::ReadI32(arr, kOffIl2CppArrayMaxLen);
                if (len > 0 && len <= 16) {
                    for (int i = 0; i < len; ++i) {
                        void* k = Il2Cpp::ReadPtr(arr, kOffIl2CppArrayElems + (size_t)i * 8);
                        if (k == kart) return true;
                    }
                }
            }
        }
    }
    return false;
}

// 自己用 / 队友给的正面 Buff：放行（护盾、天使、无敌、N2O 等）
static bool IsSafeBuff(int buffType) {
    switch (buffType) {
        case kBuffShield:            // 6005 防御护盾
        case kBuffAngelShield:       // 6009 天使护盾
        case 6014:                   // BUFF_SUPER_SHIELD
        case 6019:                   // BUFF_GHOST
        case 6025:                   // BUFF_INVINCIBLE
        case 6026:                   // BUFF_N2O
        case 6028:                   // BUFF_GOLD_N2O
        case 6029:                   // BUFF_GOLD_SHEILD
        case 6036:                   // BUFF_HEINIU_ANGEL
        case 6052:                   // BUFF_PHOENIX_N2O
        case 6055:                   // BUFF_STEALTH
        case 6077:                   // BUFF_PURIFY_SHIELD
        case 6086:                   // BUFF_ROYAL_GUARD_SHIELD
        case 6094:                   // BUFF_OPENWORLD_INVINCIBLE
        case 6097:                   // BUFF_KING_GUARD
        case 6106:                   // BUFF_OPEN_WORLD_ANGEL_GUARD
        case 6116:                   // BUFF_SPACE_TIME_INF_N2O
        case 6122:                   // BUFF_STACK_LAYER_SHEILD
            return true;
        default:
            return false;
    }
}

// 道具攻击 / 负面 Buff 黑名单（取 ResTable.BUFF 枚举值；覆盖飞碟/导弹/各类攻击道具）
static bool IsOffensiveBuff(int buffType) {
    switch (buffType) {
        case 6001: case 6002: case 6003: case 6004:  // 导弹 / 水苍蝇 / 泡泡 / 香蕉皮
        case 6006: case 6007: case 6008: case 6010:  // 飞碟(WEAK) / 闪电 / 路障 / 大魔王
        case 6011: case 6012: case 6013: case 6015:  // 乌云 / 磁铁 / 黄金磁铁 / 泡泡炸弹
        case 6016: case 6017: case 6018: case 6020:  // 地雷 / 弹簧 / 巨大屁股 / 闪电泡泡
        case 6021: case 6023: case 6024: case 6030:  // 毒泡泡 / 毒针 / 眩晕 / 冰水苍蝇
        case 6031: case 6032: case 6034: case 6035:  // 锁槽 / 冰泡泡 / 冰冻 / 魔法屎
        case 6037: case 6038: case 6039: case 6040:  // 无人机 / 炸弹 / 皮蛋炸弹 / 葱头磁铁
        case 6041: case 6044: case 6045: case 6046:  // 压扁 / 近身攻击 / 强制停车 / 墓碑
        case 6047: case 6048: case 6049: case 6050:  // 雪花 / Boss攻击 / 飞碟灯 / 二连击
        case 6051: case 6053: case 6054: case 6056:  // 火焰导弹 / 电磁击飞 / 电磁减速 / 超级大魔王
        case 6057: case 6058: case 6059: case 6061:  // 黑云 / 虎导弹 / 偷灯 / 拖拽
        case 6062: case 6063: case 6068: case 6070:  // 黄金水苍蝇 / 黄金泡泡 / 易燃 / 废油
        case 6071: case 6072: case 6074: case 6076:  // 钉刺 / 弹簧陷阱 / 强制停车2 / 灼烧导弹
        case 6078: case 6079: case 6081: case 6082:  // 锁空槽 / 角度导弹 / 气球禁用 / 飞镖
        case 6083: case 6084: case 6085: case 6087:  // 铁网 / 雪人飞碟 / 像素风暴 / 迷你飞碟
        case 6088: case 6089: case 6096: case 6099:  // 恐龙导弹 / 能量束 / 真锁槽 / 火焰导弹EX
        case 6100: case 6101: case 6107: case 6108:  // 冲击波 / 绝对停车 / 多重水苍蝇 / 珊瑚大魔王
        case 6109: case 6110: case 6111: case 6112:  // 冲击波香蕉 / 禁拾取 / 偷护盾 / 禁N2O
        case 6113: case 6114: case 6115: case 6119:  // 破盾 / 换位 / 闪现 / 道具变换
        case 6120: case 6123:                         // 破盾2 / 绝对减速
            return true;
        default:
            return false;
    }
}

// 原版防御类道具（队友/自己使用时不拦，保持正常效果）
static bool IsProtectiveItem(int itemType) {
    switch (itemType) {
        case kItemShield:
        case kItemShield2:
        case kItemAngelShield:
        case kItemSuperShield:
        case kItemGoldShield:
        case kItemInvincible:
            return true;
        default:
            return false;
    }
}

// ============================================================================
//  ④ 并发 + 致命信号兜底 + 槽位熔断（标准骨架 v3.1）
// ============================================================================
static std::mutex g_installMutex;
static std::mutex g_guardMutex;

static thread_local sigjmp_buf              t_faultJmp;
static thread_local volatile sig_atomic_t   t_inGuard    = 0;
static thread_local volatile sig_atomic_t   t_faultDepth = 0;
static thread_local volatile int            t_faultSig   = 0;
static thread_local volatile void*          t_faultAddr  = nullptr;

static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};
static bool g_lastFatal = false;

static void TplFaultHandler(int sig, siginfo_t* si, void* /*uc*/) {
    if (t_inGuard) {
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        t_faultSig  = sig;
        t_faultAddr = si ? si->si_addr : nullptr;
        siglongjmp(t_faultJmp, 1);
    }

    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv
                               : (sig == SIGBUS)  ? &g_oldBus
                                                  : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != TplFaultHandler) {
        old->sa_sigaction(sig, si, nullptr);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss;
    std::memset(&ss, 0, sizeof(ss));
    ss.ss_sp    = t_altStack;
    ss.ss_size  = sizeof(t_altStack);
    ss.ss_flags = 0;
    if (sigaltstack(&ss, nullptr) != 0) {
        LOGW(TPL_LOG " sigaltstack failed — 兜底降级为无备用栈");
    }
}

static void InstallFaultGuard() {
    if (g_guardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed.load()) return;

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = TplFaultHandler;
    sa.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);

    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS,  &sa, &g_oldBus);
    sigaction(SIGILL,  &sa, &g_oldIll);

    g_guardArmed.store(true);
    LOGI(TPL_LOG " fault guard armed (SIGSEGV/SIGBUS/SIGILL, altstack=%zu)",
         sizeof(t_altStack));
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        int rc = DobbyHook(target, hook, orig);
        t_inGuard = 0;
        if (rc != 0) {
            LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc);
            return false;
        }
        return true;
    }
    t_inGuard = 0;
    g_lastFatal = true;
    LOGW(TPL_LOG " %s dobby SIG(%d) @%p — 槽位熔断，游戏继续",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    if (orig) *orig = nullptr;
    return false;
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        *out = *reinterpret_cast<const volatile uint32_t*>(p);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    LOGW(TPL_LOG " %s prologue read SIG(%d) @%p — 跳过该槽位",
         tag, (int)t_faultSig, (void*)t_faultAddr);
    return false;
}

static const int kSlotsMax = 64;
static bool g_slotDead[kSlotsMax];
static bool g_slotInstalled[kSlotsMax];
static std::atomic<int> g_installedCount{0};

// ============================================================================
//  ⑤ 双路径挂点机器
// ============================================================================
static bool IsLibMapLine(const char* line, const char* lib) {
    return std::strstr(line, lib) != nullptr && std::strstr(line, ".so") != nullptr;
}

static void* FileOffToVa(const char* lib, uintptr_t fileOff) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;

    char line[768];
    void* best = nullptr;
    uintptr_t bestSpan = 0;

    while (std::fgets(line, sizeof(line), fp)) {
        if (!IsLibMapLine(line, lib)) continue;

        uintptr_t start = 0, end = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (!std::strchr(perm, 'x')) continue;
        if (end <= start) continue;

        uintptr_t span = end - start;
        if (fileOff >= off && fileOff < off + span) {
            if (span > bestSpan) {
                bestSpan = span;
                best = reinterpret_cast<void*>(start + (fileOff - off));
            }
        }
    }
    std::fclose(fp);
    return best;
}

static bool HookAtRva(const char* tag, uintptr_t rva, uint32_t expectInsn,
                      void* hook, void** orig) {
    void* va = FileOffToVa(TPL_TARGET_LIB, rva);
    if (!va) {
        LOGW(TPL_LOG " %s rva 0x%lX not in RX — try by-name", tag, (unsigned long)rva);
        return false;
    }
    if (expectInsn) {
        uint32_t got = 0;
        if (!ReadU32Guarded(tag, va, &got)) return false;
        if (got == 0 || got == 0xFFFFFFFFu || got != expectInsn) {
            LOGW(TPL_LOG " %s rva drift got=0x%08X want=0x%08X — try by-name",
                 tag, got, expectInsn);
            return false;
        }
    }
    if (!DobbyHookGuarded(tag, va, hook, orig)) {
        LOGW(TPL_LOG " %s dobby fail @rva 0x%lX", tag, (unsigned long)rva);
        return false;
    }
    LOGI(TPL_LOG " %s hooked @rva 0x%lX", tag, (unsigned long)rva);
    return true;
}

static bool EnsureApi() {
    if (GetApi().ready) return true;
    return GetApi().Load(TPL_TARGET_LIB);
}

static void* FindClassNs(const char* ns, const char* name) {
    size_t n = 0;
    void** asms = GetApi().Assemblies(&n);
    for (size_t i = 0; asms && i < n; ++i) {
        void* img = GetApi().ImageOf(asms[i]);
        if (!img) continue;
        void* k = GetApi().ClassFromName(img, ns, name);
        if (k) return k;
    }
    return nullptr;
}

static bool HookByName(const char* tag, const char* ns, const char* cls,
                       const char* method, int argc, void* hook, void** orig) {
    if (!EnsureApi()) {
        LOGW(TPL_LOG " %s api not ready — will retry via Tick", tag);
        return false;
    }

    void* k = FindClassNs(ns, cls);
    if (!k) k = GetApi().FindClassByShortName(cls);
    if (!k) {
        LOGW(TPL_LOG " %s class miss %s — degrade", tag, cls);
        return false;
    }

    void* mi = GetApi().GetMethod(k, method, argc);
    if (!mi) {
        LOGW(TPL_LOG " %s method miss %s.%s(argc=%d) — degrade, install others",
             tag, cls, method, argc);
        return false;
    }

    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) {
        LOGW(TPL_LOG " %s bad method ptr %s.%s", tag, cls, method);
        return false;
    }

    if (!DobbyHookGuarded(tag, fn, hook, orig)) return false;
    LOGI(TPL_LOG " %s hooked by-name %s.%s(argc=%d)", tag, cls, method, argc);
    return true;
}

struct HookSlot {
    const char* tag;
    uintptr_t   rva;
    uint32_t    expectInsn;
    const char* ns;
    const char* cls;
    const char* method;
    int         argc;
    void*       hookFn;
    void**      origPtr;
    bool        defenseOnly;
};

static bool HookSlotInstall(const HookSlot& s) {
    if (s.origPtr && *s.origPtr) return true;
    if (s.rva && HookAtRva(s.tag, s.rva, s.expectInsn, s.hookFn, s.origPtr)) return true;
    return HookByName(s.tag, s.ns, s.cls, s.method, s.argc, s.hookFn, s.origPtr);
}

// 直调辅助（不走 Dobby，仅 RVA 序言校验；供主线程保活/清理使用）
static void* ResolveDirectRva(uintptr_t rva, uint32_t expectInsn, const char* tag) {
    void* va = FileOffToVa(TPL_TARGET_LIB, rva);
    if (!va) return nullptr;
    uint32_t got = 0;
    if (!ReadU32Guarded(tag, va, &got)) return nullptr;
    if (got != expectInsn) {
        LOGW(TPL_LOG " %s direct rva drift got=0x%08X want=0x%08X", tag, got, expectInsn);
        return nullptr;
    }
    return va;
}

static void* ResolveMethodByShortClass(const char* cls, const char* method, int argc) {
    if (!EnsureApi()) return nullptr;
    void* k = FindClassNs("", cls);
    if (!k) k = GetApi().FindClassByShortName(cls);
    if (!k) return nullptr;
    void* mi = GetApi().GetMethod(k, method, argc);
    if (!mi) return nullptr;
    void* fn = *reinterpret_cast<void**>(mi);
    return OkPtr(fn) ? fn : nullptr;
}

static void ResolveDirectHelpers() {
    if (g_directResolveDone.load()) return;
    const uint64_t now = Ppkdc1NowMs();
    const uint64_t last = g_lastDirectResolveMs.load();
    if (last != 0 && now - last < 2000) return;
    g_lastDirectResolveMs.store(now);
    bool all = true;
    // 本模拟器上 libil2cpp.so 走 houdini 翻译，/proc/self/maps 无 x 段 ⇒ FileOffToVa
    // 必失败；RVA 不可用时改用 Il2Cpp API 按名取 MethodInfo->methodPointer 直调。
    if (!g_getEffectItemSys) {
        g_getEffectItemSys = reinterpret_cast<GetSystem_t>(
            ResolveDirectRva(kRvaGetEffectItemSys, kInsnGetSys, "get_EffectItemSys"));
        if (!g_getEffectItemSys) {
            g_getEffectItemSys = reinterpret_cast<GetSystem_t>(
                ResolveMethodByShortClass("GameSystemBase", "get_EffectItemSys", 0));
        }
        if (!g_getEffectItemSys) all = false;
    }
    if (!g_getKartSys) {
        g_getKartSys = reinterpret_cast<GetSystem_t>(
            ResolveDirectRva(kRvaGetKartSys, kInsnGetSys, "get_KartSys"));
        if (!g_getKartSys) {
            g_getKartSys = reinterpret_cast<GetSystem_t>(
                ResolveMethodByShortClass("GameSystemBase", "get_KartSys", 0));
        }
        if (!g_getKartSys) all = false;
    }
    if (!g_hasCharaItemBuff) {
        g_hasCharaItemBuff = reinterpret_cast<HasCharaItemBuff_t>(
            ResolveDirectRva(kRvaHasCharaItemBuff, kInsnHasCharaItemBuff, "HasCharaItemBuff"));
        if (!g_hasCharaItemBuff) {
            g_hasCharaItemBuff = reinterpret_cast<HasCharaItemBuff_t>(
                ResolveMethodByShortClass("EffectItemSys", "HasCharaItemBuff", 2));
        }
        if (!g_hasCharaItemBuff) all = false;
    }
    if (!g_removeCharaItemBuffs) {
        g_removeCharaItemBuffs = reinterpret_cast<RemoveCharaItemBuffs_t>(
            ResolveDirectRva(kRvaRemoveCharaItemBuffs, kInsnRemoveCharaItemBuffs,
                             "RemoveCharaItemBuffs"));
        if (!g_removeCharaItemBuffs) {
            g_removeCharaItemBuffs = reinterpret_cast<RemoveCharaItemBuffs_t>(
                ResolveMethodByShortClass("EffectItemSys", "RemoveCharaItemBuffs", 3));
        }
        if (!g_removeCharaItemBuffs) all = false;
    }
    if (all) {
        g_directResolveDone.store(true);
        LOGI(TPL_LOG " direct helpers resolved by-name (eis=%p ks=%p has=%p rm=%p)",
             (void*)g_getEffectItemSys, (void*)g_getKartSys,
             (void*)g_hasCharaItemBuff, (void*)g_removeCharaItemBuffs);
    }
}

// ============================================================================
//  ⑥ hook 函数与挂点表
// ============================================================================
static bool AnySpeedFeatureOn() {
    return g_charge.load() || g_accel.load();
}

static bool AnyFeatureOn() {
    return AnySpeedFeatureOn() || g_defense.load();
}

static void ResolveSetTimeScale() {
    if (g_setTimeScale || !EnsureApi()) return;
    const uint64_t now = Ppkdc1NowMs();
    const uint64_t last = g_lastResolveMs.load();
    if (last != 0 && now - last < 2000) return;
    g_lastResolveMs.store(now);
    void* k = FindClassNs("UnityEngine", "Time");
    if (!k) k = GetApi().FindClassByShortName("Time");
    if (!k) return;
    void* mi = GetApi().GetMethod(k, "set_timeScale", 1);
    if (!mi) return;
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) return;
    g_setTimeScale = reinterpret_cast<SetTimeScale_t>(fn);
    LOGI(TPL_LOG " resolved Time.set_timeScale @%p", fn);
}

static float FastTimeScaleForLevel(int v) {
    float ts = 1.0f + static_cast<float>(v) * 0.1f;
    if (ts > 7.0f) ts = 7.0f;
    return ts;
}

// 保持天使护盾 / 关闭时清理（只在 Unity 主线程调用）
static void MaintainDefenseBuff() {
    if (t_inMaintain) return;
    const uint64_t now = Ppkdc1NowMs();
    const uint64_t last = g_lastShieldSyncMs.load();
    if (last != 0 && now - last < (uint64_t)kShieldSyncIntervalMs) return;
    g_lastShieldSyncMs.store(now);

    t_inMaintain = true;
    ResolveDirectHelpers();
    void* eis = g_getEffectItemSys ? g_getEffectItemSys() : nullptr;
    void* kart = FindLocalPlayerKart();
    if (!OkPtr(eis) || !OkPtr(kart)) {
        const uint64_t ld = g_lastMaintainDiagMs.load();
        if (ld == 0 || now - ld >= 5000) {
            g_lastMaintainDiagMs.store(now);
            void* ks = g_getKartSys ? g_getKartSys() : nullptr;
            LOGW(TPL_LOG " defense wait: effSysFn=%d kartSysFn=%d eis=%p ks=%p kart=%p",
                 g_getEffectItemSys ? 1 : 0, g_getKartSys ? 1 : 0, eis, ks, kart);
        }
    } else {
        if (!g_maintainSeen.exchange(true)) {
            void* d = Il2Cpp::ReadPtr(kart, kOffKartData);
            int ct = OkPtr(d) ? Il2Cpp::ReadI32(d, kOffKartDataCarType) : -99;
            int idx = OkPtr(d) ? Il2Cpp::ReadI32(d, kOffKartDataIndex) : -99;
            char cn[64]; SafeClassName(kart, cn, sizeof(cn));
            LOGI(TPL_LOG " defense maintain: local kart=%p class=%s carType=%d index=%d",
                 kart, cn, ct, idx);
        }
        bool has = false;
        if (g_hasCharaItemBuff) has = g_hasCharaItemBuff(eis, kart, kBuffAngelShield);
        const int hasI = has ? 1 : 0;
        if (g_lastShieldHas.exchange(hasI) != hasI) {
            LOGI(TPL_LOG " defense shield presence -> %d (hasFn=%d)", hasI,
                 g_hasCharaItemBuff ? 1 : 0);
        }
        if (!has) {
            bool granted = false;
            if (g_origAddCharaItemBuff) {
                granted = g_origAddCharaItemBuff(
                              eis, kart, kart, kItemAngelShield, kBuffAngelShield,
                              static_cast<float>(kShieldDurationSec), nullptr) != nullptr;
            } else if (g_origBuffMgrAdd) {
                void* bm = Il2Cpp::ReadPtr(eis, kOffEffectItemSysBuffMgr);
                if (OkPtr(bm)) {
                    granted = g_origBuffMgrAdd(
                                  bm, kart, kart, kItemAngelShield, kBuffAngelShield,
                                  static_cast<float>(kShieldDurationSec), nullptr) != nullptr;
                }
            }
            if (granted) {
                g_shieldGranted.store(true);
                const uint32_t n = g_shieldEnsure.fetch_add(1) + 1;
                if (n <= 10 || (n % 20) == 0) {
                    LOGI(TPL_LOG " angel shield ensured #%u (dur=%ds)",
                         n, kShieldDurationSec);
                }
            } else {
                const uint64_t ld = g_lastMaintainDiagMs.load();
                if (ld == 0 || now - ld >= 5000) {
                    g_lastMaintainDiagMs.store(now);
                    LOGW(TPL_LOG " angel shield grant FAILED (eis=%p kart=%p addOrig=%d mgrOrig=%d)",
                         eis, kart, g_origAddCharaItemBuff ? 1 : 0,
                         g_origBuffMgrAdd ? 1 : 0);
                }
                g_lastShieldSyncMs.store(now + 4500);
            }
        }
    }
    t_inMaintain = false;
}

static void CleanupDefenseBuffOnce() {
    if (t_inMaintain) return;
    const uint64_t now = Ppkdc1NowMs();
    const uint64_t last = g_lastShieldSyncMs.load();
    if (last != 0 && now - last < (uint64_t)kShieldSyncIntervalMs) return;
    g_lastShieldSyncMs.store(now);

    t_inMaintain = true;
    ResolveDirectHelpers();
    if (g_getEffectItemSys && g_getKartSys && g_removeCharaItemBuffs) {
        void* eis = g_getEffectItemSys();
        void* kart = FindLocalPlayerKart();
        if (OkPtr(eis) && OkPtr(kart)) {
            g_removeCharaItemBuffs(eis, kart, kart, kBuffAngelShield);
            LOGI(TPL_LOG " angel shield removed (defense OFF)");
        }
    }
    g_shieldGranted.store(false);
    g_needShieldCleanup.store(false);
    t_inMaintain = false;
}

static float Hooked_GetDeltaTime(void* method) {
    if (!g_origGetDeltaTime) return 0.0166667f;

    if (AnySpeedFeatureOn() && !g_reenter.exchange(true)) {
        if (g_setTimeScale) {
            const int v = g_spd.load();
            const float ts = FastTimeScaleForLevel(v);
            g_setTimeScale(ts, nullptr);
            g_appliedTsX10.store(static_cast<int>(ts * 10.0f + 0.5f));
            g_tsForced.fetch_add(1);
        }
        g_reenter.store(false);
    }

    if (g_defense.load()) {
        MaintainDefenseBuff();
    } else if (g_needShieldCleanup.load()) {
        CleanupDefenseBuffOnce();
    }

    g_tsCalls.fetch_add(1);
    return g_origGetDeltaTime(method);
}

static void RestoreTimeScaleOnce() {
    if (g_appliedTsX10.load() == 10) return;
    ResolveSetTimeScale();
    if (!g_setTimeScale) return;
    if (g_reenter.exchange(true)) return;
    g_setTimeScale(1.0f, nullptr);
    g_reenter.store(false);
    g_appliedTsX10.store(10);
    LOGI(TPL_LOG " timeScale restored to 1.0");
}

// 本地服务器路径：ItemSyncLocalServer.UseItemProcedure.TryReplaceEffect
static int Hooked_TryReplaceEffect(void* self, void* roomMember, void* ownerMember, int itemType) {
    const uint32_t callNo = g_defCalls.fetch_add(1) + 1;
    const bool defOn = g_defense.load();
    const bool targetLocal = IsLocalPlayerKart(roomMember);
    const bool ownerLocal = IsLocalPlayerKart(ownerMember);

    if (defOn && targetLocal && !ownerLocal && !IsProtectiveItem(itemType)) {
        const uint32_t n = g_defBlocked.fetch_add(1) + 1;
        if (n <= 3 || n == 10 || (n % 50) == 0) {
            LOGI(TPL_LOG " defense replace-block #%u item=%d", n, itemType);
        }
        return kItemShield2;  // 10007 → CommonEffected 走 OnItemDefenced 并返回
    }
    if (defOn && (targetLocal || ownerLocal) && callNo <= 8) {
        LOGI(TPL_LOG " TryReplace pass #%u item=%d targetLocal=%d ownerLocal=%d",
             callNo, itemType, targetLocal ? 1 : 0, ownerLocal ? 1 : 0);
    }
    if (!g_origTryReplaceEffect) return 0;
    return g_origTryReplaceEffect(self, roomMember, ownerMember, itemType);
}

// 统一 Buff 落地拦截：把打到本地玩家身上的攻击/负面 Buff 替换成天使护盾
static void* Hooked_AddCharaItemBuffImpl(const char* where, void* self, void* buffOwner,
                                         void* buffGiver, int itemType, int buffType,
                                         float duration, void* extraData,
                                         AddCharaItemBuff_t orig) {
    const bool defOn = g_defense.load();
    const bool targetLocal = IsLocalPlayerKart(buffOwner);
    const bool giverLocal = IsLocalPlayerKart(buffGiver);
    const uint32_t callNo = g_buffCallLog.fetch_add(1) + 1;
    if (defOn && (callNo <= 40 || targetLocal)) {
        char tc[48], gc[48];
        SafeClassName(buffOwner, tc, sizeof(tc));
        SafeClassName(buffGiver, gc, sizeof(gc));
        LOGI(TPL_LOG " buff-call[%s] #%u item=%d buff=%d tgtLocal=%d gvrLocal=%d tgt=%s gvr=%s",
             where, callNo, itemType, buffType, targetLocal ? 1 : 0, giverLocal ? 1 : 0, tc, gc);
    }

    if (defOn && targetLocal) {
        if (!IsSafeBuff(buffType) && (IsOffensiveBuff(buffType) || !giverLocal)) {
            const uint32_t n = g_buffBlocked.fetch_add(1) + 1;
            if (n <= 5 || n == 10 || (n % 50) == 0) {
                LOGI(TPL_LOG " defense buff-block[%s] #%u item=%d buff=%d giverLocal=%d -> angel",
                     where, n, itemType, buffType, giverLocal ? 1 : 0);
            }
            buffGiver = buffOwner;
            itemType = kItemAngelShield;
            buffType = kBuffAngelShield;
            if (duration < 30.0f) duration = 30.0f;
        }
        const uint32_t ln = g_buffLocalLog.fetch_add(1) + 1;
        if (ln <= 20) {
            LOGI(TPL_LOG " buff local[%s] #%u item=%d buff=%d giverLocal=%d",
                 where, ln, itemType, buffType, giverLocal ? 1 : 0);
        }
    }
    if (!orig) return nullptr;
    return orig(self, buffOwner, buffGiver, itemType, buffType, duration, extraData);
}

static void* Hooked_AddCharaItemBuff(void* self, void* buffOwner, void* buffGiver,
                                     int itemType, int buffType, float duration, void* extraData) {
    return Hooked_AddCharaItemBuffImpl("EffectItemSys", self, buffOwner, buffGiver,
                                       itemType, buffType, duration, extraData,
                                       g_origAddCharaItemBuff);
}

static void* Hooked_BuffMgrAdd(void* self, void* buffOwner, void* buffGiver,
                               int itemType, int buffType, float duration, void* extraData) {
    return Hooked_AddCharaItemBuffImpl("ItemBuffMgrSys", self, buffOwner, buffGiver,
                                       itemType, buffType, duration, extraData,
                                       g_origBuffMgrAdd);
}

static void LogStateCall(const char* name, void* self, bool enable) {
    const uint32_t n = g_stateCallLog.fetch_add(1) + 1;
    if (n <= 30) {
        char cn[48];
        SafeClassName(self, cn, sizeof(cn));
        LOGI(TPL_LOG " state-call %s #%u enable=%d local=%d obj=%p class=%s",
             name, n, enable ? 1 : 0, IsLocalPlayerKart(self) ? 1 : 0, self, cn);
    }
}

static void LogStateBlocked(const char* name, bool enable) {
    const uint32_t n = g_stateBlocked.fetch_add(1) + 1;
    if (n <= 10 || (n % 20) == 0) {
        LOGI(TPL_LOG " defense state-block %s #%u (enable=%d -> false)",
             name, n, enable ? 1 : 0);
    }
}

static void Hooked_SetUFOState(void* self, bool enable, float coeff) {
    LogStateCall("UFO", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("UFO", enable);
        enable = false;
        coeff = 0.0f;
    }
    if (g_origSetUFOState) g_origSetUFOState(self, enable, coeff);
}

static void Hooked_SetWeakState(void* self, bool enable, float coeff) {
    LogStateCall("WEAK", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("WEAK", enable);
        enable = false;
        coeff = 0.0f;
    }
    if (g_origSetWeakState) g_origSetWeakState(self, enable, coeff);
}

static void Hooked_ForceToAir(void* self, bool enable, float height,
                              float totalTime, float moveUpTime, bool calFalling) {
    LogStateCall("AIR", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("AIR", enable);
        enable = false;
    }
    if (g_origForceToAir) g_origForceToAir(self, enable, height, totalTime, moveUpTime, calFalling);
}

static void Hooked_SetBananaSkinState(void* self, bool enable, float duration) {
    LogStateCall("BANANA", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("BANANA", enable);
        enable = false;
        duration = 0.0f;
    }
    if (g_origSetBananaSkin) g_origSetBananaSkin(self, enable, duration);
}

static void Hooked_LightningStroke(void* self, bool enable, float time, bool autoRecover) {
    LogStateCall("LIGHTNING", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("LIGHTNING", enable);
        enable = false;
    }
    if (g_origLightningStroke) g_origLightningStroke(self, enable, time, autoRecover);
}

// NewNetKart override：调完 KartBase 后还会把原始 enable 转发给状态组件
// [this+0x490]，所以必须在 override 入口就把 enable 改成 false。
static void Hooked_NewNet_SetUFOState(void* self, bool enable, float coeff) {
    LogStateCall("UFO(NewNetKart)", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("UFO(NewNetKart)", enable);
        enable = false;
        coeff = 0.0f;
    }
    if (g_origNewNetSetUFOState) g_origNewNetSetUFOState(self, enable, coeff);
}

static void Hooked_NewNet_ForceToAir(void* self, bool enable, float height,
                                     float totalTime, float moveUpTime, bool calFalling) {
    LogStateCall("AIR(NewNetKart)", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("AIR(NewNetKart)", enable);
        enable = false;
    }
    if (g_origNewNetForceToAir)
        g_origNewNetForceToAir(self, enable, height, totalTime, moveUpTime, calFalling);
}

static void Hooked_NewNet_SetBananaSkinState(void* self, bool enable, float duration) {
    LogStateCall("BANANA(NewNetKart)", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("BANANA(NewNetKart)", enable);
        enable = false;
        duration = 0.0f;
    }
    if (g_origNewNetSetBananaSkin) g_origNewNetSetBananaSkin(self, enable, duration);
}

static void Hooked_NewNet_LightningStroke(void* self, bool enable, float time, bool autoRecover) {
    LogStateCall("LIGHTNING(NewNetKart)", self, enable);
    if (enable && g_defense.load() && IsLocalPlayerKart(self)) {
        LogStateBlocked("LIGHTNING(NewNetKart)", enable);
        enable = false;
    }
    if (g_origNewNetLightningStroke)
        g_origNewNetLightningStroke(self, enable, time, autoRecover);
}

static void Hooked_SetItemSyncProxy(void* self, int proxyType) {
    const char* name = (proxyType == 1) ? "LocalServerProxy"
                     : (proxyType == 0) ? "NetProxy" : "Unknown";
    LOGI(TPL_LOG " ItemSync proxy = %s (%d)", name, proxyType);
    if (g_origSetSyncProxy) g_origSetSyncProxy(self, proxyType);
}

static void Hooked_OnItemChangeBuffStatus(void* self, int reason, PpPropBuffInfo info,
                                         int itemType, int reasonItemType,
                                         void* targetChara, void* itemOwner, bool cancel) {
    const bool defOn = g_defense.load();
    const bool tgtLocal = IsLocalPlayerKart(targetChara);
    const bool ownerLocal = IsLocalPlayerKart(itemOwner);
    const uint32_t n = g_statusCallLog.fetch_add(1) + 1;
    if (defOn && (tgtLocal || n <= 25)) {
        char tc[48];
        SafeClassName(targetChara, tc, sizeof(tc));
        LOGI(TPL_LOG " buffstatus #%u reason=%d item=%d ritem=%d buffType=%d buffID=%d dur=%d cancel=%d tgtLocal=%d ownerLocal=%d tgt=%s",
             n, reason, itemType, reasonItemType, info.buffType, info.buffID,
             info.duration, cancel ? 1 : 0, tgtLocal ? 1 : 0, ownerLocal ? 1 : 0, tc);
    }
    if (g_origOnItemChangeBuffStatus) {
        g_origOnItemChangeBuffStatus(self, reason, info, itemType, reasonItemType,
                                     targetChara, itemOwner, cancel);
    }
}

static const HookSlot kSlots[] = {
    {"get_deltaTime", kRvaGetDeltaTime, kInsnGetDeltaTime,
     "UnityEngine", "Time", "get_deltaTime", 0,
     (void*)Hooked_GetDeltaTime, (void**)&g_origGetDeltaTime, false},
    {"TryReplaceEffect", kRvaTryReplaceEffect, kInsnTryReplaceEffect,
     "ItemSyncLocalServer", "UseItemProcedure", "TryReplaceEffect", 3,
     (void*)Hooked_TryReplaceEffect, (void**)&g_origTryReplaceEffect, true},
    {"EffectItemSys.AddCharaItemBuff", kRvaAddCharaItemBuff, kInsnAddCharaItemBuff,
     "", "EffectItemSys", "AddCharaItemBuff", 6,
     (void*)Hooked_AddCharaItemBuff, (void**)&g_origAddCharaItemBuff, true},
    {"ItemBuffMgrSys.AddCharaItemBuff", kRvaBuffMgrAdd, kInsnBuffMgrAdd,
     "", "ItemBuffMgrSys", "AddCharaItemBuff", 6,
     (void*)Hooked_BuffMgrAdd, (void**)&g_origBuffMgrAdd, true},
    {"KartBase.SetUFOState", kRvaSetUFOState, kInsnSetStateDF8,
     "", "KartBase", "SetUFOState", 2,
     (void*)Hooked_SetUFOState, (void**)&g_origSetUFOState, true},
    {"KartBase.SetWeakState", kRvaSetWeakState, kInsnSetStateDF8,
     "", "KartBase", "SetWeakState", 2,
     (void*)Hooked_SetWeakState, (void**)&g_origSetWeakState, true},
    {"KartBase.ForceToAir", kRvaForceToAir, kInsnForceToAir,
     "", "KartBase", "ForceToAir", 5,
     (void*)Hooked_ForceToAir, (void**)&g_origForceToAir, true},
    {"KartBase.SetBananaSkinState", kRvaSetBananaSkin, kInsnSetStateDF8,
     "", "KartBase", "SetBananaSkinState", 2,
     (void*)Hooked_SetBananaSkinState, (void**)&g_origSetBananaSkin, true},
    {"KartBase.LightningStroke", kRvaLightningStroke, kInsnLightningStroke,
     "", "KartBase", "LightningStroke", 3,
     (void*)Hooked_LightningStroke, (void**)&g_origLightningStroke, true},
    {"NewNetKart.SetUFOState", kRvaNewNetSetUFOState, kInsnSetStateDF8,
     "", "NewNetKart", "SetUFOState", 2,
     (void*)Hooked_NewNet_SetUFOState, (void**)&g_origNewNetSetUFOState, true},
    {"NewNetKart.ForceToAir", kRvaNewNetForceToAir, kInsnForceToAir,
     "", "NewNetKart", "ForceToAir", 5,
     (void*)Hooked_NewNet_ForceToAir, (void**)&g_origNewNetForceToAir, true},
    {"NewNetKart.SetBananaSkinState", kRvaNewNetSetBananaSkin, kInsnSetStateDF8,
     "", "NewNetKart", "SetBananaSkinState", 2,
     (void*)Hooked_NewNet_SetBananaSkinState, (void**)&g_origNewNetSetBananaSkin, true},
    {"NewNetKart.LightningStroke", kRvaNewNetLightningStroke, kInsnLightningStroke,
     "", "NewNetKart", "LightningStroke", 3,
     (void*)Hooked_NewNet_LightningStroke, (void**)&g_origNewNetLightningStroke, true},
    {"ItemSyncSys.SetItemSyncProxy", kRvaSetSyncProxy, kInsnSetSyncProxy,
     "", "ItemSyncSys", "SetItemSyncProxy", 1,
     (void*)Hooked_SetItemSyncProxy, (void**)&g_origSetSyncProxy, true},
    {"ItemSyncSys.OnItemChangeBuffStatus", 0x3DCB99Cu, 0xD10243FFu,
     "", "ItemSyncSys", "OnItemChangeBuffStatus", 7,
     (void*)Hooked_OnItemChangeBuffStatus, (void**)&g_origOnItemChangeBuffStatus, true},
};

// ============================================================================
//  ⑦ 分组安装 + 懒装（全开关关 = 0 hook）
// ============================================================================
static const int kSlotsCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return;

    std::lock_guard<std::mutex> lk(g_installMutex);
    bool changed = false;
    for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
        if (g_slotInstalled[i] || g_slotDead[i]) continue;
        if (kSlots[i].defenseOnly && !g_defense.load()) continue;
        g_lastFatal = false;
        if (HookSlotInstall(kSlots[i])) {
            g_slotInstalled[i] = true;
            g_installedCount.fetch_add(1);
            changed = true;
        } else if (g_lastFatal) {
            g_slotDead[i] = true;
            LOGW(TPL_LOG " slot[%d] %s 已熔断（装钩期致命信号），本次会话不再重试",
                 i, kSlots[i].tag);
        }
    }
    if (changed) {
        int dead = 0;
        for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
            if (g_slotDead[i]) ++dead;
        }
        g_anyHooked.store(g_installedCount.load() > 0);
        LOGI(TPL_LOG " install pass: ok=%d dead=%d/%d def=%d",
             g_installedCount.load(), dead, kSlotsCount, g_defense.load() ? 1 : 0);
    }
}

static void SetDefenseFlag(bool on) {
    const bool prev = g_defense.exchange(on);
    if (prev && !on) {
        if (g_shieldGranted.load()) g_needShieldCleanup.store(true);
    } else if (!prev && on) {
        g_lastShieldSyncMs.store(0);
    }
}

// ============================================================================
//  ⑧ 对外接口（ModEntry.h 注册表契约）
// ============================================================================
bool Ppkdc1_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(TPL_TARGET_LIB)) return false;

    InstallFaultGuard();
    g_libReady.store(true);
    LOGI(TPL_LOG " lib ready (dual-path, lazy hooks)");
    SyncHooks();
    return true;
}

bool Ppkdc1_IsReady() {
    return g_libReady.load();
}

void Ppkdc1_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case PPKDC1_FEAT_CHARGE:  g_charge.store(enabled); break;
        case PPKDC1_FEAT_DEFENSE: SetDefenseFlag(enabled); break;
        case PPKDC1_FEAT_ACCEL:   g_accel.store(enabled); break;
        default: break;
    }
    if (featNum == PPKDC1_FEAT_DEFENSE) {
        LOGI(TPL_LOG " 无限防御 %s", enabled ? "ON" : "OFF");
    }
    SyncHooks();
}

void Ppkdc1_OnValueChanged(int featNum, int value) {
    if (featNum == PPKDC1_FEAT_SPD) {
        int v = value;
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
        LOGI(TPL_LOG " speed level=%d (ts=%.1fx)", v, (double)FastTimeScaleForLevel(v));
    }
}

void Ppkdc1_Tick(const bool* features, const int* values) {
    if (!features || !values) return;

    g_charge.store(features[PPKDC1_FEAT_CHARGE]);
    SetDefenseFlag(features[PPKDC1_FEAT_DEFENSE]);
    g_accel.store(features[PPKDC1_FEAT_ACCEL]);
    {
        int v = values[PPKDC1_FEAT_SPD];
        if (v < kSpdMin) v = kSpdMin;
        if (v > kSpdMax) v = kSpdMax;
        g_spd.store(v);
    }

    if (!g_libReady.load() && isLibraryLoaded(TPL_TARGET_LIB)) {
        uint64_t seen = g_libSeenMs.load();
        if (seen == 0) {
            g_libSeenMs.store(Ppkdc1NowMs());
        } else if (Ppkdc1NowMs() - seen >= 10000000ULL) {
            InstallFaultGuard();
            g_libReady.store(true);
            LOGI(TPL_LOG " lib ready (via Tick fallback after 10s delay)");
        }
    }
    if (g_libReady.load()) {
        SyncHooks();
        if (AnySpeedFeatureOn()) {
            ResolveSetTimeScale();
        } else {
            RestoreTimeScaleOnce();
        }
    }
}

void Ppkdc1_ForceClear() {
    g_charge.store(false);
    SetDefenseFlag(false);
    g_accel.store(false);
    g_spd.store(kSpdMin);
    g_reenter.store(false);
    RestoreTimeScaleOnce();
    LOGI(TPL_LOG " ForceClear (defense off, replaceBlocked=%u buffBlocked=%u stateBlocked=%u)",
         g_defBlocked.load(), g_buffBlocked.load(), g_stateBlocked.load());
}
