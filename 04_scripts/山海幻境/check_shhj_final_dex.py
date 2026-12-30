#!/usr/bin/env python3
"""山海幻境 4.6 成品 dex 改包点复核（TapTap 签名回灌、强制网登、AppActivity.get_ret、RSSDK.getMD5）。"""
import argparse, re, shutil, subprocess, sys, zipfile
from pathlib import Path

def method(text, sig):
    m = re.search(r'(\.method[^\n]*' + re.escape(sig) + r'[\s\S]*?\.end method)', text)
    if not m: raise SystemExit('method missing: ' + sig)
    return m.group(1)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--apk', required=True)
    ap.add_argument('--java', required=True)
    ap.add_argument('--baksmali', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(a.apk) as z:
        for n, d in (('classes.dex', out/'classes.dex'), ('classes4.dex', out/'classes4.dex')):
            d.write_bytes(z.read(n))
    for tag in ('classes', 'classes4'):
        dec = out/(tag + '_smali')
        if dec.exists(): shutil.rmtree(dec)
        subprocess.run([a.java, '-jar', a.baksmali, 'd', '-o', str(dec), str(out/(tag + '.dex'))],
                       stdout=subprocess.DEVNULL, check=True)
    md5 = '86d1959875555021642fcf3b0d9c161d'
    c1 = out/'classes_smali'; c4 = out/'classes4_smali'
    t = (c1/'com/taptap/sdk/kit/internal/utils/TapSignKit.smali').read_text(encoding='utf-8')
    m = method(t, 'getSign(Landroid/content/Context;)Ljava/lang/String;')
    assert ('const-string v0, "' + md5 + '"') in m and 'return-object v0' in m and 'invoke-' not in m, 'TapSignKit.getSign'
    t = (c1/'com/taptap/sdk/login/internal/util/ClientLoginUtils.smali').read_text(encoding='utf-8')
    m = method(t, 'isClientLogin(Landroid/app/Activity;)Z')
    assert 'const/4 v0, 0x0' in m and 'return v0' in m and 'invoke-' not in m, 'ClientLoginUtils.isClientLogin'
    t = (c1/'com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali').read_text(encoding='utf-8')
    m = method(t, 'canHandle(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;)Z')
    assert 'const/4 v0, 0x0' in m and 'return v0' in m and 'invoke-' not in m, 'ClientLoginHandler.canHandle'
    t = (c1/'com/chx/shhj/AppActivity.smali').read_text(encoding='utf-8')
    m = method(t, 'get_ret(I)Z')
    assert 'Lcom/starry/magic/shhj/ShhjHooks;->getRet(I)Z' in m, 'AppActivity.get_ret bridge'
    assert 'com/starry/magic/cocos/ShhjHooks' not in t, 'legacy ShhjHooks bridge present'
    t = (c4/'org/cocos2dx/javascript/service/RSSDK.smali').read_text(encoding='utf-8')
    m = method(t, 'getMD5()Ljava/lang/String;')
    assert ('const-string v0, "' + md5 + '"') in m and 'return-object v0' in m and 'invoke-' not in m, 'RSSDK.getMD5'
    print('  patched dex methods: TapSignKit/ClientLoginUtils/ClientLoginHandler/AppActivity.get_ret/RSSDK OK')
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
