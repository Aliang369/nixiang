#!/usr/bin/env python3
"""Patch official classes.dex only for TapTap signature MD5 and web-login action."""
import argparse, re, shutil, subprocess, sys
from pathlib import Path

OFFICIAL_MD5 = '197abe332aa706d62ad70f6215cf1c4d'
BING_ACTION = 'com.BG.sdk.action'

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
    tap = work / 'com/taptap/sdk/kit/internal/utils/TapSignKit.smali'
    t = tap.read_text(encoding='utf-8')
    pat = re.compile(r'\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;.*?\.end method', re.S)
    hits = pat.findall(t)
    if len(hits) != 1: raise SystemExit('TapSignKit.getSign anchor count=' + str(len(hits)))
    repl = ('.method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n'
            '    .registers 2\n'
            '    .annotation build Lw9/e;\n'
            '    .end annotation\n\n'
            '    const-string v0, \"' + OFFICIAL_MD5 + '\"\n'
            '    return-object v0\n'
            '.end method')
    t = pat.sub(lambda m: repl, t, count=1)
    tap.write_text(t, encoding='utf-8')
    act = work / 'com/taptap/sdk/login/impl/data/model/Actions$CN.smali'
    s = act.read_text(encoding='utf-8')
    old = '    const-string v0, \"com.taptap.sdk.action\"'
    if s.count(old) != 1: raise SystemExit('Actions$CN action anchor count=' + str(s.count(old)))
    s = s.replace(old, '    const-string v0, \"' + BING_ACTION + '\"', 1)
    act.write_text(s, encoding='utf-8')
    out.parent.mkdir(parents=True, exist_ok=True)
    if out.exists(): out.unlink()
    run([a.java, '-jar', a.smali, 'a', str(work), '-o', str(out)])
    raw = out.read_bytes()
    if OFFICIAL_MD5.encode() not in raw: raise SystemExit('patched dex missing official MD5')
    if BING_ACTION.encode() not in raw: raise SystemExit('patched dex missing Bing web-login action')
    print('patched classes.dex: size=%d md5=%s' % (len(raw), __import__('hashlib').md5(raw).hexdigest()))

if __name__ == '__main__': main()
