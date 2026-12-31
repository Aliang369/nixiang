/* ================================================================
 * 跑跑卡丁车 1.48.2 定制2 (com.tencent.tmgp.WePop) — 新 mod-menu 私有 hook
 * 仅本机玩家自己的车加速：正常车速 / 氮气加速（1.00–2.00，默认 1.00）
 * + 氮气延长：每次本机氮气触发时在游戏原本持续时间上一次性追加 0.00–5.00 秒。
 *
 * 生效链路（1.48.2 实测）：
 *   本机主车实际类 CKartrideModel（KartBase 派生），KartBase.m_dynModel(+0x60)
 *   指向本车 KartDynModel_Cpp 组件；该组件的逐帧物理入口是 libil2cpp.so
 *   RVA 0x2bb5ac4（x0=dyn 组件, s0=curTime, s1=deltaTime）→ native
 *   libWePopDynCpp.so DynModel_InteralCall::UpdateDynModel。
 *   只对本机主车 m_dynModel 对应调用把 deltaTime 乘有效倍率；其他车、全局时间原样。
 *   氮气状态由本机 KartBase.get_IsInN2OBoost() 选档，不叠乘。
 *   氮气延长挂 KartDynModel.SetBoost(kind,time,effType)：orig 返回成功后，若为本机 dyn
 *   且 kind 属于 BoostKindUtil.IsInN2OBoost 集合，则把 [dyn+0xe4]（BoostLeftTime）一次性加 X 秒。
 *   不写 Time.timeScale，不改全局 Time.get_deltaTime。
 * ================================================================ */
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <unistd.h>
#include "Dobby/dobby.h"
#include "Includes/SecStrings.hpp"
#include "Unity/Il2CppApi.h"

#define P_LOG "[Ppkdc2]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, P_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, P_LOG, __VA_ARGS__)

static const char* kLib = "libil2cpp.so";
static const char* kLibDyn = "libWePopDynCpp.so";
static const uintptr_t kRvaManagedDynTick = 0x2bb5ac4;
static const uint8_t kSigManagedDynTick[4] = {0xe9, 0x23, 0xbd, 0x6d};
/* libWePopDynCpp.so 原生 KartDynModel 的 SetBoost（N2O 实际走 KartN2OMgr_Cpp -> 原生 ReleaseNitrogen -> 此处）。 */
static const uintptr_t kRvaNativeDynSetBoost = 0x295c0;
static const uint8_t kSigNativeDynSetBoost[4] = {0xe9, 0x23, 0xbc, 0x6d};
static const size_t kOffKartBaseDynModel = 0x60;
static const size_t kOffKartSysMainKart = 0x70;
static const size_t kOffKartData = 0x238;
static const size_t kOffKartDataCarType = 0x14;
static const size_t kOffKartDataIndex = 0x1C;
static const int kEKartTypeMyKart = 0;
static const size_t kOffDynBoostKind = 0xe0;      /* KartDynModel.BoostKind */
static const size_t kOffDynBoostLeftTime = 0xe4;  /* KartDynModel.BoostLeftTime (float) */
static const size_t kOffDynNativePtr = 0x570;     /* KartDynModel_Cpp.m_Ptr -> 原生 dyn 对象 */
static const size_t kOffNativeDynState = 0x18;    /* 原生 dyn -> mDStates (C# dyn+0xd0) */
static const size_t kOffNativeStateBoostLeft = 0x14; /* mDStates+0x14 = C# dyn+0xe4 */

static std::atomic<int> g_normal{100};
static std::atomic<int> g_nitro{100};
static std::atomic<int> g_extendHundredths{0};    /* 氮气延长：百分之一秒，0..500 */
static std::atomic<void*> g_localKart{nullptr};
static std::atomic<void*> g_localDyn{nullptr};
static std::atomic<void*> g_localNativeDyn{nullptr};
static std::atomic<int> g_lastLogNitro{-1};

typedef bool (*GetBool_t)(void* self, void* method);
static GetBool_t g_getIsInN2OBoost = nullptr;
typedef void (*ManagedDynTick_t)(void* self, float curTime, float deltaTime, void* method);
static ManagedDynTick_t g_origManagedDynTick = nullptr;
typedef bool (*DynSetBoost_t)(void* self, int kind, float time, int effType, void* method);
static DynSetBoost_t g_origDynSetBoost = nullptr;
typedef bool (*NativeDynSetBoost_t)(void* self, int kind, float time, int effType);
static NativeDynSetBoost_t g_origNativeDynSetBoost = nullptr;
typedef void (*VoidSelf_t)(void* self, void* method);
static VoidSelf_t g_origKbSysUpd = nullptr;
typedef void* (*GetSystem_t)();
static GetSystem_t g_getKartSys = nullptr;

static bool EnsureApi() { return Il2Cpp::GetApi().Load(kLib); }

static void* FindClassNs(const char* ns, const char* name) {
    auto& api = Il2Cpp::GetApi();
    size_t n = 0;
    void** asms = api.Assemblies(&n);
    for (size_t i = 0; asms && i < n; ++i) {
        void* img = api.ImageOf(asms[i]);
        if (!img) continue;
        void* k = api.ClassFromName(img, ns, name);
        if (k) return k;
    }
    return nullptr;
}

static void* ResolveMethodByShortClass(const char* cls, const char* method, int argc) {
    if (!EnsureApi()) return nullptr;
    auto& api = Il2Cpp::GetApi();
    void* k = FindClassNs("", cls);
    if (!k) k = api.FindClassByShortName(cls);
    if (!k) return nullptr;
    void* mi = api.GetMethod(k, method, argc);
    if (!mi) return nullptr;
    void* fn = *reinterpret_cast<void**>(mi);
    return (fn && Il2Cpp::IsValidHeapPtr(fn)) ? fn : nullptr;
}

static uintptr_t ModuleBaseContains(const char* needle) {
    struct Ctx { const char* needle; uintptr_t base; } ctx{needle, 0};
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* c = static_cast<Ctx*>(data);
        if (info->dlpi_name && strstr(info->dlpi_name, c->needle)) { c->base = (uintptr_t)info->dlpi_addr; return 1; }
        return 0;
    }, &ctx);
    return ctx.base;
}

static bool IsLocalPlayerKart(void* kart) {
    if (!kart || !Il2Cpp::IsValidHeapPtr(kart)) return false;
    void* data = Il2Cpp::ReadPtr(kart, kOffKartData);
    if (!Il2Cpp::IsValidHeapPtr(data)) return false;
    if (Il2Cpp::ReadI32(data, kOffKartDataCarType) == kEKartTypeMyKart) return true;
    return false;
}

static void* GetMainKartSafe() {
    if (!g_getKartSys) {
        g_getKartSys = reinterpret_cast<GetSystem_t>(ResolveMethodByShortClass("GameSystemBase", "get_KartSys", 0));
        if (!g_getKartSys) return nullptr;
    }
    void* ks = g_getKartSys();
    if (!Il2Cpp::IsValidHeapPtr(ks)) return nullptr;
    void* mk = Il2Cpp::ReadPtr(ks, kOffKartSysMainKart);
    if (!mk || !Il2Cpp::IsValidHeapPtr(mk)) return nullptr;
    void* data = Il2Cpp::ReadPtr(mk, kOffKartData);
    return Il2Cpp::IsValidHeapPtr(data) ? mk : nullptr;
}

static bool ResolveNitroGetter() {
    if (g_getIsInN2OBoost) return true;
    auto& api = Il2Cpp::GetApi();
    void* fn = nullptr;
    void* kart = g_localKart.load();
    if (kart && api.object_class) {
        void* kls = api.object_class(kart);
        if (kls) {
            void* mi = api.GetMethod(kls, "get_IsInN2OBoost", 0);
            if (mi) fn = *reinterpret_cast<void**>(mi);
        }
    }
    if (!fn || !Il2Cpp::IsValidHeapPtr(fn)) {
        void* kb = FindClassNs("", "KartBase");
        if (!kb) kb = api.FindClassByShortName("KartBase");
        if (kb) {
            void* mi = api.GetMethod(kb, "get_IsInN2OBoost", 0);
            if (mi) fn = *reinterpret_cast<void**>(mi);
        }
    }
    if (fn && Il2Cpp::IsValidHeapPtr(fn)) {
        g_getIsInN2OBoost = reinterpret_cast<GetBool_t>(fn);
        LOGI("resolved get_IsInN2OBoost @%p", fn);
        return true;
    }
    return false;
}

static void RefreshLocalDynFromKart(void* self) {
    void* mk = GetMainKartSafe();
    bool local = mk ? (mk == self) : IsLocalPlayerKart(self);
    if (!local) return;
    void* dm = Il2Cpp::ReadPtr(self, kOffKartBaseDynModel);
    if (!dm || !Il2Cpp::IsValidHeapPtr(dm)) return;
    if (g_localDyn.load() != dm) LOGI("local kart=%p dyn=%p", self, dm);
    g_localKart.store(self);
    g_localDyn.store(dm);
}

static void Hooked_KbSysUpd(void* self, void* method) {
    if (!g_origKbSysUpd) return;
    RefreshLocalDynFromKart(self);
    g_origKbSysUpd(self, method);
}

static void Hooked_ManagedDynTick(void* self, float curTime, float deltaTime, void* method) {
    if (!g_origManagedDynTick) return;
    void* localDyn = g_localDyn.load();
    if (self && localDyn && self == localDyn) {
        void* nd = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + kOffDynNativePtr);
        if (nd) g_localNativeDyn.store(nd);
        int nm = g_normal.load();
        int nt = g_nitro.load();
        if (nm != 100 || nt != 100) {
            bool nitro = false;
            void* kart = g_localKart.load();
            if (kart && ResolveNitroGetter()) nitro = g_getIsInN2OBoost(kart, nullptr);
            int chosen = nitro ? nt : nm;
            if (chosen < 100) chosen = 100;
            if (chosen > 200) chosen = 200;
            if (chosen > 100 && deltaTime > 0.0f) {
                float mul = (float)chosen / 100.0f;
                float scaled = deltaTime * mul;
                if (scaled > 0.25f) scaled = 0.25f;
                int nit = nitro ? 1 : 0;
                if (g_lastLogNitro.exchange(nit) != nit) {
                    LOGI("DynTick scaled local=1 nitro=%d mul=%.2f dt=%.5f -> %.5f cur=%.4f", nit, (double)mul, (double)deltaTime, (double)scaled, (double)curTime);
                }
                g_origManagedDynTick(self, curTime, scaled, method);
                return;
            }
        }
    }
    g_origManagedDynTick(self, curTime, deltaTime, method);
}

static bool InstallManagedDynTickHook() {
    if (g_origManagedDynTick) return true;
    if (!EnsureApi()) return false;
    uintptr_t lb = ModuleBaseContains("libil2cpp.so");
    if (!lb) { LOGW("libil2cpp base not found"); return false; }
    void* fn = (void*)(lb + kRvaManagedDynTick);
    if (!Il2Cpp::IsReadableRange((uintptr_t)fn, 8)) { LOGW("DynTick unreadable @%p", fn); return false; }
    const uint8_t* p = reinterpret_cast<const uint8_t*>(fn);
    if (memcmp(p, kSigManagedDynTick, 4) != 0) {
        LOGW("DynTick signature mismatch %02x%02x%02x%02x @%p", p[0], p[1], p[2], p[3], fn);
        return false;
    }
    if (DobbyHook(fn, (void*)Hooked_ManagedDynTick, (void**)&g_origManagedDynTick) != 0) {
        LOGW("DobbyHook DynTick failed @%p", fn);
        return false;
    }
    LOGI("DynTick hooked @%p (rva 0x%lx)", fn, (unsigned long)kRvaManagedDynTick);
    return true;
}

static bool InstallSysUpdateHook() {
    if (g_origKbSysUpd) return true;
    if (!EnsureApi()) return false;
    auto& api = Il2Cpp::GetApi();
    void* kb = FindClassNs("", "KartBase");
    if (!kb) kb = api.FindClassByShortName("KartBase");
    if (!kb) { LOGW("KartBase class miss"); return false; }
    void* mi = api.GetMethod(kb, "SysUpdate", 0);
    if (!mi) { LOGW("KartBase.SysUpdate method miss"); return false; }
    void* fn = *reinterpret_cast<void**>(mi);
    if (!fn || !Il2Cpp::IsValidHeapPtr(fn)) { LOGW("KartBase.SysUpdate bad ptr %p", fn); return false; }
    if (DobbyHook(fn, (void*)Hooked_KbSysUpd, (void**)&g_origKbSysUpd) != 0) {
        LOGW("DobbyHook KartBase.SysUpdate failed @%p", fn);
        return false;
    }
    LOGI("KartBase.SysUpdate hooked @%p", fn);
    return true;
}

/* BoostKindUtil.IsInN2OBoost(kind) 1.48.2（RVA 0x28898c8）的判定集合：
 * mask 0x00F9F906 的位，或 (kind|1)==0x19；与游戏 KartBase.get_IsInN2OBoost 同口径。 */
static bool IsN2OKind(int kind) {
    if (kind >= 0 && kind < 32 && ((0x00F9F906u >> kind) & 1u)) return true;
    return (kind | 1) == 0x19;
}

/* KartDynModel.SetBoost(kind,time,effType)：orig 成功后读回 [self+0xe4]，一次性追加 X 秒。 */
static bool Hooked_DynSetBoost(void* self, int kind, float time, int effType, void* method) {
    if (!g_origDynSetBoost) return false;
    bool ok = g_origDynSetBoost(self, kind, time, effType, method);
    if (ok && self && self == g_localDyn.load() && IsN2OKind(kind)) {
        int hs = g_extendHundredths.load();
        if (hs > 0) {
            float* pLeft = reinterpret_cast<float*>(reinterpret_cast<char*>(self) + kOffDynBoostLeftTime);
            float before = *pLeft;
            if (before > 0.0f) {
                float add = (float)hs / 100.0f;
                *pLeft = before + add;
                LOGI("NitroExt apply kind=%d left %.3f -> %.3f add=%.2f", kind, (double)before, (double)*pLeft, (double)add);
            }
        }
    }
    return ok;
}

static bool InstallDynSetBoostHook() {
    if (g_origDynSetBoost) return true;
    if (!EnsureApi()) return false;
    auto& api = Il2Cpp::GetApi();
    void* kd = FindClassNs("", "KartDynModel");
    if (!kd) kd = api.FindClassByShortName("KartDynModel");
    if (!kd) { LOGW("KartDynModel class miss"); return false; }
    void* mi = api.GetMethod(kd, "SetBoost", 3);
    if (!mi) { LOGW("KartDynModel.SetBoost method miss"); return false; }
    void* fn = *reinterpret_cast<void**>(mi);
    if (!fn || !Il2Cpp::IsValidHeapPtr(fn)) { LOGW("KartDynModel.SetBoost bad ptr %p", fn); return false; }
    if (DobbyHook(fn, (void*)Hooked_DynSetBoost, (void**)&g_origDynSetBoost) != 0) {
        LOGW("DobbyHook KartDynModel.SetBoost failed @%p", fn);
        return false;
    }
    LOGI("KartDynModel.SetBoost hooked @%p", fn);
    return true;
}

/* 原生 boost setter：x0=原生 dyn, w1=kind, s0=time, w2=effType。orig 成功后把 mDStates+0x14 一次性加 X 秒。 */
static bool Hooked_NativeDynSetBoost(void* self, int kind, float time, int effType) {
    if (!g_origNativeDynSetBoost) return false;
    bool ok = g_origNativeDynSetBoost(self, kind, time, effType);
    if (ok && self && self == g_localNativeDyn.load() && IsN2OKind(kind)) {
        int hs = g_extendHundredths.load();
        if (hs > 0) {
            void* state = *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + kOffNativeDynState);
            if (state) {
                float* pLeft = reinterpret_cast<float*>(reinterpret_cast<char*>(state) + kOffNativeStateBoostLeft);
                float before = *pLeft;
                if (before > 0.0f) {
                    float add = (float)hs / 100.0f;
                    *pLeft = before + add;
                    LOGI("NitroExt apply native kind=%d left %.3f -> %.3f add=%.2f", kind, (double)before, (double)*pLeft, (double)add);
                }
            }
        }
    }
    return ok;
}

static bool InstallNativeDynSetBoostHook() {
    if (g_origNativeDynSetBoost) return true;
    uintptr_t base = ModuleBaseContains(kLibDyn);
    if (!base) { LOGW("libWePopDynCpp base not found"); return false; }
    void* fn = (void*)(base + kRvaNativeDynSetBoost);
    if (!Il2Cpp::IsReadableRange((uintptr_t)fn, 8)) { LOGW("NativeDynSetBoost unreadable @%p", fn); return false; }
    const uint8_t* p = reinterpret_cast<const uint8_t*>(fn);
    if (memcmp(p, kSigNativeDynSetBoost, 4) != 0) {
        LOGW("NativeDynSetBoost signature mismatch %02x%02x%02x%02x @%p", p[0], p[1], p[2], p[3], fn);
        return false;
    }
    if (DobbyHook(fn, (void*)Hooked_NativeDynSetBoost, (void**)&g_origNativeDynSetBoost) != 0) {
        LOGW("DobbyHook NativeDynSetBoost failed @%p", fn);
        return false;
    }
    LOGI("NativeDynSetBoost hooked @%p (rva 0x%lx)", fn, (unsigned long)kRvaNativeDynSetBoost);
    return true;
}

static bool InstallItemProbHooks();

extern "C" JNIEXPORT jboolean JNICALL
Java_com_starry_magic_ppkdc2_Ppkdc2Hooks_nativeInit(JNIEnv* env, jclass cls) {
    (void)env; (void)cls;
    if (!(g_origManagedDynTick && g_origKbSysUpd && g_origDynSetBoost && g_origNativeDynSetBoost)) {
        if (!EnsureApi()) { LOGW("nativeInit: il2cpp api not ready"); return JNI_FALSE; }
        bool dynOk = InstallManagedDynTickHook();
        bool sysOk = InstallSysUpdateHook();
        bool sbOk = InstallDynSetBoostHook();
        bool nbOk = InstallNativeDynSetBoostHook();
        if (!dynOk || !sysOk || !sbOk || !nbOk) {
            LOGW("nativeInit incomplete (dynTick=%d sysUpdate=%d dynSetBoost=%d nativeSetBoost=%d)", dynOk ? 1 : 0, sysOk ? 1 : 0, sbOk ? 1 : 0, nbOk ? 1 : 0);
            return JNI_FALSE;
        }
        LOGI("nativeInit -> 1");
    }
    if (!InstallItemProbHooks()) {
        LOGW("nativeInit: ItemProb hook pending, retry later");
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

/* ================================================================
 * 道具概率调整（正式功能）
 * 撞道具箱时客户端用 SendGetItemReq(kart, kart, 10000=RANDOM) 请求随机道具；
 * 本模块在请求发出前按菜单配置的概率权重抽选目标道具并替换第 3 个参数
 * （a3: 10000 -> 目标道具 ID），服务器按正常流程下发该道具并做槽位同步，
 * 不修改任何响应/槽位消息。未配置权重或抽中“回退原版”时保持原值 10000。
 * ================================================================ */
#define ITEMPROB_MAX 32
static std::mutex g_itemProbMu;
static int g_itemProbIds[ITEMPROB_MAX];
static int g_itemProbWeights[ITEMPROB_MAX];
static int g_itemProbCount = 0;
static uint32_t g_itemProbRng = 0;

static uint32_t ItemProbNextRand() {
    if (g_itemProbRng == 0) {
        g_itemProbRng = (uint32_t)time(nullptr) ^ ((uint32_t)getpid() << 16) ^ 0x9E3779B9u;
        if (g_itemProbRng == 0) g_itemProbRng = 0x1234567u;
    }
    uint32_t x = g_itemProbRng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g_itemProbRng = x;
    return x;
}

/* 绝对概率语义：总和>=100 按权重归一化必出一个配置道具；
 * 总和<100 时 r 取 0..99，落在 [0,total) 才出配置道具，否则返回 0=保留原版随机。 */
static int ItemProbPick() {
    int ids[ITEMPROB_MAX];
    int ws[ITEMPROB_MAX];
    int n = 0;
    {
        std::lock_guard<std::mutex> lk(g_itemProbMu);
        n = g_itemProbCount;
        for (int i = 0; i < n; ++i) { ids[i] = g_itemProbIds[i]; ws[i] = g_itemProbWeights[i]; }
    }
    if (n <= 0) return 0;
    int total = 0;
    for (int i = 0; i < n; ++i) if (ws[i] > 0) total += ws[i];
    if (total <= 0) return 0;
    int r;
    if (total >= 100) {
        r = (int)(ItemProbNextRand() % (uint32_t)total);
    } else {
        r = (int)(ItemProbNextRand() % 100u);
        if (r >= total) return 0;
    }
    int acc = 0;
    for (int i = 0; i < n; ++i) {
        if (ws[i] <= 0) continue;
        acc += ws[i];
        if (r < acc) return ids[i];
    }
    return 0;
}

typedef void* (*ItemReq_t)(void* self, void* a1, void* a2, void* a3, void* a4, void* method);
static ItemReq_t g_origItemReq = nullptr;

/* SendGetItemReq(kart, kart, itemType=10000): 本地玩家的请求把 RANDOM 换成本次抽中的道具 ID */
static void* Hooked_ItemReq(void* self, void* a1, void* a2, void* a3, void* a4, void* method) {
    void* local = g_localKart.load();
    int reqId = (int)(uintptr_t)a3;
    if (reqId == 10000 && local && (a1 == local || a2 == local)) {
        int pick = ItemProbPick();
        if (pick > 0) {
            a3 = (void*)(uintptr_t)pick;
            LOGI("[ItemProb] SendGetItemReq 10000 -> %d", pick);
        }
    }
    return ((ItemReq_t)g_origItemReq)(self, a1, a2, a3, a4, method);
}

static bool InstallItemProbHooks() {
    if (g_origItemReq) return true;
    if (!EnsureApi()) return false;
    void* fn = ResolveMethodByShortClass("ItemSyncNetProxy", "SendGetItemReq", 4);
    if (!fn) { LOGW("ItemProb: SendGetItemReq resolve miss"); return false; }
    if (DobbyHook(fn, (void*)Hooked_ItemReq, (void**)&g_origItemReq) != 0) {
        LOGW("ItemProb: DobbyHook SendGetItemReq failed @%p", fn);
        return false;
    }
    LOGI("ItemProb hooked SendGetItemReq @%p", fn);
    return true;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_ppkdc2_Ppkdc2Hooks_nativeSetItemProbs(JNIEnv* env, jclass cls, jintArray ids, jintArray weights) {
    (void)cls;
    if (!env) return;
    jsize n = ids ? env->GetArrayLength(ids) : 0;
    jsize m = weights ? env->GetArrayLength(weights) : 0;
    if (n > m) n = m;
    if (n < 0) n = 0;
    if (n > ITEMPROB_MAX) n = ITEMPROB_MAX;
    jint idBuf[ITEMPROB_MAX];
    jint wBuf[ITEMPROB_MAX];
    for (int i = 0; i < ITEMPROB_MAX; ++i) { idBuf[i] = 0; wBuf[i] = 0; }
    if (n > 0) {
        env->GetIntArrayRegion(ids, 0, n, idBuf);
        env->GetIntArrayRegion(weights, 0, n, wBuf);
        if (env->ExceptionCheck()) { env->ExceptionClear(); return; }
    }
    int count = 0;
    {
        std::lock_guard<std::mutex> lk(g_itemProbMu);
        for (int i = 0; i < n; ++i) {
            int id = idBuf[i];
            int w = wBuf[i];
            if (id <= 0 || w <= 0) continue;
            if (w > 100) w = 100;
            g_itemProbIds[count] = id;
            g_itemProbWeights[count] = w;
            ++count;
        }
        g_itemProbCount = count;
    }
    LOGI("[ItemProb] config count=%d", count);
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_ppkdc2_Ppkdc2Hooks_nativeSync(JNIEnv* env, jclass cls, jint normalHundredths, jint nitroHundredths, jint extendHundredths) {
    (void)env; (void)cls;
    int nm = normalHundredths < 100 ? 100 : (normalHundredths > 200 ? 200 : normalHundredths);
    int nt = nitroHundredths < 100 ? 100 : (nitroHundredths > 200 ? 200 : nitroHundredths);
    int ex = extendHundredths < 0 ? 0 : (extendHundredths > 500 ? 500 : extendHundredths);
    g_normal.store(nm);
    g_nitro.store(nt);
    g_extendHundredths.store(ex);
    g_lastLogNitro.store(-1);
    LOGI("state normal=%.2f nitro=%.2f extend=%.2f", nm / 100.0, nt / 100.0, ex / 100.0);
}
