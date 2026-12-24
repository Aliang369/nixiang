// ============================================================================
// 遇见 2.0.3.0 (com.kqengine.meet) — 星光版 yujian 私有 native bridge
// libyujian_hook.so：不携带 WB 壳；仅使用官方 libClient.so 的稳定入口与 Lua API。
// 抓点来源：10_docs/遇见/技术文档.md（2 个原生桩 + 4 个 Lua 原文）。
//   Game::PlayerRole::Update RVA 0x3f2f3c：辅助缓存本地玩家 id
//   Game::HurtInfo::HurtInfo  RVA 0x4a8068：无敌/伤害原生路径
//   lua_pcall 导出入口：捕获主 Lua 状态，注入 _wb_q 与四段原文脚本
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "dobby.h"

#define YJ_LOG "Yujian"
#define TPL_LOG "[Yujian]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, YJ_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, YJ_LOG, __VA_ARGS__)

static const char* kTargetLib = "libClient.so";
static constexpr int kLuaGlobalsIndex = -10002; // Lua 5.1

// 菜单默认：百倍伤害 1、移动速度 1、两个开关关。
static std::atomic<int>     g_dmg{1};
static std::atomic<bool>    g_inv{false};
static std::atomic<bool>    g_inf{false};
static std::atomic<int>     g_speed{1};
static std::atomic<uint32_t> g_localPlayerId{0};

static std::atomic<bool> g_hooksInstalled{false};
static std::atomic<bool> g_luaReady{false};
static std::atomic<uint32_t> g_pcallCount{0};
static std::atomic<uint32_t> g_bootstrapAttempts{0};
static std::atomic<bool> g_injecting{false};
static std::atomic<void*> g_luaState{nullptr};
static std::mutex g_installMutex;

// ---- 官方 libClient 导出 Lua 5.1 C API ----
typedef int  (*lua_gettop_fn)(void*);
typedef void (*lua_settop_fn)(void*, int);
typedef int  (*lua_loadbuffer_fn)(void*, const char*, size_t, const char*);
typedef int  (*lua_pcall_fn)(void*, int, int, int);
typedef int  (*lua_tointeger_fn)(void*, int);
typedef int  (*lua_CFunction)(void*);
typedef void (*lua_pushcclosure_fn)(void*, lua_CFunction, int);
typedef void (*lua_pushnumber_fn)(void*, double);
typedef void (*lua_setfield_fn)(void*, int, const char*);

static lua_gettop_fn g_luaGetTop = nullptr;
static lua_settop_fn g_luaSetTop = nullptr;
static lua_loadbuffer_fn g_luaLoadBuffer = nullptr;
static lua_pcall_fn g_luaPcallOrig = nullptr;
static lua_tointeger_fn g_luaToInteger = nullptr;
static lua_pushcclosure_fn g_luaPushCclosure = nullptr;
static lua_pushnumber_fn g_luaPushNumber = nullptr;
static lua_setfield_fn g_luaSetField = nullptr;

// ---- 原函数转发指针 ----
typedef void (*player_role_update_fn)(void*, uint32_t);
static player_role_update_fn g_origPlayerRoleUpdate = nullptr;
extern "C" __attribute__((visibility("hidden"))) void* g_yujian_orig_hurtinfo = nullptr;
extern "C" void yujian_hurtinfo_hook();

// ---- 四个 slot 的 Lua 原文（与 10_docs/遇见/技术文档.md §4.6 逐字一致） ----
static const char kSlot1Lua[] = R"YJ1(
local _cs={'Character','Player','PlayerPVE','PlayerRobot','PlayerRole','PlayerRoleMate','Pet','RolePet','Monster','Npc','Robot','Spirit','Penguin','Plant'}
local function isMine(c)
 if not c then return false end
 local ok,r=pcall(function() return (PlayerRole~=nil and c==PlayerRole) or c:isRole() or c:isMate() or c:isRobot() or c:isPlayerRobotTeam() or c:isPet() end)
 return ok and r and true or false
end
local ok,cnt=pcall(function()
 if type(Character)~='table' then return 0 end
 local n=0
 for _,nm in ipairs(_cs) do
  pcall(function()
   local t=_G[nm]
   if type(t)=='table' and type(t.setHP)=='function' and not t._wb_setHP then
    local orig=t.setHP
    t._wb_setHP=orig
    t.setHP=function(c,hp,wai)
     pcall(function()
      if _wb_q and hp and isMine(c) then
       local s1=select(1,_wb_q())
       if s1==1 then local mx=c:getHPMax() if mx and hp<mx then hp=mx end end
      end
     end)
     return orig(c,hp,wai)
    end
    n=n+1
   end
  end)
 end
 return n
end)
if ok and cnt>0 then _wb_ok_1=true end
local _last=-1
pcall(function()
 local LC=LuaClient
 if type(LC)=='table' and type(LC.update)=='function' and not LC._wb_u1 then
  local o=LC.update
  LC._wb_u1=o
  LC.update=function(...)
   pcall(function()
    local tm=(os and os.time and pcall(os.time)) and select(2,pcall(os.time)) or -1
    if type(tm)=='number' and tm>=0 and tm==_last then return end
    _last=tm
    if _wb_q and PlayerRole and PlayerRole.getHP and PlayerRole.setHP then
     local s1=select(1,_wb_q())
     if s1==1 then local mx=PlayerRole:getHPMax() local cur=PlayerRole:getHP() if mx and cur and cur<mx then PlayerRole:setHP(mx) end end
    end
   end)
   return o(...)
  end
 end
end)
)YJ1";
static const char kSlot2Lua[] = R"YJ2(
local _cs={'Character','Player','PlayerPVE','PlayerRobot','PlayerRole','PlayerRoleMate','Pet','RolePet','Monster','Npc','Robot','Spirit','Penguin','Plant'}
local function isMine(c)
 if not c then return false end
 local ok,r=pcall(function() return (PlayerRole~=nil and c==PlayerRole) or c:isRole() or c:isMate() or c:isRobot() or c:isPlayerRobotTeam() or c:isPet() end)
 return ok and r and true or false
end
local ok,cnt=pcall(function()
 if type(Character)~='table' then return 0 end
 local n=0
 for _,nm in ipairs(_cs) do
  pcall(function()
   local t=_G[nm]
   if type(t)=='table' and type(t.modifyHP)=='function' and not t._wb_modifyHP then
    local orig=t.modifyHP
    t._wb_modifyHP=orig
    t.modifyHP=function(c,dv)
     pcall(function()
      if _wb_q and type(dv)=='number' and dv<0 then
       local _,s2= _wb_q()
       if s2 and s2>1 then
        local caster=nil
        pcall(function() caster=SkillMgr.getResultCaster() end)
        if not caster then pcall(function() caster=BuffMgr.getResultCaster() end) end
        if caster and isMine(caster) and not isMine(c) then dv=dv*s2 end
       end
      end
     end)
     return orig(c,dv)
    end
    n=n+1
   end
  end)
 end
 return n
end)
if ok and cnt>0 then _wb_ok_2=true end
)YJ2";
static const char kSlot3Lua[] = R"YJ3(
local _cs={'Character','Player','PlayerPVE','PlayerRobot','PlayerRole','PlayerRoleMate','Pet','RolePet','Monster','Npc','Robot','Spirit','Penguin','Plant'}
local function isMine(c)
 if not c then return false end
 local ok,r=pcall(function() return (PlayerRole~=nil and c==PlayerRole) or c:isRole() or c:isMate() or c:isRobot() or c:isPlayerRobotTeam() or c:isPet() end)
 return ok and r and true or false
end
local function wrapCD()
 local n=0
 pcall(function()
  local CSD=CharacterSkillData
  if type(CSD)~='table' then return end
  local function on(sd) local ok,r=pcall(function() if not _wb_q then return false end local _,_,cd=_wb_q() return cd==1 and isMine(sd._character) end) return ok and r and true or false end
  if CSD.startCD and not CSD._wb_startCD then local o=CSD.startCD CSD._wb_startCD=o CSD.startCD=function(sd) if on(sd) then sd._leftCD=0 return end return o(sd) end n=n+1 end
  if CSD.isCD and not CSD._wb_isCD then local o=CSD.isCD CSD._wb_isCD=o CSD.isCD=function(sd) if on(sd) then return false end return o(sd) end n=n+1 end
  if CSD.getCDProgress and not CSD._wb_getCDProgress then local o=CSD.getCDProgress CSD._wb_getCDProgress=o CSD.getCDProgress=function(sd) if on(sd) then return 0 end return o(sd) end n=n+1 end
 end)
 for _,nm in ipairs(_cs) do
  pcall(function()
   local t=_G[nm]
   if type(t)=='table' and type(t.getWeaponCD)=='function' and not t._wb_wcd then
    local o=t.getWeaponCD t._wb_wcd=o
    t.getWeaponCD=function(c) local cd=false pcall(function() if _wb_q then local _,_,v=_wb_q() cd=(v==1) and isMine(c) end end) if cd then return 0 end return o(c) end
    n=n+1
   end
  end)
 end
 return n
end
if wrapCD()>0 then _wb_ok_3=true end
pcall(function()
 local LC=LuaClient
 if type(LC)=='table' and type(LC.update)=='function' and not LC._wb_u3 then
  local o=LC.update local _t=-1
  LC._wb_u3=o
  LC.update=function(...)
   pcall(function() local ok,v=pcall(os.time) if ok and type(v)=='number' and v==_t then return end _t=v wrapCD() end)
   return o(...)
  end
 end
end)
)YJ3";
static const char kSlot4Lua[] = R"YJ4(
local _cs={'Character','Player','PlayerPVE','PlayerRobot','PlayerRole','PlayerRoleMate','Pet','RolePet','Monster','Npc','Robot','Spirit','Penguin','Plant'}
local function isMine(c)
 if not c then return false end
 local ok,r=pcall(function() return (PlayerRole~=nil and c==PlayerRole) or c:isRole() or c:isMate() or c:isRobot() or c:isPlayerRobotTeam() or c:isPet() end)
 return ok and r and true or false
end
local ok,cnt=pcall(function()
 if type(Character)~='table' then return 0 end
 local n=0
 for _,nm in ipairs(_cs) do
  pcall(function()
   local t=_G[nm]
   if type(t)=='table' and type(t.syncMoveSpeed)=='function' and not t._wb_sms then
    local o=t.syncMoveSpeed t._wb_sms=o
    t.syncMoveSpeed=function(c,v)
     pcall(function()
      if _wb_q and v and isMine(c) then
       local _,_,_,spd=_wb_q()
       if spd and spd>1 then v=v*spd end
      end
     end)
     return o(c,v)
    end
    n=n+1
   end
  end)
 end
 return n
end)
if ok and cnt>0 then _wb_ok_4=true end
pcall(function()
 local LC=LuaClient
 if type(LC)=='table' and type(LC.update)=='function' and not LC._wb_u4 then
  local o=LC.update local _t=-1
  LC._wb_u4=o
  LC.update=function(...)
   pcall(function()
    local ok,v=pcall(os.time) if ok and type(v)=='number' and v==_t then return end _t=v
    if PlayerRole and PlayerRole.getMoveSpeed and PlayerRole.setMoveSpeed then PlayerRole:setMoveSpeed(PlayerRole:getMoveSpeed()) end
   end)
   return o(...)
  end
 end
end)
)YJ4";

// _wb_q：抓点中的 WB Lua 状态桥等价物。顺序固定为 s1 无敌、s2 伤害、s3 无限技能、s4 移速。
static int lua_wb_q(void* L) {
    int dmg = g_dmg.load(std::memory_order_relaxed);
    if (dmg < 1) dmg = 1;
    if (dmg > 100) dmg = 100;
    int spd = g_speed.load(std::memory_order_relaxed);
    if (spd < 1) spd = 1;
    if (spd > 5) spd = 5;
    if (!g_luaPushNumber) return 0;
    g_luaPushNumber(L, g_inv.load(std::memory_order_relaxed) ? 1.0 : 0.0);
    g_luaPushNumber(L, static_cast<double>(dmg));
    g_luaPushNumber(L, g_inf.load(std::memory_order_relaxed) ? 1.0 : 0.0);
    g_luaPushNumber(L, static_cast<double>(spd));
    return 4;
}

static int RunLuaInt(void* L, const char* code, size_t len, int* out) {
    if (!L || !g_luaGetTop || !g_luaSetTop || !g_luaLoadBuffer || !g_luaPcallOrig) return -100;
    int top = g_luaGetTop(L);
    int rc = g_luaLoadBuffer(L, code, len, "yujian");
    if (rc != 0) { g_luaSetTop(L, top); return -1; }
    rc = g_luaPcallOrig(L, 0, 1, 0);
    if (rc != 0) { g_luaSetTop(L, top); return -2; }
    int v = g_luaToInteger ? g_luaToInteger(L, -1) : 0;
    g_luaSetTop(L, top);
    if (out) *out = v;
    return 0;
}

static bool ProbeLuaReady(void* L) {
    static const char kProbe[] =
        "return (type(LuaClient)=='table' and type(LuaClient.update)=='function' "
        "and type(Character)=='table' and type(CharacterSkillData)=='table' "
        "and type(PlayerRole)=='table' and type(PlayerRole.getHP)=='function' "
        "and type(PlayerRole.setHP)=='function' and type(PlayerRole.getMoveSpeed)=='function' "
        "and type(PlayerRole.setMoveSpeed)=='function') and 1 or 0";
    int v = 0;
    return RunLuaInt(L, kProbe, sizeof(kProbe) - 1, &v) == 0 && v == 1;
}

static void InstallWbQ(void* L) {
    if (!g_luaGetTop || !g_luaSetTop || !g_luaPushCclosure || !g_luaSetField) return;
    int top = g_luaGetTop(L);
    g_luaPushCclosure(L, lua_wb_q, 0);
    g_luaSetField(L, kLuaGlobalsIndex, "_wb_q");
    g_luaSetTop(L, top);
}

static bool RunSlotScript(void* L, const char* code, int slot) {
    char buf[4096];
    int n = std::snprintf(buf, sizeof(buf), "%s\nreturn _wb_ok_%d and 1 or 0\n", code, slot);
    if (n <= 0 || n >= static_cast<int>(sizeof(buf))) return false;
    int v = 0;
    return RunLuaInt(L, buf, static_cast<size_t>(n), &v) == 0 && v == 1;
}

static void TryBootstrap(void* L) {
    if (g_luaReady.load(std::memory_order_acquire)) return;
    uint32_t n = g_pcallCount.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n != 1 && (n % 32) != 0) return;
    if (!g_luaGetTop || !g_luaSetTop || !g_luaLoadBuffer || !g_luaPcallOrig || !g_luaToInteger) return;
    if (!ProbeLuaReady(L)) return;
    InstallWbQ(L);
    bool a = RunSlotScript(L, kSlot1Lua, 1);
    bool b = RunSlotScript(L, kSlot2Lua, 2);
    bool c = RunSlotScript(L, kSlot3Lua, 3);
    bool d = RunSlotScript(L, kSlot4Lua, 4);
    if (a && b && c && d) {
        g_luaReady.store(true, std::memory_order_release);
        LOGI(TPL_LOG " lua bootstrap ready slots=4 state dmg=%d inv=%d inf=%d speed=%d",
             g_dmg.load(), g_inv.load() ? 1 : 0, g_inf.load() ? 1 : 0, g_speed.load());
    } else if (g_bootstrapAttempts.fetch_add(1) < 4) {
        LOGW(TPL_LOG " lua bootstrap incomplete ok=%d%d%d%d", a ? 1 : 0, b ? 1 : 0, c ? 1 : 0, d ? 1 : 0);
    }
}

static int Hook_lua_pcall(void* L, int nargs, int nresults, int errfunc) {
    if (!g_luaPcallOrig) return 0;
    int rc = g_luaPcallOrig(L, nargs, nresults, errfunc);
    if (L && g_hooksInstalled.load(std::memory_order_acquire)) {
        g_luaState.store(L, std::memory_order_relaxed);
        if (!g_luaReady.load(std::memory_order_acquire) && !g_injecting.exchange(true)) {
            TryBootstrap(L);
            g_injecting.store(false);
        }
    }
    return rc;
}

static void Hook_PlayerRoleUpdate(void* self, uint32_t dt) {
    if (self) {
        uint32_t v = *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(self) + 0xa8);
        if (v != 0) g_localPlayerId.store(v, std::memory_order_relaxed);
    }
    if (g_origPlayerRoleUpdate) g_origPlayerRoleUpdate(self, dt);
}

// yujian_hurtinfo_hook 的 C 助手：frame 布局见 yujian_capture.S。
extern "C" void yujian_on_hurtinfo(uint64_t* frame) {
    uint32_t w1 = static_cast<uint32_t>(frame[1] & 0xffffffffULL);
    uint32_t w2 = static_cast<uint32_t>(frame[2] & 0xffffffffULL);
    uint32_t pid = g_localPlayerId.load(std::memory_order_relaxed);
    if (pid == 0) return;
    uint8_t* f = reinterpret_cast<uint8_t*>(frame);
    const double* d[5] = {
        reinterpret_cast<const double*>(f + 0x60),
        reinterpret_cast<const double*>(f + 0x70),
        reinterpret_cast<const double*>(f + 0x80),
        reinterpret_cast<const double*>(f + 0x90),
        reinterpret_cast<const double*>(f + 0xa0),
    };
    if (pid == w1 && pid != w2) {
        if (g_inv.load(std::memory_order_relaxed)) {
            for (int i = 0; i < 5; ++i) *const_cast<double*>(d[i]) = 0.0;
        }
        return;
    }
    if (pid == w2 && pid != w1) {
        int m = g_dmg.load(std::memory_order_relaxed);
        if (m >= 2 && m <= 100) {
            double v0 = *d[0];
            if (v0 != 0.0) {
                const double scale = static_cast<double>(m);
                const double lim = 1e18;
                for (int i = 0; i < 5; ++i) {
                    double v = *d[i] * scale;
                    v = std::fmax(std::fmin(v, lim), -lim);
                    *const_cast<double*>(d[i]) = v;
                }
            }
        }
    }
}

// ---- /proc/self/maps：文件偏移 -> 运行期 VA ----
static void* FileOffToVa(const char* lib, uintptr_t rva) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return nullptr;
    char line[768];
    void* best = nullptr;
    int bestRank = -1;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, lib)) continue;
        unsigned long s = 0, e = 0, off = 0;
        char perm[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s %lx", &s, &e, perm, &off) != 4) continue;
        if (e <= s) continue;
        uintptr_t span = static_cast<uintptr_t>(e - s);
        if (rva < static_cast<uintptr_t>(off) || rva >= static_cast<uintptr_t>(off) + span) continue;
        int rank = std::strchr(perm, 'x') ? 2 : 1;
        if (rank > bestRank) {
            bestRank = rank;
            best = reinterpret_cast<void*>(s + (rva - static_cast<uintptr_t>(off)));
        }
    }
    std::fclose(fp);
    return best;
}

static bool isLibraryLoaded(const char* lib) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[768];
    bool found = false;
    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strstr(line, lib)) { found = true; break; }
    }
    std::fclose(fp);
    return found;
}

static bool CheckWords(void* va, uint32_t a, uint32_t b, uint32_t c, const char* tag) {
    uint32_t* p = reinterpret_cast<uint32_t*>(va);
    if (p[0] != a || p[1] != b || p[2] != c) {
        LOGW(TPL_LOG " %s prologue drift got=%08X/%08X/%08X want=%08X/%08X/%08X",
             tag, p[0], p[1], p[2], a, b, c);
        return false;
    }
    return true;
}

static bool InstallAllHooks() {
    std::lock_guard<std::mutex> lk(g_installMutex);
    if (g_hooksInstalled.load()) return true;
    void* h = dlopen(kTargetLib, RTLD_NOW);
    if (!h) { LOGW(TPL_LOG " dlopen %s failed: %s", kTargetLib, dlerror()); return false; }
    g_luaGetTop = reinterpret_cast<lua_gettop_fn>(dlsym(h, "lua_gettop"));
    g_luaSetTop = reinterpret_cast<lua_settop_fn>(dlsym(h, "lua_settop"));
    g_luaLoadBuffer = reinterpret_cast<lua_loadbuffer_fn>(dlsym(h, "luaL_loadbuffer"));
    g_luaToInteger = reinterpret_cast<lua_tointeger_fn>(dlsym(h, "lua_tointeger"));
    g_luaPushCclosure = reinterpret_cast<lua_pushcclosure_fn>(dlsym(h, "lua_pushcclosure"));
    g_luaPushNumber = reinterpret_cast<lua_pushnumber_fn>(dlsym(h, "lua_pushnumber"));
    g_luaSetField = reinterpret_cast<lua_setfield_fn>(dlsym(h, "lua_setfield"));
    void* luaPcallVa = dlsym(h, "lua_pcall");
    if (!g_luaGetTop || !g_luaSetTop || !g_luaLoadBuffer || !g_luaToInteger ||
        !g_luaPushCclosure || !g_luaPushNumber || !g_luaSetField || !luaPcallVa) {
        LOGW(TPL_LOG " resolve lua api failed");
        return false;
    }
    int rc = DobbyHook(luaPcallVa, reinterpret_cast<void*>(Hook_lua_pcall),
                       reinterpret_cast<void**>(&g_luaPcallOrig));
    if (rc != 0 || !g_luaPcallOrig) { LOGW(TPL_LOG " lua_pcall DobbyHook rc=%d", rc); return false; }
    void* prva = FileOffToVa(kTargetLib, 0x3f2f3c);
    if (!prva || !CheckWords(prva, 0xd10603ffu, 0x6d1123e9u, 0xa9127bfdu, "PlayerRole::Update")) return false;
    rc = DobbyHook(prva, reinterpret_cast<void*>(Hook_PlayerRoleUpdate),
                   reinterpret_cast<void**>(&g_origPlayerRoleUpdate));
    if (rc != 0 || !g_origPlayerRoleUpdate) { LOGW(TPL_LOG " PlayerRole DobbyHook rc=%d", rc); return false; }
    void* hrva = FileOffToVa(kTargetLib, 0x4a8068);
    if (!hrva || !CheckWords(hrva, 0xfc180fecu, 0x6d00abebu, 0x6d01a3e9u, "HurtInfo")) return false;
    rc = DobbyHook(hrva, reinterpret_cast<void*>(yujian_hurtinfo_hook), &g_yujian_orig_hurtinfo);
    if (rc != 0 || !g_yujian_orig_hurtinfo) { LOGW(TPL_LOG " HurtInfo DobbyHook rc=%d", rc); return false; }
    g_hooksInstalled.store(true, std::memory_order_release);
    LOGI(TPL_LOG " hooks ready PlayerRole=0x%lx HurtInfo=0x%lx lua_pcall=%p",
         static_cast<unsigned long>(0x3f2f3c), static_cast<unsigned long>(0x4a8068), luaPcallVa);
    return true;
}

static void* WatchThread(void*) {
    while (!isLibraryLoaded(kTargetLib)) usleep(5000);
    for (int i = 0; i < 20 && !g_hooksInstalled.load(); ++i) {
        if (InstallAllHooks()) break;
        usleep(100000);
    }
    if (!g_hooksInstalled.load()) LOGW(TPL_LOG " hooks install failed");
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    pthread_t th;
    if (pthread_create(&th, nullptr, WatchThread, nullptr) == 0) pthread_detach(th);
    LOGI(TPL_LOG " hook so loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_yujian_YujianHooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint inf, jint speed) {
    (void)env; (void)cls;
    int d = static_cast<int>(dmg); if (d < 1) d = 1; if (d > 100) d = 100;
    int sp = static_cast<int>(speed); if (sp < 1) sp = 1; if (sp > 5) sp = 5;
    g_dmg.store(d, std::memory_order_relaxed);
    g_inv.store(inv != 0, std::memory_order_relaxed);
    g_inf.store(inf != 0, std::memory_order_relaxed);
    g_speed.store(sp, std::memory_order_relaxed);
    LOGI(TPL_LOG " state dmg=%d inv=%d inf=%d speed=%d", d, inv != 0 ? 1 : 0, inf != 0 ? 1 : 0, sp);
}
