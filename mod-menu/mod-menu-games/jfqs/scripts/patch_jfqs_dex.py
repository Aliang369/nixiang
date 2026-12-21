#!/usr/bin/env python3
"""疾风骑士 70.0.4 TapTap 静态改包：只补丁 classes13 的 TapSignKit 与 classes14 的 ClientLoginUtils。"""
import argparse, hashlib, os, re, shutil, subprocess, zipfile
from pathlib import Path

CERT_MD5 = 'e28a5f390ab1a7590a032f05b3fde72a'

def run(cmd):
    print('[dex] ' + ' '.join(str(x) for x in cmd[:3]) + ' ...')
    r = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    if r.returncode != 0:
        raise SystemExit('[dex] command failed rc=%d\n%s' % (r.returncode, r.stdout[-4000:]))

def replace_method(text, header, replacement):
    pat = re.compile(r'(?ms)^' + re.escape(header) + r'\n.*?^\.end method\n')
    found, n = pat.subn(replacement, text, count=1)
    if n != 1: raise SystemExit('method not found or ambiguous: ' + header)
    return found

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--java', default='java')
    ap.add_argument('--baksmali', required=True)
    ap.add_argument('--smali', required=True)
    a = ap.parse_args()
    base, work, out = Path(a.base), Path(a.work), Path(a.out)
    if work.exists(): shutil.rmtree(work)
    work.mkdir(parents=True)
    out.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(base) as z:
        for name in ('classes13.dex', 'classes14.dex'):
            (work / name).write_bytes(z.read(name))
    # classes13: TapSignKit.getSign(Context) -> official certificate DER MD5
    d13 = work / 'smali13'
    run([a.java, '-Xmx2g', '-jar', a.baksmali, 'd', work / 'classes13.dex', '-o', d13])
    p = d13 / 'com/taptap/sdk/kit/internal/utils/TapSignKit.smali'
    t = p.read_text(encoding='utf-8')
    replacement = ('.method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n'
                   '    .registers 2\n\n'
                   '    const-string v0, "' + CERT_MD5 + '"\n\n'
                   '    return-object v0\n.end method\n')
    t = replace_method(t, '.method public final getSign(Landroid/content/Context;)Ljava/lang/String;', replacement)
    p.write_text(t, encoding='utf-8', newline='\n')
    out13 = out / 'classes13.dex'
    run([a.java, '-Xmx2g', '-jar', a.smali, 'a', d13, '-o', out13])
    # classes14: ClientLoginUtils.isClientLogin(Activity, Actions) -> false, route falls back to Web
    d14 = work / 'smali14'
    run([a.java, '-Xmx2g', '-jar', a.baksmali, 'd', work / 'classes14.dex', '-o', d14])
    p = d14 / 'com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali'
    t = p.read_text(encoding='utf-8')
    hdr = '.method public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z'
    replacement = (hdr + '\n    .registers 3\n\n    const/4 v0, 0x0\n\n    return v0\n.end method\n')
    t = replace_method(t, hdr, replacement)
    p.write_text(t, encoding='utf-8', newline='\n')
    out14 = out / 'classes14.dex'
    run([a.java, '-Xmx2g', '-jar', a.smali, 'a', d14, '-o', out14])
    for f, token in ((out13, CERT_MD5.encode()), (out14, b'isClientLogin')):
        b = f.read_bytes()
        if f.read_bytes()[:4] != b'dex\n': raise SystemExit('not a dex: ' + str(f))
        if token not in b: raise SystemExit('patched token missing: ' + str(f))
        print('[dex] %s size=%d sha256=%s' % (f.name, len(b), hashlib.sha256(b).hexdigest()))

if __name__ == '__main__': main()
