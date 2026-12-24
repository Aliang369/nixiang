#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""东方归言录 6.6.0 私有签名兼容补丁：把 GG SDK 的 SignUtil.getAppSignatureMD5 固定为官方证书 MD5。"""
import argparse, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BAKSMALI = ROOT / '01_tools' / 'smali' / 'baksmali-fat.jar'
SMALI = ROOT / '01_tools' / 'smali' / 'smali-fat.jar'
OFFICIAL_MD5 = '84:F8:B9:6B:4A:53:E9:88:0B:14:B8:0B:AF:80:FB:6A'

def java_bin():
    base = os.environ.get('NIXIANG_JAVA17', '')
    if base:
        for name in ('java.exe', 'java'):
            p = Path(base) / 'bin' / name
            if p.is_file(): return str(p)
    return shutil.which('java') or 'java'

def run(cmd):
    print('[signutil]', ' '.join(str(x) for x in cmd))
    subprocess.run([str(x) for x in cmd], check=True)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dex', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    src = Path(a.dex); out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='signutil_smali_', dir=str(out.parent)))
    try:
        sm = work / 'smali'
        run([java_bin(), '-jar', BAKSMALI, 'd', src, '-o', sm])
        target = sm / 'com' / 'gg' / 'sdk' / 'utils' / 'SignUtil.smali'
        if not target.is_file(): raise SystemExit('SignUtil.smali not found')
        text = target.read_text(encoding='utf-8')
        pat = re.compile(r'\.method public static getAppSignatureMD5\(Landroid/content/Context;Ljava/lang/String;\)Ljava/lang/String;.*?\.end method', re.S)
        repl = ('\n'.join([
            '.method public static getAppSignatureMD5(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;',
            '    .registers 2',
            '',
            '    const-string p0, "' + OFFICIAL_MD5 + '"',
            '',
            '    return-object p0',
            '.end method'
        ]))
        new_text, n = pat.subn(repl, text, count=1)
        if n != 1: raise SystemExit('getAppSignatureMD5 smali block replacement count=%d' % n)
        target.write_text(new_text, encoding='utf-8')
        run([java_bin(), '-jar', SMALI, 'a', sm, '-o', out])
        data = out.read_bytes()
        if OFFICIAL_MD5.encode() not in data: raise SystemExit('patched dex missing official MD5')
        if b'getAppSignatureMD5' not in data: raise SystemExit('patched dex missing method name')
        print('[signutil] OK', out, len(data), 'official_md5=' + OFFICIAL_MD5)
    finally:
        shutil.rmtree(work, ignore_errors=True)

if __name__ == '__main__':
    main()