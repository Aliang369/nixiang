#!/usr/bin/env python3
"""山海幻境 4.6 改包法：TapTap 签名回灌 / 强制网页登录 / AppActivity.get_ret 桥接 / RSSDK 签名回灌。"""
import argparse
from pathlib import Path
import re

TAP_GETSIGN = '''.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .locals 1
    .param p1    # Landroid/content/Context;
        .annotation build Lorg/jetbrains/annotations/NotNull;
        .end annotation
    .end param

    # starry_sign_bypass
    const-string v0, "MD5VALUE"

    return-object v0
.end method'''
NEW_ICL = '''.method public final isClientLogin(Landroid/app/Activity;)Z
    .locals 1

    # starry: force WebLogin
    const/4 v0, 0x0

    return v0
.end method'''
NEW_CH = '''.method public canHandle(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;)Z
    .locals 1

    # starry: force WebLogin
    const/4 v0, 0x0

    return v0
.end method'''
GET_RET = '''.method public static get_ret(I)Z
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/shhj/ShhjHooks;->getRet(I)Z

    move-result v0

    return v0
.end method
'''

def replace_method(path: Path, pattern: str, replacement: str, label: str, marker: str) -> None:
    if not path.is_file():
        raise SystemExit('missing ' + str(path))
    text = path.read_text(encoding='utf-8')
    if marker in text:
        print('  ' + label + ' already patched')
        return
    patched, n = re.subn(pattern, lambda _: replacement, text, count=1)
    if n != 1:
        raise SystemExit(label + ' patch failed')
    path.write_text(patched, encoding='utf-8')
    print('  ' + label + ' patched')

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--c1', required=True)
    ap.add_argument('--c4', required=True)
    ap.add_argument('--md5', required=True)
    a = ap.parse_args()
    c1 = Path(a.c1)
    c4 = Path(a.c4)
    replace_method(c1 / 'com/taptap/sdk/kit/internal/utils/TapSignKit.smali',
                   r'\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;[\s\S]*?\.end method',
                   TAP_GETSIGN.replace('MD5VALUE', a.md5), 'TapSignKit.getSign', 'starry_sign_bypass')
    replace_method(c1 / 'com/taptap/sdk/login/internal/util/ClientLoginUtils.smali',
                   r'\.method public final isClientLogin\(Landroid/app/Activity;\)Z[\s\S]*?\.end method',
                   NEW_ICL, 'ClientLoginUtils.isClientLogin', 'starry: force WebLogin')
    clh = c1 / 'com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali'
    if clh.is_file():
        replace_method(clh,
                       r'\.method public canHandle\(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;\)Z[\s\S]*?\.end method',
                       NEW_CH, 'ClientLoginHandler.canHandle', 'starry: force WebLogin')
    act = c1 / 'com/chx/shhj/AppActivity.smali'
    if not act.is_file():
        raise SystemExit('missing ' + str(act))
    text = act.read_text(encoding='utf-8')
    if 'Lcom/starry/magic/shhj/ShhjHooks;->getRet' not in text:
        text = text.rstrip() + '\n\n' + GET_RET
        act.write_text(text, encoding='utf-8')
        print('  AppActivity.get_ret -> ShhjHooks')
    else:
        print('  AppActivity.get_ret already patched')
    rssdk = c4 / 'org/cocos2dx/javascript/service/RSSDK.smali'
    method = '''.method public static getMD5()Ljava/lang/String;
    .registers 1

    # starry_package_sign_spoof
    const-string v0, "MD5VALUE"

    return-object v0
.end method'''.replace('MD5VALUE', a.md5)
    if not rssdk.is_file():
        raise SystemExit('missing ' + str(rssdk))
    text = rssdk.read_text(encoding='utf-8')
    patched, n = re.subn(r'\.method public static getMD5\(\)Ljava/lang/String;[\s\S]*?\.end method', lambda _: method, text, count=1)
    if n != 1:
        raise SystemExit('RSSDK.getMD5 patch failed')
    rssdk.write_text(patched, encoding='utf-8')
    print('  RSSDK.getMD5 -> ' + a.md5)
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
