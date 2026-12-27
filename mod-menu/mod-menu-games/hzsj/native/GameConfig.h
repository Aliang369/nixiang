/* ================================================================
 *  GameConfig.h（魂坠深境新 mod-menu 私有工程最小配置）
 *  仅提供 HzsjMod.cpp 使用的 GameUnity::TARGET_LIB = "libil2cpp.so"（经 OBFUSCATE）
 * ================================================================ */
#ifndef STARRY_HZSJ_GAMECONFIG_H
#define STARRY_HZSJ_GAMECONFIG_H

#include "Includes/SecStrings.hpp"

namespace GameUnity {
static const char* TARGET_LIB = sec_lib_il2cpp();
}

#endif // STARRY_HZSJ_GAMECONFIG_H
