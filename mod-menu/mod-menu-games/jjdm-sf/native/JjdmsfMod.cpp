/* =================================================================
 *  境界刀鸣私服（com.blade.bd 1.27.174003）— 星光菜单私有 hook
 *
 *  注入路线（旧渠道 1.43/1.45 已验证方法语义，1.27 私服复核）：
 *    ① dlopen("libgame.so") + dlsym 取 Lua 5.4 C API（不硬编码偏移）
 *    ② Dobby hook lua_gettop / lua_pcallk → 取 lua_State*
 *       禁止 hook 薄壳 lua_pcall（11~12B，会踩坏相邻函数）
 *    ③ luaL_loadstring + lua_pcallk 注入包装脚本与开关
 *
 *  三项功能：伤害倍率(1~100 默认1)、无敌、无限技能。
 *  DoSubHp(self, worldImpl, uid, realHurtValue, damageType, casterUid, skillId, ...)；
 *  EnterSkillCd(worldImpl, hitInfo, uid, skillId, cdTime, isNotCheckCfg, cdType, ...)，
 *  包装器在可变参数中按数字/表字段识别英雄，避免参数漂移静默失效。
 * ================================================================ */
#include <jni.h>

#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <thread>
#include <unistd.h>

#include "Dobby/dobby.h"

#define JJDM_TAG "Jjdmsf"
#define JJDM_LOG "[Jjdmsf]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, JJDM_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, JJDM_TAG, __VA_ARGS__)

struct lua_State;
typedef int (*luaL_loadstring_t)(lua_State*, const char*);
typedef int (*lua_pcallk_t)(lua_State*, int, int, int, intptr_t, void*);
typedef const char* (*lua_tolstring_t)(lua_State*, int, size_t*);
typedef void (*lua_settop_t)(lua_State*, int);
typedef void (*lua_getglobal_t)(lua_State*, const char*);
typedef int (*lua_type_t)(lua_State*, int);
typedef int (*lua_gettop_t)(lua_State*);

static luaL_loadstring_t p_luaL_loadstring = nullptr;
static lua_pcallk_t      p_lua_pcallk = nullptr;
static lua_tolstring_t   p_lua_tolstring = nullptr;
static lua_settop_t      p_lua_settop = nullptr;
static lua_getglobal_t   p_lua_getglobal = nullptr;
static lua_type_t        p_lua_type = nullptr;
static lua_gettop_t      p_lua_gettop = nullptr;
static lua_gettop_t      g_origGettop = nullptr;
static lua_pcallk_t      g_origPcallk = nullptr;

static std::atomic<bool> g_hooksInstalled{false};
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_patched{false};
static std::atomic<bool> g_wantSync{true};
static std::atomic<bool> g_inHook{false};
static std::atomic<int>  g_dmgMult{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_nocd{false};
static std::atomic<uint32_t> g_hookCalls{0};

static bool LoadLuaApi() {
    if (p_luaL_loadstring && p_lua_pcallk && p_lua_gettop) return true;
    void* h = dlopen("libgame.so", RTLD_NOW);
    if (!h) h = dlopen("libgame.so", RTLD_NOLOAD | RTLD_NOW);
    if (!h) {
        static int s_dl = 0;
        if ((s_dl++ % 100) == 0) {
            const char* e = dlerror();
            LOGI(JJDM_LOG " dlopen(libgame.so) 未成功（第 %d 次）：%s", s_dl, e ? e : "?");
        }
        return false;
    }
    p_luaL_loadstring = (luaL_loadstring_t)dlsym(h, "luaL_loadstring");
    p_lua_pcallk      = (lua_pcallk_t)dlsym(h, "lua_pcallk");
    p_lua_tolstring   = (lua_tolstring_t)dlsym(h, "lua_tolstring");
    p_lua_settop      = (lua_settop_t)dlsym(h, "lua_settop");
    p_lua_getglobal   = (lua_getglobal_t)dlsym(h, "lua_getglobal");
    p_lua_type        = (lua_type_t)dlsym(h, "lua_type");
    p_lua_gettop      = (lua_gettop_t)dlsym(h, "lua_gettop");
    if (!p_luaL_loadstring || !p_lua_pcallk || !p_lua_gettop || !p_lua_tolstring || !p_lua_settop) {
        LOGE(JJDM_LOG " libgame lua symbols missing (loadstring=%p pcallk=%p gettop=%p)",
             (void*)p_luaL_loadstring, (void*)p_lua_pcallk, (void*)p_lua_gettop);
        return false;
    }
    LOGI(JJDM_LOG " lua C api ready (Lua 5.4, libgame.so) pcallk=%p gettop=%p",
         (void*)p_lua_pcallk, (void*)p_lua_gettop);
    return true;
}

static void LogErrThrottled(const char* what, const char* err) {
    static uint64_t s_lastMs = 0;
    static unsigned s_suppressed = 0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const uint64_t nowMs = (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
    if (s_lastMs != 0 && (nowMs - s_lastMs) < 2000) { ++s_suppressed; return; }
    if (s_suppressed) {
        LOGE(JJDM_LOG " %s: %s (+%u 条同类已抑制)", what, err ? err : "?", s_suppressed);
        s_suppressed = 0;
    } else {
        LOGE(JJDM_LOG " %s: %s", what, err ? err : "?");
    }
    s_lastMs = nowMs;
}

static bool RunLua(lua_State* L, const char* chunk) {
    if (p_luaL_loadstring(L, chunk) != 0) {
        const char* err = p_lua_tolstring ? p_lua_tolstring(L, -1, nullptr) : "load err";
        LogErrThrottled("loadstring", err);
        if (p_lua_settop) p_lua_settop(L, -2);
        return false;
    }
    if (p_lua_pcallk(L, 0, 0, 0, 0, nullptr) != 0) {
        const char* err = p_lua_tolstring ? p_lua_tolstring(L, -1, nullptr) : "pcallk err";
        LogErrThrottled("pcallk", err);
        if (p_lua_settop) p_lua_settop(L, -2);
        return false;
    }
    return true;
}

static bool IsTableGlobal(lua_State* L, const char* name) {
    if (!p_lua_getglobal || !p_lua_type || !p_lua_settop) return false;
    p_lua_getglobal(L, name);
    const int type = p_lua_type(L, -1);
    p_lua_settop(L, -2);
    return type == 5; /* LUA_TTABLE */
}

static const char kInstallScript[] = R"LUA(
if type(CombatFunc) ~= 'table' or type(CTXDefine) ~= 'table' then return end
local CF, ET = CombatFunc, CTXDefine.ENTITY_TYPE
local W = __jjdm_wrap
if not W then W = {}; __jjdm_wrap = W end
if type(CF.DoSubHp) == 'function' and W.cf == CF and W.sub == CF.DoSubHp then return end
local pcall, type, select = pcall, type, select
JJDM = JJDM or {}
JJDM.v = 1
JJDM.ok = nil
JJDM.dmg = JJDM.dmg or 1
JJDM.inv = JJDM.inv or false
JJDM.nocd = JJDM.nocd or false
local hero = {}
if ET and ET.HERO then hero[ET.HERO] = true end
if ET and ET.AID_HERO then hero[ET.AID_HERO] = true end
local function etype(w, uid)
  if uid == nil then return nil end
  local ok, ei = pcall(function() return w:GetEntityImplByUid(uid) end)
  if not ok or ei == nil then return nil end
  local ok2, od = pcall(function() return ei.m_ObjData end)
  if not ok2 or od == nil then return nil end
  local ok3, et = pcall(function() return od:GetEntityType() end)
  if not ok3 then return nil end
  return et
end
local function isHero(w, uid)
  local et = etype(w, uid)
  return et ~= nil and hero[et] == true
end
local UID_KEYS = { 'uid', 'casterUid', 'castUid', 'attackUid', 'oUid', 'm_Uid', 'entityUid', 'srcUid', 'sourceUid' }
local function isHeroInTable(w, t)
  for i = 1, #UID_KEYS do
    local ok, u = pcall(function() return t[UID_KEYS[i]] end)
    if ok and type(u) == 'number' and isHero(w, u) then return true end
  end
  return false
end
local function isHeroArgs(w, ...)
  local n = select('#', ...)
  for i = 1, n do
    local v = select(i, ...)
    if type(v) == 'number' then
      if isHero(w, v) then return true end
    elseif type(v) == 'table' then
      if isHeroInTable(w, v) then return true end
    end
  end
  return false
end
local function safeHeroArgs(w, ...)
  local ok, res = pcall(isHeroArgs, w, ...)
  return ok and res == true
end
local o_sub = CF.DoSubHp
if type(o_sub) == 'function' then
  function CF:DoSubHp(worldImpl, uid, damage, attackUid, ...)
    local J = JJDM
    if J.inv and isHero(worldImpl, uid) then return end
    local m = J.dmg
    if m and m ~= 1 and isHero(worldImpl, attackUid) then
      damage = damage * m
    end
    return o_sub(self, worldImpl, uid, damage, attackUid, ...)
  end
  W.cf, W.sub = CF, CF.DoSubHp
end
local o_enter = CF.EnterSkillCd
if type(o_enter) == 'function' then
  function CF:EnterSkillCd(worldImpl, ...)
    if JJDM.nocd and safeHeroArgs(worldImpl, ...) then return end
    return o_enter(self, worldImpl, ...)
  end
  W.enter = CF.EnterSkillCd
end
JJDM.ok = (type(CF.DoSubHp) == 'function')
)LUA";

static void SyncOnLua(lua_State* L) {
    if (!g_ready.load() || !L) return;
    if (!IsTableGlobal(L, "CombatFunc")) return;
    if (!RunLua(L, kInstallScript)) return;
    const int dmg = g_dmgMult.load();
    const bool inv = g_inv.load();
    const bool nocd = g_nocd.load();
    char buf[128];
    snprintf(buf, sizeof(buf), "if JJDM then JJDM.dmg=%d JJDM.inv=%s JJDM.nocd=%s end",
             dmg, inv ? "true" : "false", nocd ? "true" : "false");
    if (!RunLua(L, buf)) return;
    if (!g_patched.exchange(true)) {
        LOGI(JJDM_LOG " lua patch installed (state=%p)", (void*)L);
    }
    g_wantSync.store(false, std::memory_order_relaxed);
    {
        static uint64_t s_lastMs = 0;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        const uint64_t nowMs = (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
        if ((nowMs - s_lastMs) >= 2000) {
            s_lastMs = nowMs;
            LOGI(JJDM_LOG " sync dmg=%d inv=%d nocd=%d", dmg, (int)inv, (int)nocd);
        }
    }
}

static inline void SyncFromLuaEntry(lua_State* L) {
    if (g_inHook.exchange(true, std::memory_order_acq_rel)) return;
    static void* s_states[8] = {0};
    static int s_nstates = 0;
    bool known = false;
    for (int i = 0; i < s_nstates; ++i) if (s_states[i] == (void*)L) { known = true; break; }
    if (!known && s_nstates < 8) {
        s_states[s_nstates++] = (void*)L;
        LOGI(JJDM_LOG " lua state #%d = %p", s_nstates, (void*)L);
    }
    const uint32_t c = g_hookCalls.fetch_add(1, std::memory_order_relaxed);
    if (c == 0) LOGI(JJDM_LOG " lua hook 首次触发 state=%p", (void*)L);
    else if ((c % 5000) == 0) LOGI(JJDM_LOG " lua hook calls=%u patched=%d nstates=%d", c, (int)g_patched.load(), s_nstates);
    bool want = g_wantSync.load(std::memory_order_relaxed);
    if (!g_patched.load(std::memory_order_relaxed) && c >= 20) want = true;
    if (want) SyncOnLua(L);
    g_inHook.store(false, std::memory_order_release);
}

static int Hook_lua_gettop(lua_State* L) {
    SyncFromLuaEntry(L);
    return g_origGettop ? g_origGettop(L) : 0;
}

static int Hook_lua_pcallk(lua_State* L, int nargs, int nres, int errfunc,
                           intptr_t ctx, void* k) {
    SyncFromLuaEntry(L);
    return (g_origPcallk ? g_origPcallk : p_lua_pcallk)(L, nargs, nres, errfunc, ctx, k);
}

static bool InstallLuaHooks() {
    if (g_hooksInstalled.load()) return true;
    if (p_lua_gettop &&
        DobbyHook((void*)p_lua_gettop, (void*)Hook_lua_gettop, (void**)&g_origGettop) == 0) {
        LOGI(JJDM_LOG " hooked lua_gettop @ %p", (void*)p_lua_gettop);
    } else {
        LOGE(JJDM_LOG " hook lua_gettop 失败");
    }
    if (p_lua_pcallk &&
        DobbyHook((void*)p_lua_pcallk, (void*)Hook_lua_pcallk, (void**)&g_origPcallk) == 0) {
        LOGI(JJDM_LOG " hooked lua_pcallk @ %p", (void*)p_lua_pcallk);
    } else {
        LOGE(JJDM_LOG " hook lua_pcallk 失败");
    }
    if (!g_origPcallk && !g_origGettop) {
        LOGE(JJDM_LOG " lua hook 全部失败");
        return false;
    }
    g_hooksInstalled.store(true);
    g_ready.store(true);
    g_wantSync.store(true);
    LOGI(JJDM_LOG " init ok (lua hook 路线，零 il2cpp 依赖)");
    return true;
}

static bool JjdmsfMapsContain(const char* needle) {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    static char buf[768 * 1024];
    const size_t got = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[got] = '\0';
    return strstr(buf, needle) != nullptr;
}

static std::atomic<bool> g_workerStarted{false};

static void JjdmsfNativeWorker() {
    uint64_t lastBump = 0;
    for (;;) {
        if (!g_ready.load(std::memory_order_acquire)) {
            if (JjdmsfMapsContain("libgame.so") && !g_hooksInstalled.load()) {
                if (LoadLuaApi()) InstallLuaHooks();
            }
        } else {
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            const uint64_t nowMs = (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
            if (lastBump == 0 || (nowMs - lastBump) >= 1000) {
                lastBump = nowMs;
                g_wantSync.store(true, std::memory_order_relaxed);
            }
        }
        usleep(200 * 1000);
    }
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* /*vm*/, void* /*reserved*/) {
    bool expect = false;
    if (g_workerStarted.compare_exchange_strong(expect, true)) {
        std::thread(JjdmsfNativeWorker).detach();
    }
    LOGI(JJDM_LOG " hook so loaded (new mod-menu private hook)");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_jjdmsf_JjdmsfHooks_nativeSync(JNIEnv* /*env*/, jclass /*cls*/,
        jint dmg, jint inv, jint nocd) {
    if (dmg < 1) dmg = 1;
    if (dmg > 100) dmg = 100;
    g_dmgMult.store((int)dmg, std::memory_order_relaxed);
    g_inv.store(inv != 0, std::memory_order_relaxed);
    g_nocd.store(nocd != 0, std::memory_order_relaxed);
    g_wantSync.store(true, std::memory_order_relaxed);
    LOGI(JJDM_LOG " state dmg=%d inv=%d nocd=%d", (int)dmg, (int)(inv != 0), (int)(nocd != 0));
}
