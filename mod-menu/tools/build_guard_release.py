#!/usr/bin/env python3
"""模板宿主一键 Guard release：prepare 新 seed → Gradle 构建 → finalize(template-only) 签名并自动登记。"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_HOST_CERT = '83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d'
DEFAULT_TOKEN_FILE = os.path.normpath(os.path.join(ROOT, '..', '01_tools', 'guard_build_token.txt'))
HEADER = os.path.join(ROOT, 'app', 'src', 'main', 'cpp', 'guard_params.h')
STATE = os.path.join(ROOT, 'build', 'guard', 'state.json')
REGISTER = os.path.join(ROOT, 'build', 'guard', 'register_guard_build.json')
GUARD_SO = os.path.join(ROOT, 'build', 'guard', 'guard_arm64.so')
CATALOG = os.path.join(ROOT, 'app', 'src', 'main', 'java', 'com', 'starry', 'menu', 'host', 'StarlightCatalog.java')
APK = os.path.join(ROOT, 'app', 'build', 'outputs', 'apk', 'release', 'app-release.apk')


def main() -> int:
    ap = argparse.ArgumentParser(description='打包并自动登记新的 Guard 核心构建')
    ap.add_argument('--version', default='1.0.0')
    ap.add_argument('--games', default='starry_self')
    ap.add_argument('--host-cert-sha256', default=os.environ.get('GUARD_HOST_CERT_SHA256', DEFAULT_HOST_CERT))
    ap.add_argument('--url', default='https://auth.xgmfyx.cn')
    ap.add_argument('--token-file', default=DEFAULT_TOKEN_FILE)
    ap.add_argument('--skip-build', action='store_true')
    ap.add_argument('--skip-register', action='store_true')
    ap.add_argument('--online', action='store_true', help='Gradle 不加 --offline')
    ap.add_argument('--dry-run', action='store_true')
    args = ap.parse_args()
    py = sys.executable
    tool = os.path.join(ROOT, 'tools', 'guard_build.py')
    gradlew = os.path.join(ROOT, 'gradlew.bat' if os.name == 'nt' else 'gradlew')
    build_cmd = [gradlew, ':app:assembleRelease']
    if not args.online:
        build_cmd.append('--offline')
    token = (os.environ.get('GUARD_BUILD_TOKEN') or '').strip()
    if not token:
        try:
            token = open(args.token_file, encoding='utf-8').read().strip()
        except OSError:
            token = ''
    prep_cmd = [py, tool, 'prepare', '--version', args.version, '--games', args.games,
                '--host-cert-sha256', args.host_cert_sha256, '--header', HEADER, '--state', STATE]
    fin_cmd = [py, tool, 'finalize', '--state', STATE, '--template-only', '--guard-so', GUARD_SO,
               '--template-source', CATALOG, '--register-out', REGISTER, '--url', args.url]
    if token:
        fin_cmd += ['--token', token]
    if args.skip_register:
        fin_cmd += ['--dev-skip-register']
    if args.dry_run:
        print('PREPARE:', ' '.join(prep_cmd))
        if not args.skip_build:
            print('BUILD:', ' '.join(build_cmd))
        print('FINALIZE:', ' '.join(fin_cmd), '[token-hidden]' if token else '[token-missing]')
        return 0
    print('== 1/3 生成新随机 Guard 参数/header ==')
    subprocess.run(prep_cmd, check=True, cwd=ROOT)
    if not args.skip_build:
        print('== 2/3 构建 release APK ==')
        shutil.rmtree(os.path.join(ROOT, 'app', '.cxx'), ignore_errors=True)
        env = os.environ.copy()
        if not env.get('ANDROID_HOME') and os.path.isdir(r'C:\Users\Administrator\AppData\Local\Android\Sdk'):
            env['ANDROID_HOME'] = r'C:\Users\Administrator\AppData\Local\Android\Sdk'
        subprocess.run(build_cmd, check=True, cwd=ROOT, env=env)
    if not os.path.exists(APK):
        print('缺少构建产物 APK: ' + APK, file=sys.stderr)
        return 1
    with zipfile.ZipFile(APK) as z:
        data = z.read('lib/arm64-v8a/libstarryguard.so')
    os.makedirs(os.path.dirname(GUARD_SO), exist_ok=True)
    with open(GUARD_SO, 'wb') as f:
        f.write(data)
    print('== 3/3 签发 schema 2 清单并自动登记 ==')
    return subprocess.run(fin_cmd, cwd=ROOT).returncode


if __name__ == '__main__':
    raise SystemExit(main())
