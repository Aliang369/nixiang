#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Compare LDPlayer official APK with the Bing mod APK without extracting to disk."""
import hashlib, json, pathlib, zipfile
ROOT = pathlib.Path(r'E:/nixiang')
GAME = ROOT / '04_scripts' / '阿瑞斯病毒'
bing = json.loads((GAME / 'binge_apk.json').read_text(encoding='utf-8'))
official = json.loads((GAME / 'official_apk.json').read_text(encoding='utf-8'))
bp = pathlib.Path(bing['apk_path']); op = pathlib.Path(official['apk_path'])
def inventory(path):
    out = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir(): continue
            h = hashlib.sha256()
            with z.open(info) as f:
                while True:
                    b = f.read(1024 * 1024)
                    if not b: break
                    h.update(b)
            out[info.filename] = {'size': info.file_size, 'crc': info.CRC, 'sha256': h.hexdigest()}
    return out
bi = inventory(bp); oi = inventory(op)
common = sorted(set(bi) & set(oi)); only_b = sorted(set(bi) - set(oi)); only_o = sorted(set(oi) - set(bi))
changed = [n for n in common if bi[n]['sha256'] != oi[n]['sha256']]
same = [n for n in common if bi[n]['sha256'] == oi[n]['sha256']]
interesting = [
    'lib/arm64-v8a/libil2cpp.so', 'lib/arm64-v8a/libunity.so', 'lib/arm64-v8a/libmain.so',
    'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'assets/bin/Data/data.unity3d',
    'assets/bin/Data/ScriptingAssemblies.json', 'assets/bin/Data/boot.config',
]
key = {}
for n in interesting:
    key[n] = {'bing': bi.get(n), 'official': oi.get(n), 'same': n in bi and n in oi and bi[n]['sha256'] == oi[n]['sha256']}
result = {
    'official_apk': str(op), 'bing_apk': str(bp),
    'official': {k: official[k] for k in ('size','md5','sha256','signer_sha256','version_name','version_code','installer')},
    'bing': {k: bing[k] for k in ('size','md5','sha256','signer_sha256','version_name','version_code')},
    'entry_counts': {'official': len(oi), 'bing': len(bi), 'common': len(common), 'only_official': len(only_o), 'only_bing': len(only_b), 'changed_common': len(changed), 'same_common': len(same)},
    'only_official': only_o, 'only_bing': only_b, 'changed_common': changed,
    'key_entries': key,
    'same_libil2cpp': key['lib/arm64-v8a/libil2cpp.so']['same'],
    'same_global_metadata': key['assets/bin/Data/Managed/Metadata/global-metadata.dat']['same'],
    'same_libunity': key['lib/arm64-v8a/libunity.so']['same'],
    'hook_rvas_reusable_if_libil2cpp_same': key['lib/arm64-v8a/libil2cpp.so']['same'],
    'official_dex': official.get('dex'), 'bing_dex': bing.get('dex'),
}
(GAME / 'official_compare.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print('official:', official['size'], official['sha256'], official['signer_sha256'])
print('bing    :', bing['size'], bing['sha256'], bing['signer_sha256'])
print('entries :', result['entry_counts'])
print('same_libil2cpp=', result['same_libil2cpp'], 'same_metadata=', result['same_global_metadata'], 'same_libunity=', result['same_libunity'])
print('changed_common[:30]=', changed[:30])
print('only_bing[:30]=', only_b[:30])
print('only_official[:30]=', only_o[:30])
for n,v in key.items(): print(('SAME ' if v['same'] else 'DIFF ')+n, (v['official'] or {}).get('sha256','<missing>'), (v['bing'] or {}).get('sha256','<missing>'))
