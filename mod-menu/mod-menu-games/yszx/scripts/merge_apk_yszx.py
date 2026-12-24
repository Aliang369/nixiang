#!/usr/bin/env python3
"""勇士之心 1.0.7 XGYX 装配：替换 Manifest 与（可选）libsecret.so，新增 classes2/classes3、guard.so、pin；其余官方条目逐字节复制。"""
import argparse, re, shutil, zipfile
SIG_RE = re.compile(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', re.I)
def copy_entry(zin, zout, info):
    name = info.filename
    ni = zipfile.ZipInfo(name, date_time=info.date_time)
    ni.compress_type = zipfile.ZIP_STORED if name == 'resources.arsc' else info.compress_type
    ni.external_attr = info.external_attr; ni.create_system = info.create_system; ni.internal_attr = info.internal_attr
    with zin.open(info, 'r') as s, zout.open(ni, 'w') as d: shutil.copyfileobj(s, d, 1 << 20)
def write_bytes(zout, name, data, compress=zipfile.ZIP_DEFLATED):
    zi = zipfile.ZipInfo(name); zi.compress_type = compress; zi.external_attr = 0o100644 << 16; zout.writestr(zi, data)
def main():
    ap = argparse.ArgumentParser()
    for a in ('base','manifest','classes2','classes3','guard-so','pin','out'): ap.add_argument('--'+a, required=True)
    ap.add_argument('--secret-so', default='')
    a = ap.parse_args()
    repl = {'AndroidManifest.xml': open(a.manifest,'rb').read()}
    if a.secret_so: repl['lib/arm64-v8a/libsecret.so'] = open(a.secret_so,'rb').read()
    new_entries = [('classes2.dex', open(a.classes2,'rb').read()), ('classes3.dex', open(a.classes3,'rb').read()), ('lib/arm64-v8a/libstarryguard.so', open(a.guard_so,'rb').read()), ('assets/starry_guard_pin.json', open(a.pin,'rb').read())]
    seen=set()
    with zipfile.ZipFile(a.base,'r') as zin, zipfile.ZipFile(a.out,'w',allowZip64=True) as zout:
        for info in zin.infolist():
            name=info.filename
            if SIG_RE.match(name): continue
            if name in repl:
                write_bytes(zout,name,repl[name]); seen.add(name)
            else:
                copy_entry(zin,zout,info); seen.add(name)
        for name,data in new_entries:
            if name in seen: raise SystemExit('ERROR: entry already exists: '+name)
            write_bytes(zout,name,data); seen.add(name)
    print('merged entries=%d' % len(seen))
if __name__=='__main__': main()