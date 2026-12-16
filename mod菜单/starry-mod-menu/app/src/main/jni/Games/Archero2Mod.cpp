/* ================================================================
 *  弓箭传说2 (com.xq.archeroii.ua) 1.2.0 — HybridCLR HotFix.BattleLogic
 *
 *  现役触发：
 *    - 拿全部技能：HeroComponentRandomSkill.AddSkill(Int32) → 展示期候选来自
 *      RandomSkillResult.get_ShowSkills / ShowSkills；命中后直调
 *      BattleWorldContext.AddSkillToCharacter 授予其它候选（绕过内部状态机门）。
 *    - 玩家隐身：EntityCharacter.SetTarget / TrySetTarget 过滤索敌（Dobby 钩）。
 *    - 全屏攻击：CharacterComponentOnHit.OnHitByBullet(2 参) 命中后，对近期索敌怪
 *      逐个以同一命中上下文重放原方法（走完整伤害管线）。
 *
 *  HybridCLR 热更方法按各自 MethodInfo.methodPointer 装钩；重放时保留原调用除
 *  x0（this）以外的全部寄存器。共享 MainModern.cpp / GameConfig.h 不改。
 * ================================================================ */

#include "Archero2Mod.h"
#include "Includes/SecStrings.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <android/log.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/StarPtr.h"   // 设备无关指针判据（清 TBI/MTE 顶字节）
#include "GameConfig.h"
#include "Unity/Il2CppApi.h"

using Il2Cpp::GetApi;

enum : size_t {
    kOffArrayLen  = 0x18,
    kOffArrayData = 0x20,
};

struct ClassNameCache {
    void* klass = nullptr;
    char name[40] = {};
    bool valid = false;
};

static ClassNameCache g_heroCache;
static ClassNameCache g_monsterCache;

static constexpr int kAoeMaxExtra = 40;
static constexpr int kRecentEnemyCap = 48;

static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_classesReady{false};
static std::atomic<bool> g_hooked{false};
static std::atomic<bool> g_steal{false};
static std::atomic<bool> g_invis{false};
static std::atomic<bool> g_aoe{false};
static std::atomic<bool> g_stealReenter{false};
static std::atomic<bool> g_aoeReenter{false};

static std::atomic<void*> g_worldCtx{nullptr};
static void* g_wctxHero = nullptr;
static std::atomic<void*> g_lastHero{nullptr};

static void* g_recentEnemies[kRecentEnemyCap]{};
static std::atomic<int> g_recentEnemyN{0};

typedef void (*AddSkillLive_t)(void* a, void* b, void* c, void* d, void* e, void* f, void* g,
                               void* h);
typedef void (*SetTarget_t)(void* self, void* target);

static AddSkillLive_t g_origAddSkillLive = nullptr;
static SetTarget_t g_origSetTarget = nullptr;
static SetTarget_t g_origTrySetTarget = nullptr;
static void* g_miSet = nullptr;
static void* g_miTry = nullptr;
static void* g_hookAt[48] = {};
static std::atomic<uint64_t> g_hookInstallMs{0};
static std::atomic<uint64_t> g_processStartMs{0};
static std::atomic<uint64_t> g_featOnMs{0};

static constexpr uint64_t kGjc2DeferAfterFeatMs = 1000ull;     // 开功能后 1s 装 Dobby（原 8s 保险针对的崩溃真因已修：帧管线错钩/缺上下文）
static constexpr uint64_t kGjc2DeferAfterProcessMs = 12000ull; // 冷启至少 12s（继续恢复窗口）

static uint64_t NowMs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ull +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ull;
}

/** 挂钩即生效（原 2s 宽限针对的崩溃真因已修；效果延迟被用户体感为「生效慢」）。 */
static bool EffectsArmed() {
    return g_hookInstallMs.load(std::memory_order_relaxed) != 0;
}

/** log 实锤 12:40:33 开全屏后 186ms 即 Dobby → 继续局卡死；推迟到宽限期外。 */
static bool CanInstallHooks() {
    uint64_t ps = g_processStartMs.load(std::memory_order_relaxed);
    uint64_t fo = g_featOnMs.load(std::memory_order_relaxed);
    if (!ps || !fo) return false;
    uint64_t now = NowMs();
    uint64_t gate = ps + kGjc2DeferAfterProcessMs;
    if (fo + kGjc2DeferAfterFeatMs > gate) gate = fo + kGjc2DeferAfterFeatMs;
    return now >= gate;
}

static void SyncFeatOnGate(bool invis, bool aoe, bool steal) {
    static bool s_prev = false;
    const bool on = invis || aoe || steal;
    if (on && !s_prev) g_featOnMs.store(NowMs(), std::memory_order_relaxed);
    s_prev = on;
}

static void* MethodPointer(void* mi) {
    return mi ? *reinterpret_cast<void**>(mi) : nullptr;
}

static void* FindClassNs(const char* ns, const char* name) {
    auto& api = GetApi();
    size_t n = 0;
    void** asms = api.Assemblies(&n);
    if (!asms || n == 0) return nullptr;
    for (size_t i = 0; i < n; i++) {
        void* img = api.ImageOf(asms[i]);
        if (!img) continue;
        void* k = api.ClassFromName(img, ns, name);
        if (k) return k;
    }
    return nullptr;
}

static void* FindBattle(const char* name) {
    void* k = FindClassNs("HotFix.BattleLogic", name);
    if (k) return k;
    return FindClassNs("", name);
}

/** 全域精确名匹配：处理器类不在已知命名空间（8/31 四个 Processor 全 missing 的教训）。 */
static void* FindClassAnywhere(const char* name) {
    auto& api = GetApi();
    static size_t (*image_get_class_count)(void*) = nullptr;
    static void* (*image_get_class)(void*, size_t) = nullptr;
    if (!image_get_class) {
        void* h = dlopen(sec_lib_il2cpp(), RTLD_NOW);
        if (!h) return nullptr;
        image_get_class_count = reinterpret_cast<decltype(image_get_class_count)>(
            dlsym(h, "il2cpp_image_get_class_count"));
        image_get_class =
            reinterpret_cast<decltype(image_get_class)>(dlsym(h, "il2cpp_image_get_class"));
    }
    if (!image_get_class || !image_get_class_count || !api.class_name) return nullptr;
    size_t n = 0;
    void** asms = api.Assemblies(&n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; i++) {
        void* img = api.ImageOf(asms[i]);
        if (!img) continue;
        size_t cnt = image_get_class_count(img);
        for (size_t k = 0; k < cnt; k++) {
            void* kls = image_get_class(img, k);
            if (!kls) continue;
            const char* cn = api.class_name(kls);
            if (cn && strcmp(cn, name) == 0) return kls;
        }
    }
    return nullptr;
}

static bool NameHas(const char* got, const char* needle) {
    if (!got || !needle) return false;
    for (size_t i = 0; got[i]; i++) {
        size_t j = 0;
        while (needle[j] && got[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

/** 热路径对象门闩：对齐 + 堆校验，挡掉伤害对象里的打包 int 对 */
static bool SoftObjPtr(void* p) {
    if (!p) return false;
    if ((reinterpret_cast<uintptr_t>(p) & 7u) != 0) return false;
    // 用户空间常见指针高位；排除 tombstone 那种 aa1f03e2… 脏值
    // ★设备无关修正：真机（arm64 + Android 12+）堆指针带 TBI 标签（形如 0xb4000076…），
    //   必须先清顶字节再判区间；原先对原始指针直接比 0x800000000000 会把合法对象判否
    //   （而且这行在 IsValidHeapPtr 之前短路）⇒ 真机上整条功能链静默失效。
    if (!starptr::InUserVa(p)) return false;
    return Il2Cpp::IsValidHeapPtr(p);
}

static bool KRead(const void* addr, void* out, size_t len);

static void* ObjClass(void* obj) {
    if (!SoftObjPtr(obj)) return nullptr;
    // 加固：klass 槽先经 process_vm 试读——已释放/未映射内存在此失败返回，
    // 不再进入 object_class（Boehm GC 复用/还页的最后一类野读，8/31 风险评审）
    void* k = nullptr;
    if (!KRead(obj, &k, sizeof(k))) return nullptr;
    auto& api = GetApi();
    return api.object_class ? api.object_class(obj) : nullptr;
}

/** process_vm 自进程安全读：坏地址=系统调用失败返回 false，不 SIGSEGV（whhx 三铁律同款）。 */
static bool KRead(const void* addr, void* out, size_t len) {
    if (!addr || !out) return false;
    iovec local{out, len};
    iovec remote{const_cast<void*>(addr), len};
    return syscall(__NR_process_vm_readv, getpid(), &local, 1, &remote, 1, 0) == (ssize_t)len;
}

/** 设备无关的对象指针挡板：SoftObjPtr 已做对齐 + 清顶字节 + InUserVa + maps 可读缓存，
 *  足以挡住打包 int 脏值；不能再写死 >>32 高位窗口——雷电 Android 14（arm64 on x86_64）
 *  堆地址形如 0x7c6c…（>>32=0x7c6c）会被旧 [0x60,0x80) 窗口整批误杀
 *  ⇒ 全屏/偷技能在 LooksLikeEntity(wctx/victim) 静默跳过。 */
static bool LooksLikeEntity(void* p) {
    return SoftObjPtr(p);
}

static const char* CacheClassName(ClassNameCache& cache, void* obj) {
    if (!SoftObjPtr(obj)) return nullptr;
    void* k = ObjClass(obj);
    if (!k || !SoftObjPtr(k)) return nullptr;
    auto& api = GetApi();
    if (!api.class_name) return nullptr;
    if (cache.klass != k) {
        const char* n = api.class_name(k);
        cache.klass = k;
        cache.valid = false;
        // 勿对 name 用 SoftObjPtr（只读串不在堆）；粗检首字节像 C# 标识符
        if (n) {
            unsigned char c0 = static_cast<unsigned char>(n[0]);
            if (c0 >= 'A' && (c0 <= 'Z' || (c0 >= 'a' && c0 <= 'z') || c0 == '_')) {
                size_t i = 0;
                for (; i + 1 < sizeof(cache.name) && n[i]; i++) {
                    unsigned char c = static_cast<unsigned char>(n[i]);
                    if (c < 32 || c > 126) break;
                    cache.name[i] = static_cast<char>(c);
                }
                cache.name[i] = 0;
                cache.valid = i > 0;
            }
        }
    }
    return cache.valid ? cache.name : nullptr;
}

static bool IsHeroObj(void* obj) {
    if (!SoftObjPtr(obj)) return false;
    const char* n = CacheClassName(g_heroCache, obj);
    return n && NameHas(n, "Hero");
}

static bool IsMonsterObj(void* obj) {
    if (!SoftObjPtr(obj)) return false;
    const char* n = CacheClassName(g_monsterCache, obj);
    return n && NameHas(n, "Monster");
}

static bool IsValidSkillId(int32_t id) {
    return id >= 10000 && id <= 99999;
}

static void RememberEnemy(void* ent) {
    // 只做指针收集（不解引用/不查类）——索敌者/受击者都是游戏刚用过的活对象；
    // 真伪过滤在扩散使用点做（LooksLikeEntity + IsMonsterObj）。
    if (!ent || !Il2Cpp::IsValidHeapPtr(ent)) return;
    int n = g_recentEnemyN.load();
    for (int i = 0; i < n && i < kRecentEnemyCap; i++) {
        if (g_recentEnemies[i] == ent) return;
    }
    if (n >= kRecentEnemyCap) {
        static std::atomic<int> sSlot{0};
        int slot = sSlot.fetch_add(1) % kRecentEnemyCap;
        g_recentEnemies[slot] = ent;
        return;
    }
    g_recentEnemies[n] = ent;
    g_recentEnemyN.store(n + 1);
}

static void* ResolveWorldCtx(void* hero) {
    void* cached = g_worldCtx.load();
    if (cached && Il2Cpp::IsValidHeapPtr(cached) && g_wctxHero == hero) return cached;
    if (!hero || !Il2Cpp::IsValidHeapPtr(hero)) return nullptr;
    auto& api = GetApi();
    void* klass = ObjClass(hero);
    if (!klass) return nullptr;
    static const char* kNames[] = {"<WorldContext>k__BackingField", "_worldContext", "WorldContext",
                                   "_world", "World", "_context", "Context", "_battleWorld",
                                   "BattleWorld", nullptr};
    for (int i = 0; kNames[i]; i++) {
        size_t off = api.FieldOffset(klass, kNames[i], 0);
        if (!off) continue;
        void* w = Il2Cpp::ReadPtr(hero, off);
        if (w && Il2Cpp::IsValidHeapPtr(w)) {
            g_worldCtx.store(w);
            g_wctxHero = hero;
            return w;
        }
    }
    for (size_t off = 0x10; off <= 0x200; off += 8) {
        void* p = Il2Cpp::ReadPtr(hero, off);
        if (!p || !Il2Cpp::IsValidHeapPtr(p)) continue;
        const char* cn = api.ClassName(p);
        if (cn && (NameHas(cn, "BattleWorld") || NameHas(cn, "WorldContext"))) {
            g_worldCtx.store(p);
            g_wctxHero = hero;
            return p;
        }
    }
    return nullptr;
}

// 偷技能：AddSkill(Int32) 命中后给其它候选直授
static int32_t g_pendingCands[8];
static std::atomic<int> g_pendingCandN{0};
static void* g_miAddToCharBwc = nullptr; // BWC.AddSkillToCharacter 的 MethodInfo
static void* g_fnAddToCharBwc = nullptr; // 其 methodPointer
typedef void* (*AddToCharWide_t)(void*, void*, void*, void*, void*, void*, void*, void*);
static size_t g_offHrsBoxResult = 0; // HRS._boxSkillResult（FieldOffset 解析）
static size_t g_offBoxId1 = 0;       // BoxSkillResult.SkillId1
static size_t g_offBoxId2 = 0;       // BoxSkillResult.SkillId2
static size_t g_offHrsRandomResult = 0; // HRS._randomSkillResult（FieldOffset 解析）
static size_t g_offRsShowSkills = 0;    // RandomSkillResult.<ShowSkills>k__BackingField

/** 直读 RSR.ShowSkills 数组（继续局选择不走 get_ShowSkills → 这是唯一可靠候选源）。 */
static int ReadShowSkillsDirect(void* hrsComp, int32_t* out, int maxN) {
    if (!hrsComp || !g_offHrsRandomResult || !g_offRsShowSkills) return 0;
    void* rsr = Il2Cpp::ReadPtr(hrsComp, g_offHrsRandomResult);
    if (!LooksLikeEntity(rsr)) return 0;
    void* arr = Il2Cpp::ReadPtr(rsr, g_offRsShowSkills);
    if (!SoftObjPtr(arr)) return 0;
    int32_t len = Il2Cpp::ReadI32(arr, kOffArrayLen);
    if (len < 2 || len > 8) return 0;
    int n = 0;
    uintptr_t data = reinterpret_cast<uintptr_t>(arr) + kOffArrayData;
    for (int i = 0; i < len && n < maxN; i++) {
        int32_t v = *reinterpret_cast<int32_t*>(data + static_cast<size_t>(i) * 4u);
        if (IsValidSkillId(v)) out[n++] = v;
    }
    return n;
}

/** 从 HRS 组件反查当前英雄实体（AddSkill 的 a 永远是当前英雄的组件 → 首次三选一也有英雄）。 */
static void* ResolveHeroFromCompLive(void* comp) {
    if (!SoftObjPtr(comp)) return nullptr;
    for (size_t off = 0x10; off <= 0xB0; off += 8) {
        void* p = Il2Cpp::ReadPtr(comp, off);
        if (IsHeroObj(p)) return p;
    }
    return nullptr;
}

static void CaptureShownCandidates(void* arr) {
    if (!SoftObjPtr(arr)) return;
    int32_t len = Il2Cpp::ReadI32(arr, kOffArrayLen);
    if (len < 2 || len > 8) return;
    int n = 0;
    uintptr_t data = reinterpret_cast<uintptr_t>(arr) + kOffArrayData;
    for (int i = 0; i < len && n < 8; i++) {
        int32_t v = *reinterpret_cast<int32_t*>(data + static_cast<size_t>(i) * 4u);
        if (IsValidSkillId(v)) g_pendingCands[n++] = v;
    }
    if (n >= 2) g_pendingCandN.store(n);
}

typedef void* (*ShowSkillsLive_t)(void*, void*, void*, void*, void*, void*, void*, void*);
static ShowSkillsLive_t g_origShowSkillsLive = nullptr;

/** get_ShowSkills 返回 Int32[]（x0 透传），展示瞬间复制候选。 */
static void* Hooked_get_ShowSkillsLive(void* self, void* b, void* c, void* d, void* e, void* f,
                                       void* g, void* h) {
    void* arr = nullptr;
    if (g_origShowSkillsLive) arr = g_origShowSkillsLive(self, b, c, d, e, f, g, h);
    if (arr) CaptureShownCandidates(arr);
    return arr;
}

/** AddSkill(Int32) 命中：本职授予后，对展示期其它候选同上下文直授。 */
static void Hooked_AddSkillLive(void* a, void* b, void* c, void* d, void* e, void* f, void* g,
                                void* h) {
    int32_t picked = static_cast<int32_t>(reinterpret_cast<uintptr_t>(b));
    if (g_steal.load() && EffectsArmed() && !g_stealReenter.load() && IsValidSkillId(picked) &&
        g_origAddSkillLive) {
        int n = g_pendingCandN.load(std::memory_order_relaxed);
        int32_t local[8] = {0};
        bool contains = false;
        for (int i = 0; i < n && i < 8; i++) {
            local[i] = g_pendingCands[i];
            if (local[i] == picked) contains = true;
        }
        if (n < 2) {
            int n2 = ReadShowSkillsDirect(a, local, 8);
            if (n2 > n) {
                n = n2;
                for (int i = 0; i < n && i < 8; i++) {
                    if (local[i] == picked) contains = true;
                }
            }
        }
        g_origAddSkillLive(a, b, c, d, e, f, g, h);
        void* hero = ResolveHeroFromCompLive(a);
        if (!hero) {
            void* h2 = g_lastHero.load();
            if (h2 && IsHeroObj(h2)) hero = h2;
        }
        if (hero) hero = IsHeroObj(hero) ? hero : nullptr;
        void* wctx = hero ? ResolveWorldCtx(hero) : nullptr;
        if (wctx && LooksLikeEntity(wctx) && hero && g_fnAddToCharBwc && g_miAddToCharBwc) {
            g_stealReenter.store(true);
            if (contains) {
                for (int i = 0; i < n && i < 8; i++) {
                    if (local[i] == picked || !IsValidSkillId(local[i])) continue;
                    reinterpret_cast<AddToCharWide_t>(g_fnAddToCharBwc)(
                        wctx, hero,
                        reinterpret_cast<void*>(
                            static_cast<uintptr_t>(static_cast<uint32_t>(local[i]))),
                        (void*)1, g_miAddToCharBwc, 0, 0, 0);
                }
            } else if (g_offHrsBoxResult && g_offBoxId1 && g_offBoxId2) {
                void* box = Il2Cpp::ReadPtr(a, g_offHrsBoxResult);
                int32_t other = 0;
                if (LooksLikeEntity(box)) {
                    int32_t id1 = Il2Cpp::ReadI32(box, g_offBoxId1);
                    int32_t id2 = Il2Cpp::ReadI32(box, g_offBoxId2);
                    other = (id1 == picked) ? id2 : (id2 == picked) ? id1 : 0;
                } else {
                    int32_t idA = Il2Cpp::ReadI32(a, 0x5c);
                    int32_t idB = Il2Cpp::ReadI32(a, 0x60);
                    other = (idA == picked) ? idB : (idB == picked) ? idA : 0;
                }
                if (IsValidSkillId(other) && other != picked) {
                    reinterpret_cast<AddToCharWide_t>(g_fnAddToCharBwc)(
                        wctx, hero,
                        reinterpret_cast<void*>(
                            static_cast<uintptr_t>(static_cast<uint32_t>(other))),
                        (void*)1, g_miAddToCharBwc, 0, 0, 0);
                }
            }
            g_stealReenter.store(false);
        }
        g_pendingCandN.store(0);
        return;
    }
    if (g_origAddSkillLive) g_origAddSkillLive(a, b, c, d, e, f, g, h);
}

static void Hooked_SetTarget(void* self, void* target) {
    if (SoftObjPtr(target) && IsHeroObj(target)) {
        if (g_lastHero.exchange(target) != target) g_recentEnemyN.store(0);
        RememberEnemy(self);
        if (g_invis.load() && EffectsArmed()) {
            if (g_origSetTarget) g_origSetTarget(self, nullptr);
            return;
        }
    }
    if (g_origSetTarget) g_origSetTarget(self, target);
}

static void Hooked_TrySetTarget(void* self, void* target) {
    if (SoftObjPtr(target) && IsHeroObj(target)) {
        if (g_lastHero.exchange(target) != target) g_recentEnemyN.store(0);
        RememberEnemy(self);
        if (g_invis.load() && EffectsArmed()) {
            if (g_origTrySetTarget) g_origTrySetTarget(self, nullptr);
            return;
        }
    }
    if (g_origTrySetTarget) g_origTrySetTarget(self, target);
}

// ---- 全屏（第 9 轮）：英雄子弹命中怪 → 对近期索敌怪重放 OnHitByBullet（走完整伤害管线）----
static size_t g_offOnHitCom = 0; // EntityCharacter.OnHitCom 字段偏移（安装期解析）

static ClassNameCache g_onHitCompCache;
static bool IsOnHitComp(void* p) {
    if (!LooksLikeEntity(p)) return false;
    const char* n = CacheClassName(g_onHitCompCache, p);
    return n && NameHas(n, "OnHit");
}

typedef void (*OnHitByBullet_t)(void* selfComp, void* b, void* c, void* d, void* e, void* f,
                                void* g, void* h);
static OnHitByBullet_t g_origOnHitByBullet = nullptr;

static void Hooked_OnHitByBullet(void* selfComp, void* b, void* c, void* d, void* e, void* f,
                                 void* g, void* h) {
    if (g_origOnHitByBullet) g_origOnHitByBullet(selfComp, b, c, d, e, f, g, h);
    if (!g_aoe.load() || !EffectsArmed() || g_aoeReenter.load()) return;
    if (!IsOnHitComp(selfComp)) return;
    void* hero = g_lastHero.load();
    if (hero) {
        void* heroComp = Il2Cpp::ReadPtr(hero, g_offOnHitCom);
        if (heroComp == selfComp) return;
    }
    int recentN = g_recentEnemyN.load(std::memory_order_relaxed);
    if (recentN < 1 || !g_offOnHitCom) return;
    g_aoeReenter.store(true);
    for (int i = 0; i < recentN && i < kAoeMaxExtra; i++) {
        void* ent = g_recentEnemies[i];
        if (!ent || !LooksLikeEntity(ent) || !IsMonsterObj(ent)) continue;
        void* comp = Il2Cpp::ReadPtr(ent, g_offOnHitCom);
        if (!comp || comp == selfComp || !IsOnHitComp(comp)) continue;
        if (g_origOnHitByBullet) g_origOnHitByBullet(comp, b, c, d, e, f, g, h);
    }
    g_aoeReenter.store(false);
}

static bool MethodNameMatch(const char* mn, const char* names) {
    if (!mn || !names) return false;
    const char* p = names;
    while (*p) {
        const char* bar = strchr(p, '|');
        size_t len = bar ? static_cast<size_t>(bar - p) : strlen(p);
        if (strlen(mn) == len && strncmp(mn, p, len) == 0) return true;
        if (!bar) break;
        p = bar + 1;
    }
    return false;
}

static void* FindMethodNth(void* klass, const char* name, int argc, int nth) {
    auto& api = GetApi();
    if (nth == 0 && !strchr(name, '|')) {
        void* mi = api.GetMethod(klass, name, argc);
        if (mi) return mi;
    }
    static void* (*class_get_methods)(void*, void**) = nullptr;
    static uint32_t (*method_get_param_count)(void*) = nullptr;
    if (!class_get_methods) {
        void* h = dlopen(sec_lib_il2cpp(), RTLD_NOW);
        if (!h) return nullptr;
        class_get_methods =
            reinterpret_cast<decltype(class_get_methods)>(dlsym(h, "il2cpp_class_get_methods"));
        method_get_param_count = reinterpret_cast<decltype(method_get_param_count)>(
            dlsym(h, "il2cpp_method_get_param_count"));
    }
    if (!class_get_methods || !api.method_get_name) return nullptr;
    void* iter = nullptr;
    int seen = 0;
    while (void* m = class_get_methods(klass, &iter)) {
        const char* mn = api.method_get_name(m);
        if (!mn || !MethodNameMatch(mn, name)) continue;
        uint32_t pc = method_get_param_count ? method_get_param_count(m) : 99;
        if ((int)pc != argc) continue;
        if (seen++ == nth) return m;
    }
    return nullptr;
}

static constexpr bool kGjc2BattleHooksEnabled = true;
static constexpr bool kGjc2AoeEnabled = true;   // 全屏：OnHitByBullet 重放
static constexpr bool kGjc2StealEnabled = true; // 拿全部技能：AddSkill 命中后补授其它候选

typedef void* (*thread_attach_t)(void*);
static thread_attach_t g_threadAttach = nullptr;

static bool EnsureIl2CppAttached() {
    auto& api = GetApi();
    if (!api.ready && !api.Load()) return false;
    if (!g_threadAttach) {
        void* h = dlopen(sec_lib_il2cpp(), RTLD_NOLOAD);
        if (!h) h = dlopen(sec_lib_il2cpp(), RTLD_NOW);
        if (h) g_threadAttach = reinterpret_cast<thread_attach_t>(dlsym(h, "il2cpp_thread_attach"));
    }
    void* domain = api.Domain();
    if (!domain) return false;
    if (g_threadAttach) g_threadAttach(domain);
    return true;
}

static void UninstallBattleHooks() {
    for (size_t i = 0; i < sizeof(g_hookAt) / sizeof(g_hookAt[0]); i++) {
        void* at = g_hookAt[i];
        if (at) DobbyDestroy(at);
        g_hookAt[i] = nullptr;
    }
    g_origSetTarget = nullptr;
    g_origTrySetTarget = nullptr;
    g_origAddSkillLive = nullptr;
    g_origShowSkillsLive = nullptr;
    g_origOnHitByBullet = nullptr;
    g_miAddToCharBwc = nullptr;
    g_fnAddToCharBwc = nullptr;
    g_offHrsBoxResult = 0;
    g_offBoxId1 = 0;
    g_offBoxId2 = 0;
    g_offHrsRandomResult = 0;
    g_offRsShowSkills = 0;
    g_offOnHitCom = 0;
    g_hooked.store(false);
    g_ready.store(false);
    g_classesReady.store(false);
    g_hookInstallMs.store(0);
    g_miSet = nullptr;
    g_miTry = nullptr;
    g_worldCtx.store(nullptr);
    g_wctxHero = nullptr;
    g_lastHero.store(nullptr);
    g_recentEnemyN.store(0);
    g_pendingCandN.store(0);
}

static bool InstallHooks() {
    if (g_hooked.load()) return true;
    if (!kGjc2BattleHooksEnabled) {
        g_hooked.store(true);
        g_ready.store(true);
        g_hookInstallMs.store(NowMs());
        return true;
    }
    if (!isLibraryLoaded(GameUnity::TARGET_LIB)) return false;
    if (!EnsureIl2CppAttached()) {
        LOGE("[Gjc2] Il2Cpp attach failed");
        return false;
    }
    auto& api = GetApi();
    void* clsEc = FindBattle("EntityCharacter");
    if (!clsEc) {
        LOGE("[Gjc2] EntityCharacter missing");
        return false;
    }
    g_miSet = FindMethodNth(clsEc, "SetTarget", 1, 0);
    g_miTry = FindMethodNth(clsEc, "TrySetTarget", 1, 0);
    void* fnSet = MethodPointer(g_miSet);
    void* fnTry = MethodPointer(g_miTry);

    auto tryHook = [](void* target, void* stub, void** orig, void** at, const char* name,
                      bool required) -> bool {
        if (!target) return !required;
        if (*at == target && *orig) return true;
        if (DobbyHook(target, stub, orig) != 0) {
            if (*orig) return true;
            if (required) LOGE("[Gjc2] Dobby %s failed", name);
            else LOGW("[Gjc2] Dobby %s failed", name);
            return !required;
        }
        *at = target;
        return true;
    };

    if (fnSet) tryHook(fnSet, (void*)Hooked_SetTarget, (void**)&g_origSetTarget, &g_hookAt[2],
                       "SetTarget", false);
    if (fnTry) tryHook(fnTry, (void*)Hooked_TrySetTarget, (void**)&g_origTrySetTarget,
                       &g_hookAt[3], "TrySetTarget", false);

    if (kGjc2AoeEnabled) {
        g_offOnHitCom = api.FieldOffset(clsEc, "OnHitCom", 0);
        void* clsOnHit = FindClassAnywhere("CharacterComponentOnHit");
        void* miB = nullptr;
        if (clsOnHit) {
            miB = FindMethodNth(clsOnHit, "OnHitByBullet", 2, 0);
            if (!miB) miB = FindMethodNth(clsOnHit, "OnHitByBullet", 1, 0);
        }
        void* fnB = MethodPointer(miB);
        if (fnB) {
            tryHook(fnB, (void*)Hooked_OnHitByBullet, (void**)&g_origOnHitByBullet, &g_hookAt[4],
                    "OnHitByBullet", false);
        } else {
            LOGW("[Gjc2] OnHitByBullet missing (aoe idle)");
        }
    }

    if (kGjc2StealEnabled) {
        void* clsHrs = FindClassAnywhere("HeroComponentRandomSkill");
        void* clsBwc = FindClassAnywhere("BattleWorldContext");
        if (clsHrs) {
            void* fnAddSkill = MethodPointer(FindMethodNth(clsHrs, "AddSkill|AddSkillS", 1, 0));
            if (fnAddSkill) {
                tryHook(fnAddSkill, (void*)Hooked_AddSkillLive, (void**)&g_origAddSkillLive,
                        &g_hookAt[5], "AddSkill", false);
            }
            void* clsRsr = FindClassAnywhere("RandomSkillResult");
            if (clsRsr) {
                void* fnShow = MethodPointer(api.GetMethod(clsRsr, "get_ShowSkills", 0));
                if (fnShow) {
                    tryHook(fnShow, (void*)Hooked_get_ShowSkillsLive,
                            (void**)&g_origShowSkillsLive, &g_hookAt[8], "get_ShowSkills", false);
                }
                g_offRsShowSkills = api.FieldOffset(clsRsr, "<ShowSkills>k__BackingField", 0);
            }
            if (clsBwc) {
                g_miAddToCharBwc =
                    FindMethodNth(clsBwc, "AddSkillToCharacter|AddjkillToCharacter", 3, 0);
                g_fnAddToCharBwc = MethodPointer(g_miAddToCharBwc);
            }
            g_offHrsBoxResult = api.FieldOffset(clsHrs, "_boxSkillResult", 0);
            g_offHrsRandomResult = api.FieldOffset(clsHrs, "_randomSkillResult", 0);
            void* clsBox = FindClassAnywhere("BoxSkillResult");
            if (clsBox && g_offHrsBoxResult) {
                g_offBoxId1 = api.FieldOffset(clsBox, "SkillId1", 0);
                g_offBoxId2 = api.FieldOffset(clsBox, "SkillId2", 0);
            }
        } else {
            LOGW("[Gjc2] HeroComponentRandomSkill missing (steal idle)");
        }
    }

    g_hookInstallMs.store(NowMs());
    g_hooked.store(true);
    g_ready.store(true);
    LOGI("[Gjc2] hooks installed");
    return true;
}

static void RebindIfMpMoved() {
    if (!g_hooked.load() || !EnsureIl2CppAttached()) return;
    struct Item {
        void** mi;
        void* stub;
        void** orig;
        void** at;
        const char* name;
    } items[] = {
        {&g_miSet, (void*)Hooked_SetTarget, (void**)&g_origSetTarget, &g_hookAt[2], "Set"},
        {&g_miTry, (void*)Hooked_TrySetTarget, (void**)&g_origTrySetTarget, &g_hookAt[3], "Try"},
    };
    for (auto& it : items) {
        if (!*it.mi) continue;
        void* cur = MethodPointer(*it.mi);
        if (!cur || cur == *it.at) continue;
        if (DobbyHook(cur, it.stub, it.orig) == 0) {
            *it.at = cur;
            LOGI("[Gjc2] rebind %s -> %p", it.name, cur);
        }
    }
}

bool Gjc2_TryInit() {
    if (!kGjc2BattleHooksEnabled) {
        if (!g_classesReady.load()) {
            g_classesReady.store(true);
            LOGW("[Gjc2] TryInit stubbed (continue A/B — no Il2Cpp)");
        }
        return true;
    }
    if (g_classesReady.load()) return true;
    if (!isLibraryLoaded(GameUnity::TARGET_LIB)) return false;
    if (!EnsureIl2CppAttached()) return false;
    void* clsEc = FindBattle("EntityCharacter");
    if (!clsEc) return false;
    g_classesReady.store(true);
    LOGI("[Gjc2] EntityCharacter ready");
    __android_log_print(ANDROID_LOG_INFO, "StarryGjc2", "EntityCharacter ready");
    return true;
}

bool Gjc2_IsReady() { return g_classesReady.load(); }

static void EnsureHooksIfNeeded() {
    if (g_hooked.load()) return;
    if (!g_invis.load() && !g_aoe.load() && !g_steal.load()) return;
    if (!CanInstallHooks()) return;
    if (!g_classesReady.load() && !Gjc2_TryInit()) return;
    InstallHooks();
}

static void SyncFeatureFlagsAndMaybeUnhook(bool invis, bool aoe, bool steal) {
    g_invis.store(invis);
    g_aoe.store(kGjc2AoeEnabled && aoe);
    g_steal.store(kGjc2StealEnabled && steal);
    if (!invis && !aoe && !steal && (g_hooked.load() || g_ready.load())) UninstallBattleHooks();
}

void Gjc2_OnFeatureChanged(int featNum, bool enabled) {
    if (!g_processStartMs.load()) g_processStartMs.store(NowMs(), std::memory_order_relaxed);
    bool invis = g_invis.load();
    bool aoe = g_aoe.load();
    bool steal = g_steal.load();
    if (featNum == GJC2_FEAT_STEAL_SKILL) steal = enabled;
    if (featNum == GJC2_FEAT_INVIS) invis = enabled;
    if (featNum == GJC2_FEAT_FULLSCREEN) aoe = enabled;
    if (enabled &&
        (featNum == GJC2_FEAT_INVIS || featNum == GJC2_FEAT_FULLSCREEN || featNum == GJC2_FEAT_STEAL_SKILL))
        g_featOnMs.store(NowMs(), std::memory_order_relaxed);
    SyncFeatureFlagsAndMaybeUnhook(invis, aoe, steal);
}

void Gjc2_OnValueChanged(int /*featNum*/, int /*value*/) {}

void Gjc2_Tick(const bool* features) {
    if (!features) return;
    if (!g_processStartMs.load()) g_processStartMs.store(NowMs(), std::memory_order_relaxed);
    const bool invis = features[GJC2_FEAT_INVIS];
    const bool aoe = features[GJC2_FEAT_FULLSCREEN];
    const bool steal = features[GJC2_FEAT_STEAL_SKILL];
    SyncFeatOnGate(invis, aoe, steal);
    SyncFeatureFlagsAndMaybeUnhook(invis, aoe, steal);
    if (!invis && !aoe && !steal) return;
    if (CanInstallHooks()) {
        if (!g_classesReady.load()) Gjc2_TryInit();
        EnsureHooksIfNeeded();
    }
    if (!g_hooked.load()) return;
    static uint32_t s_tick = 0;
    if ((++s_tick % 50) == 0) RebindIfMpMoved();
}

void Gjc2_ForceClear() {
    g_pendingCandN.store(0);
    g_recentEnemyN.store(0);
    g_lastHero.store(nullptr);
    g_worldCtx.store(nullptr);
    g_wctxHero = nullptr;
    SyncFeatureFlagsAndMaybeUnhook(false, false, false);
}
