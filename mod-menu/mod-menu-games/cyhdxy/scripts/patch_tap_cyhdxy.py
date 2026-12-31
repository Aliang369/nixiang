#!/usr/bin/env python3
"""苍翼：混沌效应 1.1.8 TapTap 静态改包：官方证书 MD5 + 恒走网页登录。"""
import argparse, hashlib, re, shutil, subprocess, sys
from pathlib import Path

OFFICIAL_MD5 = '40dfccc896a02ab8c5a8446a0ad82843'

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + '\n' + r.stderr + '\n')
        raise SystemExit('command failed: ' + ' '.join(map(str, cmd)))
    return r

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--in-dex', required=True)
    ap.add_argument('--out-dex', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--java', required=True)
    ap.add_argument('--baksmali', required=True)
    ap.add_argument('--smali', required=True)
    a = ap.parse_args()
    work = Path(a.work); out = Path(a.out_dex)
    if work.exists(): shutil.rmtree(work)
    work.mkdir(parents=True)
    run([a.java, '-jar', a.baksmali, 'd', a.in_dex, '-o', str(work)])

    sign = work / 'com/taptap/sdk/kit/internal/utils/TapSignKit.smali'
    t = sign.read_text(encoding='utf-8')
    pat = re.compile(r'\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;.*?\.end method', re.S)
    hits = pat.findall(t)
    if len(hits) != 1: raise SystemExit('TapSignKit.getSign anchor count=' + str(len(hits)))
    repl = ('.method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n'
            '    .registers 2\n\n'
            '    const-string v0, "' + OFFICIAL_MD5 + '"\n'
            '    return-object v0\n'
            '.end method')
    t = pat.sub(lambda m: repl, t, count=1)
    sign.write_text(t, encoding='utf-8')

    act = work / 'com/taptap/sdk/login/internal/LoginActivityImpl.smali'
    s = act.read_text(encoding='utf-8')
    pat2 = re.compile(r'\.method public final onCreate\(Landroid/app/Activity;\)V.*?\.end method', re.S)
    hits2 = pat2.findall(s)
    if len(hits2) != 1: raise SystemExit('LoginActivityImpl.onCreate anchor count=' + str(len(hits2)))
    repl2 = ('.method public final onCreate(Landroid/app/Activity;)V\n'
             '    .registers 4\n\n'
             '    const-string v0, "activity"\n'
             '    invoke-static {p1, v0}, Lkotlin/jvm/internal/Intrinsics;->checkNotNullParameter(Ljava/lang/Object;Ljava/lang/String;)V\n\n'
             '    invoke-virtual {p1}, Landroid/app/Activity;->getIntent()Landroid/content/Intent;\n'
             '    move-result-object v0\n\n'
             '    const-string v1, "request"\n'
             '    invoke-virtual {v0, v1}, Landroid/content/Intent;->getParcelableExtra(Ljava/lang/String;)Landroid/os/Parcelable;\n'
             '    move-result-object v0\n\n'
             '    check-cast v0, Lcom/taptap/sdk/login/internal/bean/LoginRequest;\n\n'
             '    invoke-virtual {p0, p1, v0}, Lcom/taptap/sdk/login/internal/LoginActivityImpl;->fallbackToWeb(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;)V\n\n'
             '    return-void\n'
             '.end method')
    s = pat2.sub(lambda m: repl2, s, count=1)
    act.write_text(s, encoding='utf-8')

    out.parent.mkdir(parents=True, exist_ok=True)
    if out.exists(): out.unlink()
    run([a.java, '-jar', a.smali, 'a', str(work), '-o', str(out)])
    raw = out.read_bytes()
    if OFFICIAL_MD5.encode() not in raw: raise SystemExit('patched dex missing official MD5')
    if b'LoginActivityImpl' not in raw: raise SystemExit('patched dex missing LoginActivityImpl')
    print('patched classes3.dex: size=%d md5=%s' % (len(raw), hashlib.md5(raw).hexdigest()))

if __name__ == '__main__': main()