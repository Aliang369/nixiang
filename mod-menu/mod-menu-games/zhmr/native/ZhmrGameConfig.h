/* ================================================================
 *  战魂铭人 私有游戏配置（zhmr 私有工程专用）
 *
 *  来源：旧菜单 GameConfig.h STARRY_GAME_ZHMR 段（3.8.0 实证），
 *        按 3.9.0 程序集（GameLogic_3.9.0.dll）逐条复核后迁入私有工程。
 *  3.9.0 复核结论（2026-12-27）：13 类 / 24 字段全部在位，字段名零漂移。
 *  本文件只属于 mod-menu-games/zhmr，不引用也不修改模板 GameConfig.h。
 * ================================================================ */
#ifndef ZHMR_GAME_CONFIG_H
#define ZHMR_GAME_CONFIG_H

#include <cstddef>

namespace ZhmrGame {

constexpr const char* PACKAGE   = "com.chillyroom.zhmr.yw";
constexpr const char* GAME_NAME = "战魂铭人";
constexpr const char* GAME_ID   = "zhmr";

// 目标 so：热更类全部由 HybridCLR 解释执行，AOT 侧只有引擎符号
constexpr const char* TARGET_LIB = "libil2cpp.so";

// HybridCLR 热更字段偏移取 il2cpp_field_get_offset 原值（旧「+8」已否定，
// 运行时仍保留 raw / raw+8 双方案实证兜底）
constexpr size_t HYBRIDCLR_FIELD_BIAS = 0;

namespace Class {
constexpr const char* CHARACTER      = "Character";
constexpr const char* BODY           = "Body";
constexpr const char* HERO           = "Hero";
constexpr const char* LEVEL_PROCESS  = "LevelProcess";
constexpr const char* HERO_ARCHIVE   = "HeroArchive";
constexpr const char* PLAYER_ARCHIVE = "PlayerArchive";
constexpr const char* ARCHIVE        = "Archive";
constexpr const char* ENCRYPT_VALUE  = "EncryptValue";
constexpr const char* SKILL          = "Skill";
constexpr const char* COUNTDOWN      = "Countdown";
constexpr const char* GAME_PROCESS   = "GameProcess";
constexpr const char* HERO_RUNNING   = "HeroRunningData";
constexpr const char* NETWORK_BODY   = "NetworkBodyOwl";
constexpr const char* SKIN_ENUM      = "HeroSkinName";
constexpr const char* DATA_MANAGER   = "DataManager";
}  // namespace Class

namespace Field {
constexpr const char* HERO_BODY      = "_body";
constexpr const char* BODY_CHARACTER = "<character>k__BackingField";
constexpr const char* CHAR_BLOCK     = "_isBlockDamage";
constexpr const char* CHAR_HP        = "_currentHealth";
constexpr const char* CHAR_SHIELD    = "_currentShield";
constexpr const char* CHAR_NET_BODY  = "_networkBody";
constexpr const char* CHAR_CAMP      = "_camp";
constexpr const char* LP_ALL_MONSTER = "<AllMonster>k__BackingField";
constexpr const char* EV_SHOW        = "_showValue";
constexpr const char* EV_M           = "mValue";
constexpr const char* EV_KEY         = "encryptKey";
constexpr const char* HA_NAME        = "myHeroBodyName";
constexpr const char* HA_UNLOCK      = "_isUnlock";
constexpr const char* HA_EXP         = "_experience";
constexpr const char* HA_SKILL_DICT  = "skillUnlockLibrary";
constexpr const char* HA_STYLE_DICT  = "styleUnlockLibrary";
constexpr const char* ARCHIVE_HERO_DIC  = "heroArchiveDic";
constexpr const char* ARCHIVE_SKILL_LIB = "HeroBodySkillNameLibrary";
constexpr const char* ARCHIVE_STYLE_LIB = "HeroSkillStyleNameLibrary";
constexpr const char* PA_RESOURCE_DIC   = "_resourceDic";
constexpr const char* NB_BLOCK       = "isBlockDamage";
constexpr const char* NB_HP          = "currentHealth";
constexpr const char* NB_SHIELD      = "currentShield";
constexpr const char* BODY_SKILL_LIST = "<skillList>k__BackingField";
constexpr const char* SK_COUNTDOWN   = "<countdown>k__BackingField";
constexpr const char* SK_CUR_USABLE  = "<currentUseableCount>k__BackingField";
constexpr const char* SK_MAX_USABLE  = "<maxUseableCount>k__BackingField";
constexpr const char* CD_LAST_FLUSH  = "_m_LastFlushTime";
constexpr const char* CD_INTERVAL    = "m_Interval";
constexpr const char* HRD_BACKPACK   = "heroBackpack";
}  // namespace Field

}  // namespace ZhmrGame

#endif  // ZHMR_GAME_CONFIG_H
