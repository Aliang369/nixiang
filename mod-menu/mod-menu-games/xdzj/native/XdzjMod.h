#ifndef XDZJ_MOD_H
#define XDZJ_MOD_H

void Xdzj_SetFastReload(bool enabled);
bool Xdzj_GetFastReload();

// Extension points: no-op by default in release builds; strong overrides live in probe/impl units.
void XdzjExtOnIl2CppReady();
void XdzjExtOnToggle(int enabled);

#endif // XDZJ_MOD_H
