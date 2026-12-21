#ifndef KYZT_COMPAT_H
#define KYZT_COMPAT_H
#include <cstdio>
#include <cstring>

/* 新 mod-menu 私有 hook 的本地兼容层：旧代码只用到 isLibraryLoaded（原 Utils.hpp 会拖入 KittyMemory）。 */
static inline bool isLibraryLoaded(const char* libraryName) {
    if (!libraryName || !*libraryName) return false;
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, libraryName)) { found = true; break; }
    }
    fclose(fp);
    return found;
}
#endif
