// 公主连结私有 native 工具：/proc/self/maps 判库加载（与旧 Includes/Utils.cpp 语义一致）。
#include "Includes/Utils.hpp"
#include <cstdio>
#include <cstring>

bool isLibraryLoaded(const char* libraryName) {
    if (!libraryName || !libraryName[0]) return false;
    char line[512] = {0};
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return false;
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, libraryName)) { found = true; break; }
    }
    fclose(fp);
    return found;
}
