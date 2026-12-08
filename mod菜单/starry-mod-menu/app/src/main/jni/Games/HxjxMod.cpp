// ============================================================================
//  幻想九霄（hxjx）游戏模块 — 输入级自动走位（服务端帧同步可结算）
//
//  为什么不再改血量/伤害：
//    本作战斗是服务端权威帧同步。客户端每帧只上传 2 字节输入（LSInput.V/Button），
//    服务端用同一份确定性逻辑跑权威模拟；结算时 GameApp.RequestSettle 上传
//    _frameHashes，FrameHashHelper.ComputeFrameHash 的输入是玩家/敌人的
//    currentHealth / maxHealth / position.X / position.Y + rngMTI。
//    任何客户端改 HP / 改伤害 / 改属性都会让客户端哈希与服务端不一致 ⇒ Code != 0，
//    本地看到“通关”但服务端不认，PassCount 不更新。
//
//  本模块只改输入生成，不改模拟状态：
//    AutoAFKManager.UpdateBattleInputBeforeFrame 本来只在“自动修炼/临时自动”时运行，
//    这里把 IsBattleAutoInputActive 改写成“仅当 GameApp.InBattle（关卡地图 Type>0）
//    为真时放行”，关卡外主城恒为 false、不会自动走位；再把临时自动闸门改成无条件
//    通过，并跳过 TickBattleInputOnly 里“BOSS 战/关卡 AI 原地待机”两个分支，让游戏
//    自带的 BuildDangerSnapshot + BattleAutoMoveSolver 在普通战斗和 BOSS 战都持续生效。
//    走位结果最终写进 ThirdPersonController.LSInput.V，由 FrameSyncClient.GetInput
//    原样上传；服务端回放的也是同一串输入，因此结算可过。
//
//  实现方式：HotFix.dll（HybridCLR 热更程序集）运行期内存 IL 字节补丁。
//    · 每条补丁 = 32 字节唯一签名（锚点）+ 相对偏移 + 原字节/目标字节；
//    · 只扫 rw / 非执行 / 6MB~512MB 段，跳过自身 so；
//    · 每个命中先做 PE 校验（MZ + e_lfanew + PE 头），不过的**原样跳过、绝不写**；
//    · 扫描/读取/写入全在 sigsetjmp 保护区内（坏页只作废本轮）；
//    · mprotect 改 RWX 写、写后恢复 RW + 逐点读回校验；
//    · 开关 OFF ⇒ 按记录回填原始字节（零改写）；线程/签名失败只降级。
//  日志（adb logcat | grep -i hxjx）：patch_sig / patch / patch revert / feat inv
// ============================================================================

#include "HxjxMod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <mutex>
#include <setjmp.h>
#include <signal.h>

#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "Includes/Logger.h"
#include "Includes/Utils.hpp"
#include "Includes/SecStrings.hpp"

#define TPL_LOG      "[Hxjx]"
#define HXJX_DLL_LOG "[hxjx]"

// ============================================================================
//  ① 开关
// ============================================================================
static std::atomic<bool> g_libReady{false};
static std::atomic<bool> g_inv{false};
static std::atomic<int>  g_invLogged{-1};

static void LogInvIfChanged(bool inv) {
    const int v = inv ? 1 : 0;
    if (g_invLogged.load() == v) return;
    g_invLogged.store(v);
    LOGI(TPL_LOG " feat inv=%d", v);
}

// ============================================================================
//  ② 致命信号兜底
// ============================================================================
static std::mutex g_guardMutex;

static thread_local sigjmp_buf            t_faultJmp;
static thread_local volatile sig_atomic_t t_inGuard    = 0;
static thread_local volatile sig_atomic_t t_faultDepth = 0;

static thread_local char t_altStack[65536];
static thread_local bool t_altStackSet = false;

static struct sigaction g_oldSegv;
static struct sigaction g_oldBus;
static struct sigaction g_oldIll;
static std::atomic<bool> g_guardArmed{false};

static void TplFaultHandler(int sig, siginfo_t* /*si*/, void* /*uc*/) {
    if (t_inGuard) {
        if (++t_faultDepth > 4) {
            signal(sig, SIG_DFL);
            raise(sig);
            return;
        }
        siglongjmp(t_faultJmp, 1);
    }

    const struct sigaction* old = (sig == SIGSEGV) ? &g_oldSegv
                               : (sig == SIGBUS)  ? &g_oldBus
                                                  : &g_oldIll;
    if (old->sa_sigaction && old->sa_sigaction != TplFaultHandler) {
        old->sa_sigaction(sig, nullptr, nullptr);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void ArmFaultGuardForThread() {
    if (t_altStackSet) return;
    t_altStackSet = true;
    stack_t ss;
    std::memset(&ss, 0, sizeof(ss));
    ss.ss_sp    = t_altStack;
    ss.ss_size  = sizeof(t_altStack);
    ss.ss_flags = 0;
    sigaltstack(&ss, nullptr);
}

static void InstallFaultGuard() {
    if (g_guardArmed.load()) return;
    std::lock_guard<std::mutex> lk(g_guardMutex);
    if (g_guardArmed.load()) return;

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = TplFaultHandler;
    sa.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);

    sigaction(SIGSEGV, &sa, &g_oldSegv);
    sigaction(SIGBUS,  &sa, &g_oldBus);
    sigaction(SIGILL,  &sa, &g_oldIll);

    g_guardArmed.store(true);
}

static bool RunGuarded(void (*fn)(void*), void* arg) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        fn(arg);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    return false;
}

static bool ReadBytesGuarded(const void* src, void* dst, size_t n) {
    ArmFaultGuardForThread();
    t_faultDepth = 0;
    if (sigsetjmp(t_faultJmp, 1) == 0) {
        t_inGuard = 1;
        std::memcpy(dst, src, n);
        t_inGuard = 0;
        return true;
    }
    t_inGuard = 0;
    return false;
}

// ============================================================================
//  ③ 补丁表
//
//  每条补丁都用「锚点签名 + 相对偏移」，签名本身不包含被改字节 ⇒ 打完仍能再次命中，
//  重进战斗/重载 HotFix.dll 后可重新扫描并复用。
//
//  文件偏移基于 HotFix.dll 40fc3162（PE .text VA 0x2000 / raw 0x200 ⇒ file = RVA − 0x1E00）。
//  换版本必须重新取 DLL、重算偏移并校验签名唯一性。
// ============================================================================
enum : int {
    kSigLen          = 32,
    kMaxRefsPerSpec  = 16,
    kMaxPatchBytes   = 16,
    kMinSegBytes     = 6000000,
    kMaxSegBytes     = 512 * 1024 * 1024,
    kScanBudgetBytes = 512 * 1024 * 1024,
};

struct PatchSpec {
    const char*   name;
    uintptr_t     anchorOff;   // 32B 签名在 HotFix.dll 内的文件偏移
    intptr_t      delta;       // 补丁点 = 签名命中地址 + delta
    int           len;         // 写入字节数（1..kMaxPatchBytes）
    unsigned char orig[kMaxPatchBytes];
    unsigned char patched[kMaxPatchBytes];
};

// battle  IsBattleAutoInputActive 整个方法体 → ldsfld GameApp::InBattle; ret
//         （3D 主城 Type==0 ⇒ false，不会在关卡外自动走位）
// gate2   UpdateBattleInputBeforeFrame IL_0096  brtrue.s → br.s （跳过临时自动场景闸门）
// boss    TickBattleInputOnly         IL_03f3  brfalse.s → br.s（跳过 BossState!=0 原地待机）
// levelai TickBattleInputOnly         IL_03dc  brfalse.s → br.s（跳过 LevelAI>0 原地待机）
static const PatchSpec kSpecs[] = {
    {"battle",  0x10DE7D, 0, 15,
     {0x28,0xf2,0x2f,0x00,0x06,0x2d,0x06,0x28,0xf4,0x2f,0x00,0x06,0x2a,0x17,0x2a,0x00},
     {0x7e,0xdc,0x25,0x00,0x04,0x2a,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
    {"gate2",   0x1121f2, 32,  2, {0x2d, 0x07}, {0x2b, 0x07}},
    {"boss",    0x112730, -13, 2, {0x2c, 0x1f}, {0x2b, 0x1f}},
    {"levelai", 0x1126e0, 44,  2, {0x2c, 0x13}, {0x2b, 0x13}},
};
static constexpr int kSpecCount = static_cast<int>(sizeof(kSpecs) / sizeof(kSpecs[0]));

static const char* HexSig(int i) {
    switch (i) {
        case 0: { static const std::string s = OBFUSCATE(
            "28f22f00062d0628f42f00062a172a1a7e292700042a1e0280292700042a1a7e"); return s.c_str(); }
        case 1: { static const std::string s = OBFUSCATE(
            "7e302700041833077e462700042c1a06288a01000a6fe23a00062a2888300006"); return s.c_str(); }
        case 2: { static const std::string s = OBFUSCATE(
            "0a13077e392700040658803927000438a70200007e3927000422000000003617"); return s.c_str(); }
        case 3: { static const std::string s = OBFUSCATE(
            "1a121b28833000062c0d111a1307111b130838f402000072d9fd01701308288a"); return s.c_str(); }
        default: return nullptr;
    }
}

static bool HexToBytes(const char* hex, unsigned char* out, int n) {
    if (!hex) return false;
    if (static_cast<int>(std::strlen(hex)) != n * 2) return false;
    for (int i = 0; i < n; ++i) {
        auto nib = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        const int hi = nib(hex[i * 2]);
        const int lo = nib(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<unsigned char>((hi << 4) | lo);
    }
    return true;
}

static unsigned char g_sigs[kSpecCount][kSigLen];
static std::atomic<bool> g_sigReady{false};

// ---- PE 校验：base 处必须是 HotFix.dll 镜像 ----
static bool PeValidate(uintptr_t base, uintptr_t segStart, uintptr_t segEnd) {
    if (base < segStart) return false;
    if (base + 0x400 > segEnd) return false;

    unsigned char mz[2] = {0, 0};
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base), mz, 2)) return false;
    if (mz[0] != 'M' || mz[1] != 'Z') return false;

    uint32_t lfanew = 0;
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base + 0x3c), &lfanew, 4)) return false;
    if (lfanew < 0x40 || lfanew > 0x400) return false;

    uint32_t pesig = 0;
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base + lfanew), &pesig, 4)) return false;
    if (pesig != 0x00004550u) return false;
    return true;
}

// ---- 段描述 ----
struct SegDesc {
    uintptr_t start;
    uintptr_t end;
    uintptr_t fileOff;
    char      perm[8];
    char      path[200];
};

static bool ParseMapsLine(const char* line, SegDesc* d) {
    char dev[16]   = {0};
    char ino[24]   = {0};
    char rest[200] = {0};
    unsigned long s = 0, e = 0, fo = 0;
    char perm[8] = {0};
    const int n = std::sscanf(line, "%lx-%lx %7s %lx %15s %23s %199[^\n]",
                              &s, &e, perm, &fo, dev, ino, rest);
    if (n < 4) return false;
    d->start   = static_cast<uintptr_t>(s);
    d->end     = static_cast<uintptr_t>(e);
    d->fileOff = static_cast<uintptr_t>(fo);
    std::snprintf(d->perm, sizeof(d->perm), "%s", perm);
    const char* q = rest;
    while (*q == ' ' || *q == '\t') ++q;
    std::snprintf(d->path, sizeof(d->path), "%s", *q ? q : "<anon>");
    return true;
}

// ---- 补丁点记录 ----
struct PatchRef {
    uintptr_t addr;
};
static std::mutex g_patchMutex;
static PatchRef   g_refs[kSpecCount][kMaxRefsPerSpec];
static std::atomic<int> g_refCount[kSpecCount];

static void AddPatchRef(int spec, uintptr_t addr) {
    std::lock_guard<std::mutex> lk(g_patchMutex);
    const int n = g_refCount[spec].load();
    for (int i = 0; i < n; ++i) {
        if (g_refs[spec][i].addr == addr) return;
    }
    if (n < kMaxRefsPerSpec) {
        g_refs[spec][n].addr = addr;
        g_refCount[spec].store(n + 1);
    }
}

// ---- 页级写入 ----
static bool WritePageBytes(uintptr_t addr, const unsigned char* bytes, size_t n) {
    const uintptr_t page0 = addr & ~static_cast<uintptr_t>(0xFFF);
    const uintptr_t page1 = (addr + n + 0xFFF) & ~static_cast<uintptr_t>(0xFFF);
    const size_t    len   = static_cast<size_t>(page1 - page0);

    if (mprotect(reinterpret_cast<void*>(page0), len,
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return false;
    }
    std::memcpy(reinterpret_cast<void*>(addr), bytes, n);
    __builtin___clear_cache(reinterpret_cast<char*>(addr),
                            reinterpret_cast<char*>(addr + n));
    mprotect(reinterpret_cast<void*>(page0), len, PROT_READ | PROT_WRITE);
    return true;
}

struct ScanStat {
    int hit[kSpecCount];
    int written[kSpecCount];
    int rejected[kSpecCount];
    bool budgetHit;
};

static void ScanSeg(const SegDesc& seg, ScanStat* st) {
    const unsigned char* segBegin = reinterpret_cast<const unsigned char*>(seg.start);
    const unsigned char* segEnd   = reinterpret_cast<const unsigned char*>(seg.end);

    for (int i = 0; i < kSpecCount; ++i) {
        const unsigned char* cur = segBegin;
        while (cur + kSigLen <= segEnd) {
            const unsigned char* p = static_cast<const unsigned char*>(
                memmem(cur, static_cast<size_t>(segEnd - cur), g_sigs[i], kSigLen));
            if (!p) break;

            const uintptr_t anchor = reinterpret_cast<uintptr_t>(p);
            if (anchor < kSpecs[i].anchorOff) {
                cur = p + kSigLen;
                continue;
            }
            const uintptr_t base  = anchor - kSpecs[i].anchorOff;
            const uintptr_t patch = static_cast<uintptr_t>(
                static_cast<intptr_t>(anchor) + kSpecs[i].delta);
            const int nbytes = kSpecs[i].len;

            if (!PeValidate(base, seg.start, seg.end) ||
                nbytes <= 0 || nbytes > kMaxPatchBytes ||
                patch < seg.start ||
                patch + static_cast<uintptr_t>(nbytes) > seg.end) {
                ++st->rejected[i];
                cur = p + kSigLen;
                continue;
            }

            ++st->hit[i];
            const volatile unsigned char* rp =
                reinterpret_cast<const volatile unsigned char*>(patch);
            bool isPatched = true, isOrig = true;
            for (int k = 0; k < nbytes; ++k) {
                if (rp[k] != kSpecs[i].patched[k]) isPatched = false;
                if (rp[k] != kSpecs[i].orig[k])    isOrig    = false;
            }

            if (isPatched) {
                AddPatchRef(i, patch);                 // 早前已打过
            } else if (isOrig) {
                const unsigned char b0 = rp[0], b1 = rp[1];
                if (WritePageBytes(patch, kSpecs[i].patched, (size_t)nbytes)) {
                    bool ok = true;
                    for (int k = 0; k < nbytes; ++k) {
                        if (rp[k] != kSpecs[i].patched[k]) { ok = false; break; }
                    }
                    LOGI(TPL_LOG " patch %s addr=%p base=%p before=%02x%02x after=%02x%02x len=%d ok=%d",
                         kSpecs[i].name,
                         reinterpret_cast<void*>(patch),
                         reinterpret_cast<void*>(base),
                         static_cast<unsigned>(b0),
                         static_cast<unsigned>(b1),
                         static_cast<unsigned>(rp[0]),
                         static_cast<unsigned>(rp[1]),
                         nbytes,
                         ok ? 1 : 0);
                    AddPatchRef(i, patch);
                    if (ok) ++st->written[i];
                }
            } else {
                // 字节既非原值也非目标值 ⇒ 不盲改
                ++st->rejected[i];
            }
            cur = p + kSigLen;
        }
    }
}

static bool SegSkipped(const SegDesc& d, size_t len) {
    if (!std::strchr(d.perm, 'r')) return true;
    if (!std::strchr(d.perm, 'w')) return true;
    if (std::strchr(d.perm, 'x'))  return true;
    if (len < static_cast<size_t>(kMinSegBytes)) return true;
    if (len > static_cast<size_t>(kMaxSegBytes)) return true;
    if (std::strstr(d.path, "libstarry_magic.so")) return true;
    return false;
}

static std::atomic<uint32_t> g_scanStart{0};

static void ScanMaps(ScanStat* st) {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return;

    char line[512];
    int lines = 0;
    size_t   budgetBytes = 0;
    uint32_t eligible    = 0;
    bool     budgetHit   = false;
    const uint32_t startAt = g_scanStart.load(std::memory_order_relaxed);

    while (std::fgets(line, sizeof(line), fp) && lines < 8192) {
        ++lines;
        SegDesc d;
        std::memset(&d, 0, sizeof(d));
        if (!ParseMapsLine(line, &d)) continue;
        if (d.end <= d.start) continue;
        const size_t len = static_cast<size_t>(d.end - d.start);
        if (SegSkipped(d, len)) continue;

        const uint32_t myIdx = eligible++;
        if (myIdx < startAt) continue;
        if (budgetBytes >= static_cast<size_t>(kScanBudgetBytes)) {
            if (!budgetHit) {
                budgetHit = true;
                g_scanStart.store(myIdx, std::memory_order_relaxed);
            }
            continue;
        }
        budgetBytes += len;

        ScanSeg(d, st);
    }
    std::fclose(fp);
    if (!budgetHit) g_scanStart.store(0, std::memory_order_relaxed);
    st->budgetHit = budgetHit;
}

static void ScanJobRun(void* arg) { ScanMaps(static_cast<ScanStat*>(arg)); }

// ---- 回填 ----
static bool PatchBaseValid(int spec, uintptr_t addr) {
    const intptr_t fileOff = static_cast<intptr_t>(kSpecs[spec].anchorOff) + kSpecs[spec].delta;
    if (fileOff < 0) return false;
    if (addr < static_cast<uintptr_t>(fileOff)) return false;
    const uintptr_t base = addr - static_cast<uintptr_t>(fileOff);

    unsigned char mz[2] = {0, 0};
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base), mz, 2)) return false;
    if (mz[0] != 'M' || mz[1] != 'Z') return false;

    uint32_t lfanew = 0;
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base + 0x3c), &lfanew, 4)) return false;
    if (lfanew < 0x40 || lfanew > 0x400) return false;

    uint32_t pesig = 0;
    if (!ReadBytesGuarded(reinterpret_cast<const void*>(base + lfanew), &pesig, 4)) return false;
    if (pesig != 0x00004550u) return false;
    return true;
}

static int RevertAll(int* verifiedOut) {
    std::lock_guard<std::mutex> lk(g_patchMutex);
    int ok = 0, verified = 0;
    for (int i = 0; i < kSpecCount; ++i) {
        const int n = g_refCount[i].load();
        for (int k = 0; k < n; ++k) {
            const uintptr_t addr = g_refs[i][k].addr;
            if (!PatchBaseValid(i, addr)) continue;
            if (!WritePageBytes(addr, kSpecs[i].orig, (size_t)kSpecs[i].len)) continue;
            ++ok;
            const volatile unsigned char* p =
                reinterpret_cast<const volatile unsigned char*>(addr);
            bool same = true;
            for (int b = 0; b < kSpecs[i].len; ++b) {
                if (p[b] != kSpecs[i].orig[b]) { same = false; break; }
            }
            if (same) ++verified;
        }
        g_refCount[i].store(0);
    }
    if (verifiedOut) *verifiedOut = verified;
    return ok;
}

// ============================================================================
//  ④ 后台补丁线程
// ============================================================================
static std::atomic<bool> g_threadStarted{false};
static std::atomic<bool> g_rescanReq{false};

static void* PatchThreadMain(void* /*arg*/) {
    InstallFaultGuard();

    if (!g_sigReady.load()) {
        bool ok = true;
        for (int i = 0; i < kSpecCount; ++i) {
            if (!HexToBytes(HexSig(i), g_sigs[i], kSigLen)) { ok = false; break; }
        }
        g_sigReady.store(ok);
        if (!ok) return nullptr;
    }

    int retry = 0;
    int missStreak = 0;
    bool doneOnce = false;

    for (;;) {
        if (!isLibraryLoaded(sec_lib_il2cpp())) {
            usleep(100 * 1000);
            continue;
        }

        const bool inv    = g_inv.load();
        const bool forced = g_rescanReq.exchange(false);

        if (!inv) {
            int total = 0;
            for (int i = 0; i < kSpecCount; ++i) total += g_refCount[i].load();
            if (total > 0) {
                int verified = 0;
                const int r = RevertAll(&verified);
                LOGI(TPL_LOG " patch revert n=%d verified=%d", r, verified);
                doneOnce = false;
                retry = 0;
                missStreak = 0;
            }
            usleep(200 * 1000);
            continue;
        }

        ScanStat st = {};
        const bool scanOk = RunGuarded(ScanJobRun, &st);
        if (!scanOk) {
            ++retry;
            usleep(300 * 1000);
            continue;
        }

        int totalHit = 0, totalWritten = 0, totalRejected = 0;
        for (int i = 0; i < kSpecCount; ++i) {
            totalHit       += st.hit[i];
            totalWritten   += st.written[i];
            totalRejected  += st.rejected[i];
        }

        if (totalHit > 0 || totalRejected > 0) {
            LOGI(HXJX_DLL_LOG " patch_sig hit=%d written=%d retry=%d rejected=%d",
                 totalHit, totalWritten, retry, totalRejected);
            missStreak = 0;
            doneOnce = true;
        } else {
            ++retry;
            ++missStreak;
            if (missStreak == 1 || (missStreak % 10) == 0) {
                LOGI(HXJX_DLL_LOG " patch_sig hit=0 written=0 retry=%d rejected=0", retry);
            }
        }

        int waitMs = 150;
        if (doneOnce)              waitMs = 5000;
        else if (missStreak > 40)  waitMs = 1500;
        if (st.budgetHit && waitMs < 1500) waitMs = 1500;
        if (forced)                waitMs = 0;
        if (waitMs > 0) usleep(static_cast<useconds_t>(waitMs) * 1000);
    }
    return nullptr;
}

static void EnsurePatchThread() {
    bool expected = false;
    if (!g_threadStarted.compare_exchange_strong(expected, true)) return;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    const int rc = pthread_create(&th, &attr, PatchThreadMain, nullptr);
    pthread_attr_destroy(&attr);

    if (rc != 0) {
        g_threadStarted.store(false);
    }
}

// ============================================================================
//  ⑤ 对外接口
// ============================================================================
extern "C" __attribute__((used, visibility("default"))) const char kHxjxAuthAnchor[] = "hxjx=1";

bool Hxjx_TryInit(JavaVM* /*vm*/) {
    if (g_libReady.load()) return true;
    if (!isLibraryLoaded(sec_lib_il2cpp())) return false;

    InstallFaultGuard();
    g_libReady.store(true);
    EnsurePatchThread();
    return true;
}

bool Hxjx_IsReady() {
    const char* volatile anchor = kHxjxAuthAnchor;
    return g_libReady.load() && (anchor[0] == 'h');
}

void Hxjx_OnFeatureChanged(int featNum, bool enabled) {
    if (featNum == HXJX_FEAT_DODGE) {
        g_inv.exchange(enabled);
        LogInvIfChanged(enabled);
        EnsurePatchThread();
        if (enabled) g_rescanReq.store(true);
    }
}

void Hxjx_OnValueChanged(int /*featNum*/, int /*value*/) {
}

void Hxjx_Tick(const bool* features, const int* /*values*/) {
    if (!features) return;

    const bool inv = features[HXJX_FEAT_DODGE];
    const bool prev = g_inv.exchange(inv);
    LogInvIfChanged(inv);
    if (inv && !prev) g_rescanReq.store(true);
    EnsurePatchThread();

    if (!g_libReady.load() && isLibraryLoaded(sec_lib_il2cpp())) {
        InstallFaultGuard();
        g_libReady.store(true);
        EnsurePatchThread();
    }
}

void Hxjx_ForceClear() {
    g_inv.store(false);
    LogInvIfChanged(false);
}
