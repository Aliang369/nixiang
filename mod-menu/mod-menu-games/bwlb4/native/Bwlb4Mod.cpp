// ============================================================================
// 保卫萝卜4 1.4.1 (com.feiyu.luobo4.m4399) — 星光版 bwlb4 私有 native bridge
// libbwlb4_hook.so：不携带 WB 壳；仅使用官方 libgame.so 的稳定入口与 Lua API。
// 抓点来源：10_docs/保卫萝卜4/保卫萝卜4_1.4.1_斌哥抓点.md。
//   nativeRender RVA 0x62bc68：同步四项开关到游戏 Lua
//   RVA 0x6326b8：捕获 [arg0+0x28] 的 Lua 状态句柄，随后原样转发
//   其余 5 处为原版保护/上报路径的必要配套旁路（均启动即装，不受菜单开关门控）
// ============================================================================
#include <android/log.h>
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "dobby.h"

#define BWLB4_LOG "Bwlb4"
#define TPL_LOG "[Bwlb4]"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, BWLB4_LOG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, BWLB4_LOG, __VA_ARGS__)

static const char* kTargetLib = "libgame.so";

// 菜单默认全关：d=1 即原伤害，其余 false。
static std::atomic<int>  g_dmg{1};
static std::atomic<bool> g_inv{false};
static std::atomic<bool> g_gold{false};
static std::atomic<bool> g_range{false};
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_hooksInstalled{false};
static std::atomic<bool> g_installAttempted{false};
static std::mutex g_installMutex;

static std::atomic<void*> g_luaState{nullptr};
static std::atomic<pid_t> g_luaOwnerTid{0};
static std::atomic<bool> g_luaReady{false};
static std::atomic<bool> g_stateDirty{true};
static std::atomic<uint64_t> g_renderCount{0};
static std::atomic<uint32_t> g_luaFailLogs{0};

// ---- libgame 内部 Lua API（由运行期上下文实读出的 RVA；不依赖导出符号） ----
typedef int (*lua_gettop_fn)(void*);
typedef void (*lua_settop_fn)(void*, int);
typedef int (*lua_loadbuffer_fn)(void*, const char*, size_t, const char*);
typedef int (*lua_pcall_fn)(void*, int, int, int);
typedef int (*lua_tointeger_fn)(void*, int);
static lua_gettop_fn g_luaGetTop = nullptr;
static lua_settop_fn g_luaSetTop = nullptr;
static lua_loadbuffer_fn g_luaLoadBuffer = nullptr;
static lua_pcall_fn g_luaPcall = nullptr;
static lua_tointeger_fn g_luaToInteger = nullptr;

// ---- 原函数转发指针 ----
typedef void (*native_render_fn)(void*, void*);
static native_render_fn g_origNativeRender = nullptr;
extern "C" {
__attribute__((visibility("hidden"))) void* g_bwlb4_orig_capture = nullptr;
void bwlb4_capture_lua();
}
static void* g_dummyOrigA = nullptr;
static void* g_dummyOrigB = nullptr;
static void* g_dummyOrigC = nullptr;
static void* g_dummyOrigD = nullptr;
static void* g_dummyOrigE = nullptr;

// 游戏专用 Lua 补丁：保持原函数语义，菜单关闭时透传。所有安装均幂等。
static const char kBwlb4BootstrapLua[] = R"BWLUA(
local function neutralize_anti_cheat()
  local ac = (_data and _data.AntiCheatData)
      or (package and package.loaded and package.loaded['data.AntiCheatData'])
      or rawget(_G, 'AntiCheatData')
  if ac and not ac.__bwlb4_ac then
    ac.__bwlb4_ac = true
    ac.isFuncOpen = function() return false end
    ac.checkOuterInsert = function() end
    ac.checkIfCheat = function() return false end
    ac.sendCheatInfo = function() end
    ac.sendCheatInfoToServer = function() end
    ac.getCheatInfo = function() return {} end
    ac.checkMaxHit = function() return false end
    ac.checkTowerDamage = function() return false end
    ac.bOpen = false
    ac.towerCheckOpen = false
    ac.coinCheckOpen = false
    ac.timeCheckOpen = false
    ac.otherCheckOpen = false
  end
end

neutralize_anti_cheat()
local ok = { damage = false, inv = false, gold = false, range = false }

-- slot1 百倍伤害：仅缩放非炮塔 Goods 的正数扣血参数。
local goods = (_class and _class.Goods)
    or (package and package.loaded and package.loaded['class.Goods'])
    or rawget(_G, 'Goods')
if goods and not goods.__bwlb4_dmg then
  local orig_curr = goods.subCurrHP
  local orig_next = goods.subNextHP
  if orig_curr and orig_next then
    goods.subCurrHP = function(self, val, tw, ...)
      local st = _G.__bwlb4_st
      local d = st and st.d or 1
      if d > 1 and type(val) == 'number' and val > 0
          and (not self.isTower or not self:isTower()) then
        val = val * d
      end
      return orig_curr(self, val, tw, ...)
    end
    goods.subNextHP = function(self, val, ...)
      local st = _G.__bwlb4_st
      local d = st and st.d or 1
      if d > 1 and type(val) == 'number' and val > 0
          and (not self.isTower or not self:isTower()) then
        val = val * d
      end
      return orig_next(self, val, ...)
    end
    goods.__bwlb4_dmg = true
  end
end
ok.damage = goods ~= nil and goods.__bwlb4_dmg == true

-- slot2 萝卜无敌：拦 terminalPoint 中萝卜血量单位的 subValue，并回补到初始血量。
local function is_carrot_unit(u)
  local c = _G.__bwlb4_cb
  local tp = c and c.terminalPoint
  if tp then
    for _, it in pairs(tp) do
      if it and it.nCarrotHp == u then return true end
    end
  end
  return false
end
local function wrap_carrot_hp(u)
  if not u then return end
  local mt = (debug and debug.getmetatable and debug.getmetatable(u)) or getmetatable(u)
  if mt and mt.subValue and not mt.__bwlb4_sv then
    local orig_sub = mt.subValue
    mt.subValue = function(self, v, ...)
      local st = _G.__bwlb4_st
      if st and st.i == 1 and is_carrot_unit(self) then return 0 end
      return orig_sub(self, v, ...)
    end
    mt.__bwlb4_sv = true
  end
end
local function sync_carrot(c)
  if c then _G.__bwlb4_cb = c else c = _G.__bwlb4_cb end
  local st = _G.__bwlb4_st
  if not (c and st and st.i == 1) then return end
  local tp = c.terminalPoint
  if not tp then return end
  for _, it in pairs(tp) do
    if it and it.nCarrotHp and it.nInitCarrotHp then
      wrap_carrot_hp(it.nCarrotHp)
      local ihp = it.nInitCarrotHp:getValue()
      if it.nCarrotHp:getValue() < ihp then it.nCarrotHp:setValue(ihp) end
    end
  end
end
_G.__bwlb4_sync_c = sync_carrot
local cb = (_class and _class.ChessBoard)
    or (package and package.loaded and package.loaded['gamescene.ChessBoard'])
    or rawget(_G, 'ChessBoard')
if cb and not cb.__bwlb4_inv then
  local orig_update = cb.updateCarrotHp
  local orig_add = cb.addCarrot
  if orig_update and orig_add then
    cb.updateCarrotHp = function(self, ...)
      _G.__bwlb4_cb = self
      sync_carrot(self)
      return orig_update(self, ...)
    end
    cb.addCarrot = function(self, ...)
      local r = orig_add(self, ...)
      _G.__bwlb4_cb = self
      sync_carrot(self)
      return r
    end
    cb.__bwlb4_inv = true
  end
end
if cb and cb.__bwlb4_inv then sync_carrot(_G.__bwlb4_cb) end
ok.inv = cb ~= nil and cb.__bwlb4_inv == true

-- slot3 无限金币：货币校验恒过，负扣款归零，不足 88888 时补到 99999。
local validator = (_validator and _validator.MoneyDataValidator)
    or (package and package.loaded and package.loaded['validator.MoneyDataValidator'])
if validator and not validator.__bwlb4_val then
  validator.validate = function() return true end
  validator.__bwlb4_val = true
end
local validator_root = rawget(_G, '_validator')
if validator_root and not validator_root.__bwlb4_val then
  validator_root.validate = function() return true end
  validator_root.__bwlb4_val = true
end
local function cap_game_layer(s)
  if s and s.getMoney and s.addGameLayerMoney then _G.__bwlb4_gl = s end
end
local glc = (_class and _class.GameLayer)
    or (package and package.loaded and package.loaded['gamescene.GameLayer'])
    or rawget(_G, 'GameLayer')
if glc and not glc.__bwlb4_gold then
  local orig_add_money = glc.addGameLayerMoney
  if orig_add_money then
    glc.addGameLayerMoney = function(self, nm, nt, ot, nl, ...)
      cap_game_layer(self)
      local st = _G.__bwlb4_st
      if st and st.g == 1 and type(nm) == 'number' and nm < 0
          and not _G.__bwlb4_inm then
        nm = 0
      end
      return orig_add_money(self, nm, nt, ot, nl, ...)
    end
  end
  local orig_get_money = glc.getMoney
  if orig_get_money then
    glc.getMoney = function(self, ...) cap_game_layer(self); return orig_get_money(self, ...) end
  end
  local orig_check_init = glc.checkInitMoney
  if orig_check_init then
    glc.checkInitMoney = function(self, ...) cap_game_layer(self); return orig_check_init(self, ...) end
  end
  local orig_load_money = glc.loadMoneyDataFromLocal
  if orig_load_money then
    glc.loadMoneyDataFromLocal = function(self, ...) cap_game_layer(self); return orig_load_money(self, ...) end
  end
  if glc.addGameLayerMoney and glc.getMoney then glc.__bwlb4_gold = true end
end
local function find_game_layer()
  local d = cc and cc.Director and cc.Director:getInstance()
  local sc = d and d:getRunningScene()
  if not sc then return nil end
  local q = { sc }
  local i = 1
  while i <= #q and i <= 48 do
    local n = q[i]; i = i + 1
    if n.getMoney and n.addGameLayerMoney then return n end
    local okc, cs = pcall(n.getChildren, n)
    if okc and type(cs) == 'table' then
      for _, ch in ipairs(cs) do q[#q + 1] = ch end
    end
  end
  return nil
end
_G.__bwlb4_sync_g = function()
  local st = _G.__bwlb4_st
  if not (st and st.g == 1) then return end
  local gl = rawget(_G, '__bwlb4_gl')
  local okc, cash = false, nil
  if gl and gl.getMoney and gl.addGameLayerMoney then
    okc, cash = pcall(gl.getMoney, gl)
  end
  if not okc then
    gl = find_game_layer()
    if gl then
      _G.__bwlb4_gl = gl
      okc, cash = pcall(gl.getMoney, gl)
    end
  end
  if okc and type(cash) == 'number' and cash < 88888 and not _G.__bwlb4_inm then
    _G.__bwlb4_inm = true
    pcall(gl.addGameLayerMoney, gl, 99999 - cash)
    _G.__bwlb4_inm = nil
  end
end
ok.gold = glc ~= nil and glc.__bwlb4_gold == true
    and validator ~= nil and validator.__bwlb4_val == true
    and validator_root ~= nil and validator_root.__bwlb4_val == true

-- slot4 全屏攻击：Tower.isInRange 在开启且目标非 nil 时恒真。
local tower = (_class and _class.Tower)
    or (package and package.loaded and package.loaded['tower.Tower'])
    or rawget(_G, 'Tower')
if tower and not tower.__bwlb4_range then
  local orig_in_range = tower.isInRange
  if orig_in_range then
    tower.isInRange = function(self, c, ...)
      local st = _G.__bwlb4_st
      if st and st.r == 1 and c ~= nil then return true end
      return orig_in_range(self, c, ...)
    end
    tower.__bwlb4_range = true
  end
end
ok.range = tower ~= nil and tower.__bwlb4_range == true

_G.__bwlb4_apply = function()
  if _G.__bwlb4_sync_c then _G.__bwlb4_sync_c(_G._gl and _G._gl.chessBoard) end
  if _G.__bwlb4_sync_g then _G.__bwlb4_sync_g() end
end
local all = ok.damage and ok.inv and ok.gold and ok.range
_G.__bwlb4_ready = all and true or false
_G.__bwlb4_apply()
if all then return 1 end
return 0
)BWLUA";

// ---- /proc/self/maps: 文件偏移 -> 运行期 VA（与模板既有私有 hook 同一方法） ----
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
        uintptr_t span = (uintptr_t)(e - s);
        if (rva < (uintptr_t)off || rva >= (uintptr_t)off + span) continue;
        int rank = std::strchr(perm, 'x') ? 2 : 1;
        if (rank > bestRank) {
            bestRank = rank;
            best = reinterpret_cast<void*>(s + (rva - (uintptr_t)off));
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

static bool InstallOne(const char* tag, uintptr_t rva, uint32_t w0, uint32_t w1, uint32_t w2, void* hook, void** orig) {
    void* va = FileOffToVa(kTargetLib, rva);
    if (!va) { LOGW(TPL_LOG " %s rva 0x%lx not mapped", tag, (unsigned long)rva); return false; }
    uint32_t* p = reinterpret_cast<uint32_t*>(va);
    if (p[0] != w0 || p[1] != w1 || p[2] != w2) {
        LOGW(TPL_LOG " %s prologue drift @rva 0x%lx got=%08X/%08X/%08X want=%08X/%08X/%08X",
             tag, (unsigned long)rva, p[0], p[1], p[2], w0, w1, w2);
        return false;
    }
    int rc = DobbyHook(va, hook, orig);
    if (rc != 0) { LOGW(TPL_LOG " %s DobbyHook rc=%d", tag, rc); return false; }
    LOGI(TPL_LOG " %s hooked @rva 0x%lx va=%p", tag, (unsigned long)rva, va);
    return true;
}

static int RunLua(const char* code, bool captureResult, int* result) {
    void* L = g_luaState.load(std::memory_order_acquire);
    if (!L || !g_luaGetTop || !g_luaSetTop || !g_luaLoadBuffer || !g_luaPcall) return -100;
    int top = g_luaGetTop(L);
    int rc = g_luaLoadBuffer(L, code, std::strlen(code), "bwlb4");
    if (rc != 0) {
        if (g_luaFailLogs.fetch_add(1) < 4) LOGW(TPL_LOG " lua load failed rc=%d", rc);
        g_luaSetTop(L, top);
        return -1;
    }
    rc = g_luaPcall(L, 0, captureResult ? 1 : 0, 0);
    if (rc != 0) {
        if (g_luaFailLogs.fetch_add(1) < 4) LOGW(TPL_LOG " lua pcall failed rc=%d", rc);
        g_luaSetTop(L, top);
        return -2;
    }
    if (captureResult && g_luaToInteger && result) {
        *result = g_luaToInteger(L, -1);
    }
    g_luaSetTop(L, top);
    return 0;
}

// 0x62bc68 nativeRender：先放行原渲染，再做菜单状态到 Lua 的节流同步。
static void Hook_nativeRender(void* a0, void* a1) {
    if (g_origNativeRender) g_origNativeRender(a0, a1);
    void* L = g_luaState.load(std::memory_order_acquire);
    if (!L) return;
    // 与 WB 原生同步器一致：只有捕获该 Lua 状态的线程才允许调用 Lua API。
    if (g_luaOwnerTid.load(std::memory_order_acquire) != static_cast<pid_t>(syscall(__NR_gettid))) return;
    uint64_t n = g_renderCount.fetch_add(1) + 1;
    if (!g_luaReady.load(std::memory_order_acquire) && (n == 1 || (n % 60) == 0)) {
        int res = 0;
        int rc = RunLua(kBwlb4BootstrapLua, true, &res);
        if (rc == 0 && res == 1) {
            bool first = !g_luaReady.exchange(true);
            if (first) LOGI(TPL_LOG " lua bootstrap ready");
        }
    }
    bool dirty = g_stateDirty.exchange(false);
    if (dirty || (n % 30) == 0) {
        char script[256];
        std::snprintf(script, sizeof(script),
            "_G.__bwlb4_st={d=%d,i=%d,g=%d,r=%d};if _G.__bwlb4_apply then _G.__bwlb4_apply() end",
            g_dmg.load(), g_inv.load() ? 1 : 0, g_gold.load() ? 1 : 0, g_range.load() ? 1 : 0);
        int rc = RunLua(script, false, nullptr);
        if (rc != 0 && dirty) g_stateDirty.store(true);
    }
}

// 0x6326b8：由 bwlb4_capture.S 保存全部参数寄存器，调用本助手后尾跳原函数。
extern "C" __attribute__((visibility("hidden"))) void bwlb4_on_capture(void* p) {
    if (!p) return;
    g_luaOwnerTid.store(static_cast<pid_t>(syscall(__NR_gettid)), std::memory_order_release);
    void* prev = g_luaState.exchange(p, std::memory_order_acq_rel);
    if (prev != p) {
        g_luaReady.store(false, std::memory_order_release);
        g_renderCount.store(0, std::memory_order_release);
        g_stateDirty.store(true);
        LOGI(TPL_LOG " lua state captured %p", p);
    }
}

// ---- 五处配套保护/上报旁路（均无菜单开关，启动即装） ----
static uintptr_t Hook_noopA(uintptr_t a0, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t) { return a0; }
static uintptr_t Hook_noopB(uintptr_t a0, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t) { return a0; }
static int Hook_forceFlag(void*) { return 0x8000; }

static bool WriteProtectionWord(uintptr_t a0) {
    if (!a0) return false;
    uintptr_t raw = a0 & 0x00ffffffffffffffULL;
    if (raw < 0x10000) return false;
    *reinterpret_cast<volatile uint32_t*>(raw + 0x24) = 0x8000u;
    return true;
}

static uintptr_t Hook_protectionState(uintptr_t a0) {
    WriteProtectionWord(a0);
    return 0x8000;
}

static uintptr_t Hook_protectionCheck(uintptr_t a0) {
    return WriteProtectionWord(a0) ? 4 : 0;
}

static void ResolveLuaApis() {
    g_luaLoadBuffer = reinterpret_cast<lua_loadbuffer_fn>(FileOffToVa(kTargetLib, 0x11aca54));
    g_luaPcall = reinterpret_cast<lua_pcall_fn>(FileOffToVa(kTargetLib, 0x11a1108));
    g_luaGetTop = reinterpret_cast<lua_gettop_fn>(FileOffToVa(kTargetLib, 0x119c834));
    g_luaSetTop = reinterpret_cast<lua_settop_fn>(FileOffToVa(kTargetLib, 0x119c844));
    g_luaToInteger = reinterpret_cast<lua_tointeger_fn>(FileOffToVa(kTargetLib, 0x119df58));
    LOGI(TPL_LOG " lua api load=%p pcall=%p gettop=%p settop=%p resultint=%p",
         (void*)g_luaLoadBuffer, (void*)g_luaPcall, (void*)g_luaGetTop,
         (void*)g_luaSetTop, (void*)g_luaToInteger);
}

static void InstallAllHooks() {
    if (g_installAttempted.exchange(true)) return;
    std::lock_guard<std::mutex> lk(g_installMutex);
    ResolveLuaApis();
    int ok = 0, total = 0;
    auto add = [&](const char* tag, uintptr_t rva, uint32_t w0, uint32_t w1, uint32_t w2, void* hook, void** orig) {
        ++total;
        if (InstallOne(tag, rva, w0, w1, w2, hook, orig)) ++ok;
    };
    add("lua_capture", 0x6326b8, 0xd105c3ffu, 0xa9117bfdu, 0xa9126ffcu, (void*)bwlb4_capture_lua, (void**)&g_bwlb4_orig_capture);
    add("native_render", 0x62bc68, 0xa9bf7bfdu, 0x910003fdu, 0x941672f6u, (void*)Hook_nativeRender, (void**)&g_origNativeRender);
    add("aux_noop_a", 0x62ed3c, 0xa9bf7bfdu, 0x910003fdu, 0x94146746u, (void*)Hook_noopA, (void**)&g_dummyOrigA);
    add("aux_protect_state", 0x980904, 0xd100c3ffu, 0xa9017bfdu, 0xa9024ff4u, (void*)Hook_protectionState, (void**)&g_dummyOrigB);
    add("aux_protect_check", 0x986134, 0xd10683ffu, 0xa9147bfdu, 0xa9156ffcu, (void*)Hook_protectionCheck, (void**)&g_dummyOrigC);
    add("aux_force_flag", 0x989490, 0xa9be7bfdu, 0xa9014ff4u, 0x910003fdu, (void*)Hook_forceFlag, (void**)&g_dummyOrigD);
    add("aux_suppress_report", 0x989520, 0xd102c3ffu, 0xa9077bfdu, 0xf90043f7u, (void*)Hook_noopB, (void**)&g_dummyOrigE);
    LOGI(TPL_LOG " install pass ok=%d/%d", ok, total);
    g_hooksInstalled.store(ok == total);
}

static void* WatchThread(void*) {
    while (!g_libReady.load(std::memory_order_acquire)) {
        if (isLibraryLoaded(kTargetLib)) {
            g_libReady.store(true, std::memory_order_release);
            LOGI(TPL_LOG " libgame mapped");
            break;
        }
        usleep(5000);
    }
    InstallAllHooks();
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
Java_com_starry_magic_bwlb4_Bwlb4Hooks_nativeSync(JNIEnv* env, jclass cls, jint dmg, jint inv, jint gold, jint range) {
    (void)env; (void)cls;
    int d = (int)dmg; if (d < 1) d = 1; if (d > 100) d = 100;
    g_dmg.store(d);
    g_inv.store(inv != 0);
    g_gold.store(gold != 0);
    g_range.store(range != 0);
    g_stateDirty.store(true);
    LOGI(TPL_LOG " state dmg=%d inv=%d gold=%d range=%d", d, inv != 0 ? 1 : 0, gold != 0 ? 1 : 0, range != 0 ? 1 : 0);
}
