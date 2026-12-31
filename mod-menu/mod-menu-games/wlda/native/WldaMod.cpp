/*
 * 蔚蓝档案 3.0.2 (com.RoamingStar.BlueArchive) — 星光版私有 native hook（libwlda_hook.so）
 * game_id = wlda，ABI = arm64-v8a。
 * 1:1 复刻斌哥包 5 项功能对应的 7 个运行期 hook：
 *   h01 Battle::ProcessCharacter                RVA 0x72150a8  (公共队伍缓存 A/B + TeamId)
 *   h02 CostSkillCardManager::ProcessSkillCard  RVA 0x722c750  (槽3: 主玩家卡 CurCost=MaxCost)
 *   h03 CharacterGroup::HaveEnoughSkillCost     RVA 0x7fcce98  (槽3: 组匹配恒 true 不调 orig)
 *   h04 BattleEntityStat::get_Item              RVA 0xe3acaa8  (槽5: statType==13 且命中数组B 乘 min(槽5,5))
 *   h05 NewNormalAttackAction::GetRuntimeNormalAttackSpeedRate RVA 0xe3ae364 (槽4: owner 我方 乘 min(槽4,100))
 *   h06 BattleEntity::AddHitPoint               RVA 0xe3b57b0  (槽1: value<0 且我方 置 0 后调 orig)
 *   h07 Character::ApplyDamage                  RVA 0xecdeb2c  (槽1/槽2 互斥: 临时改写 Damage 调 orig 后恢复)
 * 绑定官方底包 libil2cpp.so sha256=5ac1cbe0fb8f730ffd22b93624a70ae9c90b0a1f3f3fbeb18c5d6af3c73882c3
 * 官方 libil2cpp.so dynsym 无 il2cpp_* 导出（TSS/TP 摘符号），故定位走显式 RVA + 48B 运行期原序言 AOB 读回校验
 * 与 maps 段分组基址判据；类指针按 WB ctx_init 同源表（load_bias + ctx[0] -> table[12509]/table[13807]）解析。
 */
#include "WldaTargets.h"
#include "Dobby/dobby.h"
#include "Includes/Logger.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <jni.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#ifndef SYS_process_vm_readv
#define SYS_process_vm_readv 270
#endif

namespace {

constexpr uint64_t kPtrMask = 0x00FFFFFFFFFFFFFFULL;
constexpr size_t kCtxSize = 0x1118;

// 1..5 为菜单功能槽：槽1 玩家无敌、槽2 百倍伤害、槽3 无限技能、槽4 百倍攻速、槽5 移动倍率。
std::atomic<int32_t> g_slots[6] = {
    {0}, {0}, {0}, {0}, {0}, {0},
};

std::atomic<uint64_t> g_orig_h01{0};
std::atomic<uint64_t> g_orig_h02{0};
std::atomic<uint64_t> g_orig_h03{0};
std::atomic<uint64_t> g_orig_h04{0};
std::atomic<uint64_t> g_orig_h05{0};
std::atomic<uint64_t> g_orig_h06{0};
std::atomic<uint64_t> g_orig_h07{0};

uint8_t g_ctx[kCtxSize] __attribute__((aligned(64)));
pthread_mutex_t g_installMtx = PTHREAD_MUTEX_INITIALIZER;
bool g_hooked[7] = {false, false, false, false, false, false, false};
bool g_ctxConstInited = false;
std::atomic<bool> g_allHooked{false};
uintptr_t g_selectedBase = 0;

inline uint32_t ctxLoad32(size_t off) {
    return __atomic_load_n(reinterpret_cast<uint32_t*>(g_ctx + off), __ATOMIC_RELAXED);
}
inline uint32_t ctxLoad32Acquire(size_t off) {
    return __atomic_load_n(reinterpret_cast<uint32_t*>(g_ctx + off), __ATOMIC_ACQUIRE);
}
inline void ctxStore32(size_t off, uint32_t v) {
    __atomic_store_n(reinterpret_cast<uint32_t*>(g_ctx + off), v, __ATOMIC_RELAXED);
}
inline uint64_t ctxLoad64(size_t off) {
    return __atomic_load_n(reinterpret_cast<uint64_t*>(g_ctx + off), __ATOMIC_RELAXED);
}
inline void ctxStore64(size_t off, uint64_t v) {
    __atomic_store_n(reinterpret_cast<uint64_t*>(g_ctx + off), v, __ATOMIC_RELAXED);
}

inline int32_t getSlot(int s) {
    if (s < 1 || s > 5) return 0;
    return g_slots[s].load(std::memory_order_acquire);
}

// 与 WB 地址门控逐位等价：(addr - 0x10000) <= (2^48 - 0x10001)，无符号回绕同时拒绝 addr < 0x10000。
inline bool wbAddrOk(uint64_t addr) {
    return (addr - 0x10000ULL) <= ((1ULL << 48) - 0x10001ULL);
}

bool fallbackMappedRead(uint64_t addr, void* dst, size_t len) {
    if (addr + len < addr) return false;
    FILE* fp = fopen("/proc/self/maps", "re");
    if (!fp) return false;
    char line[512];
    bool ok = false;
    while (fgets(line, sizeof(line), fp)) {
        unsigned long long a = 0, b = 0;
        char perms[8] = {0};
        if (sscanf(line, "%llx-%llx %7s", &a, &b, perms) != 3) continue;
        if (perms[0] != 'r') continue;
        if (addr >= a && (addr + len) <= b) {
            memcpy(dst, reinterpret_cast<const void*>(addr), len);
            ok = true;
            break;
        }
    }
    fclose(fp);
    return ok;
}

// 等价于 WB 的 process_vm_readv 自进程安全读（检查返回字节数 == len）；失败仅在 ENOSYS/EPERM 走可读 VMA 回退。
bool safeRead(uint64_t addr, void* dst, size_t len) {
    if (!dst || len == 0) return false;
    if (!wbAddrOk(addr) || !wbAddrOk(addr + (len - 1))) return false;
    struct iovec local = { dst, len };
    struct iovec remote = { reinterpret_cast<void*>(addr), len };
    long pid = syscall(SYS_getpid);
    long ret = syscall(SYS_process_vm_readv, pid, &local, 1UL, &remote, 1UL, 0UL);
    if (ret == static_cast<long>(len)) return true;
    int err = errno;
    if (ret < 0 && (err == ENOSYS || err == EPERM)) return fallbackMappedRead(addr, dst, len);
    return false;
}

bool readPtrMasked(uint64_t addr, uint64_t* out) {
    uint64_t v = 0;
    if (!out) return false;
    if (!safeRead(addr, &v, 8)) { *out = 0; return false; }
    *out = v & kPtrMask;
    return true;
}

bool readCStringEq(uint64_t namePtr, const char* expect, size_t withNul) {
    if (!namePtr || withNul > 32) return false;
    uint8_t buf[32] = {0};
    if (!safeRead(namePtr, buf, withNul)) return false;
    return memcmp(buf, expect, withNul) == 0;
}

// ctx_init_d230 同源：从 load_bias 侧表解析 Character / CharacterGroup Il2CppClass*（name@+0x10 精确比对）。
void ensureClasses() {
    if (ctxLoad64(0x58) != 0 && ctxLoad64(0x60) != 0) return;
    uint64_t baseRef = ctxLoad64(0x50);
    uint32_t tabOff = ctxLoad32(0x00);
    if (!baseRef || !tabOff) return;
    uint64_t tableBase = 0;
    if (!readPtrMasked(baseRef + tabOff, &tableBase) || !tableBase) return;

    if (ctxLoad64(0x58) == 0) {
        uint32_t idx = ctxLoad32(0x04);
        if ((uint32_t)(idx - 1u) < 0x3d3fu) {
            uint64_t entry = 0;
            if (readPtrMasked(tableBase + static_cast<uint64_t>(idx) * 8ULL, &entry) && entry) {
                uint64_t namePtr = 0;
                if (readPtrMasked(entry + 0x10, &namePtr) && namePtr &&
                    readCStringEq(namePtr, "Character", sizeof("Character"))) {
                    __atomic_store_n(reinterpret_cast<uint64_t*>(g_ctx + 0x58), entry, __ATOMIC_RELEASE);
                }
            }
        }
    }
    if (ctxLoad64(0x60) == 0) {
        uint32_t idx = ctxLoad32(0x08);
        if ((uint32_t)(idx - 1u) < 0x3d3fu) {
            uint64_t entry = 0;
            if (readPtrMasked(tableBase + static_cast<uint64_t>(idx) * 8ULL, &entry) && entry) {
                uint64_t namePtr = 0;
                if (readPtrMasked(entry + 0x10, &namePtr) && namePtr &&
                    readCStringEq(namePtr, "CharacterGroup", sizeof("CharacterGroup"))) {
                    __atomic_store_n(reinterpret_cast<uint64_t*>(g_ctx + 0x60), entry, __ATOMIC_RELEASE);
                }
            }
        }
    }
}

int groupMatch(uint64_t group);

// obj_match(0x400021971210)：ctx/obj 非空、ctx[0x70] 非空 -> 数组 A 命中 1；
// 否则若 ctx[0x58] 非空走 klass(+0x58) 父链（<=0xe 计数保护）命中 CharacterClass 后进 group 回退，链断/超限返回 0；
// ctx[0x58] 为空也直接进 group 回退（读 obj + ctx[0x10] 指针 -> groupMatch）。
int objMatch(uint64_t obj) {
    if (!obj) return 0;
    uint64_t cachedGroup = ctxLoad64(0x70);
    if (!cachedGroup) return 0;
    int32_t cntA = static_cast<int32_t>(ctxLoad32Acquire(0x280));
    if (cntA >= 1) {
        uint32_t lim = (cntA < 0x40) ? static_cast<uint32_t>(cntA) : 0x40u;
        for (uint32_t i = 0; i < lim; i++) {
            uint64_t e = *reinterpret_cast<const uint64_t*>(g_ctx + 0x80 + static_cast<size_t>(i) * 8);
            if (e == obj) return 1;
        }
    }
    uint64_t charClsRaw = ctxLoad64(0x58);
    if (charClsRaw != 0) {
        uint64_t cur = 0;
        if (!readPtrMasked(obj, &cur) || cur == 0) return 0;
        uint64_t target = charClsRaw & kPtrMask;
        uint32_t depth = 0;
        for (;;) {
            if (cur == target) break;
            if (!wbAddrOk(cur)) return 0;
            uint64_t nextRaw = 0;
            if (!safeRead(cur + 0x58, &nextRaw, 8)) return 0;
            if (depth > 0xe) return 0;
            cur = nextRaw & kPtrMask;
            depth++;
            if (cur == 0) return 0;
        }
    }
    uint64_t group = 0;
    readPtrMasked(obj + ctxLoad32(0x10), &group);
    return groupMatch(group);
}

// group_match(0x400021971550)：ctx/group/ctx[0x70] 非空，group==ctx[0x70] 直接 1；
// ctx[0x60] 非空时校验 group klass(+0x58) 父链命中该类，随后比较 TeamId（group+ctx[0x18] 与 ctx[0x78] 均 >=1 且相等）。
int groupMatch(uint64_t group) {
    if (!group) return 0;
    uint64_t cached = ctxLoad64(0x70);
    if (!cached) return 0;
    if (cached == group) return 1;
    uint64_t clsTargetRaw = ctxLoad64(0x60);
    if (clsTargetRaw != 0) {
        uint64_t cur = 0;
        if (!readPtrMasked(group, &cur) || cur == 0) return 0;
        uint64_t target = clsTargetRaw & kPtrMask;
        uint32_t depth = 0;
        for (;;) {
            if (cur == target) break;
            if (!wbAddrOk(cur)) return 0;
            uint64_t nextRaw = 0;
            if (!safeRead(cur + 0x58, &nextRaw, 8)) return 0;
            if (depth > 0xe) return 0;
            cur = nextRaw & kPtrMask;
            depth++;
            if (cur == 0) return 0;
        }
    }
    uint32_t teamId = 0;
    if (!safeRead(group + ctxLoad32(0x18), &teamId, 4)) return 0;
    if (static_cast<int32_t>(teamId) < 1) return 0;
    uint32_t refTeam = ctxLoad32(0x78);
    if (static_cast<int32_t>(refTeam) < 1) return 0;
    return teamId == refTeam ? 1 : 0;
}

// ---------------- h01 Battle::ProcessCharacter ----------------
typedef void (*OrigH01)(void*, void*);

static void Hook_h01(void* selfP, void* m) {
    uint64_t self = reinterpret_cast<uint64_t>(selfP);
    OrigH01 orig = reinterpret_cast<OrigH01>(g_orig_h01.load(std::memory_order_acquire));
    do {
        if (!self) break;
        ensureClasses();
        if (ctxLoad32(0x0c) == 0) break;
        uint64_t pg = 0;
        if (!readPtrMasked(self + ctxLoad32(0x0c), &pg) || pg == 0) break;

        uint64_t cls60 = ctxLoad64(0x60);
        if (cls60 != 0) {
            uint64_t cur = 0;
            if (!readPtrMasked(pg, &cur) || cur == 0) break;
            uint64_t target = cls60 & kPtrMask;
            uint32_t depth = 0;
            bool ok = false;
            for (;;) {
                if (cur == target) { ok = true; break; }
                if (!wbAddrOk(cur)) { ok = false; break; }
                uint64_t nextRaw = 0;
                if (!safeRead(cur + 0x58, &nextRaw, 8)) { ok = false; break; }
                if (depth > 0xe) { ok = false; break; }
                cur = nextRaw & kPtrMask;
                depth++;
                if (cur == 0) { ok = false; break; }
            }
            if (!ok) break;
        }

        // 0xf868 主缓存体：先写 ctx+0x70，再读 playerGroup+ctx[0x18] TeamId 按 1..0x5f5e0ff 范围存 ctx+0x78。
        ctxStore64(0x70, pg);
        uint32_t teamId = 0;
        if (safeRead(pg + ctxLoad32(0x18), &teamId, 4)) {
            if ((uint32_t)(teamId - 1u) <= 0x05f5e0feu) ctxStore32(0x78, teamId);
        }

        // 两轮遍历 pg + ctx[0x3c] + {0, 8} 两个 List（_items@+0x10，_size@+0x18，元素数组头 0x20）：
        // 元素去重入 localA；元素经 (elem+ctx[0x1c]) 再取 (+ctx[0x20]) 去重入 localB，各上限 64。
        uint64_t localA[64] = {0};
        uint64_t localB[64] = {0};
        uint32_t countA = 0, countB = 0;
        uint32_t passOff = 0;
        for (int pass = 0; pass < 2; pass++) {
            uint32_t fieldOff = ctxLoad32(0x3c) + passOff;
            uint64_t listObj = 0;
            bool gotList = readPtrMasked(pg + fieldOff, &listObj);
            passOff = 8;
            if (!gotList || listObj == 0) continue;

            uint64_t itemsArr = 0;
            readPtrMasked(listObj + 0x10, &itemsArr);
            uint32_t sizeVal = 0;
            bool sizeOk = safeRead(listObj + 0x18, &sizeVal, 4);
            if (!sizeOk || (uint32_t)(sizeVal - 1u) > 0x7fu || itemsArr == 0) continue;

            uint32_t limit = ((sizeVal - 1u) < 0x3fu) ? sizeVal : 0x40u;
            for (uint32_t i = 0; i < limit; i++) {
                uint64_t elem = 0;
                if (!readPtrMasked(itemsArr + 0x20 + static_cast<uint64_t>(i) * 8ULL, &elem) || elem == 0) continue;

                bool inA = false;
                for (uint32_t k = 0; k < countA; k++) if (localA[k] == elem) { inA = true; break; }
                if (!inA && countA < 0x40u) localA[countA++] = elem;

                uint64_t subObj = 0;
                if (!readPtrMasked(elem + ctxLoad32(0x1c), &subObj) || subObj == 0) continue;
                uint64_t item2 = 0;
                if (!readPtrMasked(subObj + ctxLoad32(0x20), &item2) || item2 == 0) continue;

                bool inB = false;
                for (uint32_t k = 0; k < countB; k++) if (localB[k] == item2) { inB = true; break; }
                if (!inB && countB < 0x40u) localB[countB++] = item2;
            }
        }
        memcpy(g_ctx + 0x80, localA, 0x200);
        memcpy(g_ctx + 0x288, localB, 0x200);
        __atomic_store_n(reinterpret_cast<uint32_t*>(g_ctx + 0x280), countA, __ATOMIC_RELEASE);
        __atomic_store_n(reinterpret_cast<uint32_t*>(g_ctx + 0x488), countB, __ATOMIC_RELEASE);
    } while (0);

    if (orig) orig(selfP, m);
}

// ---------------- h02 CostSkillCardManager::ProcessSkillCard ----------------
typedef void (*OrigH02)(void*, void*);

static void Hook_h02(void* selfP, void* m) {
    OrigH02 orig = reinterpret_cast<OrigH02>(g_orig_h02.load(std::memory_order_acquire));
    if (orig) orig(selfP, m);
    if (!selfP) return;
    if (getSlot(3) < 1) return;
    uint64_t self = reinterpret_cast<uint64_t>(selfP);
    uint8_t isMain = 0;
    if (!safeRead(self + ctxLoad32(0x2c), &isMain, 1) || isMain != 1) return;
    uint64_t maxCost = 0;
    if (!safeRead(self + ctxLoad32(0x24), &maxCost, 8)) maxCost = 0;
    if ((maxCost - 1ULL) > 0x174876e7ffULL) return; // 1..100000000000
    uint64_t curAddr = self + ctxLoad32(0x28);
    uint64_t curCost = 0;
    safeRead(curAddr, &curCost, 8); // 读失败时 x8=0 与 WB 0x748 分支一致
    if (curCost != maxCost) *reinterpret_cast<uint64_t*>(curAddr) = maxCost;
}

// ---------------- h03 CharacterGroup::HaveEnoughSkillCost ----------------
typedef bool (*OrigH03)(void*, uint64_t, uint32_t, uint32_t, uint32_t, void*);

static bool Hook_h03(void* selfP, uint64_t costFp, uint32_t a2, uint32_t a3, uint32_t a4, void* m) {
    int32_t s3 = getSlot(3);
    if (selfP && s3 >= 1 && groupMatch(reinterpret_cast<uint64_t>(selfP))) return true;
    OrigH03 orig = reinterpret_cast<OrigH03>(g_orig_h03.load(std::memory_order_acquire));
    if (orig) return orig(selfP, costFp, a2, a3, a4, m);
    return false;
}

// ---------------- h04 BattleEntityStat::get_Item ----------------
typedef int64_t (*OrigH04)(void*, int32_t, void*);

static int64_t Hook_h04(void* selfP, int32_t statType, void* m) {
    OrigH04 orig = reinterpret_cast<OrigH04>(g_orig_h04.load(std::memory_order_acquire));
    if (!orig) return 0;
    int64_t origVal = orig(selfP, statType, m);
    int32_t v = getSlot(5);
    if (!selfP || origVal < 1 || v < 2) return origVal;
    if (ctxLoad32(0x38) != static_cast<uint32_t>(statType)) return origVal;

    int32_t cntB = static_cast<int32_t>(ctxLoad32Acquire(0x488));
    bool found = false;
    if (cntB >= 1) {
        int32_t limSigned = (cntB < 0x40) ? cntB : 0x40;
        uint32_t lim = (limSigned > 1) ? static_cast<uint32_t>(limSigned) : 1u;
        for (uint32_t i = 0; i < lim; i++) {
            if (*reinterpret_cast<const uint64_t*>(g_ctx + 0x288 + static_cast<size_t>(i) * 8) ==
                reinterpret_cast<uint64_t>(selfP)) {
                found = true;
                break;
            }
        }
    }
    if (!found) return origVal;

    int32_t cap = static_cast<int32_t>(ctxLoad32(0x48));
    int32_t mm = (v > cap) ? cap : v;
    int64_t mult = static_cast<int64_t>(mm);
    int64_t mEff = (origVal <= (INT64_MAX / mult)) ? mult : 1;
    return mEff * origVal;
}

// ---------------- h05 NewNormalAttackAction::GetRuntimeNormalAttackSpeedRate ----------------
typedef int64_t (*OrigH05)(void*, void*, void*);

static int64_t Hook_h05(void* selfP, void* strKey, void* m) {
    OrigH05 orig = reinterpret_cast<OrigH05>(g_orig_h05.load(std::memory_order_acquire));
    if (!orig) return 0;
    int64_t origVal = orig(selfP, strKey, m);
    int32_t v = getSlot(4);
    if (!selfP || origVal < 1 || v < 2) return origVal;
    uint64_t owner = 0;
    if (!readPtrMasked(reinterpret_cast<uint64_t>(selfP) + ctxLoad32(0x30), &owner) || !owner) return origVal;
    if (objMatch(owner) == 0) return origVal;
    int32_t cap = static_cast<int32_t>(ctxLoad32(0x44));
    int32_t mm = (v > cap) ? cap : v;
    int64_t mult = static_cast<int64_t>(mm);
    int64_t mEff = (origVal <= (INT64_MAX / mult)) ? mult : 1;
    return mEff * origVal;
}

// ---------------- h06 BattleEntity::AddHitPoint ----------------
typedef int64_t (*OrigH06)(void*, int64_t, void*);

static int64_t Hook_h06(void* selfP, int64_t value, void* m) {
    OrigH06 orig = reinterpret_cast<OrigH06>(g_orig_h06.load(std::memory_order_acquire));
    if (!orig) return 0;
    int64_t v = value;
    if (selfP && value < 0) {
        if (getSlot(1) >= 1 && objMatch(reinterpret_cast<uint64_t>(selfP)) != 0) v = 0;
    }
    return orig(selfP, v, m);
}

// ---------------- h07 Character::ApplyDamage ----------------
// DamageApplyResult 按 16B 双 64 位寄存器返回 (x0,x1) 透传，同时保持正常路径 orig 返回后恢复 Damage 字段。
struct Ret2 { uint64_t a, b; };
typedef Ret2 (*OrigH07)(void*, void*, void*, void*, void*);

static Ret2 Hook_h07(void* selfP, void* attackerP, void* dmgP, void* a3, void* m) {
    OrigH07 orig = reinterpret_cast<OrigH07>(g_orig_h07.load(std::memory_order_acquire));
    if (!orig) return Ret2{0, 0};

    uint32_t offDmg = ctxLoad32(0x34);
    bool modified = false;
    bool flag28 = true;
    uint64_t saved10 = 0;
    uint64_t field = reinterpret_cast<uint64_t>(dmgP) + offDmg;

    if (selfP && dmgP && offDmg != 0) {
        int targetFriendly = objMatch(reinterpret_cast<uint64_t>(selfP)) ? 1 : 0;
        int32_t s1 = getSlot(1);
        flag28 = true;
        if (field != 0 && targetFriendly != 0 && s1 >= 1) {
            uint64_t v = 0;
            if (safeRead(field & kPtrMask, &v, 8)) {
                saved10 = v;
                flag28 = false;
                modified = true;
                *reinterpret_cast<uint64_t*>(field) = 0;
            } else {
                modified = false;
                flag28 = true;
            }
        }

        int32_t s2 = getSlot(2);
        if (targetFriendly == 0 && s2 >= 2) {
            int32_t cap = static_cast<int32_t>(ctxLoad32(0x40));
            int32_t mult = (s2 > cap) ? cap : s2;
            if (objMatch(reinterpret_cast<uint64_t>(attackerP)) != 0 && field != 0) {
                if (flag28) {
                    uint64_t v = 0;
                    if (safeRead(field & kPtrMask, &v, 8)) saved10 = v;
                }
                uint64_t cur = 0;
                bool secondOk = safeRead(field & kPtrMask, &cur, 8);
                if (secondOk && static_cast<int64_t>(cur) >= 1) {
                    int64_t m64 = static_cast<int64_t>(mult);
                    if (static_cast<int64_t>(cur) <= (INT64_MAX / m64)) {
                        *reinterpret_cast<int64_t*>(field) = static_cast<int64_t>(cur) * m64;
                        modified = true;
                    }
                }
            }
        }
    }

    Ret2 ret = orig(selfP, attackerP, dmgP, a3, m);
    if (dmgP && modified) {
        *reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(dmgP) + ctxLoad32(0x34)) = saved10;
    }
    return ret;
}

// ---------------- 基址定位、AOB 校验与装钩 ----------------
struct MapSeg {
    uint64_t start, end, offset, dev, inode;
    char perms[5];
};

bool aobMatch(const uint8_t* buf, const wlda::TargetSpec& spec) {
    for (int i = 0; i < 48; i++) {
        if (spec.mask[i] != 0 && buf[i] != spec.pat[i]) return false;
    }
    return true;
}

int readIl2CppSegments(MapSeg* segs, int maxSegs) {
    FILE* fp = fopen("/proc/self/maps", "re");
    if (!fp) return 0;
    char line[512];
    int n = 0;
    while (fgets(line, sizeof(line), fp) && n < maxSegs) {
        if (!strstr(line, "libil2cpp.so")) continue;
        MapSeg s;
        memset(&s, 0, sizeof(s));
        unsigned int devMajor = 0, devMinor = 0;
        unsigned long long vStart = 0, vEnd = 0, vOff = 0, vIno = 0;
        if (sscanf(line, "%llx-%llx %4s %llx %x:%x %llu",
                   &vStart, &vEnd, s.perms, &vOff, &devMajor, &devMinor, &vIno) != 7) continue;
        s.start = static_cast<uint64_t>(vStart);
        s.end = static_cast<uint64_t>(vEnd);
        s.offset = static_cast<uint64_t>(vOff);
        s.inode = static_cast<uint64_t>(vIno);
        if (s.perms[0] != 'r') continue;
        s.dev = (static_cast<uint64_t>(devMajor) << 32) | devMinor;
        segs[n++] = s;
    }
    fclose(fp);
    return n;
}

bool isMappedRange(uint64_t addr, size_t len) {
    MapSeg segs[64];
    int n = readIl2CppSegments(segs, 64);
    for (int i = 0; i < n; i++) {
        if (addr >= segs[i].start && (addr + len) <= segs[i].end) return true;
    }
    return false;
}

// 候选基址 = libil2cpp.so off==0 映射起点；按组内 rw-p 总量加权排序，再要求 7 个 RVA 处全部通过 AOB（第 1 级判据）。
int selectBaseCandidates(MapSeg* segs, int n, uint64_t* outBases, int maxOut, int* outGroupCount) {
    uint64_t cand[16] = {0};
    uint64_t score[16] = {0};
    int nc = 0;
    for (int i = 0; i < n; i++) {
        if (segs[i].offset == 0 && nc < 16) cand[nc++] = segs[i].start;
    }
    for (int i = 0; i < nc; i++) {
        uint64_t sc = 0;
        for (int j = 0; j < n; j++) {
            if (segs[j].dev == segs[i].dev && segs[j].inode == segs[i].inode &&
                segs[j].start >= cand[i] && segs[j].end <= cand[i] + 0x11000000ULL &&
                segs[j].perms[0] == 'r' && segs[j].perms[1] == 'w') {
                sc += (segs[j].end - segs[j].start);
            }
        }
        score[i] = sc;
    }
    // 按 score 降序简单排序（nc <= 16）
    for (int i = 0; i < nc; i++) {
        for (int j = i + 1; j < nc; j++) {
            if (score[j] > score[i]) {
                uint64_t ts = score[i]; score[i] = score[j]; score[j] = ts;
                uint64_t tb = cand[i]; cand[i] = cand[j]; cand[j] = tb;
            }
        }
    }
    int outN = 0;
    for (int i = 0; i < nc && outN < maxOut; i++) outBases[outN++] = cand[i];
    if (outGroupCount) *outGroupCount = nc;
    return outN;
}

bool scanAobUniqueInText(uint64_t candBase, const MapSeg* segs, int n, const wlda::TargetSpec& spec, uint64_t* hitVa) {
    uint64_t found = 0;
    int hits = 0;
    uint8_t chunk[256 * 1024 + 48];
    for (int i = 0; i < n; i++) {
        if (segs[i].dev == 0) continue;
        uint64_t s = segs[i].start, e = segs[i].end, off = segs[i].offset;
        if (s < candBase || s >= candBase + 0x11000000ULL) continue;
        if (off < 0x59b8000ULL || off >= 0xf2c4000ULL) continue;
        for (uint64_t cur = s; cur < e;) {
            uint64_t span = e - cur;
            if (span > sizeof(chunk) - 48) span = sizeof(chunk) - 48;
            size_t want = static_cast<size_t>(span);
            size_t got = safeRead(cur, chunk, want) ? want : 0;
            if (got >= 48) {
                for (size_t k = 0; k + 48 <= got; k += 4) {
                    if (aobMatch(chunk + k, spec)) {
                        hits++;
                        if (hits == 1) found = cur + k;
                        else return false;
                    }
                }
                cur += want;
            } else {
                // 空洞按页跳过
                cur += 0x1000;
            }
        }
    }
    if (hits == 1) { *hitVa = found; return true; }
    return false;
}

void initCtxConstants(uint64_t loadBias) {
    if (!g_ctxConstInited) {
        for (int i = 0; i < 20; i++) {
            ctxStore32(static_cast<size_t>(i * 4), wlda::kCtxInitU32[i]);
        }
        g_ctxConstInited = true;
    }
    ctxStore64(0x50, loadBias); // ctx[0x50] 存 libil2cpp load_bias（与 ctx_init_d230 读取一致）
}

const char* kHookIds[7] = {"h01", "h02", "h03", "h04", "h05", "h06", "h07"};
void* const kHookFns[7] = {
    reinterpret_cast<void*>(&Hook_h01),
    reinterpret_cast<void*>(&Hook_h02),
    reinterpret_cast<void*>(&Hook_h03),
    reinterpret_cast<void*>(&Hook_h04),
    reinterpret_cast<void*>(&Hook_h05),
    reinterpret_cast<void*>(&Hook_h06),
    reinterpret_cast<void*>(&Hook_h07),
};
std::atomic<uint64_t>* const kOrigSlots[7] = {
    &g_orig_h01, &g_orig_h02, &g_orig_h03, &g_orig_h04, &g_orig_h05, &g_orig_h06, &g_orig_h07,
};
uintptr_t g_targetVa[7] = {0};
uint32_t g_targetRvaUsed[7] = {0};

bool tryInstallAll(uint32_t attempt) {
    if (g_allHooked.load(std::memory_order_acquire)) return true;
    pthread_mutex_lock(&g_installMtx);
    if (g_allHooked.load(std::memory_order_relaxed)) {
        pthread_mutex_unlock(&g_installMtx);
        return true;
    }

    MapSeg segs[96];
    int n = readIl2CppSegments(segs, 96);
    uint64_t candBases[16] = {0};
    int groupCount = 0;
    int nc = selectBaseCandidates(segs, n, candBases, 16, &groupCount);
    if (nc == 0) {
        if (attempt <= 3 || (attempt % 30) == 0) LOGI("[Wlda] wait libil2cpp.so (%u)", attempt);
        pthread_mutex_unlock(&g_installMtx);
        return false;
    }

    // 选一个基址使全部 7 个目标在 candBase + rva 处 48B AOB 匹配（写钩前读回校验 rd=1）。
    bool resolvedAll = false;
    uint64_t chosenBase = 0;
    uintptr_t chosenVa[7] = {0};
    for (int c = 0; c < nc && !resolvedAll; c++) {
        bool okAll = true;
        for (int t = 0; t < 7; t++) {
            uint8_t buf[48] = {0};
            uint64_t va = candBases[c] + wlda::kTargets[t].rva;
            if (!safeRead(va, buf, 48) || !aobMatch(buf, wlda::kTargets[t])) { okAll = false; break; }
            chosenVa[t] = va;
        }
        if (okAll) { resolvedAll = true; chosenBase = candBases[c]; }
    }

    if (!resolvedAll) {
        // 第 3 级兜底：候选基址 + RVA 不匹配时在 text VMA 内做唯一 AOB 扫描，命中后反推 RVA 再交叉验证。
        for (int c = 0; c < nc && !resolvedAll; c++) {
            bool okAll = true;
            uintptr_t tmpVa[7] = {0};
            for (int t = 0; t < 7; t++) {
                uint64_t hitVa = 0;
                if (!scanAobUniqueInText(candBases[c], segs, n, wlda::kTargets[t], &hitVa)) { okAll = false; break; }
                tmpVa[t] = hitVa;
            }
            if (okAll) {
                resolvedAll = true;
                chosenBase = candBases[c];
                for (int t = 0; t < 7; t++) chosenVa[t] = tmpVa[t];
            }
        }
    }

    if (!resolvedAll) {
        if (attempt <= 3 || (attempt % 30) == 0) LOGI("[Wlda] base candidates=%d resolving AOB (%u)", nc, attempt);
        pthread_mutex_unlock(&g_installMtx);
        return false;
    }

    if (g_selectedBase == 0) {
        g_selectedBase = chosenBase;
        initCtxConstants(static_cast<uint64_t>(chosenBase));
        for (int t = 0; t < 7; t++) {
            g_targetVa[t] = chosenVa[t];
            g_targetRvaUsed[t] = static_cast<uint32_t>(chosenVa[t] - chosenBase);
        }
        LOGI("[Wlda] base=0x%llx rd=1 AOB-48 all 7 verified maps_groups=%d",
             static_cast<unsigned long long>(chosenBase), groupCount);
    }

    for (int t = 0; t < 7; t++) {
        if (g_hooked[t]) continue;
        uintptr_t va = g_targetVa[t];
        uint32_t rvaUsed = g_targetRvaUsed[t];
        uint8_t pre[16] = {0};
        bool rdOk = safeRead(va, pre, 16) && isMappedRange(va, 16);
        // 48B 完整 AOB 已在上面读回核对；这里确认写钩前 16B 窗口可读、非全 0 且落在模块映射内。
        bool nonZero = false;
        for (int k = 0; k < 16; k++) if (pre[k] != 0) nonZero = true;
        if (!rdOk || !nonZero) {
            LOGE("[Wlda] h%02d readback pre-hook failed va=0x%llx", t + 1, static_cast<unsigned long long>(va));
            continue;
        }
        void* origOut = nullptr;
        int rc = DobbyHook(reinterpret_cast<void*>(va),
                           reinterpret_cast<dobby_dummy_func_t>(kHookFns[t]),
                           reinterpret_cast<dobby_dummy_func_t*>(&origOut));
        if (rc == 0 && origOut != nullptr) {
            kOrigSlots[t]->store(reinterpret_cast<uint64_t>(origOut), std::memory_order_release);
            g_hooked[t] = true;
            LOGI("[Wlda][hook] base=0x%llx entry=0x%llx rd=1 rva=0x%x (%s)",
                 static_cast<unsigned long long>(chosenBase), static_cast<unsigned long long>(va), rvaUsed, kHookIds[t]);
            LOGI("[Wlda][hook] DobbyHook rc=0 orig=0x%llx (%s)",
                 static_cast<unsigned long long>(reinterpret_cast<uint64_t>(origOut)), kHookIds[t]);
            LOGI("[Wlda] hooked %s rva=0x%x entry=0x%llx", kHookIds[t], rvaUsed,
                 static_cast<unsigned long long>(va));
        } else {
            LOGE("[Wlda] DobbyHook %s failed rc=%d orig=%p", kHookIds[t], rc, origOut);
        }
    }

    int doneCnt = 0;
    for (int t = 0; t < 7; t++) if (g_hooked[t]) doneCnt++;
    if (doneCnt == 7) {
        g_allHooked.store(true, std::memory_order_release);
        long page = sysconf(_SC_PAGESIZE);
        LOGI("[Wlda] armed 7/7 hooks for 5 features");
        LOGI("[Wlda] SELFCHECK base=0x%llx rd=1 hook=1 interp=0 path=A maps=%d page=%ld verity=off mode=inline-rva",
             static_cast<unsigned long long>(g_selectedBase), groupCount, page);
    }
    pthread_mutex_unlock(&g_installMtx);
    return doneCnt == 7;
}

void* tickThread(void*) {
    usleep(4000000); // 启动后延迟 4s 等 il2cpp 运行时就绪（与已验证私有工程一致的冷启保护窗口）
    for (uint32_t attempt = 1; attempt <= 1200; attempt++) {
        if (tryInstallAll(attempt)) return nullptr;
        usleep(500000);
    }
    LOGE("[Wlda] hook install gave up after bounded retries");
    return nullptr;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)vm; (void)reserved;
    LOGI("[Wlda] hook so loaded (JNI_OnLoad)");
    pthread_t th;
    if (pthread_create(&th, nullptr, tickThread, nullptr) == 0) pthread_detach(th);
    else LOGE("[Wlda] tick thread create failed");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_starry_magic_wlda_WldaHooks_nativeSync(JNIEnv* env, jclass cls,
                                               jint s1, jint s2, jint s3, jint s4, jint s5) {
    (void)env; (void)cls;
    int v1 = s1 < 0 ? 0 : (s1 > 1 ? 1 : s1);
    int v2 = s2 < 0 ? 0 : (s2 > 100 ? 100 : s2);
    int v3 = s3 < 0 ? 0 : (s3 > 1 ? 1 : s3);
    int v4 = s4 < 0 ? 0 : (s4 > 100 ? 100 : s4);
    int v5 = s5 < 0 ? 0 : (s5 > 5 ? 5 : s5);
    g_slots[1].store(v1, std::memory_order_release);
    g_slots[2].store(v2, std::memory_order_release);
    g_slots[3].store(v3, std::memory_order_release);
    g_slots[4].store(v4, std::memory_order_release);
    g_slots[5].store(v5, std::memory_order_release);
    LOGI("[Wlda] slot sync s1=%d s2=%d s3=%d s4=%d s5=%d", v1, v2, v3, v4, v5);
}
