/* ================================================================
 *  无限升级 — 热更 dll 字节替换（详见 WxsjMod.h）
 *  hook 点：RuntimeAssemblyLoader::ExecuteRuntimeAssembly（AOT，
 *  Assembly.Load(byte[]) 的唯一热更装载路径，反汇编实锤：
 *    x0=this(未用) x1=byte[] data x2=out param x3=MethodInfo*
 *    检查 data 非空且 [data+0x18](len)>0 后直调 Assembly::Load）
 *  hook 内仅 memcmp/memcpy（memcmp 级操作，无 il2cpp API 调用）；
 *  替换发生在游戏 bootstrap 线程（非渲染线程），单次装载触发。
 * ================================================================ */
/* v7.14 (2026-09-26)：单一版本重做。
 * 废弃 v7.13 的「双版本内置 + PickDllVariant」，只绑定现网官方 hotfix2 /
 * 2,030,080 一个版本，且用整包 FNV-1a 64 逐字节校验底包（同长度换版也拦得住）。
 * ❗失配仍「禁止进入游戏」（v7.15 恢复，见下）：这是**防封号基线**，不是可选项——
 * 失配意味着补丁一个字节都没打上（上报拦截/执法 RPC no-op/封号弹窗压制全失效），
 * 放行 = 玩家裸奔进游戏 ⇒ 真被对账封号（2026-09-26 实测反馈：外人安装后弹封号窗）。
 * 处置：不调 orig ⇒ 热更程序集不执行 ⇒ 进不了世界、官方上报逻辑也跑不起来；
 * 菜单/App 存活，玩家可去「游戏补丁 → 检查更新」拉新 so，重开即恢复。 */
#include "WxsjMod.h"
#include "Includes/SecStrings.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>

#include <android/log.h>
#include <dlfcn.h>
#include <link.h>

#include "Dobby/dobby.h"
#include "Includes/Logger.h"
#include "Includes/StarPtr.h"   // 设备无关指针判据（清 TBI/MTE 顶字节）
#include <jni.h>                  // 2026-11-10 签名轨 JNI 导出（见文件末尾）

#define WXSJ_LOG "[Wxsj]"
#if defined(STARRY_TRACE) && STARRY_TRACE
#define WXSJ_TRACE(...) __android_log_print(ANDROID_LOG_INFO, "StarryTrace", WXSJ_LOG " " __VA_ARGS__)
#else
#define WXSJ_TRACE(...) ((void)0)
#endif

// ---- 版本绑定常量（vc1637 / 11.266018，来源见 WxsjMod.h）----
static constexpr uintptr_t kExecRva = 0x2b890d8;  // 12.10701 / vc1644（2026-09-22 运行时映射重解；il2cpp_rx_2 +0x7460d8 prologue 实锤）
// 方法入口前 16 字节（运行时明文 .text 实测），装机即验，不符=版本漂移→拒绝 hook
static const uint8_t kExecPrologue[16] = {
    0xfe, 0x0f, 0x1c, 0xf8, 0xf8, 0x5f, 0x01, 0xa9,
    0xf6, 0x57, 0x02, 0xa9, 0xf4, 0x4f, 0x03, 0xa9,
};
// ---- 双版本表：hotfix2 2030080 + hotfix3 2028544（按运行时长度/哈希自动选）----
// 2026-10-26：官方热更又换代 —— 长度仍是 2028544，整包 fnv1a64 由 0x43df8d0d87bf08b2
//   变为 0x1bf6c08f1ba38809（真机 Exec call 实锤；同长不同字节）。已用 DIAG 包重抓官方 dll
//   （2,028,544 B / sha256 eb149a78…）→ v1 31 patches + δ 全链重放 → 补丁 dll 仍是 2,022,912 B。
//   新哈希为「当前官方」主行；旧哈希保留一行指向同一份内嵌补丁（服务端若回滚到旧 hf3，
//   照旧识别为已知底包，不再弹「已忽略本次游戏热更」提示）。
static const char kDllNameKey[] = "targetfuntional";
struct DllVariant {
    int32_t officialLen;
    uint64_t officialHash;
    uint64_t patchedBufHash;
    const uint8_t* dataStart;
    const uint8_t* dataEnd;
};
extern "C" const uint8_t _binary_wxsj_hf2_start[];
extern "C" const uint8_t _binary_wxsj_hf2_end[];
extern "C" const uint8_t _binary_wxsj_hf3_start[];
extern "C" const uint8_t _binary_wxsj_hf3_end[];
extern "C" const uint8_t _binary_wxsj_hf4_start[];
extern "C" const uint8_t _binary_wxsj_hf4_end[];
extern "C" const uint8_t _binary_wxsj_hf5_start[];
extern "C" const uint8_t _binary_wxsj_hf5_end[];
extern "C" const uint8_t _binary_wxsj_hf6_start[];
extern "C" const uint8_t _binary_wxsj_hf6_end[];
extern "C" const uint8_t _binary_wxsj_hf7_start[];
extern "C" const uint8_t _binary_wxsj_hf7_end[];
static constexpr DllVariant kDllVariants[] = {
    // 2026-12-02 官方热更换代（真机 /proc/<pid>/mem 直读实锤，段 0x6eb0000000+0x12eb950）：
    // 2,835,968 B / fnv 0x0b74f39bcb2a3892 / sha256 81a7f1d9…；1281 类型 / 13723 方法（比 2748416 版多 40 类型）。
    // 同一数组的 il2cpp 头（max_length@+0x18）读到 2,883,586 ⇒ 该版热更缓冲被撑长 47,618 B（尾部全零），
    // 两条 (len, fnv) 都登记：真实命中哪条由首次冷启 Exec call len= 决定，二者指向同一份补丁。
    // 补丁 2,848,768 B（> 2,835,968 ⇒ selfarray；≤ 2,883,586 ⇒ 原地覆写+尾零），两种路径都成立。
    {2835968, 0x0b74f39bcb2a3892ULL, 0x2cf7c635e8ea15f6ULL, _binary_wxsj_hf7_start, _binary_wxsj_hf7_end},
    {2883586, 0xea546afd1de95562ULL, 0x2cf7c635e8ea15f6ULL, _binary_wxsj_hf7_start, _binary_wxsj_hf7_end},
    // 2026-11-19 14:23 官方在 hf5 之后又推一版（DIAG 二次落盘实锤：files/wxsj_dump_2748416_4d5a9000.bin，
    // 2,748,416 B / fnv 0x2ab99f0abb45f1ea / sha256 219926211e7d5e75…；BSJB@0x16317c、.text +0x800，属另一 build）。
    // 补丁 2,761,216 B **大于**官方数组（+12,800）⇒ mode=selfarray。
    // 2026-11-19 17:17 根因修复包（allfix，2,760,704 / pad 12,288）：patcher 短跳越界已修 + 全量重放。
    // （旧值链：0x23558920cb29e5b2 → 0x4c9bde4d17b73974(hf7b) → 0xbbe1c05065ea0f8b(bisect1)
    //   → 0x68c9cf9e8185fa5a(oneshotfix) → 0x82b47810c2009ed9(oneshotfix2) → 0xb849f6ff6ff453d4）
    {2748416, 0x2ab99f0abb45f1eaULL, 0xb849f6ff6ff453d4ULL, _binary_wxsj_hf6_start, _binary_wxsj_hf6_end},
    // 2026-11-19 官方再换代（DIAG 包运行时落盘实锤：wxsj_dump_2746368_4d5a9000.bin，
    // MZ+PE+3 sections+BSJB@0x162f08，2,746,368 B / fnv 0xd303f1e9c7154db9 / sha256 ca87e40c…）。
    // 补丁 2,759,168 B **大于**官方数组（+12,800）⇒ 走 mode=selfarray；
    // patchedBufHash = 补丁整包 fnv（selfarray 不改原数组，此位只作「已知补丁」兜底放行）。
    {2746368, 0xd303f1e9c7154db9ULL, 0x0ea61c6f23b620fdULL, _binary_wxsj_hf5_start, _binary_wxsj_hf5_end},
    // 2026-11-18 13.101 / vc1650 现网换代（运行时 /proc dump 实锤：段 0x76d0000000+0x36e62e0，
    // MZ+PE+3 sections+BSJB@0x161fdc，Assembly=targetfuntional，2,738,688 B / fnv 0xd31dc94b29a8bb0d）。
    // 补丁 2,749,952 B **大于**官方数组 ⇒ 运行时走 mode=selfarray（自建字节数组）；
    // patchedBufHash 用补丁整包 fnv（selfarray 不改原数组，该行只作「已知补丁」兜底记录）。
    {2738688, 0xd31dc94b29a8bb0dULL, 0x5fb46021fcc5a58bULL, _binary_wxsj_hf4_start, _binary_wxsj_hf4_end},
    {2030080, 0x91f9acbd064fa875ULL, 0x839daa17e05c50ceULL, _binary_wxsj_hf2_start, _binary_wxsj_hf2_end},
    // 2026-11-10 现网换代：长度不变、整包 fnv 0x1bf6c08f… -> 0x1ce9b97a…（差异 172 万字节），
    // DIAG 重抓官方明文（2,028,544 B / sha256 85e4d497…）后 v1 31 patches + delta 全链重放，
    // 补丁 2,023,424 B（pad 5,120）⇒ patchedBufHash 换成 0xb7bd211de15e36f0。
    {2028544, 0x1ce9b97aae2abca3ULL, 0xb7bd211de15e36f0ULL, _binary_wxsj_hf3_start, _binary_wxsj_hf3_end},
    // 2026-10-26 旧现网（服务端回滚时仍识别为已知底包；同一份内嵌补丁）
    {2028544, 0x1bf6c08f1ba38809ULL, 0x816bab7dd2d7e4abULL, _binary_wxsj_hf3_start, _binary_wxsj_hf3_end},
    {2028544, 0x43df8d0d87bf08b2ULL, 0x816bab7dd2d7e4abULL, _binary_wxsj_hf3_start, _binary_wxsj_hf3_end},
};
static const DllVariant* PickDllVariant(int32_t len, uint64_t h) {
    for (const auto& v : kDllVariants) {
        if (v.officialLen == len && v.officialHash == h) return &v;
    }
    for (const auto& v : kDllVariants) {
        if (v.officialLen == len) return &v;
    }
    return nullptr;
}

// ---- 小工具 ----
static uint64_t Fnv1a64(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; i++) { h ^= (uint64_t)p[i]; h *= 0x100000001b3ULL; }
    return h;
}

static bool ContainsDllNameKey(const uint8_t* bytes, size_t len) {
    const size_t klen = sizeof(kDllNameKey) - 1;
    for (size_t o = 0; o + klen <= len; o++) {
        if (bytes[o] == 't' && memcmp(bytes + o, kDllNameKey, klen) == 0) return true;
    }
    return false;
}

typedef uint8_t (*Exec_t)(void* self, void* data, void* outP, void* mi);

static std::mutex g_mtx;
static Exec_t g_origExec = nullptr;
static std::atomic<bool> g_hooked{false};
static std::atomic<int> g_hits{0};
// v7.2 起：钩子装上即无条件武装（TryHookOnce 末尾 store(true)，本文件 :308 附近），与「玩家开不开功能」无关。
// 玩家装包后打开游戏就生效，无需任何菜单操作 —— 不要照旧注释以为要先开个功能。
static std::atomic<bool> g_replaceArmed{false};
// 【2026-11-18 13.101】selfarray 注入缓存：补丁 > 官方数组时自建字节数组对象（malloc，非 GC 堆），
// 只保留最近一份指针（活到进程结束；不 free，防被优化掉）。
static void* g_swapArr = nullptr;
static int32_t g_swapLen = 0;

static bool ReadFileLines(const std::string& path, std::vector<std::string>* out);
static std::string PkgName();
static void WriteConfigKey(const char* key, const std::string& val);

// ★设备无关修正：真机（arm64 + Android 12+）堆指针带 TBI 标签（形如 0xb4000076…），
//   原先对原始指针判 <0x800000000000 会把合法对象判否 ⇒ 真机功能静默失效。
static bool OkPtr(void* p) { return starptr::LiveFast(p); }

// ---- libil2cpp.so 基址（dlpi_addr = 首映射 = VA 基准）----
static int PhdrCb(struct dl_phdr_info* info, size_t, void* data) {
    uintptr_t* out = (uintptr_t*)data;
    const char* n = info->dlpi_name;
    if (n && strlen(n) >= 12 && strcmp(n + strlen(n) - 12, sec_lib_il2cpp()) == 0) {
        *out = info->dlpi_addr;
        return 1;
    }
    return 0;
}

static uintptr_t Il2CppBase() {
    uintptr_t base = 0;
    dl_iterate_phdr(PhdrCb, &base);
    return base;
}

extern "C" void StarryShowToast(const char* text);  // Main.cpp 导出，崩前提示

// 【v7.18】官方热更失配计数（替代 v7.15/v7.16 的 g_mismatchBlocked 硬拦）。
// 失配不再阻断进入游戏，而是把装载缓冲区强制覆写成内嵌补丁版 ⇒ 版本钉死、存档安全；
// 计数只用于「首次提示一次」，绝不用于拦截。
static std::atomic<int> g_hotfixForced{0};

// ---- 测试钩子：files/starry_force_mismatch ----
// 【v7.18 起语义变化】失配分支现在是「强制换成内嵌补丁版」而非「禁止进入游戏」，
// 所以本钩子验证的是「失配路径也被正确覆写 + 只提示一次 + 存档不丢」，而非「被拦」。
// 真实失配（换长度/换哈希的官方新包）无法在无网环境复现，本钩子是最接近的替代。
static bool ForceMismatch() {
    static std::atomic<int> cached{-1};  // -1 未查 / 0 无 / 1 有
    int c = cached.load(std::memory_order_relaxed);
    if (c < 0) {
        std::string pkg = PkgName();
        c = 0;
        if (!pkg.empty()) {
            std::string p = "/data/user/0/" + pkg + "/files/starry_force_mismatch";
            if (access(p.c_str(), F_OK) == 0) c = 1;
        }
        cached.store(c, std::memory_order_relaxed);
    }
    return c == 1;
}

// ---- 应急开关：files/starry_skip_dll_hash ----
// 【v7.18 起空转】旧语义是「跳过哈希门、只比长度」；新逻辑无条件覆写为嵌补丁版，
// 不再有需要跳过的门。保留函数以免调用点孤儿化，v7.19 可整体删除。
static bool SkipHashGate() {
    std::string pkg = PkgName();
    if (pkg.empty()) return false;
    return access(("/data/user/0/" + pkg + "/files/starry_skip_dll_hash").c_str(), F_OK) == 0;
}

// 【2026-11-19】PINNED 分支测试钩子：files/starry_pin_test 存在 ⇒ 强制走「未知版本」路径，
// 用于真机验证钉死注入（日志应为 PINNED ... (hot-update blocked)）。
static bool PinTest() {
    std::string pkg = PkgName();
    if (pkg.empty()) return false;
    return access(("/data/user/0/" + pkg + "/files/starry_pin_test").c_str(), F_OK) == 0;
}

// ---- DIAG 取证模式（-DWXSJ_DIAG_DUMP=1）：只落盘官方运行时 DLL，不替换/不崩 ----
#if defined(WXSJ_DIAG_DUMP) && WXSJ_DIAG_DUMP
static std::atomic<int> g_diagCount{0};
static void DiagDumpDll(const uint8_t* bytes, int32_t len, const char* head) {
    if (len < 400000) return;                 // 小框架 dll（mscorlib 等）略过
    int n = g_diagCount.load();
    if (n >= 8) return;
    g_diagCount.store(n + 1);
    std::string pkg = PkgName();
    if (pkg.empty()) { LOGE(WXSJ_LOG " DIAG pkg empty"); return; }
    char name[128];
    snprintf(name, sizeof(name), "/data/user/0/%s/files/wxsj_dump_%d_%s.bin", pkg.c_str(), len, head);
    FILE* f = fopen(name, "wb");
    if (!f) { LOGE(WXSJ_LOG " DIAG cannot write %s", name); return; }
    size_t w = fwrite(bytes, 1, (size_t)len, f);
    fclose(f);
    LOGI(WXSJ_LOG " DIAG dumped %zu/%d bytes -> %s", w, len, name);
}
#endif

// ---- hook 函数：替换 targetfuntional 字节后调原函数 ----
static uint8_t HookExec(void* self, void* data, void* outP, void* mi) {
    Exec_t orig = g_origExec;
    if (orig && OkPtr(data)) {
        int32_t len = 0;
        memcpy(&len, (const uint8_t*)data + 0x18, sizeof(len));  // il2cpp 数组 max_length@0x18
        char head[16] = {0};
        if (len >= 4) {
            const uint8_t* b = (const uint8_t*)data + 0x20;
            snprintf(head, sizeof(head), "%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
        }
        LOGI(WXSJ_LOG " Exec call len=%d head=%s armed=%d", len, head,
             g_replaceArmed.load(std::memory_order_relaxed) ? 1 : 0);
        const uint8_t* bytes = (const uint8_t*)data + 0x20;  // 数组数据@0x20
        const bool isDll = len >= 2 && bytes[0] == 'M' && bytes[1] == 'Z';
#if defined(WXSJ_DIAG_DUMP) && WXSJ_DIAG_DUMP
        // DIAG：只落盘官方运行时 dll（大数组），不替换、不崩
        if (isDll) DiagDumpDll(bytes, len, head);
#else
        // 深过滤：全数组内必须出现程序集名（实测名字在 BSJB 元数据 ~0x19 万字节处；
        // 一次性装载，2MB 扫描开销可忽略）。用它把 targetfuntional 与其它热更程序集（mscorlib 等）分开。
        if (g_replaceArmed.load(std::memory_order_relaxed) && isDll && ContainsDllNameKey(bytes, (size_t)len)) {
            const uint64_t h = Fnv1a64(bytes, (size_t)len);
            const DllVariant* v = PickDllVariant(len, h);
            // 【2026-11-19 禁热更加固】官方换代长度每次都变（2,738,688→2,746,368→2,748,416），
            // 旧逻辑只在「长度相同」时兜底命中；长度一变就落到 PASSTHROUGH 官方新版 ⇒
            // 功能与防封同时失效（用户实测「13 版禁止热更失效」的根因）。
            // 现改为钉死：未知版本一律注入最新已适配变体，热更不生效，等人工换包。
            bool pinnedVariant = false;
            if (!v || PinTest()) {
                v = &kDllVariants[0];
                pinnedVariant = true;
                LOGE(WXSJ_LOG " PINNED unknown official len=%d fnv=%016llx -> officialLen=%d patched=%d (hot-update blocked)",
                     len, (unsigned long long)h, v->officialLen, (int)(v->dataEnd - v->dataStart));
            }
            const size_t pLen = (size_t)(v->dataEnd - v->dataStart);
            // 【v7.16】同一装载缓冲区被二次执行：内容已经是我们的补丁（长度仍是官方 2030080，
            // 但整包哈希 = kPatchedBufHash）。不认这一条 ⇒ 第二次装载（换号/重登录/程序集重执行）
            // 会被当成「官方换版」误封入口——现场表现正是「第一次登录能进、第二次禁止进入」。
            // 放行是安全的：缓冲区里本就是官方底包 + 我们的补丁，与第一次注入后的内容逐字节相同。
            bool matchedPatchedBuf = false;
            for (const auto& cv : kDllVariants) {
                if (cv.officialLen == len && cv.patchedBufHash == h) { matchedPatchedBuf = true; break; }
            }
            if (matchedPatchedBuf) {
                LOGI(WXSJ_LOG " Exec call re-enter: buffer already carries our patch (hit#%d fnv=%016llx) -> passthrough",
                     g_hits.load(), (unsigned long long)h);
                return orig(self, data, outP, mi);
            }
            // 【v7.18】注入路径统一：只要缓冲区「不是我们已经注入过的内容」，就一律覆写为内嵌补丁版。
            // 不再区分「官方底包匹配 / 官方已热更」——两者结果是同一件事：跑我们的补丁版本。
            // 这正是用户定策「不让游戏热更生效，等人工换安装包」的落地：装载什么进来都无所谓。
            // （kPatchedBufHash 已在上面放行，避免二次装载时重复覆写同一缓冲区。）
            if (pLen > 0 && pLen <= (size_t)len) {
                memcpy((void*)bytes, v->dataStart, pLen);
                memset((void*)(bytes + pLen), 0, (size_t)len - pLen);  // 原长度不变，尾零填充
                int n = g_hits.fetch_add(1) + 1;
                // 【v7.18 修复】v7.18 重写时把 ForceMismatch() 的调用点删掉了，导致
                //   ① 测试钩子 files/starry_force_mismatch 变成死代码（放不放都走正常路径）
                //   ② 真机上无法复现「官方热更到新版」的失配分支，只能靠等官方真热更
                // 现接回：钩子存在 ⇒ 强制认定失配，用于复现「非已知底包」场景。
                const bool wasMismatch = !(len == v->officialLen && h == v->officialHash)
                                         || SkipHashGate() || ForceMismatch();
                if (wasMismatch) g_hotfixForced.fetch_add(1);
                LOGI(WXSJ_LOG " patched dll injected (hit #%d, loaded=official-%d fnv=%016llx patched=%zu pad=%d%s)",
                     n, len, (unsigned long long)h, pLen, (int)(len - (int32_t)pLen),
                     wasMismatch ? " [HOTFIX MISMATCH -> FORCED PATCH: hot-update neutralized, save safe]" : "");
                WXSJ_TRACE("dll replaced");
                if (wasMismatch && g_hotfixForced.load() == 1) {
                    char tb[320];
                    snprintf(tb, sizeof(tb),
                             "[无限升级] 已忽略本次游戏热更（len=%d fnv=%016llx），继续使用当前补丁版本，"
                             "你的存档不受影响。新功能请等人工更新安装包",
                             len, (unsigned long long)h);
                    StarryShowToast(tb);
                }
                if (wasMismatch) {
                    std::string pkg0 = PkgName();
                    if (!pkg0.empty()) {
                        std::string dp = "/data/user/0/" + pkg0 + "/files/starry_hotfix_mismatch";
                        FILE* f = fopen(dp.c_str(), "wb");
                        if (f) {
                            fprintf(f, "forced len=%d fnv=%016llx expect_len=%d expect_fnv=%016llx"
                                       " embedded=%zu action=forced-patch\n",
                                    len, (unsigned long long)h, v->officialLen, (unsigned long long)v->officialHash, pLen);
                            fclose(f);
                        }
                    }
                }
            } else if (pLen > 0) {
                // 【2026-11-18 13.101】补丁比官方数组大 ⇒ 原地覆写物理上无解（memcpy 越界），
                // 改走「自建同布局字节数组」（mode=selfarray），把新数组当形参传给原函数。
                // 依据：wxsjdz1 断网版 2026-11-15 实测有效（补丁 2,011,648 B > 官方数组 1,995,776 B）。
                //   64 位 il2cpp 对象布局：+0x00 klass / +0x08 monitor / +0x10 bounds /
                //                          +0x18 max_length(int32) / +0x20 内联数据起点
                //   头部 0x20 字节直接从官方数组拷（klass/monitor/bounds 原样），只改长度与数据区。
                //   放 malloc 区（不在 GC 堆）：Boehm 保守 GC 不扫描/不回收；解释器按指针惰性读 IL
                //   ⇒ 该内存必须活到进程结束（不 free，指针存在 g_swapArr 里）。
                const int32_t pLen32 = (int32_t)pLen;
                const size_t fakeSz = 0x20 + pLen + 8;
                uint8_t* fake = (uint8_t*)malloc(fakeSz);
                if (fake) {
                    memcpy(fake, data, 0x20);
                    memcpy(fake + 0x18, &pLen32, 4);
                    memcpy(fake + 0x20, v->dataStart, pLen);
                    g_swapArr = fake;
                    g_swapLen = len;
                    int n = g_hits.fetch_add(1) + 1;
                    LOGI(WXSJ_LOG " patched dll injected (hit #%d mode=selfarray loaded=official-%d fnv=%016llx patched=%zu pad=%d buf=%p)",
                         n, len, (unsigned long long)h, pLen,
                         (int)((int64_t)pLen - (int64_t)len), (void*)fake);
                    WXSJ_TRACE("dll replaced (selfarray)");
                    return orig(self, fake, outP, mi);
                }
                LOGE(WXSJ_LOG " malloc(%zu) for self-array failed : PASSTHROUGH official", fakeSz);
                g_hotfixForced.fetch_add(1);
            } else {
                // 极端：官方 dll 比我们的补丁还小且补丁为空 —— 不覆盖、不 BLOCK（丢档）。
                // 放行官方版：玩家能玩、存档不丢；mod 功能本次失效，等人工出新包。
                g_hotfixForced.fetch_add(1);
                LOGE(WXSJ_LOG " embedded %zuB > array %d : PASSTHROUGH official"
                               " (save-loss guard; rebuild APK to restore mod features)",
                     pLen, len);
                if (g_hotfixForced.load() == 1) {
                    StarryShowToast("[无限升级] 游戏已热更且体积小于补丁，本次以官方版本运行（存档安全）。"
                                    "新功能请等人工更新安装包");
                }
            }
        }
#endif  // WXSJ_DIAG_DUMP
        // 【v7.18】不再有任何「拦死」出口：加载什么进来都会被换成嵌补丁版（或极端下放行官方）。
        // 旧 v7.15/v7.16 此处是 `if (g_mismatchBlocked) return 0;` —— 正是丢档元凶，已删除。
    }
    return orig(self, data, outP, mi);
}


#if defined(WXSJ_PROBE)
// ============================================================
//  探针版（WXSJ_PROBE=1）：多候选挂点「记录型 hook」
//  目的：一次装机判定「dll byte[] 到底从哪个入口进 il2cpp」。
//  行为：只读 + 原样透传（不改参数、不改返回值语义），每候选只记首命中。
//  候选 RVA 来自 2026-11-18 运行时 dump（base=0x7714d78000）：
//    metadata(解密) → methodPointers 表(bss1 va=0x771a9bbde8) → VA - base。
// ============================================================
struct ProbeCand { uintptr_t rva; int gi; const char* name; };
static const ProbeCand kProbeCands[] = {
    {0x432bf14ULL, 16150, "RuntimeAssemblyLoader.ExecuteRuntimeAssembly"},
    {0x41f36c0ULL, 11692, "Assembly.LoadFrom"},
    {0x41f3358ULL, 11701, "Assembly.Load#1"},
    {0x41f3828ULL, 11702, "Assembly.Load#2"},
    {0x41f3330ULL, 11703, "Assembly.Load#3"},
    {0x41f3c48ULL, 11704, "Assembly.Load#4"},
    {0x41f3a14ULL, 11705, "Assembly.Load#5"},
    {0x41f3e60ULL, 11706, "Assembly.Load#6"},
    {0x41f3e4cULL, 11707, "Assembly.Load#7"},
    {0x41f3e5cULL, 11708, "Assembly.Load#8"},
    {0x41f3accULL, 11712, "Assembly.LoadWithPartialName"},
};
static const int kProbeCount = (int)(sizeof(kProbeCands) / sizeof(kProbeCands[0]));
static void* g_probeOrig[kProbeCount] = {nullptr};
static std::atomic<bool> g_probeHit[kProbeCount];

static void ProbeDumpOne(int idx, const char* tag, void* p) {
    if (!p || !starptr::LiveFast(p)) {
        LOGI(WXSJ_LOG " probe cand=%d %s p=%p (not-live)", idx, tag, p);
        return;
    }
    int32_t len = 0;
    memcpy(&len, (const uint8_t*)p + 0x18, sizeof(len));
    uint8_t head[8] = {0};
    memcpy(head, (const uint8_t*)p + 0x20, 8);
    uint8_t lraw[8] = {0};
    memcpy(lraw, (const uint8_t*)p + 0x18, 8);
    const bool isMz = (head[0] == 0x4d && head[1] == 0x5a && head[2] == 0x90 && head[3] == 0x00);
    const bool inRange = (len > (1 << 20) && len < (4 << 20));
    LOGI(WXSJ_LOG " probe cand=%d(%s) %s p=%p len=%d h18=%016llx h20=%016llx head=%02x%02x%02x%02x isMZ=%d lenIn1M4M=%d",
         idx, kProbeCands[idx].name, tag, p, len,
         (unsigned long long)(*(const uint64_t*)lraw),
         (unsigned long long)(*(const uint64_t*)head),
         head[0], head[1], head[2], head[3], isMz ? 1 : 0, inRange ? 1 : 0);
}
static void ProbeReport(int idx, void* a, void* b) {
    if (g_probeHit[idx].exchange(true)) return;   // 每候选只记首命中
    LOGI(WXSJ_LOG " ===== probe HIT cand=%d gi=%d %s rva=0x%zx x0=%p x1=%p",
         idx, kProbeCands[idx].gi, kProbeCands[idx].name, (size_t)kProbeCands[idx].rva, a, b);
    ProbeDumpOne(idx, "x0", a);
    ProbeDumpOne(idx, "x1", b);
}
#define WXSJ_DEF_PROBE(N)                                                      \
    static void* ProbeH##N(void* a, void* b, void* c, void* d) {                \
        ProbeReport(N, a, b);                                                  \
        if (g_probeOrig[N])                                                    \
            return ((void* (*)(void*, void*, void*, void*))g_probeOrig[N])(a, b, c, d); \
        return nullptr;                                                        \
    }
WXSJ_DEF_PROBE(0)  WXSJ_DEF_PROBE(1)  WXSJ_DEF_PROBE(2)  WXSJ_DEF_PROBE(3)
WXSJ_DEF_PROBE(4)  WXSJ_DEF_PROBE(5)  WXSJ_DEF_PROBE(6)  WXSJ_DEF_PROBE(7)
WXSJ_DEF_PROBE(8)  WXSJ_DEF_PROBE(9)  WXSJ_DEF_PROBE(10)
static void* const kProbeFn[kProbeCount] = {
    (void*)ProbeH0, (void*)ProbeH1, (void*)ProbeH2, (void*)ProbeH3, (void*)ProbeH4,
    (void*)ProbeH5, (void*)ProbeH6, (void*)ProbeH7, (void*)ProbeH8, (void*)ProbeH9,
    (void*)ProbeH10,
};
static std::atomic<bool> g_probeInstalled{false};
static bool ProbeInstall() {
    if (g_probeInstalled.load()) return true;
    uintptr_t base = Il2CppBase();
    if (!base) return false;
    int ok = 0, enc = 0;
    for (int i = 0; i < kProbeCount; i++) {
        void* t = (void*)(base + kProbeCands[i].rva);
        // 易盾壳按页按需解密：目标页还是 0xa1000000 填充 ⇒ 现在 hook 会挂在填充上，等下一页
        uint32_t w = 0;
        memcpy(&w, t, sizeof(w));
        if (w == 0xa1000000u) { enc++; continue; }
        if (g_probeOrig[i]) { ok++; continue; }   // 已装
        void* orig = nullptr;
        int r = DobbyHook(t, kProbeFn[i], &orig);
        g_probeOrig[i] = orig;
        LOGI(WXSJ_LOG " probe install cand=%d %s target=%p head=%08x -> ret=%d orig=%p",
             i, kProbeCands[i].name, t, w, r, orig);
        if (r == 0 && orig) ok++;
    }
    LOGI(WXSJ_LOG " probe installed %d/%d (encrypted-pages=%d) @base=%p",
         ok, kProbeCount, enc, (void*)base);
    if (ok > 0) g_probeInstalled.store(true);
    return ok > 0;
}
#endif  // WXSJ_PROBE

static bool TryHookOnce() {
    uintptr_t base = Il2CppBase();
    if (!base) return false;
    uint8_t* target = (uint8_t*)(base + kExecRva);
    // 序言三查（hook-rules §18 精神）：版本漂移/壳未解密 → 拒绝 hook，绝不盲打
    uint8_t cur[16];
    memcpy(cur, target, sizeof(cur));
    if (memcmp(cur, kExecPrologue, sizeof(cur)) != 0) return false;  // 壳未解密/漂移：静默重试
    void* orig = nullptr;
    if (DobbyHook(target, (void*)HookExec, &orig) != 0 || !orig) {
        LOGE(WXSJ_LOG " DobbyHook failed");
        return false;
    }
    g_origExec = (Exec_t)orig;
    g_hooked.store(true);
    size_t hf2Len = (size_t)(_binary_wxsj_hf2_end - _binary_wxsj_hf2_start);
    size_t hf3Len = (size_t)(_binary_wxsj_hf3_end - _binary_wxsj_hf3_start);
    size_t hf4Len = (size_t)(_binary_wxsj_hf4_end - _binary_wxsj_hf4_start);
    size_t hf5Len = (size_t)(_binary_wxsj_hf5_end - _binary_wxsj_hf5_start);
    size_t hf6Len = (size_t)(_binary_wxsj_hf6_end - _binary_wxsj_hf6_start);
    size_t hf7Len = (size_t)(_binary_wxsj_hf7_end - _binary_wxsj_hf7_start);
    LOGI(WXSJ_LOG " hook installed @base=%p +0x%zx orig=%p variants=hf2:%zuB+hf3:%zuB+hf4:%zuB+hf5:%zuB+hf6:%zuB+hf7:%zuB",
         (void*)base, kExecRva, orig, hf2Len, hf3Len, hf4Len, hf5Len, hf6Len, hf7Len);
    // v7.2：屏蔽封号执法为基线功能——无条件武装字节替换（清数据/首装同样生效）。
    // 旧逻辑「配置里有功能开启才武装」在清数据后导致原版 dll 运行，封号弹窗+COS上传全链复活。
    // ★玩家不需要任何操作：钩子装上即武装。触发链与菜单无关：
    //   StarryInitProvider.onCreate(应用进程启动) → mb_nativeInit → mod_thread
    //   → Wxsj_TryInit → FastRetryThread(每 100ms 重试, 上限 60s) → 本函数 → 此处武装。
    //   开功能按钮只写 starry_config.ini，不再参与武装判定（旧注释已删，勿再引入「要先开功能」）。
    g_replaceArmed.store(true);
    // block_report 默认开：键缺失时补 1（玩家菜单可关，关闭后保持关）
    std::string pkg = PkgName();
    if (!pkg.empty()) {
        std::vector<std::string> lines;
        const std::string cfgPath = "/data/user/0/" + pkg + "/files/starry_config.ini";
        ReadFileLines(cfgPath, &lines);
        bool hasBr = false;
        for (auto& l : lines) {
            if (l.compare(0, 13, "block_report") == 0) hasBr = true;
        }
        if (!hasBr) WriteConfigKey("block_report", "1");
        // 静默防封（出站 RPC 白名单）不再走配置键：δ 层无条件插门，加载即生效。
    }
    return true;
}

static void* FastRetryThread(void*) {
    // 热更装载在 libil2cpp 解密后 ~1.5s 内就开始（15:25 会话实测），必须 100ms 级重试
    for (int i = 0; i < 600 && !g_hooked.load(); i++) {
#if defined(WXSJ_PROBE)
        ProbeInstall();          // 探针：装到能装的全装（目标页未解密则下一轮再试）
#endif
        if (TryHookOnce()) return nullptr;
        usleep(100 * 1000);
    }
    if (!g_hooked.load()) LOGE(WXSJ_LOG " fast-retry 60s 超时放弃");
    return nullptr;
}

bool Wxsj_TryInit() {
    if (g_hooked.load()) return true;
    std::lock_guard<std::mutex> lk(g_mtx);
    if (g_hooked.load()) return true;
    pthread_t tid;
    if (pthread_create(&tid, nullptr, FastRetryThread, nullptr) == 0) {
        pthread_detach(tid);
        LOGI(WXSJ_LOG " fast-retry thread started");
    }
    return false;  // 由 fast-retry 线程完成安装；Main.cpp 轮询 IsReady
}

bool Wxsj_IsReady() { return g_hooked.load(); }

void Wxsj_ForceClear() {
    // hook 本身不改变行为（配置缺省=全关=原版），授权失效保留 hook 无副作用
    LOGI(WXSJ_LOG " ForceClear (hook kept, features config-driven)");
}

// ---- 配置文件（dll 侧 StarryConfig 消费）----
// 路径 = /data/user/0/<pkg>/files/starry_config.ini（= Application.persistentDataPath）
static std::string PkgName() {
    char b[160] = {0};
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (!f) return "";
    size_t n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    if (!n) return "";
    b[n] = 0;
    return std::string(b);
}

static bool ReadFileLines(const std::string& path, std::vector<std::string>* out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    fclose(f);
    size_t pos = 0;
    while (pos <= all.size()) {
        size_t e = all.find('\n', pos);
        if (e == std::string::npos) {
            if (pos < all.size()) out->push_back(all.substr(pos));
            break;
        }
        out->push_back(all.substr(pos, e - pos));
        pos = e + 1;
    }
    return true;
}

static void WriteConfigKey(const char* key, const std::string& val) {
    std::string pkg = PkgName();
    if (pkg.empty()) {
        LOGE(WXSJ_LOG " pkg name empty, config write skipped (%s)", key);
        return;
    }
    std::string dir = "/data/user/0/" + pkg + "/files";
    std::string path = dir + "/starry_config.ini";
    mkdir(dir.c_str(), 0755);  // files 目录已存在，兜底
    std::vector<std::string> lines;
    bool exists = ReadFileLines(path, &lines);
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) {
        LOGE(WXSJ_LOG " cannot write %s", tmp.c_str());
        return;
    }
    bool replaced = false;
    for (auto& l : lines) {
        if (l.compare(0, strlen(key), key) == 0 && l.size() > strlen(key) && l[strlen(key)] == '=') {
            fprintf(f, "%s=%s\n", key, val.c_str());
            replaced = true;
        } else if (!l.empty()) {
            fprintf(f, "%s\n", l.c_str());
        }
    }
    if (!replaced) fprintf(f, "%s=%s\n", key, val.c_str());
    fclose(f);
    rename(tmp.c_str(), path.c_str());
    (void)exists;
    LOGI(WXSJ_LOG " config %s=%s (exists=%d)", key, val.c_str(), exists ? 1 : 0);
}

void Wxsj_OnFeatureChanged(int featNum, bool enabled) {
    // 只写配置文件（dll 2s 内生效），禁碰 IL2CPP/UI
    const char* on = enabled ? "1" : "0";
    switch (featNum) {
    case WXSJ_FEAT_GOD:       WriteConfigKey("god", on); break;
    case WXSJ_FEAT_ONESHOT:   WriteConfigKey("oneshot", on); break;
    case WXSJ_FEAT_FREEADS:   WriteConfigKey("free_ads", on); break;
    case WXSJ_FEAT_ITEMKEEP:  WriteConfigKey("item_keep", on); break;
    case WXSJ_FEAT_SKILLFREE: WriteConfigKey("skill_free", on); break;
    // 广告奖励翻倍：dll 侧 GetInt("ads_reward_x",1)，<=1 走原逻辑 → 开=2，关=1（不能写 0）
    case WXSJ_FEAT_ADSREWARD:  WriteConfigKey("ads_reward_x", enabled ? "2" : "1"); break;
    case WXSJ_FEAT_ITEMDOUBLE: WriteConfigKey("item_double", on); break;
    case WXSJ_FEAT_MIJINGFREE: WriteConfigKey("mijing_free", on); break;
    case WXSJ_FEAT_SKINUNLOCK: WriteConfigKey("skin_unlock", on); break;
    case WXSJ_FEAT_FUNCUNLOCK: WriteConfigKey("func_unlock", on); break;
    default: break;
    }
    // 【v7.19】删掉冗余的 `if (enabled) g_replaceArmed.store(true);`
    // 旧注释「任一功能开启 → 武装字节替换（未开过 = 纯原版基线）」是 v7.2 前的口径，早已不成立：
    // v7.2 起 TryHookOnce 末尾（本文件 :308 附近）已经无条件 store(true)，故此处是焊死在 true 上的空操作。
    // 留着只会让读代码的人以为「得先开个功能才生效」——实测玩家无需任何菜单操作。
}

void Wxsj_OnValueChanged(int featNum, int value) {
    // 滑块通道：只写配置文件（dll 2s 内生效），禁碰 IL2CPP/UI
    switch (featNum) {
    // 经验倍率：dll 侧 GetInt("exp_multi",1)，<=1 走原逻辑
    case WXSJ_FEAT_EXPMULTI: {
        if (value < 1) value = 1;
        if (value > 1000) value = 1000;
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", value);
        WriteConfigKey("exp_multi", buf);
        break;
    }
    default: break;
    }
}

/* ---- 2026-11-10 签名轨（运行时签名替换）----
 * 12.10701 / vc1644 与 vc1637 同一官方证书（MD5 40fb0d3074290c0fd60a0dd5303b1757），
 * 04_scripts/无限升级/sigreplace/java 的 SigReplace 直接复用；这里只提供它缺的那一半 native。
 * Android 的 sun.misc.Unsafe 没有 staticFieldOffset/staticFieldBase（小米 Android 14 实测），
 * Java 侧改不了 PackageInfo.CREATOR 这个 static final ⇒ 用 JNI SetStaticObjectField 绕 final。
 * 调用方：Java com.starry.magic.sign.SigReplace.nativeSetStaticField（so 加载后轮询调用）。
 * 详见 10_docs/无限升级/签名轨_运行时替换_20261104.md（vc1637 落地记录，机制同源）。 */
extern "C" JNIEXPORT jboolean JNICALL
Java_com_starry_magic_sign_SigReplace_nativeSetStaticField(JNIEnv* env, jclass, jclass declaring,
                                                          jobject reflectedField, jobject value) {
    if (!env || !declaring || !reflectedField) return JNI_FALSE;
    jfieldID fid = env->FromReflectedField(reflectedField);
    if (!fid) return JNI_FALSE;
    env->SetStaticObjectField(declaring, fid, value);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return JNI_FALSE; }
    return JNI_TRUE;
}
