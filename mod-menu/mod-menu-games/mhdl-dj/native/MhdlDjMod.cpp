// 蛮荒大陆 1.0 Mono 功能实现（私有）v3：
//   - 仅在 UnityMain 线程执行 Mono 调用：通过 DobbyHook libmono 原生 mono_runtime_invoke，
//     在返回路径约 120ms 一次执行 tick。
//   - 无限泰拉：把本地存档 Point（泰拉币）设为 99999999 并落盘、同步 UI。
//   - 无限神月盲盒：见后续实现（不在此版本）。
#include "MhdlDjMod.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/prctl.h>
#include <time.h>
#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "MhdlHelper_blob.h"
#define MHDL_LOG "[mhdl_dj]"
#define MHLD_MONO "libmono.so"
#define MHDL_TERA_MAX 99999999u

struct MonoDomain; struct MonoThread; struct MonoAssembly; struct MonoImage;
struct MonoClass; struct MonoClassField; struct MonoVTable; struct MonoMethod;
struct MonoObject; struct MonoArray; struct MonoString;
using RuntimeInvokeFn = MonoObject* (*)(MonoMethod*, void*, void**, MonoObject**);

struct MonoApi {
  void* handle = nullptr;
  MonoDomain* (*get_root_domain)() = nullptr;
  MonoThread* (*thread_attach)(MonoDomain*) = nullptr;
  MonoImage* (*assembly_get_image)(MonoAssembly*) = nullptr;
  const char* (*image_get_name)(MonoImage*) = nullptr;
  MonoClass* (*class_from_name)(MonoImage*, const char*, const char*) = nullptr;
  MonoClassField* (*class_get_field_from_name)(MonoClass*, const char*) = nullptr;
  MonoVTable* (*class_vtable)(MonoDomain*, MonoClass*) = nullptr;
  void (*field_static_get_value)(MonoVTable*, MonoClassField*, void*) = nullptr;
  void (*field_static_set_value)(MonoVTable*, MonoClassField*, void*) = nullptr;
  MonoMethod* (*class_get_method_from_name)(MonoClass*, const char*, int) = nullptr;
  RuntimeInvokeFn runtime_invoke = nullptr;
  MonoImage* (*image_loaded)(const char*) = nullptr;
  MonoAssembly* (*domain_assembly_open)(MonoDomain*, const char*) = nullptr;
  MonoImage* (*image_open_from_data_full)(char*, uint32_t, int, int*, int) = nullptr;
  MonoAssembly* (*assembly_load_from_full)(MonoImage*, const char*, int*, int) = nullptr;
  bool resolved = false;
};
static MonoApi g_mono;
static RuntimeInvokeFn g_origRuntimeInvoke = nullptr;
static bool g_invokeHooked = false;
static MonoDomain* g_domain = nullptr;
static MonoImage* g_image = nullptr;

struct Refs {
  MonoClass* localSave = nullptr;
  MonoClass* localInv = nullptr;
  MonoClass* localSrv = nullptr;
  MonoVTable* saveVT = nullptr;
  MonoClassField* savePoint = nullptr;
  MonoMethod* saveEnsure = nullptr;
  MonoMethod* saveMarkDirty = nullptr;
  MonoMethod* saveFlush = nullptr;
  MonoMethod* invPushSynAll = nullptr;
  MonoMethod* srvPushMoney = nullptr;
  MonoClass* helperClass = nullptr;
  MonoMethod* helperTick = nullptr;
  MonoMethod* helperSetEnabled = nullptr;
};
static Refs g_ref;
static std::atomic<bool> g_ready{false};
static std::atomic<bool> g_tera{false};
static std::atomic<bool> g_box{false};

template <class T> static bool Sym(T& out, const char* n) {
  out = reinterpret_cast<T>(dlsym(g_mono.handle, n));
  return out != nullptr;
}

static bool ResolveMono() {
  if (g_mono.resolved) return true;
  void* h = dlopen(MHLD_MONO, RTLD_NOW | RTLD_NOLOAD);
  if (!h) return false;
  g_mono.handle = h;
  bool ok = true;
  ok = Sym(g_mono.get_root_domain, "mono_get_root_domain") && ok;
  ok = Sym(g_mono.thread_attach, "mono_thread_attach") && ok;
  ok = Sym(g_mono.assembly_get_image, "mono_assembly_get_image") && ok;
  ok = Sym(g_mono.image_get_name, "mono_image_get_name") && ok;
  ok = Sym(g_mono.class_from_name, "mono_class_from_name") && ok;
  ok = Sym(g_mono.class_get_field_from_name, "mono_class_get_field_from_name") && ok;
  ok = Sym(g_mono.class_vtable, "mono_class_vtable") && ok;
  ok = Sym(g_mono.field_static_get_value, "mono_field_static_get_value") && ok;
  ok = Sym(g_mono.field_static_set_value, "mono_field_static_set_value") && ok;
  ok = Sym(g_mono.class_get_method_from_name, "mono_class_get_method_from_name") && ok;
  ok = Sym(g_mono.runtime_invoke, "mono_runtime_invoke") && ok;
  (void)Sym(g_mono.image_loaded, "mono_image_loaded");
  ok = Sym(g_mono.domain_assembly_open, "mono_domain_assembly_open") && ok;
  ok = Sym(g_mono.image_open_from_data_full, "mono_image_open_from_data_full") && ok;
  ok = Sym(g_mono.assembly_load_from_full, "mono_assembly_load_from_full") && ok;
  if (!ok) { LOGW(MHDL_LOG "Mono exports incomplete"); return false; }
  g_domain = g_mono.get_root_domain();
  if (!g_domain) return false;
  g_mono.thread_attach(g_domain);
  g_mono.resolved = true;
  LOGI(MHDL_LOG "Mono API ready (unity main)");
  return true;
}

static bool ResolveManaged() {
  if (g_ref.localSave) return true;
  MonoImage* img = nullptr;
  if (g_mono.image_loaded) {
    img = g_mono.image_loaded("Assembly-CSharp.dll");
    if (!img) img = g_mono.image_loaded("Assembly-CSharp");
  }
  g_image = img;
  if (!g_image) return false;
  g_ref.localSave = g_mono.class_from_name(g_image, "", "LocalSave");
  g_ref.localInv = g_mono.class_from_name(g_image, "", "LocalInventory");
  g_ref.localSrv = g_mono.class_from_name(g_image, "", "LocalServer");
  if (!g_ref.localSave || !g_ref.localInv || !g_ref.localSrv) {
    LOGW(MHDL_LOG "managed classes incomplete");
    g_ref = Refs();
    g_image = nullptr;
    return false;
  }
  g_ref.savePoint = g_mono.class_get_field_from_name(g_ref.localSave, "Point");
  g_ref.saveVT = g_mono.class_vtable(g_domain, g_ref.localSave);
  g_ref.saveEnsure = g_mono.class_get_method_from_name(g_ref.localSave, "EnsureLoaded", 0);
  g_ref.saveMarkDirty = g_mono.class_get_method_from_name(g_ref.localSave, "MarkDirty", 0);
  g_ref.saveFlush = g_mono.class_get_method_from_name(g_ref.localSave, "Flush", 0);
  g_ref.invPushSynAll = g_mono.class_get_method_from_name(g_ref.localInv, "PushSynAll", 0);
  g_ref.srvPushMoney = g_mono.class_get_method_from_name(g_ref.localSrv, "PushMoneySync", 0);
  if (!g_ref.savePoint || !g_ref.saveVT || !g_ref.saveEnsure || !g_ref.saveMarkDirty ||
      !g_ref.saveFlush || !g_ref.invPushSynAll || !g_ref.srvPushMoney) {
    LOGW(MHDL_LOG "managed refs incomplete");
    g_ref = Refs();
    g_image = nullptr;
    return false;
  }
  LOGI(MHDL_LOG "managed path resolved");
  return true;
}

static RuntimeInvokeFn OrigInvoke() {
  return g_origRuntimeInvoke ? g_origRuntimeInvoke : g_mono.runtime_invoke;
}
static MonoObject* Invoke(MonoMethod* m, void* obj, void** args) {
  RuntimeInvokeFn fn = OrigInvoke();
  if (!m || !fn) return nullptr;
  MonoObject* ex = nullptr;
  MonoObject* ret = fn(m, obj, args, &ex);
  if (ex) LOGW(MHDL_LOG "managed invoke exception");
  return ret;
}
static void InvokeVoid(MonoMethod* m) { (void)Invoke(m, nullptr, nullptr); }

static uint32_t ReadPoint() {
  uint32_t v = 0;
  if (g_ref.saveVT && g_ref.savePoint) g_mono.field_static_get_value(g_ref.saveVT, g_ref.savePoint, &v);
  return v;
}
static void WritePointAndSync(uint32_t v) {
  if (!g_ref.saveVT || !g_ref.savePoint) return;
  g_mono.field_static_set_value(g_ref.saveVT, g_ref.savePoint, &v);
  InvokeVoid(g_ref.saveMarkDirty);
  InvokeVoid(g_ref.saveFlush);
  InvokeVoid(g_ref.srvPushMoney);
}

static bool g_helperTried = false;
static bool g_helperEnabled = false;
static bool EnsureHelper() {
  if (g_ref.helperTick) return true;
  if (g_helperTried) return false;
  g_helperTried = true;
  int status = 0;
  char* buf = static_cast<char*>(std::malloc(kMhdlHelperDllSize));
  if (!buf) return false;
  std::memcpy(buf, kMhdlHelperDll, kMhdlHelperDllSize);
  MonoImage* himg = g_mono.image_open_from_data_full(buf, kMhdlHelperDllSize, 1, &status, 0);
  std::free(buf);
  if (!himg) { LOGW(MHDL_LOG "helper: image_open_from_data failed status=%d", status); return false; }
  status = 0;
  MonoAssembly* asm_ = g_mono.assembly_load_from_full(himg, "MhdlHelper.dll", &status, 0);
  if (!asm_) { LOGW(MHDL_LOG "helper: assembly_load_from_full failed status=%d", status); return false; }
  himg = g_mono.assembly_get_image(asm_);
  if (!himg) { LOGW(MHDL_LOG "helper: image missing"); return false; }
  g_ref.helperClass = g_mono.class_from_name(himg, "", "MhdlHelper");
  if (g_ref.helperClass) {
    g_ref.helperTick = g_mono.class_get_method_from_name(g_ref.helperClass, "Tick", 0);
    g_ref.helperSetEnabled = g_mono.class_get_method_from_name(g_ref.helperClass, "SetEnabled", 1);
  }
  if (!g_ref.helperTick || !g_ref.helperSetEnabled) { LOGW(MHDL_LOG "helper: methods missing"); return false; }
  LOGI(MHDL_LOG "helper loaded class=%p tick=%p", g_ref.helperClass, g_ref.helperTick);
  return true;
}

static void UnityMainTick() {
  if (!g_mono.resolved) { if (!ResolveMono()) return; }
  if (!g_ref.localSave) { if (!ResolveManaged()) return; }
  if (!g_ready.exchange(true)) LOGI(MHDL_LOG "unity main ready (tera=%d box=%d)", (int)g_tera.load(), (int)g_box.load());
  if (EnsureHelper()) {
    bool boxNow = g_box.load();
    if (boxNow != g_helperEnabled) {
      uint8_t bv = boxNow ? 1 : 0;
      void* args[1] = { &bv };
      (void)Invoke(g_ref.helperSetEnabled, nullptr, args);
      g_helperEnabled = boxNow;
    }
    if (boxNow) (void)Invoke(g_ref.helperTick, nullptr, nullptr);
  }
  if (g_tera.load()) {
    InvokeVoid(g_ref.saveEnsure);
    uint32_t p = ReadPoint();
    if (p < MHDL_TERA_MAX) {
      WritePointAndSync(MHDL_TERA_MAX);
      LOGI(MHDL_LOG "tera set %u (was %u)", MHDL_TERA_MAX, p);
    }
  }
}

static uint64_t NowMs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}
static thread_local int tl_depth = 0;
static thread_local int tl_isUnityMain = 0;
static thread_local uint64_t tl_lastTick = 0;

static MonoObject* HookRuntimeInvoke(MonoMethod* method, void* obj, void** params, MonoObject** exc) {
  RuntimeInvokeFn orig = g_origRuntimeInvoke;
  MonoObject* ret = orig ? orig(method, obj, params, exc) : nullptr;
  if (tl_depth == 0) {
    if (tl_isUnityMain == 0) {
      char name[16] = {0};
      if (prctl(PR_GET_NAME, (unsigned long)name, 0, 0, 0) == 0 && std::strcmp(name, "UnityMain") == 0) tl_isUnityMain = 1;
      else tl_isUnityMain = -1;
    }
    if (tl_isUnityMain == 1) {
      uint64_t now = NowMs();
      if (now - tl_lastTick >= 120) {
        tl_lastTick = now;
        tl_depth = 1;
        UnityMainTick();
        tl_depth = 0;
      }
    }
  }
  return ret;
}

static void TryHookRuntimeInvoke() {
  if (g_invokeHooked) return;
  void* h = dlopen(MHLD_MONO, RTLD_NOW | RTLD_NOLOAD);
  if (!h) return;
  void* fn = dlsym(h, "mono_runtime_invoke");
  if (!fn) return;
  int rc = DobbyHook(fn, reinterpret_cast<void*>(HookRuntimeInvoke), reinterpret_cast<void**>(&g_origRuntimeInvoke));
  if (rc == 0 && g_origRuntimeInvoke) { g_invokeHooked = true; LOGI(MHDL_LOG "mono_runtime_invoke hooked (%p)", fn); }
  else LOGW(MHDL_LOG "mono_runtime_invoke hook failed rc=%d", rc);
}

bool MhdlDj_TryInit(JavaVM*) { return g_ready.load(); }
bool MhdlDj_IsReady() { return g_ready.load(); }
void MhdlDj_OnFeatureChanged(int f, bool e) {
  if (f == MHDLDJ_FEAT_TERA) g_tera.store(e);
  if (f == MHDLDJ_FEAT_BOX) g_box.store(e);
}
void MhdlDj_OnValueChanged(int, int) {}
void MhdlDj_Tick(const bool* fs, const int*) {
  if (fs) { g_tera.store(fs[MHDLDJ_FEAT_TERA]); g_box.store(fs[MHDLDJ_FEAT_BOX]); }
  TryHookRuntimeInvoke();
}
void MhdlDj_ForceClear() { g_tera.store(false); g_box.store(false); }
