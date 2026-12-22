/* ================================================================
 * 圣翼传说 定制1 (com.aiyue.wscq 7.8.16) — 新 mod-menu 私有 native hook
 *
 * 锚点 (file_off，libil2cpp.so md5 69f17ce963a6328cd85ccf4e56c3df52, va = file+0x4000):
 *   Enemy::GetHurt             0x1333638 insn 0xFC180FEA  伤害倍率/全屏扩散
 *   PlayerCtr::GetHurt         0x13F8734 insn 0xFC1A0FEA  玩家无敌
 *   PlayerCtr::FixedUpdate     0x13FA4B0 insn 0x6DBB23E9  帧序/临时难度还原
 *   EnemyCtr2::FixedUpdate     0x13B9EF8 insn 0x6DBA33ED  全屏活体登记
 *   Random.Range(int,int)      va 0x26B0E1C (file 0x26ACE1C) 转盘/宝石/3孔拦截
 *   转盘抽奖.抽奖                va 0x1385870 (file 0x1381870) 转盘上下文
 *   转盘抽奖.Start              va 0x1384D60 (file 0x1380D60) 探针读取奖励表
 * ================================================================ */
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <sys/time.h>
#include "dobby.h"

#define SYCS1_LOG "[Sycs1]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, SYCS1_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, SYCS1_LOG, __VA_ARGS__)

static const char* kLib = "libil2cpp.so";

/* ---------------- state ---------------- */
static std::atomic<int>   g_dmgMul{1};
static std::atomic<bool>  g_inv{false};
static std::atomic<bool>  g_aoe{false};
static std::atomic<bool>  g_gem{false};
static std::atomic<bool>  g_socket3{false};
static std::atomic<bool>  g_mapOn{false};
static std::atomic<bool>  g_fishAuto{false};
static std::atomic<bool>  g_fishRare{false};
static std::atomic<int>   g_pendingTeleport{-1};
static std::atomic<int>   g_rouletteSel{-1};
static std::atomic<bool>  g_libReady{false};
static std::atomic<uintptr_t> g_libBase{0};

/* socket3 临时抬高难度门槛字段（下一帧 FixedUpdate 还原） */
static void* g_savedCfg = nullptr;
static int   g_savedDiff[21];
static std::atomic<bool> g_diffDirty{false};

/* ---------------- /proc/self/maps helpers ---------------- */
static bool IsLibLine(const char* line, const char* lib) {
    const char* p = strstr(line, lib);
    if (!p) return false;
    if (p > line && p[-1] != '/') return false;
    const char* e = p + strlen(lib);
    return *e == 0 || *e == '\n' || *e == '\r' || *e == ' ' || *e == '\t';
}

static bool isLibraryLoaded() {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (IsLibLine(line, kLib) && strchr(line, '/')) { found = true; break; }
    }
    fclose(fp);
    return found;
}

static bool LibInfo(char* pathOut, size_t pathCap, uintptr_t* baseOut) {
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return false;
    char line[768];
    bool found = false;
    uintptr_t bestBase = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (!IsLibLine(line, kLib)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (off == 0 && !found) {
            const char* slash = strchr(line, '/');
            if (slash) {
                size_t n = strlen(slash);
                while (n > 0 && (slash[n - 1] == '\n' || slash[n - 1] == '\r' || slash[n - 1] == ' ')) n--;
                if (n >= pathCap) n = pathCap - 1;
                memcpy(pathOut, slash, n);
                pathOut[n] = 0;
            }
            bestBase = s;
            found = true;
        }
    }
    fclose(fp);
    if (found && baseOut) *baseOut = bestBase;
    return found;
}

static void* FileOffToVa(uintptr_t fileOff) {
    enum { kMaxSeg = 128 };
    struct Seg { uintptr_t s, e, off; char perm[8]; };
    Seg segs[kMaxSeg];
    int n = 0;
    FILE* fp = fopen("/proc/self/maps", "rt");
    if (!fp) return nullptr;
    char line[768];
    while (fgets(line, sizeof(line), fp)) {
        if (!IsLibLine(line, kLib)) continue;
        unsigned long start = 0, end = 0, off = 0;
        char perm[8] = {0};
        if (sscanf(line, "%lx-%lx %7s %lx", &start, &end, perm, &off) != 4) continue;
        if (end <= start || n >= kMaxSeg) continue;
        segs[n].s = start; segs[n].e = end; segs[n].off = off;
        memcpy(segs[n].perm, perm, 7); segs[n].perm[7] = 0;
        n++;
    }
    fclose(fp);
    if (n == 0) return nullptr;
    bool pref[kMaxSeg] = {};
    for (int i = 0; i < n; ) {
        int j = i;
        uintptr_t hi = segs[i].e;
        bool good = strchr(segs[i].perm, 'w') || strchr(segs[i].perm, 'x');
        while (j + 1 < n && segs[j + 1].s <= hi + 0x10000) {
            j++;
            if (segs[j].e > hi) hi = segs[j].e;
            if (strchr(segs[j].perm, 'w') || strchr(segs[j].perm, 'x')) good = true;
        }
        if (good) { for (int k = i; k <= j; k++) pref[k] = true; }
        i = j + 1;
    }
    void* pfX = nullptr; size_t pfXSpan = 0;
    void* pfAny = nullptr; size_t pfSpan = 0;
    void* anyX = nullptr; size_t anyXSpan = 0;
    void* any = nullptr; size_t anySpan = 0;
    for (int i = 0; i < n; i++) {
        if (segs[i].e <= segs[i].s) continue;
        if (fileOff < segs[i].off || fileOff - segs[i].off >= (uintptr_t)(segs[i].e - segs[i].s)) continue;
        const size_t span = (size_t)(segs[i].e - segs[i].s);
        void* cand = (void*)(segs[i].s + (fileOff - segs[i].off));
        const bool isX = strchr(segs[i].perm, 'x') != nullptr;
        if (pref[i]) {
            if (isX) { if (span > pfXSpan) { pfXSpan = span; pfX = cand; } }
            if (span > pfSpan) { pfSpan = span; pfAny = cand; }
        }
        if (isX) { if (span > anyXSpan) { anyXSpan = span; anyX = cand; } }
        if (span > anySpan) { anySpan = span; any = cand; }
    }
    if (pfX) return pfX;
    if (pfAny) return pfAny;
    if (anyX) return anyX;
    return any;
}

/* ---------------- readable pointer check (cached maps) ---------------- */
struct PermRange { uintptr_t s, e; char r; };
static std::vector<PermRange> g_ranges;
static std::atomic<long long> g_rangesAt{0};
static long long NowMs() { struct timeval tv; gettimeofday(&tv, nullptr); return (long long)tv.tv_sec * 1000LL + tv.tv_usec / 1000; }
static bool IsReadablePtr(void* p) {
    uintptr_t a = (uintptr_t)p;
    if (a < 0x10000ULL || a > 0x0000FFFFFFFFFFFFULL) return false;
    long long now = NowMs();
    if (now - g_rangesAt.load() > 1000 || g_ranges.empty()) {
        g_ranges.clear();
        FILE* fp = fopen("/proc/self/maps", "rt");
        if (fp) {
            char line[512];
            while (fgets(line, sizeof(line), fp)) {
                unsigned long s = 0, e = 0;
                char perm[8] = {0};
                if (sscanf(line, "%lx-%lx %7s", &s, &e, perm) != 3) continue;
                PermRange pr; pr.s = s; pr.e = e; pr.r = perm[0];
                g_ranges.push_back(pr);
            }
            fclose(fp);
        }
        g_rangesAt.store(now);
    }
    for (size_t i = 0; i < g_ranges.size(); i++) {
        if (a >= g_ranges[i].s && a < g_ranges[i].e) return g_ranges[i].r == 'r';
    }
    return false;
}
static bool OkPtr(void* p) { return p && IsReadablePtr(p); }
static int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ---------------- il2cpp API (dlopen + dlsym, fallback base+rva) ---------------- */
typedef void* (*fn_domain_get)();
typedef void** (*fn_domain_assemblies)(void*, size_t*);
typedef void* (*fn_assembly_image)(void*);
typedef void* (*fn_class_from_name)(void*, const char*, const char*);
typedef void* (*fn_class_method)(void*, const char*, int);
typedef void* (*fn_class_get_type)(void*);
typedef void* (*fn_type_get_object)(void*);
typedef void* (*fn_runtime_invoke)(void*, void*, void**, void**);
typedef void* (*fn_object_get_class)(void*);
typedef void* (*fn_string_new)(const char*);
typedef const char* (*fn_class_get_name)(void*);
typedef void* (*fn_thread_attach)(void*);
typedef void* (*fn_class_get_methods)(void*, void**);
typedef const char* (*fn_method_get_name)(void*);
typedef uint32_t (*fn_method_get_param_count)(void*);

struct Il2Api {
    fn_domain_get domain_get = nullptr;
    fn_domain_assemblies domain_assemblies = nullptr;
    fn_assembly_image assembly_image = nullptr;
    fn_class_from_name class_from_name = nullptr;
    fn_class_method class_method = nullptr;
    fn_class_get_type class_get_type = nullptr;
    fn_type_get_object type_get_object = nullptr;
    fn_runtime_invoke runtime_invoke = nullptr;
    fn_object_get_class object_get_class = nullptr;
    fn_string_new string_new = nullptr;
    fn_class_get_name class_get_name = nullptr;
    fn_thread_attach thread_attach = nullptr;
    fn_class_get_methods class_get_methods = nullptr;
    fn_method_get_name method_get_name = nullptr;
    fn_method_get_param_count method_param_count = nullptr;
    bool ready = false;
};
static Il2Api g_api;
static void* g_il2Handle = nullptr;

template <typename T>
static void LoadSym(const char* name, uintptr_t fallback, T* out) {
    void* p = g_il2Handle ? dlsym(g_il2Handle, name) : nullptr;
    if (!p && g_libBase.load() && fallback) p = (void*)(g_libBase.load() + fallback);
    *out = (T)p;
}

static bool EnsureApi() {
    if (g_api.ready) return true;
    char path[512] = {0};
    uintptr_t base = 0;
    if (!LibInfo(path, sizeof(path), &base)) return false;
    /* LibInfo 取 maps 第一条 off==0 的 libil2cpp 映射；真机 Android 14 上那可能是不可执行的
     * 只读副本（base+RVA 直调落到 r--p 页 SIGSEGV，lr-base 判定失效），不是可执行主映像。
     * 统一改用 FileOffToVa 的主映像簇：off==0 段地址即主映像 ELF 装载基址。 */
    uintptr_t mainBase = (uintptr_t)FileOffToVa(0);
    if (!mainBase) {
        void* loadScene = FileOffToVa(0x26C0080); /* LoadScene RVA 0x26C4080 的 file_off */
        if (loadScene) mainBase = (uintptr_t)loadScene - 0x26C4080;
    }
    if (mainBase) base = mainBase;
    g_libBase.store(base);
    if (!g_il2Handle) {
        g_il2Handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!g_il2Handle) g_il2Handle = dlopen(kLib, RTLD_NOW | RTLD_NOLOAD);
    }
    if (!g_il2Handle) return false;
    LoadSym("il2cpp_domain_get", 0x1133008, &g_api.domain_get);
    LoadSym("il2cpp_domain_get_assemblies", 0x1133014, &g_api.domain_assemblies);
    LoadSym("il2cpp_assembly_get_image", 0x1132ad8, &g_api.assembly_image);
    LoadSym("il2cpp_class_from_name", 0x1132b10, &g_api.class_from_name);
    LoadSym("il2cpp_class_get_method_from_name", 0x1132b38, &g_api.class_method);
    LoadSym("il2cpp_class_get_type", 0x1132bbc, &g_api.class_get_type);
    LoadSym("il2cpp_type_get_object", 0x11334bc, &g_api.type_get_object);
    LoadSym("il2cpp_runtime_invoke", 0x113342c, &g_api.runtime_invoke);
    LoadSym("il2cpp_object_get_class", 0x11333d8, &g_api.object_get_class);
    LoadSym("il2cpp_string_new", 0x1133448, &g_api.string_new);
    LoadSym("il2cpp_class_get_name", 0x1132b3c, &g_api.class_get_name);
    LoadSym("il2cpp_thread_attach", 0x1133464, &g_api.thread_attach);
    LoadSym("il2cpp_class_get_methods", 0x1132b34, &g_api.class_get_methods);
    LoadSym("il2cpp_method_get_name", 0x113334c, &g_api.method_get_name);
    LoadSym("il2cpp_method_get_param_count", 0x113335c, &g_api.method_param_count);
    bool ok = g_api.domain_get && g_api.domain_assemblies && g_api.assembly_image
            && g_api.class_from_name && g_api.class_method && g_api.class_get_type
            && g_api.type_get_object && g_api.runtime_invoke && g_api.object_get_class;
    if (!ok) { LOGW("il2cpp api incomplete"); return false; }
    g_api.ready = true;
    LOGI("il2cpp api ready base=%p", (void*)base);
    return true;
}

static void* FindClassAny(const char* ns, const char* name) {
    if (!EnsureApi()) return nullptr;
    size_t n = 0;
    void** asms = g_api.domain_assemblies(g_api.domain_get(), &n);
    if (!asms) return nullptr;
    for (size_t i = 0; i < n; i++) {
        void* img = g_api.assembly_image(asms[i]);
        if (!img) continue;
        void* k = g_api.class_from_name(img, ns, name);
        if (k) return k;
    }
    return nullptr;
}

static void* FindMethod(void* klass, const char* name, int argc) {
    if (!klass || !g_api.class_method) return nullptr;
    return g_api.class_method(klass, name, argc);
}

static void* Invoke(void* method, void* obj, void** params) {
    if (!method || !g_api.runtime_invoke) return nullptr;
    void* exc = nullptr;
    void* ret = g_api.runtime_invoke(method, obj, params, &exc);
    if (exc) LOGW("runtime_invoke exception=%p", exc);
    return ret;
}

static std::string ToUtf8(void* strObj) {
    if (!strObj || !IsReadablePtr(strObj)) return "";
    int32_t len = *(int32_t*)((char*)strObj + 0x10);
    if (len < 0 || len > 4096) return "";
    const uint16_t* ch = (const uint16_t*)((char*)strObj + 0x14);
    std::string out;
    out.reserve((size_t)len);
    for (int32_t i = 0; i < len; i++) {
        uint32_t c = ch[i];
        if (c < 0x80) out.push_back((char)c);
        else if (c < 0x800) { out.push_back((char)(0xC0 | (c >> 6))); out.push_back((char)(0x80 | (c & 0x3F))); }
        else { out.push_back((char)(0xE0 | (c >> 12))); out.push_back((char)(0x80 | ((c >> 6) & 0x3F))); out.push_back((char)(0x80 | (c & 0x3F))); }
    }
    return out;
}

static void* g_cfgObj = nullptr;
static void* EnsureCfgObj() {
    if (g_cfgObj && IsReadablePtr(g_cfgObj)) return g_cfgObj;
    if (!EnsureApi()) return nullptr;
    void* cfgClass = FindClassAny("", "config");
    if (!cfgClass) { LOGW("config class miss"); return nullptr; }
    void* res = FindClassAny("UnityEngine", "Resources");
    if (!res) { LOGW("Resources class miss"); return nullptr; }
    void* m = FindMethod(res, "FindObjectsOfTypeAll", 1);
    if (!m) { LOGW("FindObjectsOfTypeAll miss"); return nullptr; }
    void* typeObj = g_api.type_get_object(g_api.class_get_type(cfgClass));
    if (!typeObj) { LOGW("config type object miss"); return nullptr; }
    void* args[1] = { typeObj };
    void* arr = Invoke(m, nullptr, args);
    if (!arr || !IsReadablePtr(arr)) { LOGW("FindObjectsOfTypeAll null"); return nullptr; }
    uintptr_t len = *(uintptr_t*)((char*)arr + 0x18);
    if (len > 100000) return nullptr;
    void** vec = (void**)((char*)arr + 0x20);
    for (uintptr_t i = 0; i < len; i++) {
        void* o = vec[i];
        if (!o || !IsReadablePtr(o)) continue;
        if (g_api.object_get_class(o) == cfgClass) { g_cfgObj = o; return o; }
    }
    return nullptr;
}

static void ExecuteTeleportNow(int sceneIndex);

/* ---------------- old 3 features ---------------- */
typedef void (*EnemyGetHurt_t)(void* self, int64_t blood, uint8_t is吸血, uint8_t is真伤, uint8_t is暴击, void* fx, void* mi);
typedef void (*PlayerGetHurt_t)(void* self, float hurt, void* color, void* mi);
typedef void (*VoidSelf_t)(void* self, void* mi);

static EnemyGetHurt_t  g_origEnemyGetHurt  = nullptr;
static PlayerGetHurt_t g_origPlayerGetHurt = nullptr;
static VoidSelf_t      g_origPlayerFixed   = nullptr;
static VoidSelf_t      g_origEnemyCtr2Fix  = nullptr;

enum : int { kAoeCap = 256, kAoeHitsMax = 0x3F };
struct AoeEntry { void* ptr; void* klass; uint32_t stamp; };
static AoeEntry g_aoeReg[kAoeCap];
static std::atomic<uint32_t> g_aoeCount{0};
static std::atomic<uint32_t> g_frameTick{0};
static std::atomic<bool> g_aoeReenter{false};

static void AoeTouch(void* self) {
    if (!self) return;
    void* klass = g_api.object_get_class ? g_api.object_get_class(self) : nullptr;
    const uint32_t n = g_aoeCount.load();
    const uint32_t t = g_frameTick.load();
    for (uint32_t i = 0; i < n; i++) {
        if (g_aoeReg[i].ptr == self) { g_aoeReg[i].klass = klass; g_aoeReg[i].stamp = t; return; }
    }
    if (n < (uint32_t)kAoeCap) {
        g_aoeReg[n].ptr = self; g_aoeReg[n].klass = klass; g_aoeReg[n].stamp = t; g_aoeCount.store(n + 1); return;
    }
    uint32_t oldest = 0;
    for (uint32_t i = 1; i < n; i++) if (g_aoeReg[i].stamp < g_aoeReg[oldest].stamp) oldest = i;
    g_aoeReg[oldest].ptr = self; g_aoeReg[oldest].klass = klass; g_aoeReg[oldest].stamp = t;
}

static void AoeSpread(void* self, int64_t dmg, uint8_t a, uint8_t b, uint8_t c, void* fx, void* mi) {
    if (!g_origEnemyGetHurt) return;
    bool expect = false;
    if (!g_aoeReenter.compare_exchange_strong(expect, true)) return;
    const uint32_t n = g_aoeCount.load();
    const uint32_t t = g_frameTick.load();
    int hits = 0;
    for (uint32_t i = 0; i < n && hits <= kAoeHitsMax; i++) {
        void* e = g_aoeReg[i].ptr;
        if (!e || e == self) continue;
        if (t - g_aoeReg[i].stamp > 1) continue;
        if (!IsReadablePtr(e)) continue;
        if (g_aoeReg[i].klass && g_api.object_get_class
                && g_api.object_get_class(e) != g_aoeReg[i].klass) continue;
        g_origEnemyGetHurt(e, dmg, a, b, c, fx, mi);
        hits++;
    }
    g_aoeReenter.store(false);
}

static void Hooked_EnemyGetHurt(void* self, int64_t blood, uint8_t is吸血, uint8_t is真伤,
                                uint8_t is暴击, void* fx, void* mi) {
    if (!g_origEnemyGetHurt) return;
    const int mul = g_dmgMul.load();
    int64_t dmg = blood;
    if (mul > 1 && blood > 0) dmg = blood * (int64_t)mul;
    const bool nested = g_aoeReenter.load();
    g_origEnemyGetHurt(self, dmg, is吸血, is真伤, is暴击, fx, mi);
    if (dmg >= 1 && g_aoe.load() && !nested) AoeSpread(self, dmg, is吸血, is真伤, is暴击, fx, mi);
}

static void Hooked_PlayerGetHurt(void* self, float hurt, void* color, void* mi) {
    if (!g_origPlayerGetHurt) return;
    if (g_inv.load() && hurt < 0.0f) hurt = 0.0f;
    g_origPlayerGetHurt(self, hurt, color, mi);
}

static void Hooked_PlayerFixedUpdate(void* self, void* mi) {
    g_frameTick.fetch_add(1);
    g_aoeReenter.store(false); /* 帧边界自愈：避免异常展开导致全屏扩散标志永久卡住 */
    if (g_diffDirty.exchange(false)) {
        void* cfg = g_savedCfg;
        if (cfg && IsReadablePtr(cfg)) {
            for (int i = 0; i < 21; i++) ((int*)((char*)cfg + 0x1c4))[i] = g_savedDiff[i];
        }
        g_savedCfg = nullptr;
    }
    if (g_origPlayerFixed) g_origPlayerFixed(self, mi);
    /* 先跑完本帧玩家逻辑再切场景，避免 LoadScene 销毁当前 PlayerCtr 后还调用其原函数 */
    int pendingScene = g_pendingTeleport.exchange(-1);
    if (pendingScene >= 0) ExecuteTeleportNow(pendingScene);
}

static void Hooked_EnemyCtr2FixedUpdate(void* self, void* mi) {
    if (g_aoe.load() && OkPtr(self)) AoeTouch(self);
    if (g_origEnemyCtr2Fix) g_origEnemyCtr2Fix(self, mi);
}

/* ---------------- Random.Range(int,int) / wheel / gem / socket ---------------- */
typedef int (*RangeIntInt_t)(int min, int max, void* mi);
static RangeIntInt_t g_origRangeIntInt = nullptr;
static std::atomic<bool> g_rangeHooked{false};
static thread_local int t_wheelForce = -1;
static thread_local int t_wheelStage = 0;
static thread_local bool t_wheelFired = false;

/* 宝石合成：Async 入口 hook 记录原料等级并修正结果；Random.Range 钩子里按目标值返回 */
typedef void (*GemSynth_t)(void* self, void* mi);
static GemSynth_t g_origGemSynth = nullptr;
static std::atomic<bool> g_gemSynthHooked{false};
static thread_local int t_gemForceMode = 0; /* 1=1级原料强制升2级，2=2级原料强制升特殊 */

static void* IListGet(void* list, int idx) {
    if (!list || !IsReadablePtr(list)) return nullptr;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || idx < 0 || idx >= size) return nullptr;
    void* o = *(void**)((char*)arr + 0x20 + (size_t)idx * sizeof(void*));
    return (o && IsReadablePtr(o)) ? o : nullptr;
}
static int IListSize(void* list) {
    if (!list || !IsReadablePtr(list)) return 0;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || size < 0 || size > 100000) return 0;
    return size;
}
static void IListSet(void* list, int idx, void* v) {
    if (!list || !IsReadablePtr(list)) return;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || idx < 0 || idx >= size) return;
    *(void**)((char*)arr + 0x20 + (size_t)idx * sizeof(void*)) = v;
}
static int IntListGet(void* list, int idx) {
    if (!list || !IsReadablePtr(list)) return 0;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || idx < 0 || idx >= size) return 0;
    return *(int*)((char*)arr + 0x20 + (size_t)idx * 4);
}
static void IntListSet(void* list, int idx, int v) {
    if (!list || !IsReadablePtr(list)) return;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || idx < 0 || idx >= size) return;
    *(int*)((char*)arr + 0x20 + (size_t)idx * 4) = v;
}

/* 游戏 确定宝石合成 用 config.BOSS死亡时间[0] 做哈希门槛：hash<0xA7C6 时把结果级别强制为1(仍出同阶)。
 * 在保持低 4 位十进制计数不变的前提下，把该值微调 10000 的倍数直到哈希通过。 */
static void GemFixSeed() {
    void* cfg = EnsureCfgObj();
    if (!cfg || !IsReadablePtr(cfg)) return;
    void* list = *(void**)((char*)cfg + 0x70);
    if (!list || !IsReadablePtr(list)) return;
    void* arr = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    if (!arr || !IsReadablePtr(arr) || size <= 0) return;
    uint32_t* vec = (uint32_t*)((char*)arr + 0x20);
    uint32_t v = vec[0];
    uint32_t h = v * 0x0BCBE61Du; h = (h >> 5) | (h << 27);
    if (h >= 0xA7C6u) return;
    for (uint32_t k = 1; k <= 100; k++) {
        uint32_t nv = v + k * 10000u;
        uint32_t hh = nv * 0x0BCBE61Du; hh = (hh >> 5) | (hh << 27);
        if (hh >= 0xA7C6u) { vec[0] = nv; LOGI("gem seed hash fixed %u -> %u", v, nv); return; }
    }
}

static void* GemPickInRange(void* allList, int lo, int hi, void* itemKlass, float targetLv) {
    int cnt = IListSize(allList);
    if (hi >= cnt) hi = cnt - 1;
    if (lo < 0) lo = 0;
    int foundTmp[128]; int n = 0;
    for (int i = lo; i <= hi; i++) {
        void* o = IListGet(allList, i);
        if (!o) continue;
        if (itemKlass && g_api.object_get_class && g_api.object_get_class(o) != itemKlass) continue;
        float lv = *(float*)((char*)o + 0x34);
        float d = lv - targetLv; if (d < 0) d = -d;
        if (d < 1.0f) { if (n < 128) foundTmp[n++] = i; }
    }
    if (n == 0) return nullptr;
    uint32_t seed = (uint32_t)NowMs() ^ ((uint32_t)(uintptr_t)allList >> 4);
    return IListGet(allList, foundTmp[seed % (uint32_t)n]);
}

static void Hooked_GemSynth(void* self, void* mi) {
    void* inv = self ? *(void**)((char*)self + 0x60) : nullptr;
    void* list = (inv && IsReadablePtr(inv)) ? *(void**)((char*)inv + 0x18) : nullptr;
    void* numList = (inv && IsReadablePtr(inv)) ? *(void**)((char*)inv + 0x20) : nullptr;
    void* it56Before = IListGet(list, 56);
    void* it60Before = IListGet(list, 60);
    void* it61Before = IListGet(list, 61);
    int n56Before = IntListGet(numList, 56);
    int n60Before = IntListGet(numList, 60);
    int n61Before = IntListGet(numList, 61);
    float ingrLv = -1.0f;
    void* ingrKlass = nullptr;
    if (it56Before && IsReadablePtr(it56Before)) {
        EnsureApi();
        ingrLv = *(float*)((char*)it56Before + 0x34);
        ingrKlass = (g_api.object_get_class ? g_api.object_get_class(it56Before) : nullptr);
    }
    int mode = 0;
    if (g_gem.load() && it56Before) {
        if (ingrLv > 100.0f && ingrLv <= 120.5f) mode = 1;
        else if (ingrLv > 120.5f && ingrLv <= 130.5f) mode = 2;
    }
    if (mode) GemFixSeed();
    t_gemForceMode = mode;
    void* selfSaved = self;
    if (g_origGemSynth) g_origGemSynth(self, mi);
    t_gemForceMode = 0;
    if (!g_gem.load() || !mode || !list) return;
    void* it56After = IListGet(list, 56);
    void* it60After = IListGet(list, 60);
    void* it61After = IListGet(list, 61);
    int n56After = IntListGet(numList, 56);
    int n60After = IntListGet(numList, 60);
    int n61After = IntListGet(numList, 61);
    bool success = (it61After != it61Before) || (n61After != n61Before)
            || (it56After != it56Before) || (n56After != n56Before)
            || (it60After != it60Before) || (n60After != n60Before);
    if (!success) return;
    void* allitems = *(void**)((char*)selfSaved + 0x78);
    void* allList = (allitems && IsReadablePtr(allitems)) ? *(void**)((char*)allitems + 0x18) : nullptr;
    void* target = nullptr;
    if (mode == 1) {
        /* 1级(I, lv120) 必出 2级(II, lv130)：原函数已出 II 就保留，否则替换为同名下一阶 */
        if (it61After && IsReadablePtr(it61After) && g_api.object_get_class && g_api.object_get_class(it61After) == ingrKlass) {
            float lv = *(float*)((char*)it61After + 0x34);
            if (lv > 129.0f && lv < 131.0f) return;
        }
        int cnt = IListSize(allList);
        int ingrIdx = -1;
        for (int i = 0; i < cnt; i++) if (IListGet(allList, i) == it56Before) { ingrIdx = i; break; }
        if (ingrIdx >= 0 && ingrIdx + 5 < cnt) {
            void* cand = IListGet(allList, ingrIdx + 5);
            if (cand && g_api.object_get_class && g_api.object_get_class(cand) == ingrKlass) {
                float lv = *(float*)((char*)cand + 0x34);
                if (lv > 129.0f && lv < 131.0f) target = cand;
            }
        }
        if (!target) target = GemPickInRange(allList, 202, 211, ingrKlass, 130.0f);
        if (target) {
            IListSet(list, 61, target);
            IntListSet(numList, 61, 1);
            LOGI("gem synth force I -> II lv=130");
        }
    } else if (mode == 2) {
        /* 2级(II, lv130) 必出下一阶(特殊宝石 lv150) */
        target = GemPickInRange(allList, 261, 350, ingrKlass, 150.0f);
        if (target) {
            IListSet(list, 61, target);
            IntListSet(numList, 61, 1);
            LOGI("gem synth force II -> special lv=150");
        }
    }
    if (target && g_libBase.load()) {
        void* mgr = *(void**)((char*)selfSaved + 0x70);
        if (mgr && IsReadablePtr(mgr)) {
            ((void (*)(void*, void*))(g_libBase.load() + 0x13C6F50))(mgr, nullptr);
        }
    }
}

typedef void (*VoidSelf_t2)(void* self, void* mi);
static VoidSelf_t2 g_origWheelDraw = nullptr;
static std::atomic<bool> g_wheelHooked{false};

enum : uintptr_t {
    kRetGem100       = 0x12a4658,  /* 确定宝石合成: Random.Range(0,100) */
    kRetSocketRoll   = 0x13cccf0,  /* ItemOnWorld.AddNewItem: Random.Range(0,100) */
};

static int Hooked_RangeIntInt(int min, int max, void* mi) {
    if (t_wheelForce >= 0) {
        if (t_wheelStage == 1 && min == 0 && max == 10) {
            int sel = t_wheelForce;
            int idx = sel <= 8 ? sel : 9;
            t_wheelStage = (idx == 9) ? 2 : 0;
            t_wheelFired = true;
            LOGI("wheel force index=%d (sel=%d)", idx, sel);
            return idx;
        }
        if (t_wheelStage == 2 && min == 0 && max == 100) {
            t_wheelStage = 0;
            int r = 81;
            switch (t_wheelForce) {
                case 9:  r = 0;  break; /* <2 → 特别奖励A */
                case 10: r = 2;  break; /* 2..30 → 特别奖励B */
                case 11: r = 31; break; /* 31..80 → 特别奖励C */
                default: r = 81; break; /* >=81 → 特别奖励D */
            }
            LOGI("wheel force special sel=%d r=%d", t_wheelForce, r);
            return r;
        }
    }
    if (t_gemForceMode && min == 0 && max == 100) {
        int r = (t_gemForceMode == 1) ? 0 : 50;
        return r;
    }
    uintptr_t base = g_libBase.load();
    if (!base && g_libReady.load()) { EnsureApi(); base = g_libBase.load(); } /* 兜底：确保 g_libBase 已就绪 */
    if (base) {
        uintptr_t lr = (uintptr_t)__builtin_return_address(0);
        if (lr > base) {
            uintptr_t off = lr - base;
            if (off == kRetGem100 && g_gem.load()) {
                return 0; /* 确定宝石合成: 两段 +1 概率均命中 */
            }
            if (off == kRetSocketRoll && g_socket3.load()) {
                /* 强制 150 级装备孔洞 roll=0 → 3 孔分支；临时抬高难度门槛字段保证第 3 孔落位 */
                if (!g_diffDirty.load()) {
                    void* cfg = EnsureCfgObj();
                    if (cfg && !g_diffDirty.load()) {
                        g_diffDirty.store(true);
                        g_savedCfg = cfg;
                        for (int i = 0; i < 21; i++) {
                            int v = ((int*)((char*)cfg + 0x1c4))[i];
                            g_savedDiff[i] = v;
                            if (v < 3) ((int*)((char*)cfg + 0x1c4))[i] = 3;
                        }
                    }
                }
                LOGI("socket3 force roll=0");
                return 0;
            }
            /* 钓鱼：命中稀有档（二级鱼及以上）+ 奖励物品必出。只认 检测有没有鱼 / 检测能否钓上来 的返回点。 */
            if (g_fishRare.load()) {
                if (off == 0x1288914 && min == 0 && max == 15) {
                    LOGI("fish tier base roll -> rare");
                    return 0; /* 鱼等级基础 roll 命中 → 鱼等级=2（二级鱼）；后续升档 roll 同样命中 */
                }
                if (min == 0 && (off == 0x128894c || off == 0x1288978
                        || off == 0x12889a0 || off == 0x12889c8)) {
                    LOGI("fish tier upgrade roll -> lv3");
                    return 0;
                }
                if (off == 0x1289914 || off == 0x1289d44 || off == 0x128a2ec) {
                    LOGI("fish reward item roll -> success");
                    return 0; /* 主奖励(宝石) / 三级鱼二次 roll / 意外获得 → 必中 */
                }
            }
        }
    }
    return g_origRangeIntInt(min, max, mi);
}

static void Hooked_WheelDraw(void* self, void* mi) {
    if (!g_origWheelDraw) return;
    int sel = g_rouletteSel.load();
    if (sel < 0) { g_origWheelDraw(self, mi); return; }
    void* cfg = self ? *(void**)((char*)self + 0x98) : nullptr;
    int oldCount = 0;
    bool hasCfg = cfg && IsReadablePtr(cfg);
    if (hasCfg) {
        oldCount = *(int*)((char*)cfg + 0x140);
        *(int*)((char*)cfg + 0x140) = 0; /* 抑制 100 次保底覆盖自选结果 */
    }
    t_wheelForce = sel;
    t_wheelStage = 1;
    t_wheelFired = false;
    g_origWheelDraw(self, mi);
    bool fired = t_wheelFired;
    t_wheelForce = -1;
    t_wheelStage = 0;
    t_wheelFired = false;
    if (hasCfg && IsReadablePtr(cfg)) {
        int cur = *(int*)((char*)cfg + 0x140);
        if (!fired) {
            *(int*)((char*)cfg + 0x140) = oldCount;
        } else if (cur == 0) {
            *(int*)((char*)cfg + 0x140) = 0;
        } else {
            int nc = oldCount + 1;
            if (nc >= 100) nc = 0;
            *(int*)((char*)cfg + 0x140) = nc;
        }
    }
}

/* ---------------- 钓鱼：自动钓鱼（0 熟练度解锁）+ 立即完成 ---------------- */
typedef void (*VoidSelfFn_t)(void* self, void* mi);
static VoidSelfFn_t g_origCastRod = nullptr;
static VoidSelfFn_t g_origDetectCatch = nullptr;
static std::atomic<bool> g_autoFishForced{false}; /* 本菜单开关是否已把游戏内置 自动钓鱼 置 1 */

/* 游戏内置「自动钓鱼」= Canvas_all+0x22B：开启后 检测能否钓上来 会把拉扯条固定在安全位置并在收竿后 Invoke("抛竿",1.5f) 自动回抛。
 * 菜单 fish.auto 打开时直接把这个布尔置 1（不依赖自动钓鱼按钮是否可见）；关闭时只回收我们置过的 1。 */
static void ApplyAutoFishFlag(void* self) {
    if (!self || !IsReadablePtr(self)) return;
    if (g_fishAuto.load()) {
        *(uint8_t*)((char*)self + 0x22B) = 1; /* Canvas_all.自动钓鱼 */
        g_autoFishForced.store(true);
    } else if (g_autoFishForced.exchange(false)) {
        *(uint8_t*)((char*)self + 0x22B) = 0;
    }
}

/* 抛竿：原函数只在 config.钓鱼数量>=10001 时把「自动钓鱼按钮」SetActive(true)；
 * 打开 fish.auto 后仍尝试解锁该按钮（不改熟练度数值），并同步内置 自动钓鱼 布尔。 */
static void Hooked_CastRod(void* self, void* mi) {
    ApplyAutoFishFlag(self);
    if (g_origCastRod) g_origCastRod(self, mi);
    if (!g_fishAuto.load() || !self || !IsReadablePtr(self)) return;
    uintptr_t base = g_libBase.load();
    if (!base) { EnsureApi(); base = g_libBase.load(); }
    void* btn = *(void**)((char*)self + 0x198); /* Canvas_all.自动钓鱼按钮 */
    static std::atomic<bool> sCastLogged{false};
    if (!sCastLogged.exchange(true)) LOGI("castrod hook fishAuto=1 btn=%p base=%p", btn, (void*)base);
    if (base && btn && IsReadablePtr(btn)) {
        ((void (*)(void*, bool, void*))(base + 0x26B5504))(btn, true, nullptr); /* GameObject.SetActive(true) */
    }
}

/* 检测能否钓上来：成功条件为 钓鱼力气条.fillAmount > 0.98；每帧 +1/(鱼耐力*60)。
 * 打开 fish.auto 且处于拉扯阶段时把 鱼耐力 压到 0.01 → 下一次调用即越过阈值，立即完成。 */
static void Hooked_DetectCatch(void* self, void* mi) {
    ApplyAutoFishFlag(self);
    if (g_fishAuto.load() && self && IsReadablePtr(self)) {
        if (*(uint8_t*)((char*)self + 0x228) != 0) { /* 拉扯阶段 */
            *(float*)((char*)self + 0x220) = 0.01f;  /* 鱼耐力 */
        }
    }
    if (g_origDetectCatch) g_origDetectCatch(self, mi);
}


/* ---------------- hook install ---------------- */
static bool HookAtFileOff(const char* tag, uintptr_t fileOff, uint32_t expectInsn, void* hook, void** orig) {
    void* va = FileOffToVa(fileOff);
    if (!va) { LOGW("%s file_off 0x%lx not mapped", tag, (unsigned long)fileOff); return false; }
    if (expectInsn) {
        uint32_t got = 0;
        memcpy(&got, va, 4);
        if (got != expectInsn) { LOGW("%s drift got=0x%08X want=0x%08X", tag, got, expectInsn); return false; }
    }
    if (DobbyHook(va, hook, orig) != 0) { LOGW("%s dobby fail @0x%lx", tag, (unsigned long)fileOff); return false; }
    LOGI("%s hooked file_off=0x%lx", tag, (unsigned long)fileOff);
    return true;
}

static bool InstallSlot(int slot) {
    if (!g_libReady.load()) return false;
    switch (slot) {
        case 0:
            if (g_origEnemyGetHurt) return true;
            return HookAtFileOff("EnemyGetHurt", 0x1333638, 0xFC180FEA, (void*)Hooked_EnemyGetHurt, (void**)&g_origEnemyGetHurt);
        case 1:
            if (g_origPlayerGetHurt) return true;
            return HookAtFileOff("PlayerGetHurt", 0x13F8734, 0xFC1A0FEA, (void*)Hooked_PlayerGetHurt, (void**)&g_origPlayerGetHurt);
        case 2:
            if (g_origPlayerFixed) return true;
            return HookAtFileOff("PlayerFixedUpdate", 0x13FA4B0, 0x6DBB23E9, (void*)Hooked_PlayerFixedUpdate, (void**)&g_origPlayerFixed);
        case 3:
            if (g_origEnemyCtr2Fix) return true;
            return HookAtFileOff("EnemyCtr2FixedUpdate", 0x13B9EF8, 0x6DBA33ED, (void*)Hooked_EnemyCtr2FixedUpdate, (void**)&g_origEnemyCtr2Fix);
        case 4:
            if (g_origCastRod) return true;
            return HookAtFileOff("抛竿", 0x128314C, 0xA9BC67FE, (void*)Hooked_CastRod, (void**)&g_origCastRod);
        case 5:
            if (g_origDetectCatch) return true;
            return HookAtFileOff("检测能否钓上来", 0x1284E30, 0xD10203FF, (void*)Hooked_DetectCatch, (void**)&g_origDetectCatch);
        default: return false;
    }
}

static void InstallRangeIfNeeded() {
    if (g_rangeHooked.load()) return;
    bool need = g_gem.load() || g_socket3.load() || g_rouletteSel.load() >= 0 || g_fishRare.load();
    if (!need || !g_libReady.load()) return;
    void* va = FileOffToVa(0x26ACE1C);
    if (!va) return;
    uint32_t got = 0; memcpy(&got, va, 4);
    if (got != 0xA9BE57FE) { LOGW("Random.Range prologue drift 0x%08X", got); return; }
    if (DobbyHook(va, (void*)Hooked_RangeIntInt, (void**)&g_origRangeIntInt) != 0) {
        LOGW("Random.Range dobby fail");
        return;
    }
    g_rangeHooked.store(true);
    LOGI("Random.Range hooked va=%p", va);
}

static void InstallGemSynthIfNeeded() {
    if (!g_libReady.load() || g_gemSynthHooked.load() || !g_gem.load()) return;
    if (HookAtFileOff("GemSynth", 0x129F83C, 0xFC1A0FE8, (void*)Hooked_GemSynth, (void**)&g_origGemSynth)) {
        g_gemSynthHooked.store(true);
    }
}

static void InstallWheelIfNeeded() {
    if (!g_libReady.load()) return;

    if (g_rouletteSel.load() < 0) return;
    if (!g_wheelHooked.load()) {
        if (HookAtFileOff("转盘抽奖.抽奖", 0x1381870, 0xA9BA7BFD, (void*)Hooked_WheelDraw, (void**)&g_origWheelDraw)) {
            g_wheelHooked.store(true);
        }
    }
}

static void SyncHooks() {
    if (!g_libReady.load()) return;
    if (!g_libBase.load()) EnsureApi(); /* g_libBase 由 EnsureApi 设置；Random.Range 的 LR 判定依赖它 */
    if (g_dmgMul.load() > 1 || g_aoe.load()) InstallSlot(0);
    if (g_inv.load()) InstallSlot(1);
    if (g_aoe.load()) { InstallSlot(3); }
    if (g_aoe.load() || g_socket3.load() || g_mapOn.load() || g_pendingTeleport.load() >= 0 || g_diffDirty.load()) InstallSlot(2);
    InstallRangeIfNeeded();
    InstallGemSynthIfNeeded();
    InstallWheelIfNeeded();
    if (g_fishAuto.load()) { InstallSlot(4); InstallSlot(5); }
}

/* ---------------- map teleport ---------------- */
/* UI 线程只登记请求；实际写 config + SceneManager.LoadScene 在 Unity 主线程的 FixedUpdate 回调里执行 */
static void DoTeleport(int sceneIndex) {
    if (!g_mapOn.load()) { LOGW("teleport ignored: map feature off"); return; }
    if (sceneIndex < 0 || sceneIndex > 200) return;
    g_pendingTeleport.store(sceneIndex);
    LOGI("teleport queued scene=%d", sceneIndex);
}

/* 各场景默认进入坐标（config.传送位置x/y），取自游戏自带入口：
 *  - NPC事件.条件1 各 NPC 传送分支字面量（含 str xzr = (0,0)）
 *  - 大秘境层数按钮CS.进入大秘境(22)、女管家cs.神石传送、最终大道cs.进入天庭/进入古或今困难面板、
 *    兔年活动cs.进入活动地图(36)、小队管理cs.<小队操作>(42)、天宫cs.下凡/进入空间站、
 *    魔塔面板cs.选择层数并挑战(58)、齐天大圣团本cs.进入花果山(78)、空间站外廊cs.星球传送(85)、
 *    PlayerCtr/传送门 回城(23) 等 */
struct MapSpawnEntry { int scene; float x; float y; };
static const MapSpawnEntry kMapSpawns[] = {
    {1, 617.0f, 292.0f}, {2, 672.0f, 320.0f}, {3, 600.0f, 280.0f}, {4, 589.0f, 577.0f},
    {5, 4.0f, -43.0f}, {6, 0.0f, -35.0f}, {7, -36.0f, -10.0f}, {8, -42.0f, -15.0f},
    {9, -38.0f, -11.0f}, {10, 1393.0f, 681.0f}, {11, 927.0f, 530.0f}, {12, 934.0f, 501.0f},
    {13, 0.0f, -20.0f}, {14, 0.0f, -2.0f}, {15, 1.0f, -6.0f}, {16, 0.0f, -3.5f},
    {17, 0.0f, 0.0f}, {18, 0.0f, 0.0f}, {19, 1.0f, -6.0f}, {20, 1.0f, -6.0f},
    {21, 1.0f, -6.0f}, {22, 0.0f, 2.0f}, {23, 43.0f, 97.0f}, {25, 61.0f, -17.0f},
    {26, 4.0f, 0.0f}, {27, 3.0f, 1.5f}, {28, -5.0f, 2.0f}, {29, 1.0f, 1.0f},
    {30, -68.0f, 3.3f}, {31, -35.0f, 2.0f}, {32, -22.0f, -2.0f}, {33, 0.0f, 4.0f},
    {34, 0.0f, 4.0f}, {35, 0.0f, 0.0f}, {36, 0.0f, 0.0f}, {37, 3.3f, -9.4f},
    {38, 0.0f, 0.0f}, {39, -33.0f, -5.0f}, {40, 0.0f, -7.0f}, {41, -12.0f, 0.0f},
    {42, 0.0f, 0.0f}, {43, 0.0f, -5.0f}, {44, 0.0f, 0.0f}, {45, 0.0f, 0.0f},
    {46, 0.0f, 0.0f}, {47, -2.5f, 5.4f}, {48, -28.0f, -4.18f}, {49, 2.0f, 4.18f},
    {50, 0.0f, 0.0f}, {51, 0.0f, 0.0f}, {52, 0.0f, 0.0f}, {53, -15.0f, -10.0f},
    {54, 0.0f, 26.0f}, {55, 0.0f, 0.0f}, {56, 0.0f, 0.0f}, {57, -14.72f, 18.0f},
    {58, 0.0f, 0.0f}, {59, 0.0f, 0.0f}, {60, 0.0f, 0.0f}, {61, 0.0f, 0.0f},
    {62, 0.0f, -13.0f}, {63, 0.0f, 0.0f}, {64, 0.0f, 0.0f}, {65, 0.0f, 0.0f},
    {66, 0.0f, 0.0f}, {67, 0.0f, 0.0f}, {68, -14.0f, -6.0f}, {69, 2.0f, 1.0f},
    {70, 10.0f, 0.0f}, {71, 0.0f, 0.0f}, {73, 0.0f, 0.0f}, {74, 0.0f, 0.0f},
    {75, 16.0f, -4.0f}, {76, 0.0f, 0.0f}, {77, 0.0f, 0.0f}, {78, 0.0f, 0.0f},
    {79, 0.0f, 0.0f}, {80, 0.0f, 0.0f}, {81, 0.0f, 0.0f}, {82, 400.0f, 300.0f},
    {83, 0.0f, 0.0f}, {84, 0.0f, 0.0f}, {85, 0.0f, 0.0f},
};

static bool ApplyMapSpawn(void* cfg, int scene) {
    for (size_t i = 0; i < sizeof(kMapSpawns) / sizeof(kMapSpawns[0]); i++) {
        if (kMapSpawns[i].scene == scene) {
            *(float*)((char*)cfg + 0x50) = kMapSpawns[i].x; /* config.传送位置x */
            *(float*)((char*)cfg + 0x54) = kMapSpawns[i].y; /* config.传送位置y */
            LOGI("teleport spawn scene=%d pos=(%.2f,%.2f)", scene, kMapSpawns[i].x, kMapSpawns[i].y);
            return true;
        }
    }
    return false;
}

/* 与游戏自带 NPC/大秘境/神石传送一致：写 config.传送位置x/y 与 跳转场景id，再直接 LoadScene(目标场景)；
 * 不走 跳转场景(72) 清理协程，也不在玩家原 FixedUpdate 之前切场景（避免销毁 self 后再调用原函数卡死）。 */
static void ExecuteTeleportNow(int sceneIndex) {
    if (!EnsureApi()) { LOGW("teleport: il2cpp api not ready"); return; }
    void* cfg = EnsureCfgObj();
    if (!cfg) { LOGW("teleport: config object miss"); return; }
    if (!ApplyMapSpawn(cfg, sceneIndex)) {
        LOGW("teleport: scene=%d no spawn entry (keep current 传送位置)", sceneIndex);
    }
    *(int*)((char*)cfg + 0x58) = sceneIndex; /* config.跳转场景id */
    uintptr_t base = g_libBase.load();
    if (!base) return;
    void* fn = (void*)(base + 0x26C4080);    /* SceneManager::LoadScene(int, MethodInfo*) */
    LOGI("teleport: config.传送位置=(%.2f,%.2f) config.跳转场景id=%d → SceneManager.LoadScene(%d) fn=%p",
         *(float*)((char*)cfg + 0x50), *(float*)((char*)cfg + 0x54), sceneIndex, sceneIndex, fn);
    ((void (*)(int, void*))fn)(sceneIndex, nullptr);
}

/* ---------------- worker thread ---------------- */
static std::atomic<bool> g_workerStarted{false};
static void* WorkerThread(void*) {
    while (!g_libReady.load()) {
        if (isLibraryLoaded()) {
            g_libReady.store(true);
            LOGI("libil2cpp mapped");
            break;
        }
        usleep(200 * 1000);
    }

    usleep(1000 * 1000); /* 等 libil2cpp 全部段映射完成再写挂点 */
    while (true) {
        SyncHooks();
        usleep(400 * 1000);
    }
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, WorkerThread, nullptr) == 0) pthread_detach(th);
    }
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_sycs1_Sycs1Hooks_nativeSync(JNIEnv* env, jclass cls,
        jint damage, jint invincible, jint aoe, jint gemAlways, jint socket3,
        jint mapTeleport, jint rouletteSel, jint fishAuto, jint fishRare) {
    (void)env; (void)cls;
    int dmg = ClampI(damage, 1, 1000);
    int sel = ClampI(rouletteSel, -1, 31);
    g_dmgMul.store(dmg);
    g_inv.store(invincible != 0);
    g_aoe.store(aoe != 0);
    g_gem.store(gemAlways != 0);
    g_socket3.store(socket3 != 0);
    g_mapOn.store(mapTeleport != 0);
    g_rouletteSel.store(sel);
    g_fishAuto.store(fishAuto != 0);
    g_fishRare.store(fishRare != 0);
    LOGI("state dmg=%d inv=%d aoe=%d gem=%d sock3=%d map=%d roulette=%d fishAuto=%d fishRare=%d ready=%d",
         dmg, invincible ? 1 : 0, aoe ? 1 : 0, gemAlways ? 1 : 0, socket3 ? 1 : 0,
         mapTeleport ? 1 : 0, sel, fishAuto ? 1 : 0, fishRare ? 1 : 0, g_libReady.load() ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_sycs1_Sycs1Hooks_nativeTeleport(JNIEnv* env, jclass cls, jint sceneIndex) {
    (void)env; (void)cls;
    DoTeleport((int)sceneIndex);
}
