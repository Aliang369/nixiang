#!/usr/bin/env python3
"""3.56.5 TapTap SDK 3.29.3：把 LoginClient.sendLoginRequest 固定路由到 WebViewHandler。"""
import argparse, hashlib, os, shutil, subprocess, sys, zipfile
from pathlib import Path

def run(cmd):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        raise SystemExit("command failed: %r\n%s" % (cmd, r.stdout[-4000:]))

def tree_hashes(root):
    out = {}
    for dp, dn, fn in os.walk(root):
        for f in fn:
            p = os.path.join(dp, f)
            out[os.path.relpath(p, root).replace(os.sep, '/')] = hashlib.sha256(open(p, 'rb').read()).hexdigest()
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base-apk', required=True)
    ap.add_argument('--dex-out', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--baksmali', required=True)
    ap.add_argument('--smali', required=True)
    a = ap.parse_args()
    work = Path(a.work); work.mkdir(parents=True, exist_ok=True)
    smali_in = work / 'smali_in'; smali_verify = work / 'smali_verify'; smali_roundtrip = work / 'smali_roundtrip'
    for d in (smali_in, smali_verify, smali_roundtrip):
        if d.exists(): shutil.rmtree(d)
    official = work / 'classes3_official.dex'
    with zipfile.ZipFile(a.base_apk) as z:
        official.write_bytes(z.read('classes3.dex'))
    run(['java', '-jar', a.baksmali, 'd', str(official), '-o', str(smali_in)])
    # smali/baksmali roundtrip may normalize text in unrelated files; compare against a roundtrip baseline instead of raw baksmali output.
    roundtrip = work / 'classes3_roundtrip.dex'
    run(['java', '-jar', a.smali, 'a', str(smali_in), '-o', str(roundtrip)])
    run(['java', '-jar', a.baksmali, 'd', str(roundtrip), '-o', str(smali_roundtrip)])
    before = tree_hashes(smali_roundtrip)
    p = smali_in / 'com' / 'taptap' / 'sdk' / 'ui' / 'LoginClient.smali'
    s = p.read_text(encoding='utf-8')
    marker = 'tcswjdzz: force TapTap WebView login'
    if marker in s:
        raise SystemExit('LoginClient already patched')
    sig = '.method public sendLoginRequest(Lcom/taptap/sdk/LoginRequest;)Z'
    start = s.find(sig)
    if start < 0: raise SystemExit('sendLoginRequest missing')
    end = s.find('.end method', start)
    body = s[start:end]
    anchor = '    iput-object p1, p0, Lcom/taptap/sdk/ui/LoginClient;->request:Lcom/taptap/sdk/LoginRequest;'
    if body.count(anchor) != 1: raise SystemExit('LoginClient request anchor count=%d' % body.count(anchor))
    inject = ('\n\n    # ' + marker + '\n'
              '    iget-object v0, p0, Lcom/taptap/sdk/ui/LoginClient;->webViewHandler:Lcom/taptap/sdk/ui/WebViewHandler;\n\n'
              '    invoke-virtual {v0, p1}, Lcom/taptap/sdk/ui/WebViewHandler;->authorize(Lcom/taptap/sdk/LoginRequest;)V\n\n'
              '    const/4 p1, 0x0\n\n'
              '    return p1')
    body2 = body.replace(anchor, anchor + inject, 1)
    s = s[:start] + body2 + s[end:]
    # We bypassed cloudGameHandler.bindCloudGameService(); make getServiceConnection() null so LoginBlock.onDestroy does not unbind an unregistered service.
    gsig = '.method public getServiceConnection()Landroid/content/ServiceConnection;'
    gstart = s.find(gsig)
    if gstart < 0: raise SystemExit('getServiceConnection missing')
    gend = s.find('.end method', gstart)
    gbody = s[gstart:gend]
    if '.registers 2' not in gbody: raise SystemExit('getServiceConnection unexpected registers')
    gnew = gsig + '\n    .registers 2\n\n    const/4 v0, 0x0\n\n    return-object v0\n'
    s = s[:gstart] + gnew + s[gend:]
    p.write_text(s, encoding='utf-8')
    out = Path(a.dex_out); out.parent.mkdir(parents=True, exist_ok=True)
    run(['java', '-jar', a.smali, 'a', str(smali_in), '-o', str(out)])
    # verify: only LoginClient.smali changed and the web route is before cloud/client code
    run(['java', '-jar', a.baksmali, 'd', str(out), '-o', str(smali_verify)])
    after = tree_hashes(smali_verify)
    changed = sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))
    if changed != ['com/taptap/sdk/ui/LoginClient.smali']:
        raise SystemExit('unexpected smali changes: %r' % changed)
    v = (smali_verify / 'com' / 'taptap' / 'sdk' / 'ui' / 'LoginClient.smali').read_text(encoding='utf-8')
    a0 = v.find(sig); a1 = v.find('.end method', a0); vb = v[a0:a1]
    iw = vb.find('WebViewHandler;->authorize')
    ic = vb.find('CloudGameHandler;->authorize')
    ia = vb.find('ActivityHandler;->authorize')
    if iw < 0 or (ic >= 0 and iw > ic) or (ia >= 0 and iw > ia):
        raise SystemExit('web-only route verification failed')
    if vb.find('return p1', iw) < 0:
        raise SystemExit('web route placement invalid')
    gsig = '.method public getServiceConnection()Landroid/content/ServiceConnection;'
    gs = v.find(gsig); ge = v.find('.end method', gs); gbody = v[gs:ge]
    if 'const/4 v0, 0x0' not in gbody or 'CloudGameServiceConnection' in gbody:
        raise SystemExit('unbound service guard verification failed')
    print('TAP_WEB_PATCH_OK dex=%s bytes=%d changed_smali=%s' % (out, out.stat().st_size, changed[0]))

if __name__ == '__main__':
    main()