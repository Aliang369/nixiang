/* ================================================================
 *  战魂铭人 MOD — 游戏逻辑（3.5.0 重构，骨架 Games/_TemplateMod v2；3.8.0 复核＝零漂移）
 *
 *  3.8.0 / hotfix 3.8.0.1 复核（2026-11-27，与 3.7.x 逐符号比对：类名/字段名/枚举全部同名同位，
 *  8 功能代码路径 0 改动，本块仅供下一版 diff 起点）：
 *    证据 03_decompiled/战魂铭人/3.8.0/hotfix_cs/ + 06_dumped/战魂铭人/3.8.0/hotfix/GameLogic_3.8.0.1.dll
 *    无敌/秒杀  Character._isBlockDamage:109 _currentHealth:147 _currentShield:149 _networkBody:99
 *               _camp:59；getter 在 !hasOriginProperties 时仍转发 networkBody（Character.cs:635 起）
 *               NetworkBodyOwl.isBlockDamage:322 currentHealth:325 currentShield:328 netIDtoBody:84
 *               LevelProcess.AllMonster:155；Hero._body:32；Body.<character>k__BackingField（Body.cs:1013）
 *    无限技能   Body.skillList:1017；Skill.countdown:487 currentUseableCount:181 maxUseableCount:183
 *               Ive/Countdown._m_LastFlushTime:7 m_Interval:9 isCountdownOver:23
 *    局内金币   GameProcess.heroRunningData:486；HeroRunningData.heroBackpack:97；ItemID.coin_base=0（ItemID.cs:3）
 *    货币/道具  PlayerArchive._ex*:1042-1068 _fertilizer:1066 _resourceDic:1074；EncryptValue 三字段 :8/:10/:12
 *    解锁       HeroArchive:25 _isUnlock:31 myHeroBodyName:27 skill/styleUnlockLibrary:47/49
 *               Archive.heroArchiveDic:4911 HeroBodySkillNameLibrary:4913 HeroSkillStyleNameLibrary:4917
 *    全皮肤     HeroSkinConfig.HeroSkinName（运行时枚举字段，165 个 hero_* 徽标）/ResourceTag.HeroSkin=1:873
 *    3.8.0 新增约束：EncryptValue.SetValue/OffSetValue 先过 IsLegal()（EncryptValue.cs:33/:58），不合法即
 *      Event_Report("ram_cheat_detected") + isCheated=true（:35/:40，全工程唯一置位点）
 *      ⇒ 直写必须继续维持 _showValue == mValue ^ encryptKey（EvWrite 写前校验，勿改成只写 _showValue）
 *
 *  3.5.0 实测证据（10_docs/战魂铭人/战魂铭人_3.5.0_复刻记录_20260829.md）：
 *    1) HybridCLR 游戏内调用走解释器分发，不经过 MethodInfo.methodPointer
 *       （Trace 实锤：4 个 hook 装在真函数序言上，战斗全程命中=0）→ 0 Dobby hook
 *    2) runtime_invoke 调热更方法从 starry 线程走解释器 SIGSEGV（tombstone 实锤：
 *       #00-#09 libil2cpp 解释器，#10-#12 libstarry_magic Tick 线程）
 *       → 经济/道具/皮肤也全部直写，0 invoke
 *    3) Body 字段装的是派生类实例（Hero._body=QuanhuyingBody 等）→ 类名判断
 *       必须用 il2cpp_class_is_assignable_from（本地 dlsym，不动共享 Il2CppApi）
 *    4) 未解锁 HeroArchive 的 skill/style 字典为 null → 解锁校验不得要求字典
 *    5) 旧文档「运行偏移」全部比 il2cpp_field_get_offset 原值大 8（旧工程扫描
 *       基址偏差）→ 偏移一律用原值；EncryptValue 用不变式 _showValue==mValue^key 自校验
 *
 *  铁律落点：0 hook / 0 invoke / Tick 轻量（无 SafeProbe）/ 跨对象读全走
 *  process_vm_readv 安全读（坏指针返回失败不崩）/ 失败路径节流日志
 * ================================================================ */

#include "ZhmrMod.h"
#include "Includes/SecStrings.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>


#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "ZhmrGameConfig.h"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;
using Il2Cpp::IsValidHeapPtr;
using Il2Cpp::WriteF32;
using Il2Cpp::WriteU8;
using Il2Cpp::SafeProbe;

#define ZHMR_LOG "[Zhmr]"

// ============================================================
// ① 开关（功能位号见 ZhmrMod.h，与 Main.cpp g_featureList 对齐）
// ============================================================
static std::atomic<bool> g_god{false};
static std::atomic<bool> g_onehit{false};
static std::atomic<bool> g_currency{false};
static std::atomic<bool> g_items{false};
static std::atomic<bool> g_unlock{false};
static std::atomic<bool> g_skin{false};
// 2026-11-03 新增：无限技能 / 局内无限金币（3.7.0.3 真程序集：Skill.countdown + HeroRunningData.heroBackpack）
static std::atomic<bool> g_skill{false};
static std::atomic<bool> g_coin{false};
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_heroReset{false};  // 无敌关闭后下一 Tick 摘除免伤标志
// 3.6.0 relaunch SIGABRT 根因（tombstone_04 + crash 缓冲 14:08:30，三次同型，
// 反汇编 abort 调用点 0x20d4998 → 断言串 "Collecting from unknown thread"）：
// 我们的 mod_thread 在 libil2cpp 加载前创建，Boehm GC 线程表里没有它；
// il2cpp_init 中途 Tick 首探触碰 il2cpp API 后，UnityMain 一旦触发 GC 收集
// 就会扫到这个「未知线程」→ abort。首启会话 Tick 首探常落在 init 结束后
// （attach 成功 → GC 已知）故幸存；重开会话 init 变慢 → 必撞。
// 本工程（zhmr 私有·新菜单）不带 Dobby：改用「domain_get 非空 + 两轮 settle」
// 作为等价就绪判据（domain 只在 il2cpp_init 内部建立），语义与旧「init 返回」一致。
static std::atomic<bool> g_il2cppInitDone{false};

// 热更类「可查到」≠「已完成 layout」：类齐后先缓存，隔一轮（≥2s）再读偏移，
// 指针漂移则复位重等（热更重注册防御，保留）。
static std::atomic<bool> g_classesSettled{false};

// 一次性待办（开关 ON 时置位，Tick 里执行一次）
static std::atomic<bool> g_currencyPending{false};
static std::atomic<bool> g_itemsPending{false};
static std::atomic<bool> g_skinPending{false};
static std::atomic<bool> g_skillsPending{false};

// ============================================================
// ② 类 / 字段偏移（全部运行时按名解析，禁猜；一律原值 + 两组兜底）
// ============================================================
struct CombatOff {  // 战斗：Hero→Body→Character 链 + LevelProcess.AllMonster
    size_t hero_body, body_char, char_block, char_hp, char_shield, lp_allmonster;
};
struct ArchiveOff {  // 解锁：HeroArchive
    size_t ha_name, ha_unlock, ha_exp, ha_skillDict, ha_styleDict;
};
struct EvOff {  // EncryptValue：三字段不变式 _showValue == mValue ^ encryptKey
    size_t ev_show, ev_m, ev_key;
};
// 3.7.0 战斗状态迁移：Character.isBlockDamage / currentHealth / currentShield 在
// !hasOriginProperties 时全部转发到 NetworkBodyOwl 的同名字段（反编译 Character.cs
// 780/807/827 行实锤）。单机也会起本地 host（isNetworkActive=true）⇒ 只写 Character
// 本体的旧实现失效（用户实测：无敌/秒杀无效）。故 Character + NetworkBody 两条路径都写。
struct NetOff {
    size_t char_netbody;   // Character._networkBody
    size_t nb_block;       // NetworkBodyOwl.isBlockDamage
    size_t nb_hp;          // NetworkBodyOwl.currentHealth
    size_t nb_shield;      // NetworkBodyOwl.currentShield
};
// 无限技能：Body.skillList(List<Skill>) → Skill.<countdown>（Ive.Countdown 实例）
// → m_LastFlushTime/m_Interval 直写（isCountdownOver = unscaledTime >= last+interval）
struct SkillOff {
    size_t body_skills = 0;   // Body.skillList
    size_t sk_countdown = 0;  // Skill.<countdown>k__BackingField
    size_t sk_cur = 0;        // Skill.<currentUseableCount>k__BackingField
    size_t sk_max = 0;        // Skill.<maxUseableCount>k__BackingField
    size_t cd_last = 0;       // Ive.Countdown.m_LastFlushTime
    size_t cd_interval = 0;   // Ive.Countdown.m_Interval
};
// 局内无限金币：GameProcess.<heroRunningData> → HeroRunningData.heroBackpack
// Dictionary<ItemID,int>，coin_base = 0
struct CoinOff {
    size_t hrd_backpack = 0;
};
static SkillOff g_skOff[2] = {};
static CoinOff g_coinOff[2] = {};
static std::atomic<int> g_skillScheme{-1};
static std::atomic<int> g_coinScheme{-1};
static void* g_skillClass     = nullptr;
static void* g_countdownClass = nullptr;
static void* g_gameProcClass  = nullptr;
static void* g_hrdClass       = nullptr;
static const int32_t kCoinValue = 9999;  // 局内金币（绝对值，不累加）
static const int32_t kCoinBaseId = 0;    // ItemID.coin_base（枚举首项）

static CombatOff g_combat[2] = {};
static ArchiveOff g_arch[2] = {};
static EvOff g_ev[2] = {};
static NetOff g_net[2] = {};
static std::atomic<int> g_combatScheme{-1};
static std::atomic<int> g_archScheme{-1};
static std::atomic<int> g_evScheme{-1};

static void* g_heroClass      = nullptr;
static void* g_levelProcess   = nullptr;
static void* g_playerArchive  = nullptr;
static void* g_archiveClass   = nullptr;
static void* g_haClass        = nullptr;
static void* g_bodyClass      = nullptr;
static void* g_charClass      = nullptr;
static void* g_evClass        = nullptr;
static void* g_dataManager    = nullptr;
static void* g_skinEnumClass  = nullptr;  // HeroSkinConfig.HeroSkinName
static void* g_netBodyClass   = nullptr;  // NetworkBodyOwl（3.7.0 战斗状态真身）
static size_t g_char_camp     = 0;      // Character._camp（1=玩家侧 2=敌方）

typedef uint8_t (*class_is_assignable_t)(void* klass, void* objklass);
static class_is_assignable_t g_isAssignable = nullptr;

typedef void* (*object_new_t)(void* klass);
static object_new_t g_objectNew = nullptr;

typedef void* (*class_get_fields_t)(void* klass, void** iter);
typedef const char* (*field_get_name_t)(void* field);
typedef void* (*field_get_value_object_t)(void* field, void* obj);
static class_get_fields_t       g_classGetFields = nullptr;
static field_get_name_t         g_fieldGetName   = nullptr;
static field_get_value_object_t g_fieldGetValue  = nullptr;

typedef void* (*thread_current_t)();
typedef void* (*thread_attach_t)(void*);
static thread_current_t g_threadCurrent = nullptr;
static thread_attach_t  g_threadAttach  = nullptr;
static std::atomic<bool> g_threadAttached{false};

// 无限道具 dic 条目（tag 来自 3.5.0 ResourceTag 枚举，值 999）
struct DicItem {
    int32_t     tag;
    const char* id;
};
static const DicItem kDicItems[] = {
    {14, "SkinPiecesCount"},      // exchangeablePieces 皮肤碎片
    {14, "HP_HeroCommonPiece"},   // exchangeablePieces 通用英雄碎片
    {16, "BattlePassLevelKey"},   // battlePass 历练之钥
    {17, "PP_FoodCount"},         // petParadise 宠物食品
    {17, "PP_ToyCount"},          // petParadise 宠物玩具
    {47, "OrbRefineTicketCount"}, // SixCycleOrb 净化之水
    // 3.7.0 新增（ActivityIntegrationComponent.SetGachaCoinAmount 实锤：tag=ActivityIntegration(50)）
    {50, "GachaMachine202510_GachaCoinAmount"}, // 扭蛋币
};

static const int kCurrencyValue = 9999;  // anti-ban 安全线（3.4.0 终态值）
static const int kItemsValue    = 999;
static const int kSkinValue     = 1;

// ============================================================
// ③ 安全助手（Tick 路径禁 SafeProbe：跨对象读走内核安全读）
// ============================================================
static bool OkPtr(void* p) { return p && Il2Cpp::IsValidHeapPtr(p); }

static bool SafeReadMem(const void* addr, void* out, size_t len) {
    if (!OkPtr(const_cast<void*>(addr))) return false;
    iovec local{out, len};
    iovec remote{const_cast<void*>(addr), len};
    return syscall(__NR_process_vm_readv, getpid(), &local, 1, &remote, 1, 0) ==
           static_cast<ssize_t>(len);
}

static bool SafeReadPtr(const void* addr, void** out) { return SafeReadMem(addr, out, 8); }

static bool SafeReadI32(const void* addr, int32_t* out) { return SafeReadMem(addr, out, 4); }

static void SafeWriteF32(void* obj, size_t off, float v) {
    if (OkPtr(obj) && off) memcpy(reinterpret_cast<uint8_t*>(obj) + off, &v, sizeof(v));
}

// 类名缓存：校验只在低频 Tick 路径调用，禁止每帧解析
struct ClassNameCache {
    void* klass = nullptr;
    char  name[48] = {};
    bool  valid = false;
};

static const char* CacheClassName(ClassNameCache& cache, void* obj) {
    if (!OkPtr(obj)) return nullptr;
    auto& api = GetApi();
    void* k = nullptr;
    if (!SafeReadPtr(obj, &k) || !k || !api.class_name) return nullptr;
    uint64_t probe = 0;
    if (!SafeReadMem(k, &probe, 8)) return nullptr;
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(k) + 8, &probe, 8)) return nullptr;
    if (cache.klass != k) {
        const char* n = api.class_name(k);
        cache.klass = k;
        cache.valid = false;
        if (n) {
            size_t i = 0;
            for (; i + 1 < sizeof(cache.name) && n[i]; i++) cache.name[i] = n[i];
            cache.name[i] = 0;
            cache.valid = i > 0;
        }
    }
    return cache.valid ? cache.name : nullptr;
}

// 派生类判断：klass 指针白名单表。新 klass 首次出现才走一次 il2cpp 登记
// （attach 后低频调用），稳态 Tick 对已登记类零 il2cpp 调用。
struct KlassSlot {
    void* klass;
    void* base;
    bool  ok;
};
static KlassSlot g_klassTable[32];
static std::atomic<int> g_klassCount{0};

static bool IsKindOfCached(void* obj, void* baseKlass) {
    if (!OkPtr(obj) || !baseKlass) return false;
    void* k = nullptr;
    if (!SafeReadPtr(obj, &k) || !k) return false;
    uint64_t probe = 0;
    if (!SafeReadMem(k, &probe, 8)) return false;
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(k) + 8, &probe, 8)) return false;
    int n = g_klassCount.load();
    for (int i = 0; i < n; i++) {
        if (g_klassTable[i].klass == k && g_klassTable[i].base == baseKlass)
            return g_klassTable[i].ok;
    }
    bool ok = false;
    if (g_isAssignable) {
        ok = g_isAssignable(baseKlass, k) != 0;
    } else {
        static ClassNameCache fbCache;
        const char* nm = CacheClassName(fbCache, obj);
        ok = nm && strstr(nm, "Body") != nullptr;
    }
    if (n < static_cast<int>(sizeof(g_klassTable) / sizeof(g_klassTable[0]))) {
        g_klassTable[n].klass = k;
        g_klassTable[n].base = baseKlass;
        g_klassTable[n].ok = ok;
        g_klassCount.store(n + 1);
    }
    static int s_reg = 0;
    if (s_reg < 5) {
        s_reg++;
        LOGI(ZHMR_LOG " [TRACE] klass 登记 %s (base=%s)", ok ? "✓" : "✗",
             baseKlass == g_bodyClass ? "Body" : (baseKlass == g_charClass ? "Character" : "?"));
    }
    return ok;
}

static const CombatOff* ActiveCombat() {
    int s = g_combatScheme.load();
    if (s < 0) return nullptr;
    return &g_combat[s ? 1 : 0];
}

static const EvOff* ActiveEv() {
    int s = g_evScheme.load();
    if (s < 0) return nullptr;
    return &g_ev[s ? 1 : 0];
}

// NetworkBody 偏移组按「与战斗组同一 bias 方案」取用（两组字段同源同名，实证一致）
static const NetOff* ActiveNet() {
    int s = g_combatScheme.load();
    if (s < 0) s = 0;
    return &g_net[s ? 1 : 0];
}

// 把 Character 上的免伤/血量同步到它的 NetworkBodyOwl（3.7.0 真正被读取的那份）
static void SyncNetBody(void* ch, bool blockOn, float hpValue, bool setShieldZero) {
    const NetOff* n = ActiveNet();
    if (!n || !n->char_netbody) return;
    void* nb = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(ch) + n->char_netbody, &nb) || !OkPtr(nb)) {
        static int s_nb = 0;
        if (s_nb < 3) {
            s_nb++;
            LOGI(ZHMR_LOG " [链路] _networkBody 为空（hasOriginProperties=true，仅走本体字段）");
        }
        return;
    }
    if (n->nb_block) WriteU8(nb, n->nb_block, blockOn ? 1 : 0);
    if (!blockOn && hpValue < 0.0f) return;   // 仅关免伤，不动血量
    if (n->nb_hp) SafeWriteF32(nb, n->nb_hp, hpValue);
    if (setShieldZero && n->nb_shield) SafeWriteF32(nb, n->nb_shield, 0.0f);
}

// 注意：不缓存 LevelProcess/Hero 单例实例——换角色/新开一局会换实例，
// klass 校验无法发现（同类新实例），写旧对象=无效+内存腐蚀。
// 每秒经 StaticRefField 重新解析（attach 后多会话 5s 频率实证稳定）。

// 战斗组 bias 实证：Hero._body 链路逐跳校验（Body→Character）
static bool ValidateChain(const CombatOff& o, void** outCh) {
    auto& api = GetApi();
    void* hero = api.StaticRefField(g_heroClass, "singleton");
    if (!OkPtr(hero)) {
        static int s_a = 0;
        if (s_a < 3) {
            s_a++;
            LOGI(ZHMR_LOG " [链路] singleton=null（主菜单？等待进关卡）");
        }
        return false;
    }
    (void)0;
    void* body = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(hero) + o.hero_body, &body) ||
        !IsKindOfCached(body, g_bodyClass)) {
        static int s_b = 0;
        if (++s_b % 10 == 1)
            LOGI(ZHMR_LOG " [链路] body@%zu 读失败或非 Body 派生 body=%p", o.hero_body, body);
        return false;
    }
    void* ch = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(body) + o.body_char, &ch) ||
        !IsKindOfCached(ch, g_charClass)) {
        static int s_c = 0;
        if (++s_c % 10 == 1)
            LOGI(ZHMR_LOG " [链路] char@%zu 读失败或非 Character 派生 ch=%p", o.body_char, ch);
        return false;
    }
    *outCh = ch;
    return true;
}

static void DecideCombatSchemeIfNeeded() {
    if (g_combatScheme.load() >= 0) return;
    void* ch = nullptr;
    for (int s = 0; s < 2; s++) {
        if (!g_combat[s].hero_body) continue;
        if (ValidateChain(g_combat[s], &ch)) {
            g_combatScheme.store(s);
            LOGI(ZHMR_LOG " 战斗 bias 方案实证: %s (hero_body@%zu char@%zu)",
                 s ? "raw+8" : "raw", g_combat[s].hero_body, g_combat[s].body_char);
            return;
        }
    }
}

// ============================================================
// ⑤ 战斗：单例缓存 + 字段直写（0 hook 0 invoke；稳态 Tick 零 il2cpp 调用）
// ============================================================
static void ApplyGod(bool on) {
    const CombatOff* o = ActiveCombat();
    if (!o) return;
    // 每秒重新解析：换角色/新局会换 Hero 实例，缓存会写旧对象
    void* ch = nullptr;
    if (!ValidateChain(*o, &ch)) return;
    if (o->char_block) WriteU8(ch, o->char_block, on ? 1 : 0);
    if (on && o->char_hp) SafeWriteF32(ch, o->char_hp, 999999.0f);
    // 3.7.0：两份状态都写（Character 本体 + NetworkBodyOwl）
    SyncNetBody(ch, on, on ? 999999.0f : -1.0f, false);
    static int s_log = 0;
    if (s_log < 3) {
        s_log++;
        LOGI(ZHMR_LOG " ApplyGod(%d) ch=%p", on ? 1 : 0, ch);
    }
}

// 单个 Body → 杀伤：Character 本体与 NetworkBodyOwl 两处都写（3.7.0 状态拆分）
static bool KillEnemyBody(void* body, const CombatOff& o) {
    if (!IsKindOfCached(body, g_bodyClass)) return false;
    void* ch = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(body) + o.body_char, &ch) || !IsKindOfCached(ch, g_charClass))
        return false;
    // 敌我过滤：Character._camp（1=玩家侧 / 2=敌方）；读不到就按敌方处理（AllMonster 已由游戏过滤）
    if (g_char_camp) {
        int32_t camp = -1;
        if (SafeReadI32(reinterpret_cast<uint8_t*>(ch) + g_char_camp, &camp) && camp >= 0 && camp < 2)
            return false;
    }
    if (o.char_hp) WriteF32(ch, o.char_hp, 0.1f);
    if (o.char_shield) WriteF32(ch, o.char_shield, 0.0f);
    SyncNetBody(ch, false, 0.1f, true);
    return true;
}

// 遍历 List<T>（klass@0 monitor@8 _items@0x10 _size@0x18，数据@+0x20）
static int KillBodiesInList(void* list, const CombatOff& o, int* outSize) {
    void* items = nullptr;
    int32_t size = 0;
    if (!OkPtr(list)) return -1;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(list) + 0x10, &items)) return -2;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(list) + 0x18, &size)) return -3;
    if (outSize) *outSize = size;
    if (!OkPtr(items) || size <= 0 || size > 1000) return -4;
    int hit = 0;
    for (int32_t i = 0; i < size; i++) {
        void* body = nullptr;
        if (!SafeReadPtr(reinterpret_cast<uint8_t*>(items) + 0x20 + static_cast<size_t>(i) * 8, &body))
            continue;
        if (KillEnemyBody(body, o)) hit++;
    }
    return hit;
}

// 兜底来源：NetworkBodyOwl.netIDtoBody（Dictionary<uint, Body>，全局所有 Body，跨房间不丢）
static int KillBodiesInNetDict(const CombatOff& o, int* outSize) {
    if (!g_netBodyClass) return -1;
    auto& api = GetApi();
    void* dic = api.StaticRefField(g_netBodyClass, "netIDtoBody");
    if (!OkPtr(dic)) return -2;
    void* entries = nullptr;
    int32_t count = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return -3;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return -3;
    if (outSize) *outSize = count;
    if (!OkPtr(entries) || count <= 0 || count > 2000) return -4;
    int hit = 0;
    for (int32_t i = 0; i < count; i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        int32_t hash = -1;
        if (!SafeReadI32(entry, &hash) || hash < 0) continue;
        void* body = nullptr;
        if (!SafeReadPtr(entry + 0x10, &body)) continue;
        if (KillEnemyBody(body, o)) hit++;
    }
    return hit;
}

static void ApplyOneHit() {
    const CombatOff* o = ActiveCombat();
    if (!o || !o->lp_allmonster) return;
    auto& api = GetApi();
    // ① 主路径：LevelProcess.singleton.<AllMonster>（游戏按房间重建）
    void* lp = api.StaticRefField(g_levelProcess, "singleton");
    int amSize = -1, amHit = -2;
    if (OkPtr(lp)) {
        void* list = nullptr;
        if (SafeReadPtr(reinterpret_cast<uint8_t*>(lp) + o->lp_allmonster, &list) && OkPtr(list))
            amHit = KillBodiesInList(list, *o, &amSize);
    } else {
        amHit = -1;
    }
    // ② 兜底：netIDtoBody（AllMonster 为空/失效时仍能命中；含场上全部 Body）
    int ndSize = -1, ndHit = -2;
    if (amHit <= 0) ndHit = KillBodiesInNetDict(*o, &ndSize);
    // 节流日志：首 3 次 + 每 5 次（≈5s）一条，带失败码，杜绝「静默失效」
    static int s_log = 0;
    s_log++;
    if (s_log <= 3 || s_log % 5 == 0) {
        LOGI(ZHMR_LOG " ApplyOneHit lp=%s allMonster(size=%d,hit=%d) netDict(size=%d,hit=%d)",
             OkPtr(lp) ? "ok" : "null", amSize, amHit, ndSize, ndHit);
    }
}

// ============================================================
// ⑥ EncryptValue 直写（三字段一致；不变式自校验防写错偏移）
// ============================================================
static bool EvWrite(void* ev, int32_t value, const EvOff& e) {
    if (!OkPtr(ev) || !e.ev_show || !e.ev_m || !e.ev_key) return false;
    int32_t show = 0, m = 0, key = 0;
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + e.ev_show, &show, 4)) return false;
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + e.ev_m, &m, 4)) return false;
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + e.ev_key, &key, 4)) return false;
    if (show != (m ^ key)) return false;  // 不变式不成立 = 偏移错/对象错，拒绝写
    // 3.8.0：SetValue/OffSetValue 内建 IsLegal() 反作弊（EncryptValue.cs:33/:58），不合法即
    // 上报 ram_cheat_detected + isCheated=true（:35/:40）⇒ 这里只能「保持不变式」的直写
    memcpy(reinterpret_cast<uint8_t*>(ev) + e.ev_key, &key, 4);  // key 不变
    int32_t nv = value ^ key;
    memcpy(reinterpret_cast<uint8_t*>(ev) + e.ev_m, &nv, 4);
    memcpy(reinterpret_cast<uint8_t*>(ev) + e.ev_show, &value, 4);
    return true;
}

// 读 PlayerArchive 静态 EncryptValue 字段并直写（字段名直接给 StaticRefField）
static void ApplyStaticEv(const char* tag, int32_t value) {
    auto& api = GetApi();
    void* ev = api.StaticRefField(g_playerArchive, tag);
    if (!OkPtr(ev)) return;
    const EvOff* e = ActiveEv();
    if (!e) return;
    if (EvWrite(ev, value, *e)) {
        static int s_log = 0;
        if (s_log < 6) {
            s_log++;
            LOGI(ZHMR_LOG " [TRACE] %s = %d (直写)", tag, value);
        }
    }
}

// Il2CppString：length@0x10，UTF-16 字符 @0x14
static bool Il2cppStrEquals(void* str, const char* ascii) {
    if (!OkPtr(str)) return false;
    int32_t len = 0;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(str) + 0x10, &len)) return false;
    if (len < 0 || len > 256) return false;
    size_t want = strlen(ascii);
    if (static_cast<size_t>(len) != want) return false;
    uint16_t buf[256];
    if (!SafeReadMem(reinterpret_cast<uint8_t*>(str) + 0x14, buf, want * 2)) return false;
    for (size_t i = 0; i < want; i++) {
        if (buf[i] != static_cast<uint8_t>(ascii[i])) return false;
    }
    return true;
}

// ============================================================
// ⑥b Dictionary 插入工具（corlib AOT set_Item 原生指针直调，不走解释器——
//     runtime_invoke 走解释器在我们线程必炸，tombstone 实锤）
// ============================================================
static bool DictSetItem(void* dict, void* keyArg, void* valArg) {
    if (!OkPtr(dict)) return false;
    void* k = nullptr;
    if (!SafeReadPtr(dict, &k) || !k) return false;
    static void* s_cachedKlass = nullptr;
    static void* s_cachedFn = nullptr;
    static void* s_cachedMi = nullptr;
    if (k != s_cachedKlass) {
        auto& api = GetApi();
        void* mi = api.GetMethod(k, "set_Item", 2);
        if (!mi) return false;
        void* fn = *reinterpret_cast<void**>(mi);
        if (!OkPtr(fn)) return false;
        s_cachedKlass = k;
        s_cachedFn = fn;
        s_cachedMi = mi;
    }
    typedef void (*SetItem_t)(void*, void*, void*, void*);
    reinterpret_cast<SetItem_t>(s_cachedFn)(dict, keyArg, valArg, s_cachedMi);
    return true;
}

// 手动构造 EncryptValue（ctor 只填三字段，object_new 后手填等价；
// key 模拟游戏 Random.Range(200,500)，保持 _showValue==mValue^key 不变式）
static void* EvCreate(int32_t value) {
    const EvOff* e = ActiveEv();
    if (!e || !g_objectNew || !g_evClass) return nullptr;
    void* ev = g_objectNew(g_evClass);
    if (!OkPtr(ev)) return nullptr;
    int32_t key = 200 + (value % 300);
    int32_t m = value ^ key;
    memcpy(reinterpret_cast<uint8_t*>(ev) + e->ev_show, &value, 4);
    memcpy(reinterpret_cast<uint8_t*>(ev) + e->ev_m, &m, 4);
    memcpy(reinterpret_cast<uint8_t*>(ev) + e->ev_key, &key, 4);
    return ev;
}

// _resourceDic 遍历：tag(int32)→内层 Dictionary<string,EncryptValue>→id 字符串→直写；
// 条目/字典缺失时用 set_Item 创建（AOT 直调）
static int ApplyDicItems(int32_t tag, const char* id, int32_t value) {
    auto& api = GetApi();
    const EvOff* e = ActiveEv();
    if (!e) return -1;
    void* dic = api.StaticRefField(g_playerArchive, ZhmrGame::Field::PA_RESOURCE_DIC);
    if (!OkPtr(dic)) return -1;
    void* entries = nullptr;
    int32_t count = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return -1;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return -1;
    if (!OkPtr(entries) || count <= 0 || count > 512) return -1;
    void* inner = nullptr;
    void* innerTmpl = nullptr;
    for (int32_t i = 0; i < count; i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        int32_t key = -1;
        void* val = nullptr;
        if (!SafeReadI32(entry + 0x8, &key)) continue;
        if (!SafeReadPtr(entry + 0x10, &val)) continue;
        if (key == tag && OkPtr(val)) {
            inner = val;
            break;
        }
        if (!innerTmpl && OkPtr(val)) innerTmpl = val;  // 内层字典类型模板
    }
    if (!inner) {
        // tag 字典不存在：按已有内层字典类型创建并挂到外层
        if (!innerTmpl || !g_objectNew) return 0;
        void* tmplK = nullptr;
        if (!SafeReadPtr(innerTmpl, &tmplK) || !OkPtr(tmplK)) return 0;
        void* newInner = g_objectNew(tmplK);
        if (!OkPtr(newInner)) return 0;
        int32_t tagKey = tag;
        if (!DictSetItem(dic, &tagKey, newInner)) return -1;
        inner = newInner;
        LOGI(ZHMR_LOG " [TRACE] 新建 tag=%d 字典", tag);
    }
    void* iEntries = nullptr;
    int32_t iCount = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(inner) + 0x18, &iEntries)) return -1;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(inner) + 0x20, &iCount)) return -1;
    if (OkPtr(iEntries) && iCount > 0 && iCount <= 1024) {
        for (int32_t i = 0; i < iCount; i++) {
            const uint8_t* entry =
                reinterpret_cast<uint8_t*>(iEntries) + 0x20 + static_cast<size_t>(i) * 0x18;
            void* keyStr = nullptr;
            void* ev = nullptr;
            if (!SafeReadPtr(entry + 0x8, &keyStr)) continue;
            if (!Il2cppStrEquals(keyStr, id)) continue;
            if (!SafeReadPtr(entry + 0x10, &ev) || !OkPtr(ev)) continue;
            return EvWrite(ev, value, *e) ? 1 : -1;
        }
    }
    // 条目不存在：创建 EncryptValue 并插入
    void* ev = EvCreate(value);
    if (!ev) return -1;
    void* sid = api.string_new ? api.string_new(id) : nullptr;
    if (!sid) return -1;
    if (!DictSetItem(inner, sid, ev)) return -1;
    return 1;
}

static void ApplyCurrency() {
    ApplyStaticEv("_exSoulStoneCount", kCurrencyValue);
    ApplyStaticEv("_exBlueStoneCount", kCurrencyValue);
    ApplyStaticEv("_exRedStoneCount", kCurrencyValue);
    LOGI(ZHMR_LOG " 货币重放(直写) 值=%d", kCurrencyValue);
}

static void ApplyItems() {
    ApplyStaticEv("_exWeaponUpgradeTicket", kItemsValue);
    ApplyStaticEv("_exRebornCard", kItemsValue);
    ApplyStaticEv("_exProbationTicket", kItemsValue);
    // 3.7.0 催熟剂：PlayerArchive.Fertilizer 属性读写 _fertilizer（反编译 Archive.cs:1364）
    ApplyStaticEv("_fertilizer", kItemsValue);
    int ok = 0, miss = 0;
    for (const DicItem& it : kDicItems) {
        int r = ApplyDicItems(it.tag, it.id, kItemsValue);
        if (r == 1) ok++;
        else if (r == 0) miss++;
    }
    LOGI(ZHMR_LOG " 道具重放(直写+建条目) ok=%d miss=%d/6 值=%d", ok, miss, kItemsValue);
}

// 皮肤解锁（3.7.0 重写）：直接遍历 _resourceDic[ResourceTag.HeroSkin=1] 的现有条目直写 value。
// 依据（3.7.0 热更 DLL 反编译）：判持有统一为
//   ResourceDic.GetResourceCount(ResourceTag.HeroSkin, HeroSkinName.ToString()) > 0
//   （DailyChallengeManager.cs:2000/2049、SixCycleModeData.cs:759、HeroConfirmUI 授予同 key）
// 运行时该 tag 下 165 条 enum 名条目已由游戏自建 ⇒ 不需要 HeroSkinName 枚举→名字映射；
// 旧路径在 3.7.0 必败（il2cpp_field_get_value_object 对解释器类枚举字面量返回空 →
// 日志「皮肤枚举映射 0 项 / 名字缺失=165」，实测）。
// 皮肤解锁（3.7.0 v3）：判持有统一为
//   ResourceDic.GetResourceCount(ResourceTag.HeroSkin=1, HeroSkinName.ToString()) > 0
// v2 只写"内层字典里已存在的条目" —— 清档后内层字典为 0 条，重放等于空转
// （实测日志 `皮肤重放：内层条目非法 iEntries=0x0 iCount=0`）⇒ 现在改为
// **按 HeroSkinName 枚举字段名逐条建条目**（il2cpp_class_get_fields 只为解释器类
// 返回 FieldInfo，名字可用；枚举"值"仍取不到，但这里只要名字）。
static void ApplySkin() {
    auto& api = GetApi();
    const EvOff* e = ActiveEv();
    if (!e) return;
    int ok = 0, fail = 0, total = 0;

    // ① 首选：枚举字段名（清档/新号场景唯一可靠的名字来源）
    if (g_skinEnumClass && api.class_fields && api.field_name) {
        void* iter = nullptr;
        while (void* f = api.class_fields(g_skinEnumClass, &iter)) {
            const char* nm = api.field_name(f);
            if (!nm || !*nm) continue;
            if (!strcmp(nm, "value__") || !strcmp(nm, "default_skin") || !strcmp(nm, "Empty"))
                continue;
            total++;
            if (ApplyDicItems(1 /* HeroSkin */, nm, kSkinValue) == 1) ok++;
            else fail++;
        }
    }

    // ② 兜底：枚举拿不到（g_skinEnumClass 未解析）就沿用内层字典现有条目
    if (total == 0) {
        void* dic = api.StaticRefField(g_playerArchive, ZhmrGame::Field::PA_RESOURCE_DIC);
        if (!OkPtr(dic)) return;
        void* entries = nullptr;
        int32_t count = 0;
        if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return;
        if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return;
        if (!OkPtr(entries) || count <= 0 || count > 512) return;
        void* inner = nullptr;
        for (int32_t i = 0; i < count; i++) {
            const uint8_t* entry =
                reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
            int32_t key = -1;
            void* val = nullptr;
            if (!SafeReadI32(entry + 0x8, &key)) continue;
            if (!SafeReadPtr(entry + 0x10, &val)) continue;
            if (key == 1 && OkPtr(val)) {
                inner = val;
                break;
            }
        }
        if (!inner) {
            LOGW(ZHMR_LOG " 皮肤重放：tag=1(HeroSkin) 字典缺失且枚举不可用");
            return;
        }
        void* iEntries = nullptr;
        int32_t iCount = 0;
        if (!SafeReadPtr(reinterpret_cast<uint8_t*>(inner) + 0x18, &iEntries)) return;
        if (!SafeReadI32(reinterpret_cast<uint8_t*>(inner) + 0x20, &iCount)) return;
        if (!OkPtr(iEntries) || iCount <= 0 || iCount > 1024) {
            LOGW(ZHMR_LOG " 皮肤重放：内层条目非法 iEntries=%p iCount=%d", iEntries, iCount);
            return;
        }
        for (int32_t i = 0; i < iCount; i++) {
            const uint8_t* entry =
                reinterpret_cast<uint8_t*>(iEntries) + 0x20 + static_cast<size_t>(i) * 0x18;
            void* ev = nullptr;
            if (!SafeReadPtr(entry + 0x10, &ev) || !OkPtr(ev)) {
                fail++;
                continue;
            }
            if (EvWrite(ev, kSkinValue, *e)) ok++;
            else fail++;
        }
        total = iCount;
    }

    LOGI(ZHMR_LOG " 皮肤重放(枚举建条目) ok=%d 失败=%d 总数=%d 枚举类=%s",
         ok, fail, total, g_skinEnumClass ? "ok" : "null");
}

// ============================================================
// ⑥c 技能/风格解锁：填充 HeroArchive.skill/style 字典
//     IsSkillUnlock/IsStyleUnlock = 字典 ContainsKey（反编译实锤）；
//     配置源 Archive.HeroBodySkillNameLibrary / HeroSkillStyleNameLibrary
//     （静态字段，游戏懒加载——先开一次选人界面再开开关）
// ============================================================
// ============================================================
// ⑩ 无限技能（2026-11-03）：CD 恒结束 + 可用次数补满，0 hook 0 invoke
//    Skill.countdown 为 Ive.Countdown 实例：
//      isCountdownOver = Time.unscaledTime >= m_LastFlushTime + m_Interval
//    ⇒ m_LastFlushTime 写极小值、m_Interval 写 0，任何时刻都判「冷却完毕」
//    ⇒ 次数型技能（currentUseableCount）同步补到 maxUseableCount
// ============================================================
static void ApplySkills() {
    const CombatOff* o = ActiveCombat();
    if (!o) return;
    int s = g_combatScheme.load();
    if (s < 0) s = 0;
    const SkillOff& so = g_skOff[s];
    // cd_last 必须解析成功：偏移 0 会盖掉 Countdown 的 klass 指针（会崩）
    if (!so.body_skills || !so.sk_countdown || !so.cd_last) return;
    auto& api = GetApi();
    void* hero = api.StaticRefField(g_heroClass, "singleton");
    if (!OkPtr(hero)) return;
    void* body = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(hero) + o->hero_body, &body) || !OkPtr(body))
        return;
    void* list = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(body) + so.body_skills, &list) || !OkPtr(list))
        return;
    void* items = nullptr;
    int32_t n = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(list) + 0x10, &items)) return;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(list) + 0x18, &n)) return;
    if (!OkPtr(items) || n <= 0 || n > 24) return;
    int cdOk = 0, cntOk = 0;
    for (int32_t i = 0; i < n; i++) {
        void* sk = nullptr;
        if (!SafeReadPtr(reinterpret_cast<uint8_t*>(items) + 0x20 + static_cast<size_t>(i) * 8,
                         &sk))
            continue;
        if (!OkPtr(sk)) continue;
        void* cd = nullptr;
        if (SafeReadPtr(reinterpret_cast<uint8_t*>(sk) + so.sk_countdown, &cd) && OkPtr(cd)) {
            // 只把「上次刷新时间」推到极早：isCountdownOver = NowTime >= last + interval 恒真；
            // 不动 m_Interval（UI 进度条 timeLeftRatio 依赖它，且 0 值分支易踩）
            SafeWriteF32(cd, so.cd_last, -1.0e7f);
            cdOk++;
        }
        if (so.sk_cur && so.sk_max) {
            int32_t mx = 0;
            if (SafeReadI32(reinterpret_cast<uint8_t*>(sk) + so.sk_max, &mx) && mx > 0) {
                int32_t want = mx;
                memcpy(reinterpret_cast<uint8_t*>(sk) + so.sk_cur, &want, 4);
                cntOk++;
            }
        }
    }
    static int s_log = 0;
    if (s_log < 3) {
        s_log++;
        LOGI(ZHMR_LOG " 无限技能: skills=%d cd=%d 次数=%d", (int)n, cdOk, cntOk);
    }
}

// ============================================================
// ⑪ 局内无限金币（2026-11-03）：heroBackpack[ItemID.coin_base] 直写
//    Dictionary 条目 stride 0x10（hash@0 next@4 key@8 value@0xC），hash<0 为空槽
// ============================================================
static bool ApplyCoinOne(int s) {
    const CoinOff& co = g_coinOff[s];
    if (!co.hrd_backpack || !g_gameProcClass) return false;
    auto& api = GetApi();
    void* hrd = api.StaticRefField(g_gameProcClass, "<heroRunningData>k__BackingField");
    if (!OkPtr(hrd)) return false;
    void* dic = nullptr;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(hrd) + co.hrd_backpack, &dic) || !OkPtr(dic))
        return false;
    void* entries = nullptr;
    int32_t cnt = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return false;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &cnt)) return false;
    if (!OkPtr(entries) || cnt <= 0 || cnt > 1024) return false;
    int hit = 0, wrote = 0;
    for (int32_t i = 0; i < cnt; i++) {
        uint8_t* e = reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x10;
        int32_t hash = 0, key = -1, val = 0;
        if (!SafeReadI32(e, &hash)) continue;
        if (hash < 0) continue;
        if (!SafeReadI32(e + 0x8, &key)) continue;
        if (key != kCoinBaseId) continue;
        if (!SafeReadI32(e + 0xC, &val)) continue;
        hit++;
        if (val >= kCoinValue) continue;
        int32_t want = kCoinValue;
        memcpy(e + 0xC, &want, 4);
        wrote++;
    }
    static int s_log = 0;
    if (hit == 0) {
        static int s_miss = 0;
        if (++s_miss % 50 == 1)
            LOGI(ZHMR_LOG " 局内金币：heroBackpack 无 coin_base 条目 dic=%p cnt=%d bias=%d", dic,
                 (int)cnt, s);
        return false;
    }
    if (s_log < 3) {
        s_log++;
        LOGI(ZHMR_LOG " 局内金币: bias=%d 条目=%d 写入=%d 值=%d", s, hit, wrote, kCoinValue);
    }
    return true;
}

static void ApplyCoin() {
    int s = g_coinScheme.load();
    if (s >= 0) {
        ApplyCoinOne(s);
        return;
    }
    for (int i = 0; i < 2; i++) {
        if (g_coinOff[i].hrd_backpack && ApplyCoinOne(i)) {
            g_coinScheme.store(i);
            LOGI(ZHMR_LOG " 金币 bias 方案实证: %s", i ? "raw+8" : "raw");
            return;
        }
    }
}


static bool IntArrayGet(void* arr, int32_t idx, int32_t* out) {
    if (!OkPtr(arr)) return false;
    int32_t len = 0;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(arr) + 0x18, &len)) return false;
    if (idx < 0 || idx >= len) return false;
    return SafeReadI32(reinterpret_cast<uint8_t*>(arr) + 0x20 + static_cast<size_t>(idx) * 4, out);
}

// Dictionary<int32key, ...>：按 key 找 value（key@+0x8 value@+0x10）
static void* DicLookupInt(void* dic, int32_t key) {
    if (!OkPtr(dic)) return nullptr;
    void* entries = nullptr;
    int32_t count = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return nullptr;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return nullptr;
    if (!OkPtr(entries) || count <= 0 || count > 2048) return nullptr;
    for (int32_t i = 0; i < count; i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        int32_t k = -1;
        void* v = nullptr;
        if (!SafeReadI32(entry + 0x8, &k)) continue;
        if (k != key) continue;
        if (!SafeReadPtr(entry + 0x10, &v)) return nullptr;
        return v;
    }
    return nullptr;
}

static void WritePtrSafe(void* obj, size_t off, void* v) {
    if (OkPtr(obj) && off) *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(obj) + off) = v;
}

static bool ApplyHeroSkills() {
    int scheme = g_archScheme.load();
    if (scheme < 0) return false;
    const ArchiveOff& o = g_arch[scheme ? 1 : 0];
    auto& api = GetApi();
    void* dic = api.StaticRefField(g_archiveClass, ZhmrGame::Field::ARCHIVE_HERO_DIC);
    if (!OkPtr(dic)) return false;
    void* skillLib = api.StaticRefField(g_archiveClass, ZhmrGame::Field::ARCHIVE_SKILL_LIB);
    void* styleLib = api.StaticRefField(g_archiveClass, ZhmrGame::Field::ARCHIVE_STYLE_LIB);
    if (!OkPtr(skillLib) || !OkPtr(styleLib)) return false;
    int32_t libN = 0;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(skillLib) + 0x20, &libN) || libN <= 0) {
        LOGI(ZHMR_LOG " 技能库未懒加载（先开一次选人界面）");
        return false;
    }
    void* entries = nullptr;
    int32_t count = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return false;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return false;
    if (!OkPtr(entries) || count <= 0 || count > 512) return false;

    // 字典 klass 模板：任一已持有非空字典的英雄
    void* skillTmpl = nullptr;
    void* styleTmpl = nullptr;
    for (int32_t i = 0; i < count && (!skillTmpl || !styleTmpl); i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        void* ha = nullptr;
        if (!SafeReadPtr(entry + 0x10, &ha) || !OkPtr(ha)) continue;
        void* sd = nullptr;
        void* td = nullptr;
        if (!skillTmpl && SafeReadPtr(reinterpret_cast<uint8_t*>(ha) + o.ha_skillDict, &sd))
            skillTmpl = sd;
        if (!styleTmpl && SafeReadPtr(reinterpret_cast<uint8_t*>(ha) + o.ha_styleDict, &td))
            styleTmpl = td;
    }
    int heroes = 0, inserts = 0, styleInserts = 0, styleLibMiss = 0, styleDictMiss = 0,
        skillLibMiss = 0;
    for (int32_t i = 0; i < count; i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        void* ha = nullptr;
        if (!SafeReadPtr(entry + 0x10, &ha) || !OkPtr(ha)) continue;
        uint8_t isU = 0;
        if (!SafeReadMem(reinterpret_cast<uint8_t*>(ha) + o.ha_unlock, &isU, 1) || isU != 1)
            continue;
        int32_t bodyName = -1;
        if (!SafeReadMem(reinterpret_cast<uint8_t*>(ha) + o.ha_name, &bodyName, 4)) continue;
        void* skills = DicLookupInt(skillLib, bodyName);          // SkillName[]
        void* styleOf = DicLookupInt(styleLib, bodyName);         // Dict<SkillName, Style[]>
        if (!skills) {
            skillLibMiss++;
            continue;
        }
        if (!OkPtr(styleOf)) styleLibMiss++;
        void* sd = nullptr;
        void* td = nullptr;
        if (!SafeReadPtr(reinterpret_cast<uint8_t*>(ha) + o.ha_skillDict, &sd) || !OkPtr(sd)) {
            if (!skillTmpl || !g_objectNew) continue;
            sd = g_objectNew(skillTmpl);
            if (!OkPtr(sd)) continue;
            WritePtrSafe(ha, o.ha_skillDict, sd);
        }
        if (SafeReadPtr(reinterpret_cast<uint8_t*>(ha) + o.ha_styleDict, &td) && !OkPtr(td) &&
            styleTmpl && g_objectNew) {
            td = g_objectNew(styleTmpl);
            if (OkPtr(td)) WritePtrSafe(ha, o.ha_styleDict, td);
        }
        if (!OkPtr(td)) styleDictMiss++;
        heroes++;
        // 游戏创建英雄时已把全部技能/风格以 false 预填进字典（DUMP 实锤）。
        // Dictionary<枚举,bool> 的 Entry stride=0x10（hash@0 next@4 key@8 value@12），
        // 原地翻转 value 字节即可——禁用 set_Item（值类型闭包泛型是解释器桩，直调无效）。
        int32_t want[192];
        int wantN = 0;
        int32_t n = 0;
        if (!SafeReadI32(reinterpret_cast<uint8_t*>(skills) + 0x18, &n)) continue;
        for (int32_t j = 0; j < n && wantN < 192; j++) {
            int32_t skillId = -1;
            if (IntArrayGet(skills, j, &skillId) && wantN < 192) want[wantN++] = skillId;
            if (OkPtr(styleOf)) {
                void* styles = DicLookupInt(styleOf, skillId);
                int32_t sn = 0;
                if (OkPtr(styles) &&
                    SafeReadI32(reinterpret_cast<uint8_t*>(styles) + 0x18, &sn)) {
                    for (int32_t q = 0; q < sn && q < 64 && wantN < 192; q++) {
                        int32_t styleId = -1;
                        if (IntArrayGet(styles, q, &styleId) && wantN < 192)
                            want[wantN++] = styleId;
                    }
                }
            }
        }
        // 翻转技能字典
        {
            void* e2 = nullptr;
            int32_t c2 = 0;
            if (SafeReadPtr(reinterpret_cast<uint8_t*>(sd) + 0x18, &e2) &&
                SafeReadI32(reinterpret_cast<uint8_t*>(sd) + 0x20, &c2) && OkPtr(e2) &&
                c2 > 0 && c2 <= 2048) {
                for (int32_t q = 0; q < c2; q++) {
                    const uint8_t* ee =
                        reinterpret_cast<uint8_t*>(e2) + 0x20 + static_cast<size_t>(q) * 0x10;
                    int32_t kk = -1;
                    if (!SafeReadI32(ee + 0x8, &kk)) continue;
                    for (int w = 0; w < wantN; w++) {
                        if (want[w] == kk) {
                            WriteU8(reinterpret_cast<void*>(const_cast<uint8_t*>(ee)), 0xC, 1);
                            inserts++;
                            break;
                        }
                    }
                }
            }
        }
        // 翻转风格字典
        if (OkPtr(td)) {
            void* e2 = nullptr;
            int32_t c2 = 0;
            if (SafeReadPtr(reinterpret_cast<uint8_t*>(td) + 0x18, &e2) &&
                SafeReadI32(reinterpret_cast<uint8_t*>(td) + 0x20, &c2) && OkPtr(e2) &&
                c2 > 0 && c2 <= 2048) {
                for (int32_t q = 0; q < c2; q++) {
                    const uint8_t* ee =
                        reinterpret_cast<uint8_t*>(e2) + 0x20 + static_cast<size_t>(q) * 0x10;
                    int32_t kk = -1;
                    if (!SafeReadI32(ee + 0x8, &kk)) continue;
                    for (int w = 0; w < wantN; w++) {
                        if (want[w] == kk) {
                            WriteU8(reinterpret_cast<void*>(const_cast<uint8_t*>(ee)), 0xC, 1);
                            styleInserts++;
                            break;
                        }
                    }
                }
            } else {
                styleDictMiss++;
            }
        }
    }
    static int s_fillLog = 0;
    if (s_fillLog < 2) {
        s_fillLog++;
        LOGI(ZHMR_LOG " 技能/风格填充(翻转): heroes=%d 技能=%d 风格=%d 字典缺=%d",
             heroes, inserts - styleInserts, styleInserts, styleDictMiss);
    }
    return heroes > 0;
}

// ============================================================
// ⑦ 解锁全角色：heroArchiveDic 遍历直写 _isUnlock（未解锁条目字典可能为 null，
//    不得用字典类名做过滤——实锤过滤掉 32 个未解锁英雄）
// ============================================================
static int CountUnlockCandidates(const ArchiveOff& o, bool doWrite) {
    auto& api = GetApi();
    void* dic = api.StaticRefField(g_archiveClass, ZhmrGame::Field::ARCHIVE_HERO_DIC);
    if (!OkPtr(dic)) return -1;
    void* entries = nullptr;
    int32_t count = 0;
    if (!SafeReadPtr(reinterpret_cast<uint8_t*>(dic) + 0x18, &entries)) return -1;
    if (!SafeReadI32(reinterpret_cast<uint8_t*>(dic) + 0x20, &count)) return -1;
    if (!OkPtr(entries) || count <= 0 || count > 512) return -1;
    int valid = 0, written = 0;
    for (int32_t i = 0; i < count; i++) {
        const uint8_t* entry =
            reinterpret_cast<uint8_t*>(entries) + 0x20 + static_cast<size_t>(i) * 0x18;
        void* ha = nullptr;
        if (!SafeReadPtr(entry + 0x10, &ha) || !OkPtr(ha)) continue;
        uint8_t isU = 2;
        // 条目来自 heroArchiveDic 本体，天生是 HeroArchive；只校验解锁布尔
        // （name/exp 哨兵值会把未解锁档案拒掉——valid=11/43 实锤）
        if (o.ha_unlock && !SafeReadMem(reinterpret_cast<uint8_t*>(ha) + o.ha_unlock, &isU, 1))
            continue;
        if (isU > 1) continue;
        valid++;
        if (doWrite && isU == 0) {
            WriteU8(ha, o.ha_unlock, 1);
            written++;
        }
    }
    if (doWrite) LOGI(ZHMR_LOG " 解锁重放: entries=%d valid=%d written=%d", (int)count, valid, written);
    return valid;
}

static void ApplyUnlockHero() {
    int scheme = g_archScheme.load();
    if (scheme >= 0) {
        CountUnlockCandidates(g_arch[scheme ? 1 : 0], true);
        return;
    }
    int v0 = CountUnlockCandidates(g_arch[0], false);
    int v1 = (g_arch[1].ha_unlock) ? CountUnlockCandidates(g_arch[1], false) : -1;
    if (v0 <= 0 && v1 <= 0) return;
    int s = (v1 > v0) ? 1 : 0;
    g_archScheme.store(s);
    LOGI(ZHMR_LOG " 存档 bias 方案实证(dic): %s valid=%d/%d", s ? "raw+8" : "raw",
         s ? v1 : v0, s ? v0 : v1);
    CountUnlockCandidates(g_arch[s], true);
}

// ============================================================
// ⑧ init（一次性解析；SafeProbe 仅此一处）
// ============================================================
static bool ResolveAll() {
    auto& api = GetApi();
    if (!api.Load(ZhmrGame::TARGET_LIB)) return false;

    // 派生类判断 + 对象创建 API（本地 dlsym，不改共享 Il2CppApi）
    void* h = dlopen(sec_lib_il2cpp(), RTLD_LAZY | RTLD_NOLOAD);
    if (h) {
        g_isAssignable = reinterpret_cast<class_is_assignable_t>(
            dlsym(h, "il2cpp_class_is_assignable_from"));
        g_objectNew = reinterpret_cast<object_new_t>(dlsym(h, "il2cpp_object_new"));
        // il2cpp 契约：外部线程调 il2cpp API/解释器前必须 attach（未 attach 的
        // 线程 field_static_get_value / 解释器 invoke 随机 SIGSEGV——tombstone 实锤）
        g_threadCurrent = reinterpret_cast<thread_current_t>(dlsym(h, "il2cpp_thread_current"));
        g_threadAttach  = reinterpret_cast<thread_attach_t>(dlsym(h, "il2cpp_thread_attach"));
        g_classGetFields = reinterpret_cast<class_get_fields_t>(dlsym(h, "il2cpp_class_get_fields"));
        g_fieldGetName   = reinterpret_cast<field_get_name_t>(dlsym(h, "il2cpp_field_get_name"));
        g_fieldGetValue  = reinterpret_cast<field_get_value_object_t>(dlsym(h, "il2cpp_field_get_value_object"));
    }

    g_heroClass     = api.FindClassByShortName(ZhmrGame::Class::HERO);
    g_levelProcess  = api.FindClassByShortName(ZhmrGame::Class::LEVEL_PROCESS);
    g_playerArchive = api.FindClassByShortName(ZhmrGame::Class::PLAYER_ARCHIVE);
    g_archiveClass  = api.FindClassByShortName(ZhmrGame::Class::ARCHIVE);
    g_haClass       = api.FindClassByShortName(ZhmrGame::Class::HERO_ARCHIVE);
    g_bodyClass     = api.FindClassByShortName(ZhmrGame::Class::BODY);
    g_charClass     = api.FindClassByShortName(ZhmrGame::Class::CHARACTER);
    g_evClass       = api.FindClassByShortName(ZhmrGame::Class::ENCRYPT_VALUE);
    g_dataManager   = api.FindClassByShortName("DataManager");
    g_skinEnumClass = api.FindClassByShortName("HeroSkinName");
    g_netBodyClass  = api.FindClassByShortName("NetworkBodyOwl");  // 3.7.0 战斗状态真身
    // 2026-11-03 新增功能所需（3.7.0.3 真程序集实测类名）
    g_skillClass     = api.FindClassByShortName("Skill");
    g_countdownClass = api.FindClassByShortName("Countdown");
    g_gameProcClass  = api.FindClassByShortName("GameProcess");
    g_hrdClass       = api.FindClassByShortName("HeroRunningData");
    if (!g_heroClass || !g_levelProcess || !g_playerArchive || !g_archiveClass) {
        LOGI(ZHMR_LOG " 热更类未就绪（HybridCLR 未加载?）");
        return false;
    }
    if (!g_classesSettled.exchange(true)) {
        // 本轮类首次查齐：只缓存不碰 FieldOffset，下一轮（2s 后）再读偏移
        LOGI(ZHMR_LOG " classes 齐了（缓存），隔 2s 再读 offsets（3.6.0 abort 防御）");
        return false;
    }
    if (api.FindClassByShortName(ZhmrGame::Class::HERO) != g_heroClass) {
        // settle 轮指针漂移 = 热更仍在重新注册，复位重等
        g_classesSettled.store(false);
        LOGI(ZHMR_LOG " 类指针漂移（热更重注册中），继续等待");
        return false;
    }
    LOGI(ZHMR_LOG " classes: hero=%p lp=%p pa=%p arc=%p ha=%p body=%p char=%p ev=%p assignable=%d",
         g_heroClass, g_levelProcess, g_playerArchive, g_archiveClass, g_haClass,
         g_bodyClass, g_charClass, g_evClass, g_isAssignable ? 1 : 0);

    using namespace ZhmrGame::Field;
    for (int s = 0; s < 2; s++) {
        size_t bias = s ? 8 : 0;
        g_combat[s].hero_body     = api.FieldOffset(g_heroClass, HERO_BODY, bias);
        g_combat[s].body_char     = g_bodyClass ? api.FieldOffset(g_bodyClass, BODY_CHARACTER, bias) : 0;
        g_combat[s].char_block    = g_charClass ? api.FieldOffset(g_charClass, CHAR_BLOCK, bias) : 0;
        g_combat[s].char_hp       = g_charClass ? api.FieldOffset(g_charClass, CHAR_HP, bias) : 0;
        g_combat[s].char_shield   = g_charClass ? api.FieldOffset(g_charClass, CHAR_SHIELD, bias) : 0;
        g_combat[s].lp_allmonster = api.FieldOffset(g_levelProcess, LP_ALL_MONSTER, bias);
        if (g_haClass) {
            g_arch[s].ha_name      = api.FieldOffset(g_haClass, HA_NAME, bias);
            g_arch[s].ha_unlock    = api.FieldOffset(g_haClass, HA_UNLOCK, bias);
            g_arch[s].ha_exp       = api.FieldOffset(g_haClass, HA_EXP, bias);
            g_arch[s].ha_skillDict = api.FieldOffset(g_haClass, HA_SKILL_DICT, bias);
            g_arch[s].ha_styleDict = api.FieldOffset(g_haClass, HA_STYLE_DICT, bias);
        }
        if (g_evClass) {
            g_ev[s].ev_show = api.FieldOffset(g_evClass, EV_SHOW, bias);
            g_ev[s].ev_m    = api.FieldOffset(g_evClass, EV_M, bias);
            g_ev[s].ev_key  = api.FieldOffset(g_evClass, EV_KEY, bias);
        }
        // 3.7.0：Character._networkBody → NetworkBodyOwl.isBlockDamage/currentHealth/currentShield
        if (g_charClass) g_net[s].char_netbody = api.FieldOffset(g_charClass, "_networkBody", bias);
        if (g_charClass && s == 0) g_char_camp = api.FieldOffset(g_charClass, "_camp", 0);
        if (g_netBodyClass) {
            g_net[s].nb_block  = api.FieldOffset(g_netBodyClass, "isBlockDamage", bias);
            g_net[s].nb_hp     = api.FieldOffset(g_netBodyClass, "currentHealth", bias);
            g_net[s].nb_shield = api.FieldOffset(g_netBodyClass, "currentShield", bias);
        }
        // 无限技能
        // 运行时实测：Body.<skillList>k__BackingField@296（属性 backing field，非 skillList）
        if (g_bodyClass)
            g_skOff[s].body_skills = api.FieldOffset(g_bodyClass, "<skillList>k__BackingField", bias);
        if (g_skillClass) {
            g_skOff[s].sk_countdown = api.FieldOffset(g_skillClass, "<countdown>k__BackingField", bias);
            g_skOff[s].sk_cur       = api.FieldOffset(g_skillClass, "<currentUseableCount>k__BackingField", bias);
            g_skOff[s].sk_max       = api.FieldOffset(g_skillClass, "<maxUseableCount>k__BackingField", bias);
        }
        if (g_countdownClass) {
            // 运行时实测：Ive.Countdown 私有字段是 _m_LastFlushTime@16（带下划线前缀）
            g_skOff[s].cd_last     = api.FieldOffset(g_countdownClass, "_m_LastFlushTime", bias);
            g_skOff[s].cd_interval = api.FieldOffset(g_countdownClass, "m_Interval", bias);
        }
        // 局内无限金币
        if (g_hrdClass) g_coinOff[s].hrd_backpack = api.FieldOffset(g_hrdClass, "heroBackpack", bias);
    }
    LOGI(ZHMR_LOG " offsets raw: hero_body=%zu body_char=%zu block=%zu hp=%zu monsters=%zu "
         "unlock=%zu ev(show,m,key)=%zu,%zu,%zu",
         g_combat[0].hero_body, g_combat[0].body_char, g_combat[0].char_block,
         g_combat[0].char_hp, g_combat[0].lp_allmonster, g_arch[0].ha_unlock,
         g_ev[0].ev_show, g_ev[0].ev_m, g_ev[0].ev_key);
    LOGI(ZHMR_LOG " offsets net: char_netbody=%zu nb(block,hp,shield)=%zu,%zu,%zu netCls=%p",
         g_net[0].char_netbody, g_net[0].nb_block, g_net[0].nb_hp, g_net[0].nb_shield,
         g_netBodyClass);
    return true;
}

// ============================================================
// ⑨ 对外接口（Main.cpp 契约）
// ============================================================
bool Zhmr_TryInit() {
    if (g_ready.load()) return true;
    if (!isLibraryLoaded(ZhmrGame::TARGET_LIB)) return false;

    // ① 引擎就绪门（3.9.0 私有工程版：0 Dobby hook，改用等价轮询）。
    //    历史坑（3.6.0 relaunch 三连 SIGABRT）：本 worker 线程在 libil2cpp 加载前创建，
    //    Boehm GC 线程表里没有它；若在 il2cpp_init 完成前触碰 il2cpp API，UnityMain
    //    一旦触发 GC 扫到这个「未知线程」就 abort（断言串 Collecting from unknown thread）。
    //    旧实现靠 Dobby 挂 il2cpp_init 拿「返回回调」作门；本工程不带 Dobby，
    //    改为「domain_get 非空 + 两轮 settle 间隔」等价判据（domain 只在 init 内建立）。
    if (!g_il2cppInitDone.load()) {
        static std::atomic<int> s_waitN{0};
        int n = s_waitN.fetch_add(1) + 1;
        void* dom = nullptr;
        auto& api0 = GetApi();
        if (api0.domain_get) {
            // domain_get 本身是纯读导出，init 前返回 null 不触 GC
            dom = api0.domain_get();
        }
        if (dom && n >= 3) {
            LOGI(ZHMR_LOG " 引擎就绪门：domain=%p（等待 %d 轮，等价于 il2cpp_init 返回）", dom, n);
            g_il2cppInitDone.store(true);
        } else if (n >= 40) {
            LOGE(ZHMR_LOG " 引擎就绪门超时（80s），强制放行以免功能死锁");
            g_il2cppInitDone.store(true);
        }
        if (!g_il2cppInitDone.load()) return false;
    }

    Il2Cpp::SetScanThread(pthread_self());
    bool ok = SafeProbe([&]() -> bool { return ResolveAll(); });
    if (!ok) return false;
    // 本线程 attach 到 il2cpp domain（一次性；外部线程未 attach 直接调 il2cpp
    // API/解释器会随机 SIGSEGV——tombstone 实锤）。Api 已缓存 domain_get。
    if (!g_threadAttached.load() && g_threadAttach) {
        void* t = g_threadCurrent ? g_threadCurrent() : nullptr;
        if (!t) t = g_threadAttach(GetApi().domain_get());
        g_threadAttached.store(t != nullptr);
        LOGI(ZHMR_LOG " il2cpp 线程 attach: thread=%p ok=%d", t, g_threadAttached.load() ? 1 : 0);
    }
    g_ready.store(true);
    LOGI(ZHMR_LOG " 初始化成功（0 hook 0 invoke，单例/dic 直写 + 安全读）");
    return true;
}

bool Zhmr_IsReady() { return g_ready.load(); }

void Zhmr_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case ZHMR_FEAT_GOD:
            if (g_god.load() && !enabled) g_heroReset.store(true);
            g_god.store(enabled);
            break;
        case ZHMR_FEAT_ONEHIT:   g_onehit.store(enabled); break;
        case ZHMR_FEAT_CURRENCY: g_currency.store(enabled); if (enabled) g_currencyPending.store(true); break;
        case ZHMR_FEAT_ITEMS:    g_items.store(enabled); if (enabled) g_itemsPending.store(true); break;
        case ZHMR_FEAT_UNLOCK:   g_unlock.store(enabled); if (enabled) g_skillsPending.store(true); break;
        case ZHMR_FEAT_SKIN:     g_skin.store(enabled); if (enabled) g_skinPending.store(true); break;
        case ZHMR_FEAT_SKILL:    g_skill.store(enabled); break;
        case ZHMR_FEAT_COIN:     g_coin.store(enabled); break;
        default: break;
    }
}

void Zhmr_OnValueChanged(int /*featNum*/, int /*value*/) {}

void Zhmr_Tick(const bool* features) {
    if (!features) return;
    g_god.store(features[ZHMR_FEAT_GOD]);
    g_onehit.store(features[ZHMR_FEAT_ONEHIT]);
    g_currency.store(features[ZHMR_FEAT_CURRENCY]);
    g_items.store(features[ZHMR_FEAT_ITEMS]);
    g_unlock.store(features[ZHMR_FEAT_UNLOCK]);
    g_skin.store(features[ZHMR_FEAT_SKIN]);
    g_skill.store(features[ZHMR_FEAT_SKILL]);
    g_coin.store(features[ZHMR_FEAT_COIN]);
    if (!g_ready.load()) return;

    static int tick = 0;
    tick++;

    // EncryptValue 不变式自校验（读 _exSoulStoneCount 现值即可验证 ev 偏移组）
    if (g_evScheme.load() < 0) {
        auto& api = GetApi();
        void* ev = api.StaticRefField(g_playerArchive, "_exSoulStoneCount");
        if (OkPtr(ev)) {
            for (int s = 0; s < 2; s++) {
                int32_t show = 0, m = 0, key = 0;
                if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + g_ev[s].ev_show, &show, 4))
                    continue;
                if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + g_ev[s].ev_m, &m, 4)) continue;
                if (!SafeReadMem(reinterpret_cast<uint8_t*>(ev) + g_ev[s].ev_key, &key, 4))
                    continue;
                if (show == (m ^ key)) {
                    g_evScheme.store(s);
                    LOGI(ZHMR_LOG " EV bias 方案实证: %s show=%d key=%d", s ? "raw+8" : "raw",
                         show, key);
                    break;
                }
            }
        }
    }

    DecideCombatSchemeIfNeeded();
    // 诊断（约 10s 一条）：无敌/秒杀 ON 时暴露单例与 bias 方案，便于线上定位「开关开了没效果」
    if ((g_god.load() || g_onehit.load()) && tick % 50 == 0) {
        auto& api2 = GetApi();
        void* hero = api2.StaticRefField(g_heroClass, "singleton");
        void* lp = api2.StaticRefField(g_levelProcess, "singleton");
        LOGI(ZHMR_LOG " [诊断] scheme=%d hero=%p lp=%p god=%d onehit=%d",
             g_combatScheme.load(), hero, lp, g_god.load() ? 1 : 0, g_onehit.load() ? 1 : 0);
    }
    if (g_god.load() && tick % 5 == 0) ApplyGod(true);
    if (g_heroReset.load()) {
        g_heroReset.store(false);
        ApplyGod(false);
    }
    if (g_onehit.load() && tick % 5 == 0) ApplyOneHit();

    if (g_currency.load() && (g_currencyPending.load() || tick % 150 == 0)) {
        g_currencyPending.store(false);
        ApplyCurrency();
    }
    if (g_items.load() && (g_itemsPending.load() || tick % 25 == 0)) {
        g_itemsPending.store(false);
        ApplyItems();
    }
    if (g_unlock.load() && tick % 25 == 0) {
        ApplyUnlockHero();
        // 持续重放：游戏打开选人/存档时可能从 CryptoPrefs 重载英雄字典，冲掉插入
        ApplyHeroSkills();
    }
    if (g_skin.load() && (g_skinPending.load() || tick % 25 == 0)) {
        g_skinPending.store(false);
        ApplySkin();
    }
    // 无限技能：CD 会被 Flush 重置，需高频重放（每 200ms 的 Tick 内 5 拍≈1s 太慢 ⇒ 每拍都写）
    if (g_skill.load()) ApplySkills();
    // 局内金币：捡钱/花钱都会改字典值，5s 重放与道具同频
    if (g_coin.load() && tick % 25 == 0) ApplyCoin();
}

void Zhmr_ForceClear() {
    g_god.store(false);
    g_onehit.store(false);
    g_currency.store(false);
    g_items.store(false);
    g_unlock.store(false);
    g_skin.store(false);
    g_skill.store(false);
    g_coin.store(false);
    g_currencyPending.store(false);
    g_itemsPending.store(false);
    g_skinPending.store(false);
    g_heroReset.store(true);
    LOGI(ZHMR_LOG " ForceClear：全部开关复位");
}

// ============================================================
// ⑩ 新菜单私有桥：JNI_OnLoad + RegisterNatives + native worker
//    Java 侧 com.starry.magic.zhmr.ZhmrHooks 只调用 nativeSync / nativeClear，
//    本文件负责把 8 项开关翻译成 Zhmr_Tick 的 bool 数组。
// ============================================================
#include <stdarg.h>

namespace {

// 位号 → 数组下标（1..8），Tick 内 features[1..8] 有效
std::atomic<int> g_featBits{0};   // bit(i) = 功能 i 是否开启（i 取位号 1..8）
std::atomic<bool> g_workerStop{false};
std::atomic<bool> g_workerStarted{false};

void* WorkerFn(void*) {
    LOGI(ZHMR_LOG " native worker 启动（每 200ms tick）");
    static bool feat[ZHMR_FEAT_COUNT];
    while (!g_workerStop.load()) {
        int bits = g_featBits.load();
        for (int i = 1; i < ZHMR_FEAT_COUNT; i++) feat[i] = ((bits >> i) & 1) != 0;
        // 旧菜单由 Main.cpp 的引擎线程负责 TryInit；新菜单由本 worker 自己推进：
        // 未就绪时每拍尝试一次，就绪后进入常规 tick。
        if (!Zhmr_IsReady()) {
            Zhmr_TryInit();
        } else {
            Zhmr_Tick(feat);
        }
        usleep(200 * 1000);
    }
    LOGI(ZHMR_LOG " native worker 退出");
    return nullptr;
}

// JNI 侧：nativeSync(int bits) —— 一次下发全部 8 项状态
void JniSync(JNIEnv*, jclass, jint bits) {
    g_featBits.store(bits);
}

// JNI 侧：nativeClear() —— 退出菜单/授权失效，全部复位
void JniClear(JNIEnv*, jclass) {
    g_featBits.store(0);
    Zhmr_ForceClear();
}

void JniReady(JNIEnv*, jclass, jboolean) { }

}  // namespace

void Zhmr_Start() {
    if (g_workerStarted.exchange(true)) return;
    g_workerStop.store(false);
    pthread_t th;
    if (pthread_create(&th, nullptr, WorkerFn, nullptr) != 0) {
        LOGE(ZHMR_LOG " worker 线程创建失败");
        g_workerStarted.store(false);
        return;
    }
    pthread_detach(th);
}

void Zhmr_Stop() {
    g_workerStop.store(true);
}

namespace {

const JNINativeMethod kMethods[] = {
    { const_cast<char*>("nativeSync"),  const_cast<char*>("(I)V"),  reinterpret_cast<void*>(JniSync) },
    { const_cast<char*>("nativeClear"), const_cast<char*>("()V"),  reinterpret_cast<void*>(JniClear) },
};

const char* const kHooksClasses[] = {
    "com/starry/magic/zhmr/ZhmrHooks",
};

bool RegisterOne(JNIEnv* env, const char* cls, const JNINativeMethod* m, int n) {
    jclass k = env->FindClass(cls);
    if (!k) { LOGE(ZHMR_LOG " FindClass 失败: %s", cls); return false; }
    int rc = env->RegisterNatives(k, m, n);
    env->DeleteLocalRef(k);
    if (rc != 0) { LOGE(ZHMR_LOG " RegisterNatives 失败: %s rc=%d", cls, rc); return false; }
    LOGI(ZHMR_LOG " RegisterNatives ok: %s (%d)", cls, n);
    return true;
}

}  // namespace

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK || !env) {
        return JNI_ERR;
    }
    LOGI(ZHMR_LOG " JNI_OnLoad 进入（zhmr 3.9.0）");
    for (const char* cls : kHooksClasses) {
        RegisterOne(env, cls, kMethods, static_cast<int>(sizeof(kMethods) / sizeof(kMethods[0])));
    }
    Zhmr_Start();
    return JNI_VERSION_1_6;
}
