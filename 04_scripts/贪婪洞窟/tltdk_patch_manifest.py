#!/usr/bin/env python3
"""Add Starry provider/service and permissions to decoded AndroidManifest.xml."""

from __future__ import annotations

import argparse
from pathlib import Path


PACKAGE = "com.avalon.cave.cn.leiting"
PROVIDER_NAME = "com.starry.magic.StarryInitProvider"
PROVIDER_AUTH = PACKAGE + ".starryinit"
SERVICE_NAME = "com.starry.magic.menu.MenuService"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("manifest")
    args = ap.parse_args()
    path = Path(args.manifest)
    text = path.read_text(encoding="utf-8")

    for token in (
        'android:name="org.cocos2dx.cpp.CaveApplication"',
        'android:appComponentFactory="androidx.core.app.CoreComponentFactory"',
        'package="com.avalon.cave.cn.leiting"',
    ):
        if token not in text:
            raise SystemExit(f"官方 Manifest 身份锚点缺失: {token}")

    permissions = []
    for perm in (
        "android.permission.FOREGROUND_SERVICE",
        "android.permission.FOREGROUND_SERVICE_SPECIAL_USE",
    ):
        if f'android:name="{perm}"' not in text:
            permissions.append(f'    <uses-permission android:name="{perm}"/>')
    if permissions:
        marker = "    <application "
        pos = text.find(marker)
        if pos < 0:
            raise SystemExit("找不到 application 起点")
        text = text[:pos] + "\n".join(permissions) + "\n" + text[pos:]

    provider = (
        f'        <provider android:name="{PROVIDER_NAME}" '
        f'android:authorities="{PROVIDER_AUTH}" '
        'android:enabled="true" android:exported="false"/>'
    )
    if PROVIDER_NAME not in text:
        open_tag_end = text.find(">", text.find("    <application "))
        if open_tag_end < 0:
            raise SystemExit("找不到 application 开标签结束")
        text = text[:open_tag_end + 1] + "\n" + provider + text[open_tag_end + 1:]

    service = f"""\
        <service android:name="{SERVICE_NAME}" android:enabled="true" android:exported="false" android:foregroundServiceType="specialUse" android:stopWithTask="false">
            <property android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE" android:value="MOD 菜单悬浮窗服务，需要持续显示悬浮窗供用户操作游戏辅助功能"/>
        </service>
"""
    if SERVICE_NAME not in text:
        pos = text.find("</application>")
        if pos < 0:
            raise SystemExit("找不到 </application>")
        text = text[:pos] + service + "    " + text[pos:]

    for token in (
        PROVIDER_NAME,
        PROVIDER_AUTH,
        SERVICE_NAME,
        'android.permission.FOREGROUND_SERVICE',
        'android.permission.FOREGROUND_SERVICE_SPECIAL_USE',
        'android:name="org.cocos2dx.cpp.CaveApplication"',
        'android:appComponentFactory="androidx.core.app.CoreComponentFactory"',
    ):
        if token not in text:
            raise SystemExit(f"Manifest 补丁回读缺: {token}")

    path.write_text(text, encoding="utf-8")
    print(f"patched manifest: {path} ({len(text.encode('utf-8'))} B)")


if __name__ == "__main__":
    main()
