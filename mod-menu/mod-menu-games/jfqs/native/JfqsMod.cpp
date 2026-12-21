/* ================================================================
 * 疾风骑士 70.0.4 / vc118 / com.emay.wxsy.topon 私有星光 hook
 * 目标：libil2cpp.so（Unity 6000.3.20f1 / metadata v39 / arm64-v8a）
 * 锚点：2026-12-21 从雷电实拉官方原版重新解析；只编译进本游戏 XGYX 载荷。
 * 继承 60.0.1 已验证的 15 项功能语义，并按新布局更新。
 * ================================================================ */
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dobby.h"

#define TPL_LOG "[Jfqs]"
#define JFQS_LOG "Jfqs"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, JFQS_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, JFQS_LOG, __VA_ARGS__)
static const char* kTargetLib = "libil2cpp.so";

/* ------------------------------ 状态 ------------------------------ */
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_anyHooked{false};
static std::atomic<bool> g_reenter{false};
static std::atomic<int> g_installedCount{0};
static std::atomic<bool> g_workerStarted{false};
static std::mutex g_installMutex;

static std::atomic<int> g_dmgMul{1};
static std::atomic<int> g_moveMul{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_money{false};
static std::atomic<bool> g_skill{false};
static std::atomic<bool> g_jump{false};
static std::atomic<bool> g_noad{false};
static std::atomic<bool> g_char{false};
static std::atomic<bool> g_skin{false};
static std::atomic<bool> g_weapon{false};
static std::atomic<bool> g_pet{false};
static std::atomic<bool> g_artifact{false};
static std::atomic<bool> g_skillUnlock{false};
static std::atomic<bool> g_synergy{false};
static std::atomic<bool> g_statue{false};

static const int kCurrencyMax = 999999999;
static const int kMoreJumpCount = 999;
static const size_t kOff_WeaponSkillCoolTime = 0x620; /* v70.0.4 getter ldr s0,[x0,#0x620] */

/* --------------------- 装钩期致命信号兜底 ------------------------ */
static thread_local sigjmp_buf t_faultJmp;
static thread_local volatile sig_atomic_t t_inGuard = 0;
static thread_local volatile sig_atomic_t t_faultDepth = 0;
static thread_local volatile int t_faultSig = 0;
static thread_local volatile void* t_faultAddr = nullptr;
static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::mutex g_guardMutex;
static bool g_guardArmed = false;
static bool g_lastFatal = false;
static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

static void JfqsFaultHandler(int sig, siginfo_t* si, void* uc) {
    if (t_inGuard) {
        if (++t_faultDepth > 4) { signal(sig, SIG_DFL); raise(sig); return; }
        t_faultSig = sig; t_faultAddr = si ? si->si_addr : nullptr; siglongjmp(t_faultJmp, 1);
    }
    struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv : (sig == SIGBUS) ? &g_oldBus : &g_oldIll;
    if ((old->sa_flags & SA_SIGINFO) && old->sa_sigaction) old->sa_sigaction(sig, si, uc);
    else if (old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN) old->sa_handler(sig);
    signal(sig, SIG_DFL); raise(sig);
}

static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss{}; ss.ss_sp = t_altStack; ss.ss_size = sizeof(t_altStack); ss.ss_flags = 0;
    if (sigaltstack(&ss, nullptr) != 0) LOGW(TPL_LOG " sigaltstack failed");
}

static void InstallFaultGuard() {
    ArmFaultGuardForThread();
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed) return;
    g_guardArmed = true;
    struct sigaction sa{}; sa.sa_sigaction = JfqsFaultHandler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER; sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_oldSegv); sigaction(SIGBUS, &sa, &g_oldBus); sigaction(SIGILL, &sa, &g_oldIll);
    LOGI(TPL_LOG " fault guard armed");
}

static bool DobbyHookGuarded(const char* tag, void* target, void* hook, void** orig) {
    InstallFaultGuard();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1; int rc = DobbyHook(target, hook, orig); t_inGuard = 0;
        if (rc != 0) { LOGW(TPL_LOG " %s dobby fail rc=%d", tag, rc); return false; }
        return true;
    }
    t_inGuard = 0; g_lastFatal = true;
    LOGW(TPL_LOG " %s dobby SIG(%d) @%p — slot disabled", tag, (int)t_faultSig, const_cast<void*>(t_faultAddr));
    if (orig) *orig = nullptr;
    return false;
}

static bool ReadU32Guarded(const char* tag, const void* p, uint32_t* out) {
    InstallFaultGuard(); t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) { t_inGuard = 1; memcpy(out, p, sizeof(*out)); t_inGuard = 0; return true; }
    t_inGuard = 0; g_lastFatal = true;
    LOGW(TPL_LOG " %s prologue read SIG(%d) @%p", tag, (int)t_faultSig, p); return false;
}

static bool RunGuarded(const char* tag, void (*fn)(void*), void* arg) {
    if (!fn) return false;
    InstallFaultGuard(); t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) { t_inGuard = 1; fn(arg); t_inGuard = 0; return true; }
    t_inGuard = 0; LOGW(TPL_LOG " %s callback SIG(%d) @%p — swallowed", tag, (int)t_faultSig, const_cast<void*>(t_faultAddr)); return false;
}

/* --------------------- 最小 IL2CPP 运行时解析 --------------------- */
struct Il2CppApi {
    void* (*domain_get)() = nullptr;
    void** (*domain_get_assemblies)(void*, size_t*) = nullptr;
    void* (*assembly_get_image)(void*) = nullptr;
    void* (*class_from_name)(void*, const char*, const char*) = nullptr;
    void* (*class_get_method_from_name)(void*, const char*, int) = nullptr;
    void* (*object_get_class)(void*) = nullptr;
    const char* (*class_get_name)(void*) = nullptr;
    uint32_t (*image_get_class_count)(void*) = nullptr;
    void* (*image_get_class)(void*, uint32_t) = nullptr;
    uint32_t (*method_get_param_count)(void*) = nullptr;
    bool ready = false;

    void* object_class(void* obj) const { return object_get_class ? object_get_class(obj) : nullptr; }
    const char* class_name(void* klass) const { return class_get_name ? class_get_name(klass) : nullptr; }
    void* GetMethod(void* klass, const char* name, int argc) const {
        if (!klass || !name || !class_get_method_from_name) return nullptr;
        void* mi = class_get_method_from_name(klass, name, argc);
        if (mi && method_get_param_count && (int)method_get_param_count(mi) != argc) return nullptr;
        return mi;
    }
};
static Il2CppApi g_api;
static Il2CppApi& GetApi() { return g_api; }

template <typename T> static bool ResolveSym(void* handle, const char* name, T* out) {
    void* p = dlsym(handle, name);
    if (!p) { LOGW(TPL_LOG " missing export %s", name); return false; }
    *out = reinterpret_cast<T>(p); return true;
}

static bool EnsureApi() {
    if (g_api.ready) return true;
    void* h = dlopen(kTargetLib, RTLD_NOW | RTLD_NOLOAD);
    if (!h) return false;
    Il2CppApi a;
    bool ok = ResolveSym(h, "il2cpp_domain_get", &a.domain_get)
        && ResolveSym(h, "il2cpp_domain_get_assemblies", &a.domain_get_assemblies)
        && ResolveSym(h, "il2cpp_assembly_get_image", &a.assembly_get_image)
        && ResolveSym(h, "il2cpp_class_from_name", &a.class_from_name)
        && ResolveSym(h, "il2cpp_class_get_method_from_name", &a.class_get_method_from_name)
        && ResolveSym(h, "il2cpp_object_get_class", &a.object_get_class)
        && ResolveSym(h, "il2cpp_class_get_name", &a.class_get_name)
        && ResolveSym(h, "il2cpp_image_get_class_count", &a.image_get_class_count)
        && ResolveSym(h, "il2cpp_image_get_class", &a.image_get_class)
        && ResolveSym(h, "il2cpp_method_get_param_count", &a.method_get_param_count);
    if (!ok) return false;
    if (!a.domain_get()) return false;
    a.ready = true; g_api = a;
    LOGI(TPL_LOG " il2cpp api ready");
    return true;
}

static bool OkPtr(const void* p) { return p != nullptr; }
static void SafeWriteF32(void* obj, size_t off, float v) {
    if (!obj) return;
    memcpy(static_cast<uint8_t*>(obj) + off, &v, sizeof(v));
}

struct ClassNameCache { void* klass = nullptr; char name[40] = {}; bool valid = false; };
static const char* CacheClassName(ClassNameCache& cache, void* obj) {
    if (!obj) return nullptr;
    void* k = GetApi().object_class(obj);
    if (!k) return nullptr;
    if (cache.valid && cache.klass == k) return cache.name;
    const char* n = GetApi().class_name(k);
    if (!n) return nullptr;
    cache.klass = k; cache.valid = true; snprintf(cache.name, sizeof(cache.name), "%s", n); return cache.name;
}
static bool NameHas(const char* got, const char* needle) { return got && needle && strstr(got, needle) != nullptr; }

static void* FindClassNs(const char* ns, const char* name) {
    if (!name || !EnsureApi()) return nullptr;
    size_t n = 0; void** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; ++i) {
        void* img = g_api.assembly_get_image(asms[i]);
        if (!img) continue;
        void* k = g_api.class_from_name(img, ns ? ns : "", name);
        if (k) return k;
    }
    return nullptr;
}

static void* FindClassByShortName(const char* name) {
    if (!name || !EnsureApi()) return nullptr;
    size_t n = 0; void** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; ++i) {
        void* img = g_api.assembly_get_image(asms[i]); if (!img) continue;
        uint32_t count = g_api.image_get_class_count(img);
        for (uint32_t j = 0; j < count; ++j) {
            void* k = g_api.image_get_class(img, j); if (!k) continue;
            const char* got = g_api.class_name(k);
            if (got && strcmp(got, name) == 0) return k;
        }
    }
    return nullptr;
}

static bool HookByName(const char* tag, const char* ns, const char* cls, const char* method, int argc, void* hook, void** orig) {
    if (!EnsureApi()) return false;
    void* klass = FindClassNs(ns, cls);
    if (!klass && (!ns || !*ns)) klass = FindClassByShortName(cls);
    if (!klass) { LOGW(TPL_LOG " %s class miss %s", tag, cls); return false; }
    void* mi = g_api.GetMethod(klass, method, argc);
    if (!mi) { LOGW(TPL_LOG " %s method miss %s.%s argc=%d", tag, cls, method, argc); return false; }
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) { LOGW(TPL_LOG " %s fn bad %s.%s", tag, cls, method); return false; }
    if (!DobbyHookGuarded(tag, fn, hook, orig)) { LOGW(TPL_LOG " %s dobby fail %s.%s", tag, cls, method); return false; }
    LOGI(TPL_LOG " %s hooked %s.%s argc=%d", tag, cls, method, argc);
    return true;
}

struct HookSlot {
    const char* tag; uintptr_t rva; uint32_t expectInsn;
    const char* ns; const char* cls; const char* method; int argc;
    void* hookFn; void** origPtr; bool branch4 = false;
};

/* 只给 4/8/12 字节且邻居入口已落入 16B 窗口的三个槽位用：只改入口 4B B，不碰邻居。 */
static void* AllocNearPage(void* target) {
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
    uintptr_t t = reinterpret_cast<uintptr_t>(target);
    uintptr_t lo = (t & ~static_cast<uintptr_t>(0xFFF)) - 0x07000000ULL;
    uintptr_t hi = (t & ~static_cast<uintptr_t>(0xFFF)) + 0x07000000ULL;
    for (uintptr_t p = lo; p < hi; p += 0x10000ULL) {
        void* want = reinterpret_cast<void*>(p);
        void* got = mmap(want, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (got == want) return got;
        if (got != MAP_FAILED) munmap(got, 0x1000);
    }
    return nullptr;
}

static bool PatchEntryBranch4(const char* tag, void* entry, void* hook) {
    if (!entry || !hook) return false;
    int64_t delta = static_cast<int64_t>(reinterpret_cast<uintptr_t>(hook)) - static_cast<int64_t>(reinterpret_cast<uintptr_t>(entry));
    void* dest = hook;
    if (delta > 0x07C00000LL || delta < -0x07C00000LL) {
        uint32_t* page = reinterpret_cast<uint32_t*>(AllocNearPage(entry));
        if (!page) { LOGW(TPL_LOG " %s no near trampoline", tag); return false; }
        page[0] = 0x58000051u; /* ldr x17, #8 */
        page[1] = 0xD61F0220u; /* br x17 */
        *reinterpret_cast<uint64_t*>(page + 2) = reinterpret_cast<uint64_t>(hook);
        __builtin___clear_cache(reinterpret_cast<char*>(page), reinterpret_cast<char*>(page) + 16);
        dest = page;
    }
    int64_t words = (static_cast<int64_t>(reinterpret_cast<uintptr_t>(dest)) - static_cast<int64_t>(reinterpret_cast<uintptr_t>(entry))) / 4;
    if (words > 0x1FFFFFFLL || words < -0x2000000LL) { LOGW(TPL_LOG " %s branch out of range", tag); return false; }
    long ps = sysconf(_SC_PAGESIZE); if (ps <= 0) ps = 4096;
    uintptr_t pg = reinterpret_cast<uintptr_t>(entry) & ~static_cast<uintptr_t>(ps - 1);
    if (mprotect(reinterpret_cast<void*>(pg), static_cast<size_t>(ps), PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGW(TPL_LOG " %s mprotect failed errno=%d", tag, errno); return false;
    }
    uint32_t oldw = *reinterpret_cast<volatile uint32_t*>(entry);
    *reinterpret_cast<volatile uint32_t*>(entry) = 0x14000000u | (static_cast<uint32_t>(words) & 0x03FFFFFFu);
    __builtin___clear_cache(reinterpret_cast<char*>(entry), reinterpret_cast<char*>(entry) + 4);
    mprotect(reinterpret_cast<void*>(pg), static_cast<size_t>(ps), PROT_READ | PROT_EXEC);
    LOGI(TPL_LOG " %s tiny branch4 entry=%p old=%08X dest=%p", tag, entry, oldw, dest);
    return true;
}

static const int kSlotsMax = 64;
static bool g_slotDone[kSlotsMax];
static bool g_slotDead[kSlotsMax];

extern const HookSlot kSlots[]; /* definition follows the hook table */

static bool HookSlotInstall(int idx) {
    const HookSlot& s = kSlots[idx];
    if (g_slotDone[idx]) return true;
    if (s.origPtr && *s.origPtr) { g_slotDone[idx] = true; return true; }
    g_lastFatal = false;
    if (s.branch4) {
        if (!EnsureApi()) return false;
        void* klass = FindClassNs(s.ns, s.cls); if (!klass && !s.ns[0]) klass = FindClassByShortName(s.cls);
        if (!klass) return false;
        void* mi = g_api.GetMethod(klass, s.method, s.argc); if (!mi) return false;
        void* fn = *reinterpret_cast<void**>(mi); if (!fn) return false;
        if (!PatchEntryBranch4(s.tag, fn, s.hookFn)) return false;
        g_slotDone[idx] = true; return true;
    }
    if (HookByName(s.tag, s.ns, s.cls, s.method, s.argc, s.hookFn, s.origPtr)) { g_slotDone[idx] = true; return true; }
    return false;
}

/* --------------------------------- ⑤-A 真实写入工具（2026-10-02 新增） */
/* 反汇编结论（v2 实测"解锁全角色没效果 / 宠物重启后消失并卡死"的根因）：
 *
 *   DataController.LoadPlayerUnlock(CharacterName)          RVA 0x390BB38  ← 角色【真门禁】
 *     IsCharacterUnlockedForPurchase 0x390BBCC 只是外壳，尾部 bl #0x390bb38。
 *     0x390BB38 内部：cmp w19,#0x11 → cset w9,lo（角色 0..16 合法）；
 *                     cbz w19 → 角色 0 恒真；其余走时限判定。
 *   DataController.LoadPlayerSkinUnlock(CharacterName,int)  RVA 0x390C4EC
 *   DataController.LoadLobbySkinUnlock(LobbySkins)          RVA 0x390C7FC
 *   DataController.LoadPlayerWeaponUnlock(CharacterName,int)RVA 0x38FE118
 *   DataController.LoadPetUnlock(int)                       RVA 0x390B060
 *
 * 每一对都有配套 Save*（同为 DataController 实例方法，self 可直接透传）：
 *   SavePlayerUnlock(CharacterName,bool=False) 0x390BCC8
 *   SavePlayerSkinUnlock(CharacterName,int)    0x390C6D8
 *   SaveLobbySkinUnlock(LobbySkins)            0x390C988
 *   SavePlayerWeaponUnlock(CharacterName,int)  0x390CF3C
 *   SavePetUnlock(int)                         0x390B0DC（HashSet<int> 落库）
 *
 * ★ 设计：谓词返 true 的【同时】调游戏自己的 Save*，把解锁真正写进存档。
 *   旧版只"撒谎"不写档 ⇒ UI 允许装备实际未拥有的东西 ⇒ 宠物 ID 落进存档 ⇒
 *   重启后功能关闭，游戏读到"拥有集合里没有、存档却引用了"⇒ 弹「尚未拥有该宠物」
 *   并卡死 UI。真实写入同时消灭了这个不一致。 */

/* 记忆已写过的 id：Save* 会落库（+云同步），不能每帧都写。8 组独立命名空间。 */
static const int kMemoMax = 4096;
static uint8_t   g_memo[8][kMemoMax];
static std::mutex g_memoMutex;

static bool MemoFirst(int bucket, int idx) {
    if (bucket < 0 || bucket >= 8) return false;
    if (idx < 0 || idx >= kMemoMax) return true;      // 越界不记忆，每次都写
    std::lock_guard<std::mutex> lk(g_memoMutex);
    if (g_memo[bucket][idx]) return false;
    g_memo[bucket][idx] = 1;
    return true;
}

/* IL2CPP MethodInfo 首字段即函数指针（布局稳定）。按名取方法后直接调用，
 * 比 runtime_invoke 少一层装箱，且不必构造 Il2CppObject* 参数数组。 */
static void CallVoid1(void* klass, const char* name, void* self, int a0) {
    if (!OkPtr(klass) || !OkPtr(self) || !name) return;
    void* mi = GetApi().GetMethod(klass, name, 1);
    if (!mi) return;
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) return;
    reinterpret_cast<void (*)(void*, int, void*)>(fn)(self, a0, mi);
}

static void CallVoid2I(void* klass, const char* name, void* self, int a0, int a1) {
    if (!OkPtr(klass) || !OkPtr(self) || !name) return;
    void* mi = GetApi().GetMethod(klass, name, 2);
    if (!mi) return;
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) return;
    reinterpret_cast<void (*)(void*, int, int, void*)>(fn)(self, a0, a1, mi);
}

/* 类指针按名缓存（与 HookByName 同序：先 ClassFromName，再短名兜底） */
static void* ClassCached(const char* name) {
    static char  s_name[6][40] = {};
    static void* s_klass[6]    = {};
    static int   s_n           = 0;
    if (!name || !EnsureApi()) return nullptr;
    for (int i = 0; i < s_n; ++i) {
        if (strcmp(s_name[i], name) == 0) return s_klass[i];
    }
    void* k = FindClassNs("", name);
    if (!k) k = FindClassByShortName(name);
    if (k && s_n < 6) {
        snprintf(s_name[s_n], sizeof(s_name[s_n]), "%s", name);
        s_klass[s_n] = k;
        ++s_n;
    }
    return k;
}

/* 免广告用：直接触发 System.Action.Invoke（跳过广告播放，但照常发奖）。
 * ★ 分两层：Raw 是裸调用，InvokeAction 把它套进信号保护区 ——
 *   游戏侧奖励回调可能读 ADXManager 上只有 SDK 回调才填的字段，踩空就是 SIGSEGV；
 *   接住它最多"本次不发奖"，绝不让整个游戏陪着一起死。 */
static void InvokeActionRaw(void* action) {
    void* k = GetApi().object_class(action);
    if (!OkPtr(k)) return;
    void* mi = GetApi().GetMethod(k, "Invoke", 0);
    if (!mi) return;
    void* fn = *reinterpret_cast<void**>(mi);
    if (!OkPtr(fn)) return;
    reinterpret_cast<void (*)(void*, void*)>(fn)(action, mi);
}

static void InvokeAction(void* action) {
    if (!OkPtr(action)) return;
    g_reenter.store(true);
    RunGuarded("InvokeAction", InvokeActionRaw, action);
    g_reenter.store(false);
}

/* ------------------------------------------------- ⑤ 钩子体与槽表 */
/* 统一范式：先调 orig（铁律）→ reenter 守卫 → 全关不动 → 仅在开关开时改返回值。 */

/* ★ 诊断探针（v5，2026-10-02 新增）
 * 问题：42 个槽全部 hooked 成功、无崩溃，但"技能无限 / 免广告"实测仍无效 ——
 *       说明我们挂的函数根本不是游戏真正走的那条路径，而 logcat 看不出哪条被调过。
 * 做法：每个 hook 前 3 次被调用时打一条日志（带 orig 返回值），之后静默。
 *       只读写一个静态 int，无锁无分配；确认完把 JFQS_TRACE 改成 0 即整体关闭。 */
#define JFQS_TRACE 0

#if JFQS_TRACE
static void TraceHit(int* counter, const char* tag, int val) {
    if (!counter || *counter >= 3) return;
    ++*counter;
    LOGI(TPL_LOG " trace %s orig=%d", tag, val);
}
#define JFQS_TR(fn, v) TraceHit(&s_tr_##fn, #fn, (int)(v))
#else
#define JFQS_TR(fn, v) do { } while (0)
#endif

#define JFQS_DEF_BOOL0(fn, flagExpr)                                          \
    static bool (*g_orig_##fn)(void*, void*) = nullptr;                       \
    static int s_tr_##fn = 0;                                                 \
    static bool Hooked_##fn(void* self, void* method) {                       \
        bool orig = g_orig_##fn ? g_orig_##fn(self, method) : false;          \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return true;                                                          \
    }

#define JFQS_DEF_BOOL1(fn, flagExpr)                                          \
    static bool (*g_orig_##fn)(void*, void*, void*) = nullptr;                \
    static int s_tr_##fn = 0;                                                 \
    static bool Hooked_##fn(void* self, void* a0, void* method) {             \
        bool orig = g_orig_##fn ? g_orig_##fn(self, a0, method) : false;      \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return true;                                                          \
    }

#define JFQS_DEF_BOOL2(fn, flagExpr)                                          \
    static bool (*g_orig_##fn)(void*, void*, void*, void*) = nullptr;         \
    static int s_tr_##fn = 0;                                                 \
    static bool Hooked_##fn(void* self, void* a0, void* a1, void* method) {   \
        bool orig = g_orig_##fn ? g_orig_##fn(self, a0, a1, method) : false;  \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return true;                                                          \
    }

#define JFQS_DEF_BOOL3(fn, flagExpr)                                          \
    static bool (*g_orig_##fn)(void*, void*, void*, void*, void*) = nullptr;  \
    static int s_tr_##fn = 0;                                                 \
    static bool Hooked_##fn(void* self, void* a0, void* a1, void* a2,         \
                            void* method) {                                   \
        bool orig = g_orig_##fn ? g_orig_##fn(self, a0, a1, a2, method)       \
                                : false;                                      \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return true;                                                          \
    }

#define JFQS_DEF_INT0(fn, flagExpr, constExpr)                                \
    static int (*g_orig_##fn)(void*, void*) = nullptr;                        \
    static int s_tr_##fn = 0;                                                 \
    static int Hooked_##fn(void* self, void* method) {                        \
        int orig = g_orig_##fn ? g_orig_##fn(self, method) : 0;               \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return (constExpr);                                                   \
    }

#define JFQS_DEF_FMUL0(fn, mulExpr)                                           \
    static float (*g_orig_##fn)(void*, void*) = nullptr;                      \
    static int s_tr_##fn = 0;                                                 \
    static float Hooked_##fn(void* self, void* method) {                      \
        float orig = g_orig_##fn ? g_orig_##fn(self, method) : 0.0f;          \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        int m = (mulExpr);                                                    \
        if (m <= 1) return orig;                                              \
        return orig * static_cast<float>(m);                                  \
    }

#define JFQS_DEF_FCONST0(fn, flagExpr, constExpr)                             \
    static float (*g_orig_##fn)(void*, void*) = nullptr;                      \
    static int s_tr_##fn = 0;                                                 \
    static float Hooked_##fn(void* self, void* method) {                      \
        float orig = g_orig_##fn ? g_orig_##fn(self, method) : 0.0f;          \
        JFQS_TR(fn, orig);                                                    \
        if (g_reenter.load()) return orig;                                    \
        if (!(flagExpr)) return orig;                                         \
        return (constExpr);                                                   \
    }

/* --- 1. 伤害倍率 ------------------------------------------------------ */
JFQS_DEF_FMUL0(PA_GetNormalAttackDamage,   g_dmgMul.load())   // RVA 0x37E68E4
JFQS_DEF_FMUL0(Proj_GetNormalAttackDamage, g_dmgMul.load())   // RVA 0x379E6D4

/* --- 2. 超级无敌 ------------------------------------------------------ */
/* ★ 唯一特许「不调 orig」的 hook：对齐斌哥 H1 handler
 *   （bit0 置位 → stur wzr,[x29,#-4] → 直接返 HPType 0）。 */
typedef int (*PD_TakeDamage_t)(void* self, int damage, void* info, void* method);
static PD_TakeDamage_t g_orig_PD_TakeDamage = nullptr;
static int Hooked_PD_TakeDamage(void* self, int damage, void* info, void* method) {
    if (g_inv.load() && !g_reenter.load()) return 0;   // 特许：吞掉伤害，不调 orig
    return g_orig_PD_TakeDamage ? g_orig_PD_TakeDamage(self, damage, info, method) : 0;
}

/* --- 3. 无限货币 ------------------------------------------------------ */
/* 货币为局内/存档读接口（DataController 无 LoadGold/SaveGold），
 * 读满 + 吞掉消费 ⇒ 实际无限。云同步不一致风险已在单机 CTF 目标下接受。 */
JFQS_DEF_INT0(DC_LoadGem,         g_money.load(), kCurrencyMax)   // RVA 0x3907570
JFQS_DEF_INT0(DC_LoadSoulStone,   g_money.load(), kCurrencyMax)   // RVA 0x39075E0
JFQS_DEF_INT0(DC_LoadPrayerStone, g_money.load(), kCurrencyMax)   // RVA 0x3907650
JFQS_DEF_INT0(DC_LoadBreachStone, g_money.load(), kCurrencyMax)   // RVA 0x3907870
JFQS_DEF_INT0(DC_LoadMileagePoint,g_money.load(), kCurrencyMax)   // RVA 0x3906610

typedef void (*PD_UseGold_t)(void* self, int gold, void* method);
static PD_UseGold_t g_orig_PD_UseGold = nullptr;
static void Hooked_PD_UseGold(void* self, int gold, void* method) {
    if (g_money.load()) return;                        // 免费消费：不调 orig
    if (g_orig_PD_UseGold) g_orig_PD_UseGold(self, gold, method);
}

/* --- 4. 移动速度 ------------------------------------------------------ */
JFQS_DEF_FMUL0(PM_GetMoveSpeedPower, g_moveMul.load())        // RVA 0x37C0B4C

/* --- 5. 技能无限 ------------------------------------------------------ */
/* ★ 用户实测"技能还有 cd 限制"。v2 只挂了 3 个谓词 + SkillCoolTime：
 *   反汇编 CheckCanSubSkillByCoolTime 0x3817E6C 的真实语义其实是
 *     return CheckCanAttackSkill() && !CheckEquipNormalArtifact(0x23) && !CheckEquipNormalArtifact(0x15b)
 *   —— 与"冷却"无关，名字骗人。真正的冷却门禁在 PlayerSkillManager 的
 *   CheckCanSubSkill / CheckCanAttackSkill / CheckCanBuffSkill / CheckSkillReady，
 *   以及 SkillManager 的 SkillCoolTimeRealtime（SkillCoolTime 只喂 UI 显示）。 */
JFQS_DEF_BOOL0(PSM_CheckMainSkillAble,          g_skill.load())  // 0x3810568
JFQS_DEF_BOOL0(PSM_CheckCanAllSkill,            g_skill.load())  // 0x3810E74
JFQS_DEF_BOOL0(PSM_CheckCanSubSkillByCoolTime,  g_skill.load())  // 0x3817E6C
JFQS_DEF_BOOL0(PSM_CheckCanSubSkill,            g_skill.load())  // 0x3811130
JFQS_DEF_BOOL0(PSM_CheckCanAttackSkill,         g_skill.load())  // 0x38110C0
JFQS_DEF_BOOL0(PSM_CheckCanBuffSkill,           g_skill.load())  // 0x3816604
JFQS_DEF_BOOL1(PSM_CheckSkillReady,             g_skill.load())  // 0x3811158

typedef float (*SM_SkillCoolTime_t)(void* self, int a0, int a1, void* a2, void* method);
static SM_SkillCoolTime_t g_orig_SM_SkillCoolTime = nullptr;
static int s_tr_SM_SkillCoolTime = 0;
static float Hooked_SM_SkillCoolTime(void* self, int a0, int a1, void* a2, void* method) {
    float orig = g_orig_SM_SkillCoolTime
                     ? g_orig_SM_SkillCoolTime(self, a0, a1, a2, method)
                     : 0.0f;
    if (g_reenter.load()) return orig;
    if (!g_skill.load()) return orig;
    return 0.0f;                                       // 冷却归零
}                                                      // RVA 0x34D2850

static SM_SkillCoolTime_t g_orig_SM_SkillCoolTimeRealtime = nullptr;
static int s_tr_SM_SkillCoolTimeRealtime = 0;
static float Hooked_SM_SkillCoolTimeRealtime(void* self, int a0, int a1, void* a2,
                                             void* method) {
    float orig = g_orig_SM_SkillCoolTimeRealtime
                     ? g_orig_SM_SkillCoolTimeRealtime(self, a0, a1, a2, method)
                     : 0.0f;
    if (g_reenter.load()) return orig;
    if (!g_skill.load()) return orig;
    return 0.0f;
}                                                      // RVA 0x34D35D0

/* ★ v5 追加：武器技能冷却。
 *   用户说"放技能还是有 CD"，而上面 7 条主/副技能谓词已全部恒 true ——
 *   说明他按下的是「武器技能」按钮，冷却圈画在武器技能自己的计时器上。
 *   玩家身上的武器技能冷却读写全在 PlayerMovement（cid 123660）：
 *     public float get_WeaponSkillCoolTime()          0x37AA27C  ← 属性 getter
 *     public float GetWeaponSkillCoolTime()           0x37D3CA0
 *     public void  SetWeaponSkillCoolTime(bool more)  0x37B596C  ← 起冷却（先只观察）
 *     public void  SetPlusWeaponSkillCoolTime(float)  0x37D3D6C  ← 加时长（先只观察）
 *   各角色脚本与 UI 侧另有若干读取点，一并归零。 */
/* v70.0.4: ldr s0,[x0,#0x620]; ret (8B), next method at +8 => 4B branch only. */
static float Hooked_Tiny_PM_getWeaponSkillCoolTime(void* self, void* method) {
    (void)method; if (g_skill.load() || !self) return 0.0f;
    float v = 0.0f; memcpy(&v, static_cast<uint8_t*>(self) + kOff_WeaponSkillCoolTime, sizeof(v)); return v;
}
JFQS_DEF_FCONST0(PM_GetWeaponSkillCoolTime,            g_skill.load(), 0.0f) // 0x37D3CA0
JFQS_DEF_FCONST0(WS_GetWeaponSkillCoolTime,            g_skill.load(), 0.0f) // 0x37A0B34 WeaponSkill
JFQS_DEF_FCONST0(CIS_GetWeaponSkillCoolTime,           g_skill.load(), 0.0f) // 0x3799108 CharacterInfoSelector
JFQS_DEF_FCONST0(HR_GetWeaponSkillCoolTimeFillAmount,  g_skill.load(), 0.0f) // 0x36E20F8 HighRollerScript
/* v70.0.4: ldr s0,[x0,#0x34]; ret (8B), next method at +8 => 4B branch only. */
static float Hooked_Tiny_SUM_getWeaponSkillCoolTime(void* self, void* method) {
    (void)method; if (g_skill.load() || !self) return 0.0f;
    float v = 0.0f; memcpy(&v, static_cast<uint8_t*>(self) + 0x34, sizeof(v)); return v;
}
JFQS_DEF_FCONST0(SUM_GetWeaponSkillCoolTime,           g_skill.load(), 0.0f) // 0x3774DB4 SummonerScript
JFQS_DEF_BOOL0(PSM_CheckCanSubSkillByAttack,           g_skill.load())       // 0x3817D7C
JFQS_DEF_BOOL1(PSM_CheckUse,                           g_skill.load())       // 0x381503C

/* ★★ v5 关键：武器技能冷却的**唯一计时字段** this+0x588。
 * 反汇编三条证实了这一点：
 *   PlayerMovement.get_WeaponSkillCoolTime() 0x37AA27C（8 字节 getter）
 *       ldr s0, [x0, #0x588] ; ret          ← 剩余冷却秒数
 *   PlayerMovement.SetWeaponSkillCoolTime(bool more) 0x37B596C（w1 实际未被使用）
 *       bl #0x37d3ca0        ; s0 = GetWeaponSkillCoolTime()（算总时长）
 *       str s0, [x19, #0x588]               ← 起冷却 = 把剩余量填满
 *   PlayerMovement.SetPlusWeaponSkillCoolTime(float time) 0x37D3D6C
 *       ldr s1,[x0,#0x588]; fadd s1,s1,s0; fmax s1,s1,#0
 *       str s1,[x0,#0x588]                  ← 加/减冷却
 * ⇒ 想"无冷却"，堵住写入点即可（读取点 getter 也一并归零，保证 UI 冷却圈是满的）。
 *   注意：SetWeaponSkillCoolTime 忽略 more 参数，语义就是"把冷却重置为满"，
 *   所以开技能无限时必须**跳过 orig**，否则每次放完技能又被填满。 */
/* v70.0.4 field moved from 0x588 to 0x620; verified by getter/setter disassembly. */

typedef void (*PM_SetWSCD_t)(void* self, bool more, void* method);
static PM_SetWSCD_t g_orig_PM_SetWeaponSkillCoolTime = nullptr;
static int s_tr_PM_SetWeaponSkillCoolTime = 0;
static void Hooked_PM_SetWeaponSkillCoolTime(void* self, bool more, void* method) {
    /* 功能开启时以「保持冷却为 0」替代原写入；关闭时完整转发 orig。 */
    if (!g_reenter.load() && g_skill.load()) {
        if (self) SafeWriteF32(self, kOff_WeaponSkillCoolTime, 0.0f);
        return;
    }
    if (g_orig_PM_SetWeaponSkillCoolTime)
        g_orig_PM_SetWeaponSkillCoolTime(self, more, method);
}                                                      // RVA 0x37B596C

typedef void (*PM_SetPlusWSCD_t)(void* self, float time, void* method);
static PM_SetPlusWSCD_t g_orig_PM_SetPlusWeaponSkillCoolTime = nullptr;
static int s_tr_PM_SetPlusWeaponSkillCoolTime = 0;
static void Hooked_PM_SetPlusWeaponSkillCoolTime(void* self, float time, void* method) {
    /* 开启时替代原「加/减冷却并触发 UI 冷却事件」契约：字段保持 0，不触发加冷却事件。 */
    if (!g_reenter.load() && g_skill.load()) {
        if (self) SafeWriteF32(self, kOff_WeaponSkillCoolTime, 0.0f);
        return;
    }
    if (g_orig_PM_SetPlusWeaponSkillCoolTime)
        g_orig_PM_SetPlusWeaponSkillCoolTime(self, time, method);
}                                                      // RVA 0x37D3D6C

/* --- 6. 无限跳跃 ------------------------------------------------------ */
/* ★★ v5 最终结论（用户实测反馈 m02751 定案）：
 *   用户原话："无限跳跃打开后，自动跳一下，落地后会自动一直无限跳跃…
 *              跳跃本身是限制只能跳两次，让不限制不就可以无限跳了"。
 *   反汇编证实用户说的完全正确 —— 游戏原生就是「地面 1 跳 + 空中 1 跳」：
 *
 *   PlayerMoreJumpCountReset(int moreCount) 0x37C46C0   ← 每次落地/重置时调用
 *       0x37C46D4: bl  #0x37c4728          ; w0 = GetMaxMoreJumpCount()
 *       0x37C46D8: add w0, w0, w19         ; + moreCount
 *       0x37C46FC: str w9, [x20, #0x450]   ; ObscuredInt(24B) @ 0x440 = MoreJumpCount
 *
 *   GetMaxMoreJumpCount() 0x37C4728
 *       return CheckEquipNormalArtifact(0x6d) ? (artifactLevel + 1) : 1;
 *       ⇒ 默认 1 ⇒ 空中只能再跳 1 次 = 总共 2 跳（正是用户描述的"只能跳两次"）
 *
 *   CanMoreJump() 0x37C47E4 = (ObscuredInt@0x440 > 0)   —— 纯派生谓词
 *   CheckCanJump() 0x37BB970 —— 状态门禁（检查 0x470/0x4d0/0x4dc 等多个 Obscured 状态位）
 *
 * ★ 教训：v2~v4 把 CanMoreJump()/CheckCanJump() 一律撒谎成 true，等价于把
 *   "现在允许起跳"永远置真 ⇒ 状态机每帧都认为可以跳 ⇒ 自动连跳。
 *   正确做法是**只改数量上限**（GetMaxMoreJumpCount → 999），
 *   谓词与状态门禁一律交回 orig —— 数量变了，限制自然消失，且不会触发自动跳。 */
JFQS_DEF_INT0 (PM_GetMaxMoreJumpCount, g_jump.load(), kMoreJumpCount)  // 0x37C4728
/* 注：CanMoreJump() / CheckCanJump() / PlayerJumpCooltime() 均已从 kSlots 移除。
 *     它们分别是"派生谓词""状态门禁""节流"，撒谎都会破坏状态机。 */

/* --- 7. 免广告 -------------------------------------------------------- */
/* ★ 实测"点了还是看广告"的根因：下面两个谓词只管"是否已购买免广告道具"，
 *   与"要不要弹广告"无关。真正的广告收口在 ADXManager（cid 138016）：
 *     public void ShowRewardedAd(Action callback)       RVA 0x38B5324
 *     public void ShowInterstitialAd(Action callback)   RVA 0x38B4FB0
 *   反汇编 ShowRewardedAd：先 bl #0x2d96fc8 分配 <>c__DisplayClass29_0，
 *   把 callback 存 [obj+0x10]、this 存 [obj+0x18]，再 bl #0x6b5d97c 做静态判定，
 *   之后才向 SDK 发播放请求。⇒ 我们不发播放请求，改为立刻 Invoke(callback) 发奖。 */
JFQS_DEF_BOOL0(GS_IsNoAd,         g_noad.load())   // RVA 0x3A82944（函数体仅 16 B）
JFQS_DEF_BOOL0(DC_LoadRemoveAds,  g_noad.load())   // RVA 0x3909CB8

typedef void (*ADX_ShowAd_t)(void* self, void* callback, void* method);
static ADX_ShowAd_t g_orig_ADX_ShowRewardedAd = nullptr;
static int s_tr_ADX_ShowRewardedAd = 0;
static void Hooked_ADX_ShowRewardedAd(void* self, void* callback, void* method) {
    if (g_reenter.load() || !g_noad.load()) {
        if (g_orig_ADX_ShowRewardedAd) g_orig_ADX_ShowRewardedAd(self, callback, method);
        return;
    }
    LOGI(TPL_LOG " ad skipped (rewarded) → invoke callback");
    InvokeAction(callback);                 // 不播广告，直接发奖
}                                           // RVA 0x38B5324

static ADX_ShowAd_t g_orig_ADX_ShowInterstitialAd = nullptr;
static int s_tr_ADX_ShowInterstitialAd = 0;
static void Hooked_ADX_ShowInterstitialAd(void* self, void* callback, void* method) {
    if (g_reenter.load() || !g_noad.load()) {
        if (g_orig_ADX_ShowInterstitialAd) g_orig_ADX_ShowInterstitialAd(self, callback, method);
        return;
    }
    LOGI(TPL_LOG " ad skipped (interstitial) → invoke callback");
    InvokeAction(callback);
}                                           // RVA 0x38B4FB0

/* ★★ v5 关键补挂：真正的 Unity→SDK 广告桥。
 * v4 只挂了 ADXManager，实测 logcat 里 "ad skipped" 一条都没有 ⇒ 用户那次根本没走 ADXManager。
 * 真实链路：广告按钮 → AdsPanel / NewMissionSlotView → MarSDKManager.ShowReward(...)
 *   → MarSDKInterfaceAndroid.ShowReward(string) → Java com.mar.sdk.gg.topon.ToponAd → 快手/穿山甲。
 * 反汇编 NewMissionSlotView.OnClickWatchAd() 0x31D8E58：
 *   bl #0x38b4958 (ADXManager.get_Instance) → bl #0x38b4f8c (ResetAdsCoolTimeForMission)
 *   → 分配闭包 → 再取 Instance → ShowRewardedAd。⇒ ADXManager 只是一层薄包装，
 *   但并非所有入口都经过它，所以两头都挂才保险。
 *
 * MarSDKManager（cid 201842）两个重载：
 *   public void ShowReward(Action success, Action fail, Action onAdShowSuccess,
 *                          Action onAdShowFailed, Action onAdClicked, Action OnAdClosed)
 *        RVA 0x3BD1B90  argc=6，序言 stp x30,x27,[sp,#-0x50]! (0xA9BB6FFE)
 *        寄存器分配：x0=self, x1=success, x2=fail, x3=onAdShowSuccess,
 *                    x4=onAdShowFailed, x5=onAdClicked, x6=OnAdClosed
 *        ⇒ 8 个参数正好塞满 x0–x7，可直接用 C 签名 hook。
 *   public void ShowReward(string data, ...同 6 个 Action)
 *        RVA 0x3BDA06C  argc=7
 *
 * 开免广告时：跳过 orig（不发播放请求），按"广告正常播完"的顺序补齐回调 ——
 *   onAdShowSuccess（广告开始）→ success（发奖）→ OnAdClosed（广告结束）。
 * 每个 InvokeAction 内部都套 RunGuarded，回调里踩空只会被吞掉并记日志，不会带走进程。 */
typedef void (*MRSDK_ShowReward6_t)(void* self, void* success, void* fail,
                                    void* onShow, void* onShowFailed,
                                    void* onClicked, void* onClosed, void* method);
static MRSDK_ShowReward6_t g_orig_MRSDK_ShowReward6 = nullptr;
static int s_tr_MRSDK_ShowReward6 = 0;
static void Hooked_MRSDK_ShowReward6(void* self, void* success, void* fail,
                                     void* onShow, void* onShowFailed,
                                     void* onClicked, void* onClosed, void* method) {
    if (g_reenter.load() || !g_noad.load()) {
        if (g_orig_MRSDK_ShowReward6)
            g_orig_MRSDK_ShowReward6(self, success, fail, onShow, onShowFailed,
                                     onClicked, onClosed, method);
        return;
    }
    LOGI(TPL_LOG " ad skipped (MarSDKManager.ShowReward/6) → invoke callbacks");
    InvokeAction(onShow);
    InvokeAction(success);
    InvokeAction(onClosed);
}                                           // RVA 0x3BD1B90

typedef void (*MRSDK_ShowReward7_t)(void* self, void* data, void* success, void* fail,
                                    void* onShow, void* onShowFailed,
                                    void* onClicked, void* onClosed, void* method);
static MRSDK_ShowReward7_t g_orig_MRSDK_ShowReward7 = nullptr;
static int s_tr_MRSDK_ShowReward7 = 0;
static void Hooked_MRSDK_ShowReward7(void* self, void* data, void* success, void* fail,
                                     void* onShow, void* onShowFailed,
                                     void* onClicked, void* onClosed, void* method) {
    if (g_reenter.load() || !g_noad.load()) {
        if (g_orig_MRSDK_ShowReward7)
            g_orig_MRSDK_ShowReward7(self, data, success, fail, onShow, onShowFailed,
                                     onClicked, onClosed, method);
        return;
    }
    LOGI(TPL_LOG " ad skipped (MarSDKManager.ShowReward/7) → invoke callbacks");
    InvokeAction(onShow);
    InvokeAction(success);
    InvokeAction(onClosed);
}                                           // RVA 0x3BDA06C

/* --- 8. 解锁全角色 ---------------------------------------------------- */
/* ★ 真门禁是 LoadPlayerUnlock(CharacterName) 0x390BB38（IsCharacterUnlockedForPurchase
 *   0x390BBCC 只是外壳，尾部 bl #0x390bb38）。v2 只 hook 外壳 ⇒ 用户实测"没效果"。
 *   现在：谓词恒 true 的同时调 SavePlayerUnlock 真落库（见 ⑤-A 节）。 */
typedef bool (*DC_LoadPlayerUnlock_t)(void* self, int character, void* method);
static DC_LoadPlayerUnlock_t g_orig_DC_LoadPlayerUnlock = nullptr;
static bool Hooked_DC_LoadPlayerUnlock(void* self, int character, void* method) {
    bool orig = g_orig_DC_LoadPlayerUnlock
                    ? g_orig_DC_LoadPlayerUnlock(self, character, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_char.load()) return orig;
    if (MemoFirst(0, character)) {
        g_reenter.store(true);
        CallVoid2I(ClassCached("DataController"), "SavePlayerUnlock", self, character, 0);
        g_reenter.store(false);
    }
    return true;
}                                                                  // RVA 0x390BB38

JFQS_DEF_BOOL2(DC_IsCharacterUnlockedForPurchase, g_char.load())  // 0x390BBCC
JFQS_DEF_BOOL0(DC_IsAllCharacterOwned,            g_char.load())  // 0x390C0B8

/* --- 9. 解锁全皮肤 ---------------------------------------------------- */
typedef bool (*DC_LoadPlayerSkinUnlock_t)(void* self, int character, int skinID,
                                          void* method);
static DC_LoadPlayerSkinUnlock_t g_orig_DC_LoadPlayerSkinUnlock = nullptr;
static bool Hooked_DC_LoadPlayerSkinUnlock(void* self, int character, int skinID,
                                           void* method) {
    bool orig = g_orig_DC_LoadPlayerSkinUnlock
                    ? g_orig_DC_LoadPlayerSkinUnlock(self, character, skinID, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_skin.load()) return orig;
    if (MemoFirst(1, character * 64 + (skinID & 63))) {
        g_reenter.store(true);
        CallVoid2I(ClassCached("DataController"), "SavePlayerSkinUnlock",
                   self, character, skinID);
        g_reenter.store(false);
    }
    return true;
}                                                                  // RVA 0x390C4EC

typedef bool (*DC_LoadLobbySkinUnlock_t)(void* self, int lobbySkin, void* method);
static DC_LoadLobbySkinUnlock_t g_orig_DC_LoadLobbySkinUnlock = nullptr;
static bool Hooked_DC_LoadLobbySkinUnlock(void* self, int lobbySkin, void* method) {
    bool orig = g_orig_DC_LoadLobbySkinUnlock
                    ? g_orig_DC_LoadLobbySkinUnlock(self, lobbySkin, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_skin.load()) return orig;
    if (MemoFirst(2, lobbySkin)) {
        g_reenter.store(true);
        CallVoid1(ClassCached("DataController"), "SaveLobbySkinUnlock", self, lobbySkin);
        g_reenter.store(false);
    }
    return true;
}                                                                  // RVA 0x390C7FC

/* --- 10. 解锁全武器 --------------------------------------------------- */
typedef bool (*DC_LoadPlayerWeaponUnlock_t)(void* self, int character, int weaponID,
                                            void* method);
static DC_LoadPlayerWeaponUnlock_t g_orig_DC_LoadPlayerWeaponUnlock = nullptr;
static bool Hooked_DC_LoadPlayerWeaponUnlock(void* self, int character, int weaponID,
                                             void* method) {
    bool orig = g_orig_DC_LoadPlayerWeaponUnlock
                    ? g_orig_DC_LoadPlayerWeaponUnlock(self, character, weaponID, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_weapon.load()) return orig;
    if (MemoFirst(3, character * 256 + (weaponID & 255))) {
        g_reenter.store(true);
        CallVoid2I(ClassCached("DataController"), "SavePlayerWeaponUnlock",
                   self, character, weaponID);
        g_reenter.store(false);
    }
    return true;
}                                                                  // RVA 0x38FE118

/* --- 11. 解锁全宠物 --------------------------------------------------- */
/* ★ 用户实测 bug：v2 只让 LoadPetUnlock 恒返 true（撒谎、不写档）⇒ 装备后宠物 ID
 *   落进存档，重启关闭功能 → "拥有集合里没有、存档却引用" → 弹「尚未拥有该宠物」
 *   并卡死 UI。现调游戏自己的 SavePetUnlock(petID) 真落库（DataController
 *   内部即 petUnlockData HashSet<int>.Add + SavePetUnlockData）。 */
typedef bool (*DC_LoadPetUnlock_t)(void* self, int petID, void* method);
static DC_LoadPetUnlock_t g_orig_DC_LoadPetUnlock = nullptr;
static bool Hooked_DC_LoadPetUnlock(void* self, int petID, void* method) {
    bool orig = g_orig_DC_LoadPetUnlock
                    ? g_orig_DC_LoadPetUnlock(self, petID, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_pet.load()) return orig;
    if (MemoFirst(4, petID)) {
        g_reenter.store(true);
        CallVoid1(ClassCached("DataController"), "SavePetUnlock", self, petID);
        g_reenter.store(false);
    }
    return true;
}                                                                  // RVA 0x390B060

/* --- 12. 解锁全神器 --------------------------------------------------- */
JFQS_DEF_BOOL3(AM_CheckHaveArtifact,    g_artifact.load())        // 0x3404990
JFQS_DEF_BOOL2(AM_CheckHaveArtifactAll, g_artifact.load())        // 0x33F6EA8

/* static 方法：签名不含 this */
typedef bool (*AM_GetIsDefaultUnlockArtifact_t)(int id, void* method);
static AM_GetIsDefaultUnlockArtifact_t g_orig_AM_GetIsDefaultUnlockArtifact = nullptr;
static bool Hooked_AM_GetIsDefaultUnlockArtifact(int id, void* method) {
    bool orig = g_orig_AM_GetIsDefaultUnlockArtifact
                    ? g_orig_AM_GetIsDefaultUnlockArtifact(id, method)
                    : false;
    if (g_reenter.load()) return orig;
    if (!g_artifact.load()) return orig;
    return true;
}                                                                  // RVA 0x340FB54

/* --- 13. 解锁全部技能 ------------------------------------------------- */
JFQS_DEF_BOOL1(UM_UnlockSkillsCheck, g_skillUnlock.load())        // 0x3A39380
/* CheckUnlock 另有 (UnlockItems,int) argc=2 重载 ⇒ 靠 argc 消歧取 argc=1。
 * 注：这是通用解锁判定，可能连带解锁神器 —— 两者都是解锁开关，已接受。 */
/* v70.0.4: cmp w1,#0; cset w0,eq; ret (12B), next method at +12 => 4B branch only. */
static bool Hooked_Tiny_UM_CheckUnlock(void* self, int info, void* method) {
    (void)self; (void)method; return g_skillUnlock.load() || info == 0;
}

/* --- 14. 解锁协同 ----------------------------------------------------- */
JFQS_DEF_BOOL1(SYN_CheckHaveSynergy,            g_synergy.load()) // 0x3837178
JFQS_DEF_BOOL1(SYN_CheckUseSynergy,             g_synergy.load()) // 0x3835FB0
JFQS_DEF_BOOL1(SYN_CheckHaveItemSynergy,        g_synergy.load()) // 0x383729C
JFQS_DEF_BOOL1(SYN_CheckCanObtainSynergyBySkill,g_synergy.load()) // 0x3837704

/* --- 15. 百分百改造成功 ----------------------------------------------- */
/* StatueofEnhancement.GetChance() = base + slope * level（0..1 概率）
 * hook 返 1.0f ⇒ 必成。
 * 死路备忘：ArtifactManager.UpgradeChance() @ 0x34010A4 是死桩
 *          （fmov s0,wzr; mov x0,xzr; ret 恒返 false），不是目标。 */
JFQS_DEF_FCONST0(SOE_GetChance, g_statue.load(), 1.0f)            // 0x38AE260

/* 槽表：全部按名挂载（rva=0），ns 全空。一 slot 一具体方法，
 * 禁止 hook 共享 invoke 入口。 */
const HookSlot kSlots[] = {
    /* 1  伤害倍率 */
    {"PA_GetNormalAttackDamage",    0, 0, "", "PlayerAttackColl",   "GetNormalAttackDamage",     0, (void*)Hooked_PA_GetNormalAttackDamage,    (void**)&g_orig_PA_GetNormalAttackDamage},
    {"Proj_GetNormalAttackDamage",  0, 0, "", "CharacterProjectile","GetNormalAttackDamage",     0, (void*)Hooked_Proj_GetNormalAttackDamage,  (void**)&g_orig_Proj_GetNormalAttackDamage},
    /* 2  无敌 */
    {"PD_TakeDamage",               0, 0, "", "PlayerData",         "TakeDamage",                2, (void*)Hooked_PD_TakeDamage,               (void**)&g_orig_PD_TakeDamage},
    /* 3  无限货币 */
    {"DC_LoadGem",                  0, 0, "", "DataController",     "LoadGem",                   0, (void*)Hooked_DC_LoadGem,                  (void**)&g_orig_DC_LoadGem},
    {"DC_LoadSoulStone",            0, 0, "", "DataController",     "LoadSoulStone",             0, (void*)Hooked_DC_LoadSoulStone,            (void**)&g_orig_DC_LoadSoulStone},
    {"DC_LoadPrayerStone",          0, 0, "", "DataController",     "LoadPrayerStone",           0, (void*)Hooked_DC_LoadPrayerStone,          (void**)&g_orig_DC_LoadPrayerStone},
    {"DC_LoadBreachStone",          0, 0, "", "DataController",     "LoadBreachStone",           0, (void*)Hooked_DC_LoadBreachStone,          (void**)&g_orig_DC_LoadBreachStone},
    {"DC_LoadMileagePoint",         0, 0, "", "DataController",     "LoadMileagePoint",          0, (void*)Hooked_DC_LoadMileagePoint,         (void**)&g_orig_DC_LoadMileagePoint},
    {"PD_UseGold",                  0, 0, "", "PlayerData",         "UseGold",                   1, (void*)Hooked_PD_UseGold,                  (void**)&g_orig_PD_UseGold},
    /* 4  移动速度 */
    {"PM_GetMoveSpeedPower",        0, 0, "", "PlayerMovement",     "GetMoveSpeedPower",         0, (void*)Hooked_PM_GetMoveSpeedPower,        (void**)&g_orig_PM_GetMoveSpeedPower},
    /* 5  技能无限 */
    {"PSM_CheckMainSkillAble",      0, 0, "", "PlayerSkillManager", "CheckMainSkillAble",        0, (void*)Hooked_PSM_CheckMainSkillAble,      (void**)&g_orig_PSM_CheckMainSkillAble},
    {"PSM_CheckCanAllSkill",        0, 0, "", "PlayerSkillManager", "CheckCanAllSkill",          0, (void*)Hooked_PSM_CheckCanAllSkill,        (void**)&g_orig_PSM_CheckCanAllSkill},
    {"PSM_CheckCanSubSkillByCoolTime",0,0,"", "PlayerSkillManager", "CheckCanSubSkillByCoolTime",0, (void*)Hooked_PSM_CheckCanSubSkillByCoolTime,(void**)&g_orig_PSM_CheckCanSubSkillByCoolTime},
    {"PSM_CheckCanSubSkill",        0, 0, "", "PlayerSkillManager", "CheckCanSubSkill",          0, (void*)Hooked_PSM_CheckCanSubSkill,        (void**)&g_orig_PSM_CheckCanSubSkill},
    {"PSM_CheckCanAttackSkill",     0, 0, "", "PlayerSkillManager", "CheckCanAttackSkill",       0, (void*)Hooked_PSM_CheckCanAttackSkill,     (void**)&g_orig_PSM_CheckCanAttackSkill},
    {"PSM_CheckCanBuffSkill",       0, 0, "", "PlayerSkillManager", "CheckCanBuffSkill",         0, (void*)Hooked_PSM_CheckCanBuffSkill,       (void**)&g_orig_PSM_CheckCanBuffSkill},
    {"PSM_CheckSkillReady",         0, 0, "", "PlayerSkillManager", "CheckSkillReady",           1, (void*)Hooked_PSM_CheckSkillReady,         (void**)&g_orig_PSM_CheckSkillReady},
    {"SM_SkillCoolTime",            0, 0, "", "SkillManager",       "SkillCoolTime",             3, (void*)Hooked_SM_SkillCoolTime,            (void**)&g_orig_SM_SkillCoolTime},
    {"SM_SkillCoolTimeRealtime",    0, 0, "", "SkillManager",       "SkillCoolTimeRealtime",     3, (void*)Hooked_SM_SkillCoolTimeRealtime,    (void**)&g_orig_SM_SkillCoolTimeRealtime},
    {"PSM_CheckCanSubSkillByAttack",0, 0, "", "PlayerSkillManager", "CheckCanSubSkillByAttack",  0, (void*)Hooked_PSM_CheckCanSubSkillByAttack,(void**)&g_orig_PSM_CheckCanSubSkillByAttack},
    {"PSM_CheckUse",                0, 0, "", "PlayerSkillManager", "CheckUse",                  1, (void*)Hooked_PSM_CheckUse,                (void**)&g_orig_PSM_CheckUse},
    /* 5b 武器技能冷却（v5 追加，见第 5 节注释） */
{"PM_get_WeaponSkillCoolTime",  0, 0, "", "PlayerMovement",     "get_WeaponSkillCoolTime",   0, (void*)Hooked_Tiny_PM_getWeaponSkillCoolTime,  nullptr, true},
    {"PM_GetWeaponSkillCoolTime",   0, 0, "", "PlayerMovement",     "GetWeaponSkillCoolTime",    0, (void*)Hooked_PM_GetWeaponSkillCoolTime,   (void**)&g_orig_PM_GetWeaponSkillCoolTime},
    {"WS_GetWeaponSkillCoolTime",   0, 0, "", "WeaponSkill",        "GetWeaponSkillCoolTime",    0, (void*)Hooked_WS_GetWeaponSkillCoolTime,   (void**)&g_orig_WS_GetWeaponSkillCoolTime},
    {"CIS_GetWeaponSkillCoolTime",  0, 0, "", "CharacterInfoSelector","GetWeaponSkillCoolTime",  0, (void*)Hooked_CIS_GetWeaponSkillCoolTime,  (void**)&g_orig_CIS_GetWeaponSkillCoolTime},
    {"HR_GetWeaponSkillCoolTimeFillAmount",0,0,"","HighRollerScript","GetWeaponSkillCoolTimeFillAmount",0,(void*)Hooked_HR_GetWeaponSkillCoolTimeFillAmount,(void**)&g_orig_HR_GetWeaponSkillCoolTimeFillAmount},
{"SUM_get_WeaponSkillCoolTime", 0, 0, "", "SummonerScript",     "get_WeaponSkillCoolTime",   0, (void*)Hooked_Tiny_SUM_getWeaponSkillCoolTime, nullptr, true},
    {"SUM_GetWeaponSkillCoolTime",  0, 0, "", "SummonerScript",     "GetWeaponSkillCoolTime",    0, (void*)Hooked_SUM_GetWeaponSkillCoolTime,  (void**)&g_orig_SUM_GetWeaponSkillCoolTime},
    /* 5c 武器技能冷却写入点：v5 已改为真拦截（[this+0x588] 归零，跳过 orig） */
    {"PM_SetWeaponSkillCoolTime",   0, 0, "", "PlayerMovement",     "SetWeaponSkillCoolTime",    1, (void*)Hooked_PM_SetWeaponSkillCoolTime,   (void**)&g_orig_PM_SetWeaponSkillCoolTime},
    {"PM_SetPlusWeaponSkillCoolTime",0,0, "", "PlayerMovement",     "SetPlusWeaponSkillCoolTime",1, (void*)Hooked_PM_SetPlusWeaponSkillCoolTime,(void**)&g_orig_PM_SetPlusWeaponSkillCoolTime},
    /* 6  无限跳跃（v5 定案：只改数量上限；CanMoreJump/CheckCanJump/PlayerJumpCooltime 已移除） */
    {"PM_GetMaxMoreJumpCount",      0, 0, "", "PlayerMovement",     "GetMaxMoreJumpCount",       0, (void*)Hooked_PM_GetMaxMoreJumpCount,      (void**)&g_orig_PM_GetMaxMoreJumpCount},
    /* 7  免广告 */
    {"GS_IsNoAd",                   0, 0, "", "GameSetting",        "IsNoAd",                    0, (void*)Hooked_GS_IsNoAd,                   (void**)&g_orig_GS_IsNoAd},
    {"DC_LoadRemoveAds",            0, 0, "", "DataController",     "LoadRemoveAds",             0, (void*)Hooked_DC_LoadRemoveAds,            (void**)&g_orig_DC_LoadRemoveAds},
    {"ADX_ShowRewardedAd",          0, 0, "", "ADXManager",         "ShowRewardedAd",            1, (void*)Hooked_ADX_ShowRewardedAd,          (void**)&g_orig_ADX_ShowRewardedAd},
    {"ADX_ShowInterstitialAd",      0, 0, "", "ADXManager",         "ShowInterstitialAd",        1, (void*)Hooked_ADX_ShowInterstitialAd,      (void**)&g_orig_ADX_ShowInterstitialAd},
    /* 7b 真广告桥（v5 追加，见第 7 节注释） */
    {"MRSDK_ShowReward6",           0, 0, "MarSDK", "MarSDKManager",      "ShowReward",                6, (void*)Hooked_MRSDK_ShowReward6,           (void**)&g_orig_MRSDK_ShowReward6},
    {"MRSDK_ShowReward7",           0, 0, "MarSDK", "MarSDKManager",      "ShowReward",                7, (void*)Hooked_MRSDK_ShowReward7,           (void**)&g_orig_MRSDK_ShowReward7},
    /* 8  解锁全角色 */
    {"DC_LoadPlayerUnlock",         0, 0, "", "DataController",     "LoadPlayerUnlock",          1, (void*)Hooked_DC_LoadPlayerUnlock,         (void**)&g_orig_DC_LoadPlayerUnlock},
    {"DC_IsCharacterUnlockedForPurchase",0,0,"","DataController",   "IsCharacterUnlockedForPurchase",2,(void*)Hooked_DC_IsCharacterUnlockedForPurchase,(void**)&g_orig_DC_IsCharacterUnlockedForPurchase},
    {"DC_IsAllCharacterOwned",      0, 0, "", "DataController",     "IsAllCharacterOwned",       0, (void*)Hooked_DC_IsAllCharacterOwned,      (void**)&g_orig_DC_IsAllCharacterOwned},
    /* 9  解锁全皮肤 */
    {"DC_LoadPlayerSkinUnlock",     0, 0, "", "DataController",     "LoadPlayerSkinUnlock",      2, (void*)Hooked_DC_LoadPlayerSkinUnlock,     (void**)&g_orig_DC_LoadPlayerSkinUnlock},
    {"DC_LoadLobbySkinUnlock",      0, 0, "", "DataController",     "LoadLobbySkinUnlock",       1, (void*)Hooked_DC_LoadLobbySkinUnlock,      (void**)&g_orig_DC_LoadLobbySkinUnlock},
    /* 10 解锁全武器 */
    {"DC_LoadPlayerWeaponUnlock",   0, 0, "", "DataController",     "LoadPlayerWeaponUnlock",    2, (void*)Hooked_DC_LoadPlayerWeaponUnlock,   (void**)&g_orig_DC_LoadPlayerWeaponUnlock},
    /* 11 解锁全宠物 */
    {"DC_LoadPetUnlock",            0, 0, "", "DataController",     "LoadPetUnlock",             1, (void*)Hooked_DC_LoadPetUnlock,            (void**)&g_orig_DC_LoadPetUnlock},
    /* 12 解锁全神器 */
    {"AM_CheckHaveArtifact",        0, 0, "", "ArtifactManager",    "CheckHaveArtifact",         3, (void*)Hooked_AM_CheckHaveArtifact,        (void**)&g_orig_AM_CheckHaveArtifact},
    {"AM_CheckHaveArtifactAll",     0, 0, "", "ArtifactManager",    "CheckHaveArtifactAll",      2, (void*)Hooked_AM_CheckHaveArtifactAll,     (void**)&g_orig_AM_CheckHaveArtifactAll},
    {"AM_GetIsDefaultUnlockArtifact",0,0, "", "ArtifactManager",    "GetIsDefaultUnlockArtifact",1, (void*)Hooked_AM_GetIsDefaultUnlockArtifact,(void**)&g_orig_AM_GetIsDefaultUnlockArtifact},
    /* 13 解锁全部技能 */
    {"UM_UnlockSkillsCheck",        0, 0, "", "UnlockManager",      "UnlockSkillsCheck",         1, (void*)Hooked_UM_UnlockSkillsCheck,        (void**)&g_orig_UM_UnlockSkillsCheck},
{"UM_CheckUnlock",              0, 0, "", "UnlockManager",      "CheckUnlock",               1, (void*)Hooked_Tiny_UM_CheckUnlock,         nullptr, true},
    /* 14 解锁协同 */
    {"SYN_CheckHaveSynergy",        0, 0, "", "SynergyManager",     "CheckHaveSynergy",          1, (void*)Hooked_SYN_CheckHaveSynergy,        (void**)&g_orig_SYN_CheckHaveSynergy},
    {"SYN_CheckUseSynergy",         0, 0, "", "SynergyManager",     "CheckUseSynergy",           1, (void*)Hooked_SYN_CheckUseSynergy,         (void**)&g_orig_SYN_CheckUseSynergy},
    {"SYN_CheckHaveItemSynergy",    0, 0, "", "SynergyManager",     "CheckHaveItemSynergy",      1, (void*)Hooked_SYN_CheckHaveItemSynergy,    (void**)&g_orig_SYN_CheckHaveItemSynergy},
    {"SYN_CheckCanObtainSynergyBySkill",0,0,"","SynergyManager",    "CheckCanObtainSynergyBySkill",1,(void*)Hooked_SYN_CheckCanObtainSynergyBySkill,(void**)&g_orig_SYN_CheckCanObtainSynergyBySkill},
    /* 15 百分百改造成功 */
    {"SOE_GetChance",               0, 0, "", "StatueofEnhancement","GetChance",                 0, (void*)Hooked_SOE_GetChance,               (void**)&g_orig_SOE_GetChance},
};


static const int kSlotsCount = static_cast<int>(sizeof(kSlots) / sizeof(kSlots[0]));

static int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool AnyFeatureOn() {
    return g_dmgMul.load() > 1 || g_moveMul.load() > 1 || g_inv.load() || g_money.load() || g_skill.load()
        || g_jump.load() || g_noad.load() || g_char.load() || g_skin.load() || g_weapon.load()
        || g_pet.load() || g_artifact.load() || g_skillUnlock.load() || g_synergy.load() || g_statue.load();
}

/* 只在 g_installMutex 保护下调用；成功槽位由 g_slotDone 记忆，重试不二次 Dobby。 */
static int InstallBattleHooks() {
    int ok = 0, dead = 0;
    for (int i = 0; i < kSlotsCount && i < kSlotsMax; ++i) {
        if (g_slotDead[i]) { ++dead; continue; }
        if (HookSlotInstall(i)) { ++ok; }
        else if (g_lastFatal) { g_slotDead[i] = true; LOGW(TPL_LOG " slot[%d] %s disabled after fatal signal", i, kSlots[i].tag); }
    }
    if (dead > 0) LOGW(TPL_LOG " install pass ok=%d dead=%d/%d", ok, dead, kSlotsCount);
    if (ok > 0) g_anyHooked.store(true);
    return ok;
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!AnyFeatureOn()) return; /* 全关：不安装任何 hook */
    if (g_installedCount.load() >= kSlotsCount) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_installedCount.load() >= kSlotsCount) return;
    int n = InstallBattleHooks();
    g_installedCount.store(n);
    if (n >= kSlotsCount) LOGI(TPL_LOG " install pass ok=%d/%d", n, kSlotsCount);
}

static bool IsLibraryMapped() {
    FILE* fp = fopen("/proc/self/maps", "r"); if (!fp) return false;
    char line[512]; bool found = false;
    while (fgets(line, sizeof(line), fp)) { if (strstr(line, kTargetLib)) { found = true; break; } }
    fclose(fp); return found;
}

static void* WorkerThread(void*) {
    while (!IsLibraryMapped()) usleep(5000);
    g_libReady.store(true);
    usleep(2000 * 1000); /* 等 Unity/IL2CPP 元数据与程序集完成初始化 */
    LOGI(TPL_LOG " libil2cpp mapped; lazy hooks armed");
    while (true) {
        if (AnyFeatureOn() && g_installedCount.load() < kSlotsCount) SyncHooks();
        usleep(250 * 1000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th; if (pthread_create(&th, nullptr, WorkerThread, nullptr) == 0) pthread_detach(th);
    }
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_jfqs_JfqsHooks_nativeSync(JNIEnv* env, jclass cls,
        jint damage, jint move, jint inv, jint money, jint skill, jint jump, jint noAd,
        jint chr, jint skin, jint weapon, jint pet, jint artifact, jint unlockSkill,
        jint synergy, jint enhance) {
    (void)env; (void)cls;
    int d = ClampInt((int)damage, 1, 100);
    int m = ClampInt((int)move, 1, 20);
    g_dmgMul.store(d); g_moveMul.store(m);
    g_inv.store(inv != 0); g_money.store(money != 0); g_skill.store(skill != 0); g_jump.store(jump != 0);
    g_noad.store(noAd != 0); g_char.store(chr != 0); g_skin.store(skin != 0); g_weapon.store(weapon != 0);
    g_pet.store(pet != 0); g_artifact.store(artifact != 0); g_skillUnlock.store(unlockSkill != 0);
    g_synergy.store(synergy != 0); g_statue.store(enhance != 0);
    SyncHooks();
    LOGI(TPL_LOG " state dmg=%d move=%d inv=%d money=%d skill=%d jump=%d noad=%d char=%d skin=%d weapon=%d pet=%d artifact=%d unlockskill=%d synergy=%d enhance=%d",
         d, m, g_inv.load()?1:0, g_money.load()?1:0, g_skill.load()?1:0, g_jump.load()?1:0, g_noad.load()?1:0,
         g_char.load()?1:0, g_skin.load()?1:0, g_weapon.load()?1:0, g_pet.load()?1:0, g_artifact.load()?1:0,
         g_skillUnlock.load()?1:0, g_synergy.load()?1:0, g_statue.load()?1:0);
}
