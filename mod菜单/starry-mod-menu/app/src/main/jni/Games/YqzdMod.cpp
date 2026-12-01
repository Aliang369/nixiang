/* ================================================================
 *  遗弃之地 (com.hortor.yqzd) 0.1.70 TapTap — Cocos Creator 3.x
 *
 *  零 native hook（ACE/TSS 存活形态要求：不新增 so、不动 lib/）：
 *    框架 so 走签名块 cargo → code_cache 加载，只在 Java 层取 CocosJsBridge，
 *    由 com.starry.magic.cocos.CocosJsBridge.evalOnGLThread 执行 JS 补丁。
 *
 *  挂点（0.1.70 实测，锚点各命中 1 次；与斌哥包同语义）：
 *    character-helper.ts   characterHelper.subLifeValue(t,e,s,c)
 *        e<0 不改；敌方(!t.compCampFriend) → e*N；友方且无敌 → e=0
 *    shop-helper.ts        playRewardVideo(e,t,r)  ON → e(!1)（＝终身卡特权分支，奖励照发）
 *    ui-common-jump-rv-tip.ts  watchRV()           ON → callback(!1)+closeSelf（＝preview 分支）
 *    battle-world.ts       getBattleVerifyData()   maxDmg /= N（战报归一化，防异常）
 *
 *  幂等：每 5s 重放安装脚本（模块重载自动重挂）；旗标变化即时同步。
 *  旗标通道：globalThis.__YQZD {inv, dmg, ad}
 * ================================================================ */
#include "YqzdMod.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"

#include <jni.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <link.h>
#include <pthread.h>
#include <unistd.h>

static JavaVM* g_vm = nullptr;
static jmethodID g_evalMid = nullptr;
static char g_filesDir[512] = {0};
static char g_okPath[600] = {0};
static char g_rdyPath[600] = {0};

static std::atomic_bool g_ready{false};
static std::atomic_bool g_bridge{false};

static std::atomic_int g_dmg{1};
static std::atomic_int g_inv{0};
static std::atomic_int g_ad{0};
static std::atomic_int g_pushed{-1};

static bool LibLoaded(const char* name) {
    struct Ctx { const char* name; bool hit; } ctx{name, false};
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* c = static_cast<Ctx*>(data);
        if (info->dlpi_name && strstr(info->dlpi_name, c->name)) { c->hit = true; return 1; }
        return 0;
    }, &ctx);
    return ctx.hit;
}

static jclass FindAppClass(JNIEnv* env, const char* dotted) {
    jclass at = env->FindClass("android/app/ActivityThread");
    if (!at) { env->ExceptionClear(); return nullptr; }
    jmethodID cur = env->GetStaticMethodID(at, "currentActivityThread", "()Landroid/app/ActivityThread;");
    jmethodID getApp = env->GetMethodID(at, "getApplication", "()Landroid/app/Application;");
    jobject app = nullptr;
    if (cur && getApp) {
        jobject thiz = env->CallStaticObjectMethod(at, cur);
        if (thiz) app = env->CallObjectMethod(thiz, getApp);
    }
    env->DeleteLocalRef(at);
    if (!app) { env->ExceptionClear(); return nullptr; }
    jclass ctxCls = env->FindClass("android/content/Context");
    jmethodID getCl = env->GetMethodID(ctxCls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject cl = env->CallObjectMethod(app, getCl);
    env->DeleteLocalRef(ctxCls);
    if (env->ExceptionCheck() || !cl) { env->ExceptionClear(); return nullptr; }
    jclass clCls = env->FindClass("java/lang/ClassLoader");
    jmethodID loadCls = env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring nm = env->NewStringUTF(dotted);
    auto cls = static_cast<jclass>(env->CallObjectMethod(cl, loadCls, nm));
    env->DeleteLocalRef(nm);
    env->DeleteLocalRef(clCls);
    env->DeleteLocalRef(cl);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    return cls;
}

static void EnsureJava() {
    if (!g_vm) return;
    JNIEnv* env = nullptr;
    bool detach = false;
    if (g_vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != 0) return;
        detach = true;
    }
    if (!g_filesDir[0]) {
        jclass at = env->FindClass("android/app/ActivityThread");
        if (at) {
            jmethodID cur = env->GetStaticMethodID(at, "currentActivityThread", "()Landroid/app/ActivityThread;");
            jmethodID getApp = env->GetMethodID(at, "getApplication", "()Landroid/app/Application;");
            jobject app = nullptr;
            if (cur && getApp) {
                jobject thiz = env->CallStaticObjectMethod(at, cur);
                if (thiz) app = env->CallObjectMethod(thiz, getApp);
            }
            if (app) {
                jclass ctxCls = env->FindClass("android/content/Context");
                jmethodID getFiles = env->GetMethodID(ctxCls, "getFilesDir", "()Ljava/io/File;");
                jobject f = env->CallObjectMethod(app, getFiles);
                if (f) {
                    jclass fileCls = env->FindClass("java/io/File");
                    jmethodID getPath = env->GetMethodID(fileCls, "getAbsolutePath", "()Ljava/lang/String;");
                    auto js = static_cast<jstring>(env->CallObjectMethod(f, getPath));
                    if (js) {
                        const char* p = env->GetStringUTFChars(js, nullptr);
                        if (p) {
                            snprintf(g_filesDir, sizeof(g_filesDir), "%s", p);
                            snprintf(g_okPath, sizeof(g_okPath), "%s/yqzd_ok.txt", p);
                            snprintf(g_rdyPath, sizeof(g_rdyPath), "%s/yqzd_rdy.txt", p);
                            env->ReleaseStringUTFChars(js, p);
                        }
                        env->DeleteLocalRef(js);
                    }
                    env->DeleteLocalRef(fileCls);
                    env->DeleteLocalRef(f);
                }
                env->DeleteLocalRef(ctxCls);
                env->DeleteLocalRef(app);
            }
            env->DeleteLocalRef(at);
        }
        env->ExceptionClear();
    }
    if (!g_evalMid) {
        jclass cargo = FindAppClass(env, OBFUSCATE("com/starry/magic/yqzd/Cargo"));
        if (cargo) {
            g_evalMid = env->GetStaticMethodID(cargo, OBFUSCATE("evalJs"), "(Ljava/lang/String;)V");
            env->DeleteLocalRef(cargo);
            env->ExceptionClear();
        }
    }
    g_bridge.store(g_evalMid != nullptr);
    if (detach) g_vm->DetachCurrentThread();
}

static void EvalJs(const char* js) {
    if (!g_evalMid || !g_vm || !js) return;
    JNIEnv* env = nullptr;
    bool detach = false;
    if (g_vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != 0) return;
        detach = true;
    }
    jclass cargo = FindAppClass(env, OBFUSCATE("com/starry/magic/yqzd/Cargo"));
    if (cargo) {
        jstring s = env->NewStringUTF(js);
        env->CallStaticVoidMethod(cargo, g_evalMid, s);
        env->DeleteLocalRef(s);
        env->DeleteLocalRef(cargo);
        env->ExceptionClear();
    }
    if (detach) g_vm->DetachCurrentThread();
}

// ---------------- JS ----------------
/* 资源定位（2026-12-02 修正）
 * Cocos 的 System.get(id) 直接返回模块命名空间；同一 bundle 里模块导出有两种形态：
 *   (a) 类         —— ShopHelper / UICommonJumpRVTip / BattleWorld，方法在 prototype 上
 *   (b) 实例       —— characterHelper / shopHelper，是 new class{...} 的实例
 * 旧实现 CL() 只匹配 v.prototype[p]，对 (b) 恒返回 null：
 *   character-helper 是纯实例导出 ⇒ subLifeValue 从来没挂上 ⇒ 无敌/伤害倍率全无效。
 * 现场证据：files/yqzd_ok.txt = "ok3"（4 项里只成 3 项，缺的正是 character-helper）。
 * 现在 WRAP 同时支持「实例 own 覆盖」与「类原型覆盖」，并按导出名直取（导出名不压缩）。
 */
static char g_probeTpl[768] =
"(function(){try{if(!globalThis.System)return;"
 "var m=System.get?System.get('chunks:///_virtual/character-helper.ts'):null;"
 "var ns=m?(m.ns||m.n||m):null;"
 "if(ns&&ns.characterHelper&&typeof ns.characterHelper.subLifeValue==='function'){"
 "jsb.fileUtils.writeStringToFile('rdy','%s')}}catch(e){}})();";
static char g_probeJs[800] = {0};

static bool FileIs(const char* path, const char* magic) {
    if (!path[0]) return false;
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    char buf[16] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    return n > 0 && strncmp(buf, magic, strlen(magic)) == 0;
}
static char g_installJs[8192] = {0};

static const char* kInstallJsTpl =
"(function(){try{"
 "var G=globalThis;"
 "G.__YQZD=G.__YQZD||{inv:0,dmg:1,ad:0};"
 "if(G.__YQZD_JS>=4)return;"
 "function NS(id){try{var r=System.get?System.get(id):null;if(r){var n=r.ns||r.n||r;if(n)return n}}catch(e){}"
  "try{var it=System.entries?System.entries():null;if(it&&typeof it.next==='function'){"
   "for(;;){var q=it.next();if(q.done)break;var pv=q.value;"
    "if(pv&&pv[0]===id){var rec=pv[1];return rec?(rec.ns||rec.n||rec):null}}}}catch(e){}return null}"
 "function EXP(id,name,meth){var ns=NS(id);if(!ns)return null;"
  "if(name){var d=ns[name];if(d)return d}"
  "for(var k in ns){var v=ns[k];if(v&&typeof v[meth]==='function')return v}"
  "for(var k2 in ns){var w=ns[k2];if(w&&w.prototype&&typeof w.prototype[meth]==='function')return w}"
  "return null}"
 "function WRAP(o,p,fn){if(!o)return 0;"
  "var h=(typeof o[p]==='function')?o:((o.prototype&&typeof o.prototype[p]==='function')?o.prototype:null);"
  "if(!h)return 0;if(h['__yq_'+p])return 1;var old=h[p];h[p]=fn(old);h['__yq_'+p]=1;return 1}"
 "var n=0;"
 "n+=WRAP(EXP('chunks:///_virtual/character-helper.ts','characterHelper','subLifeValue'),'subLifeValue',function(o){return function(t,e,s,c){"
   "try{var F=G.__YQZD||{};if(e>0&&t){if(t.compCampFriend){if(F.inv)e=0}else if(F.dmg>1){e=e*F.dmg}}}catch(x){}"
   "return o.call(this,t,e,s,c)}});"
 "n+=WRAP(EXP('chunks:///_virtual/shop-helper.ts','shopHelper','playRewardVideo'),'playRewardVideo',function(o){return function(e,t,r){"
   "if((G.__YQZD||{}).ad){try{if(e)e(!1)}catch(x){}return}return o.apply(this,arguments)}});"
 "n+=WRAP(EXP('chunks:///_virtual/ui-common-jump-rv-tip.ts','UICommonJumpRVTip','watchRV'),'watchRV',function(o){return function(){"
   "if((G.__YQZD||{}).ad){try{var cb=this.callback;if(cb)cb.call(this,!1)}catch(x){}"
   "try{if(this.closeSelf)this.closeSelf()}catch(x){}return}return o.apply(this,arguments)}});"
 "n+=WRAP(EXP('chunks:///_virtual/battle-world.ts','BattleWorld','getBattleVerifyData'),'getBattleVerifyData',function(o){return function(){"
   "var r=o.apply(this,arguments);try{var m=(G.__YQZD||{}).dmg||1;"
   "if(m>1&&r&&typeof r.maxDmg==='number')r.maxDmg=Math.round(r.maxDmg/m)}catch(x){}return r}});"
 "G.__YQZD_JS=n;"
 "try{jsb.fileUtils.writeStringToFile('ok'+n,'%s')}catch(e){}"
 "console.log('[STARRY-YQZD] js patch installed n='+n);"
"}catch(e){try{console.log('[STARRY-YQZD] install err '+e)}catch(_){}}})();";

static const char* kSyncFmt =
"(function(){try{var F=globalThis.__YQZD||(globalThis.__YQZD={});"
 "F.inv=%d;F.dmg=%d;F.ad=%d;}catch(e){}})();";


static void PushFlags() {
    char js[256];
    snprintf(js, sizeof(js), kSyncFmt, g_inv.load(), g_dmg.load(), g_ad.load());
    EvalJs(js);
}

static bool OkDone() {
    if (!g_okPath[0]) return false;
    FILE* f = fopen(g_okPath, "rb");
    if (!f) return false;
    char buf[16] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    return n >= 3 && buf[0] == 'o' && buf[1] == 'k' && buf[2] == '4';
}

static void BuildJs() {
    if (g_installJs[0]) return;
    if (!g_okPath[0]) return;
    snprintf(g_installJs, sizeof(g_installJs), kInstallJsTpl, g_okPath);
    if (g_rdyPath[0]) snprintf(g_probeJs, sizeof(g_probeJs), g_probeTpl, g_rdyPath);
}

static void* BootThread(void*) {
    for (int w = 0; w < 600 && !g_okPath[0]; w++) { EnsureJava(); usleep(100 * 1000); }
    BuildJs();
    usleep(6 * 1000 * 1000);   // 引擎启动期不做任何 eval

    // 探测：只读 System.get，不遍历、不改状态；命中才注入（每 2s，最多 3 分钟）
    bool installed = false;
    for (int i = 0; i < 90 && !installed; i++) {
        if (!LibLoaded("libcocos.so") || !g_evalMid) { EnsureJava(); usleep(2 * 1000 * 1000); continue; }
        EvalJs(g_probeJs);
        usleep(1500 * 1000);
        if (FileIs(g_rdyPath, "rdy")) {
            LOGI("[Yqzd] engine modules ready -> install js once");
            BuildJs();
            EvalJs(g_installJs);
            PushFlags();
            installed = true;
            break;
        }
        usleep(500 * 1000);
    }
    if (!installed) LOGW("[Yqzd] probe timeout, js not installed");
    // 注入后只推旗标；若 ok != ok4（有项未挂上）则低频幂等补装，上限 12 次
    int tick = 0, retry = 0;
    for (;;) {
        usleep(3 * 1000 * 1000);
        PushFlags();
        if (++tick >= 5) {
            tick = 0;
            if (!OkDone() && retry < 12 && g_evalMid) {
                retry++;
                EvalJs(g_installJs);
                LOGI("[Yqzd] reinstall js attempt %d", retry);
            }
        }
    }
    return nullptr;
}

bool Yqzd_TryInit(JavaVM* vm) {
    g_vm = vm;
    EnsureJava();
    g_ready.store(true);
    LOGI("[Yqzd] init eval=%d files=%s", g_evalMid ? 1 : 0, g_filesDir);
    pthread_t th;
    if (pthread_create(&th, nullptr, BootThread, nullptr) == 0) pthread_detach(th);
    return true;
}

bool Yqzd_IsReady() { return g_ready.load(); }

void Yqzd_Tick(const bool* features, const int* values) {
    if (!features) return;
    int dmg = values ? values[YQZD_FEAT_DMG] : 1;
    if (dmg < 1) dmg = 1;
    if (dmg > 100) dmg = 100;
    int inv = features[YQZD_FEAT_INV] ? 1 : 0;
    int ad = features[YQZD_FEAT_ADFREE] ? 1 : 0;
    int packed = (inv << 16) | (dmg << 8) | ad;
    if (packed == g_pushed.load()) return;
    g_pushed.store(packed);
    g_inv.store(inv); g_dmg.store(dmg); g_ad.store(ad);
    PushFlags();
}

void Yqzd_OnFeatureChanged(int featNum, bool enabled) {
    if (featNum == YQZD_FEAT_INV) g_inv.store(enabled ? 1 : 0);
    else if (featNum == YQZD_FEAT_ADFREE) g_ad.store(enabled ? 1 : 0);
    g_pushed.store(-1);
    PushFlags();
}

void Yqzd_OnValueChanged(int featNum, int value) {
    if (featNum == YQZD_FEAT_DMG) {
        if (value < 1) value = 1;
        if (value > 100) value = 100;
        g_dmg.store(value);
    }
    g_pushed.store(-1);
    PushFlags();
}

void Yqzd_ForceClear() {
    g_inv.store(0); g_ad.store(0); g_dmg.store(1);
    g_pushed.store(-1);
    PushFlags();
}
