/* ================================================================
 *  ByswzMod.cpp — 冰原守卫者 1.5.2（TapTap）星光菜单
 *
 *  路线：Unity IL2CPP + tolua/LuaJIT。global-metadata.dat 加密，
 *        IL2CPP 静态路线不可用；玩法主体在 1228 个 LuaJIT 模块。
 *
 *  native 只做三件事：
 *    ① by-name 解析 libtolua.so 的 lua_* API；
 *    ② hook lua_gettop + lua_pcall 捕获 lua_State，在每个 VM 的
 *      稳定边界上执行内嵌 Lua 补丁（__byswz_v 幂等）；
 *    ③ 把菜单开关写入状态文件，由 Lua 侧 Game.Update 轮询。
 *
 *  静态证据（10_docs/冰原守卫者/分析_1.5.2.md）：
 *    - libtolua.so dynsym: lua_gettop @0x4d14c(size 0x14)、
 *      lua_pcall @0x4f7f0(0xd4)、luaL_loadstring @0x5915c(0x34)。
 *    - Game 全局在 Logic/Game.lua proto 48 建立，Game.Update 为
 *      proto 11（每帧 UIManager/ActorManager/StateManager.update）。
 *    - isGod 由 Game.ExeGMCMD("god") 翻转（proto 17 @241）。
 *    - 秒杀走 C2SAddBuff + 即死 Buff 25910973。
 * ================================================================ */

#include "ByswzMod.h"
#include "ByswzPatch.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>

#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/Utils.hpp"

#define BYSWZ_LOG "[Byswz]"

static const char* kLib = "libtolua.so";
static const int   kLuaGlobalsIndex = -10002;   // Lua 5.1 / LuaJIT registry globals pseudo-index
static const char* kStatePath =
    "/data/data/com.yunshi.leitingwinter/files/byswz_menu.txt";

typedef int  (*lua_gettop_t)(void*);
typedef void (*lua_settop_t)(void*, int);
typedef int  (*lua_type_t)(void*, int);
typedef void (*lua_getfield_t)(void*, int, const char*);
typedef int  (*luaL_loadstring_t)(void*, const char*);
typedef int  (*lua_pcall_t)(void*, int, int, int);

static lua_gettop_t     p_gettop = nullptr;
static lua_settop_t     p_settop = nullptr;
static lua_type_t       p_type = nullptr;
static lua_getfield_t   p_getfield = nullptr;
static luaL_loadstring_t p_loadstring = nullptr;
static lua_pcall_t      p_pcall = nullptr;

static lua_gettop_t g_origGetTop = nullptr;
static lua_pcall_t  g_origPcall = nullptr;

static std::mutex g_installMutex;
static std::mutex g_stateMutex;
static std::mutex g_patchMutex;

static std::atomic<bool> g_hookInstalled{false};
static std::atomic<bool> g_patchInstalled{false};
static std::atomic<bool> g_inTry{false};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_kill{false};
static std::atomic<int>  g_spd{1};
static std::atomic<uint32_t> g_hookCalls{0};

static int g_lastState[3] = {-1, -1, -1};

// 每个 lua_State 只装一次；游戏可能有加载 VM / 战斗 VM 两套。
static const int kMaxStates = 8;
static void* g_patchedStates[kMaxStates] = {nullptr};
static int   g_patchedCount = 0;
static uint64_t g_lastTryMs = 0;

static uint64_t NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static void* Resolve(const char* name, uintptr_t base, uintptr_t fallbackRva) {
    void* p = DobbySymbolResolver(kLib, name);
    if (p) return p;
    if (base && fallbackRva) return (void*)(base + fallbackRva);
    return nullptr;
}

static void WriteStateLocked() {
    const int cur[3] = {g_inv.load() ? 1 : 0,
                        g_kill.load() ? 1 : 0,
                        g_spd.load()};
    if (cur[0] == g_lastState[0] && cur[1] == g_lastState[1] &&
        cur[2] == g_lastState[2]) {
        return;
    }

    mkdir("/data/data/com.yunshi.leitingwinter/files", 0700);
    char tmp[256];
    std::snprintf(tmp, sizeof(tmp), "%s.tmp", kStatePath);
    FILE* f = std::fopen(tmp, "wb");
    if (!f) return;
    std::fprintf(f, "%d,%d,%d\n", cur[0], cur[1], cur[2]);
    std::fflush(f);
    std::fclose(f);
    if (std::rename(tmp, kStatePath) == 0) {
        g_lastState[0] = cur[0];
        g_lastState[1] = cur[1];
        g_lastState[2] = cur[2];
        LOGI(BYSWZ_LOG " state=%d,%d,%d", cur[0], cur[1], cur[2]);
    } else {
        std::remove(tmp);
    }
}

static void WriteState() {
    std::lock_guard<std::mutex> lk(g_stateMutex);
    WriteStateLocked();
}

static bool RunLuaSource(void* L, const char* src) {
    if (!L || !p_gettop || !p_settop || !p_loadstring || !p_pcall) return false;
    const int top = p_gettop(L);
    int rc = p_loadstring(L, src);
    if (rc != 0) {
        p_settop(L, top);
        LOGE(BYSWZ_LOG " luaL_loadstring rc=%d", rc);
        return false;
    }
    rc = p_pcall(L, 0, 0, 0);
    p_settop(L, top);
    if (rc != 0) {
        LOGE(BYSWZ_LOG " lua_pcall rc=%d", rc);
        return false;
    }
    return true;
}

static bool HasGlobal(void* L, const char* name, int wantType) {
    if (!L || !p_gettop || !p_getfield || !p_type || !p_settop) return false;
    const int top = p_gettop(L);
    p_getfield(L, kLuaGlobalsIndex, name);
    const int t = p_type(L, -1);
    p_settop(L, top);
    return t == wantType;
}

static bool IsPatchedState(void* L) {
    std::lock_guard<std::mutex> lk(g_patchMutex);
    for (int i = 0; i < g_patchedCount; ++i) {
        if (g_patchedStates[i] == L) return true;
    }
    return false;
}

static void MarkPatchedState(void* L) {
    std::lock_guard<std::mutex> lk(g_patchMutex);
    for (int i = 0; i < g_patchedCount; ++i) {
        if (g_patchedStates[i] == L) return;
    }
    if (g_patchedCount < kMaxStates) {
        g_patchedStates[g_patchedCount++] = L;
    }
}

static bool TryInstallOn(void* L) {
    if (!L || IsPatchedState(L)) return false;
    if (HasGlobal(L, "__byswz_v", 0)) {
        // 已经由别的 hook 装过：记录状态即可
        MarkPatchedState(L);
        return false;
    }
    if (!HasGlobal(L, "Game", 5)) return false;   // LUA_TTABLE
    if (!RunLuaSource(L, kByswzLuaPatch)) return false;
    MarkPatchedState(L);
    g_patchInstalled.store(true);
    LOGI(BYSWZ_LOG " Lua patch installed state=%p tid=%d",
         L, (int)syscall(SYS_gettid));
    return true;
}

static void SyncFromLuaEntry(void* L) {
    if (!L) return;
    if (g_inTry.exchange(true)) return;

    const uint32_t n = g_hookCalls.fetch_add(1) + 1;
    const uint64_t now = NowMs();
    const uint64_t interval = g_patchInstalled.load() ? 1000ull : 500ull;
    if (n < 8 || (now - g_lastTryMs) >= interval) {
        g_lastTryMs = now;
        TryInstallOn(L);
    }
    g_inTry.store(false);
}

static int HookGetTop(void* L) {
    const int top = g_origGetTop ? g_origGetTop(L) : 0;
    SyncFromLuaEntry(L);
    return top;
}

static int HookPcall(void* L, int nargs, int nres, int errfunc) {
    const int rc = (g_origPcall ? g_origPcall : p_pcall)(L, nargs, nres, errfunc);
    SyncFromLuaEntry(L);
    return rc;
}

bool Byswz_TryInit(JavaVM* vm) {
    (void)vm;
    if (g_hookInstalled.load()) return true;
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_hookInstalled.load()) return true;

    uintptr_t base = getLibraryAddress(kLib);
    if (!base) {
        LOGE(BYSWZ_LOG " %s not mapped", kLib);
        return false;
    }

    p_settop     = (lua_settop_t)Resolve("lua_settop", base, 0x4d160);
    p_type       = (lua_type_t)Resolve("lua_type", base, 0x4d3a4);
    p_getfield   = (lua_getfield_t)Resolve("lua_getfield", base, 0x4eb78);
    p_loadstring = (luaL_loadstring_t)Resolve("luaL_loadstring", base, 0x5915c);
    void* pcall  = Resolve("lua_pcall", base, 0x4f7f0);
    void* gettop = Resolve("lua_gettop", base, 0x4d14c);

    if (!gettop || !pcall || !p_settop || !p_type || !p_getfield || !p_loadstring) {
        LOGE(BYSWZ_LOG " lua api resolve failed base=0x%lx", (unsigned long)base);
        return false;
    }

    bool any = false;
    if (DobbyHook(gettop, (void*)HookGetTop, (void**)&g_origGetTop) == 0 &&
        g_origGetTop) {
        any = true;
        LOGI(BYSWZ_LOG " lua_gettop hooked @%p", gettop);
    } else {
        g_origGetTop = (lua_gettop_t)gettop;
        LOGW(BYSWZ_LOG " lua_gettop hook failed; fallback direct=%p", gettop);
    }
    if (DobbyHook(pcall, (void*)HookPcall, (void**)&g_origPcall) == 0 &&
        g_origPcall) {
        any = true;
        LOGI(BYSWZ_LOG " lua_pcall hooked @%p", pcall);
    } else {
        g_origPcall = (lua_pcall_t)pcall;
        LOGW(BYSWZ_LOG " lua_pcall hook failed; fallback direct=%p", pcall);
    }

    p_gettop = g_origGetTop;
    p_pcall  = g_origPcall;
    if (!any) {
        LOGE(BYSWZ_LOG " no lua hook installed");
        return false;
    }
    g_hookInstalled.store(true);
    WriteState();
    LOGI(BYSWZ_LOG " init ok base=0x%lx", (unsigned long)base);
    return true;
}

bool Byswz_IsReady() {
    return g_hookInstalled.load();
}

void Byswz_OnFeatureChanged(int featNum, bool enabled) {
    switch (featNum) {
        case BYSWZ_FEAT_INV:  g_inv.store(enabled); break;
        case BYSWZ_FEAT_KILL: g_kill.store(enabled); break;
        default: break;
    }
    LOGI(BYSWZ_LOG " feat[%d]=%d", featNum, enabled ? 1 : 0);
    WriteState();
}

void Byswz_OnValueChanged(int featNum, int value) {
    if (featNum == BYSWZ_FEAT_SPD) {
        if (value < 1) value = 1;
        if (value > 5) value = 5;
        g_spd.store(value);
        LOGI(BYSWZ_LOG " spd=%d", value);
        WriteState();
    }
}

void Byswz_Tick(const bool* features, const int* values) {
    if (features) {
        g_inv.store(features[BYSWZ_FEAT_INV] ? true : false);
        g_kill.store(features[BYSWZ_FEAT_KILL] ? true : false);
    }
    if (values) {
        const int s = values[BYSWZ_FEAT_SPD];
        if (s >= 1 && s <= 5) g_spd.store(s);
    }
    WriteState();
}

void Byswz_ForceClear() {
    g_inv.store(false);
    g_kill.store(false);
    g_spd.store(1);
    WriteState();
    LOGI(BYSWZ_LOG " forceClear");
}
