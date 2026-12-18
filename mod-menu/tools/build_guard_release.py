#!/usr/bin/env python3
"""One-command Guard release: new random core build -> signed release APK -> auto register CoreBuild."""
from __future__ import annotations

import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_HOST_CERT = '83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d'
DEFAULT_TOKEN_FILE = os.path.normpath(os.path.join(ROOT, '..', '01_tools', 'guard_build_token.txt'))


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

    gen_cmd = [sys.executable, os.path.join(ROOT, 'tools', 'guard_build.py'), 'new',
               '--version', args.version, '--games', args.games,
               '--host-cert-sha256', args.host_cert_sha256]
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
    reg_cmd = [sys.executable, os.path.join(ROOT, 'tools', 'register_guard_build.py'),
               '--url', args.url] + (['--token', token] if token else [])

    if args.dry_run:
        print('GEN:', ' '.join(gen_cmd))
        if not args.skip_build: print('BUILD:', ' '.join(build_cmd))
        if not args.skip_register: print('REGISTER:', ' '.join(reg_cmd[:-2] if token else reg_cmd), '[token-hidden]' if token else '[token-missing]')
        return 0

    print('== 1/3 生成新随机核心构建 ==')
    subprocess.run(gen_cmd, check=True, cwd=ROOT)
    if not args.skip_build:
        print('== 2/3 构建 release APK ==')
        env = os.environ.copy()
        if not env.get('ANDROID_HOME') and os.path.isdir(r'C:\Users\Administrator\AppData\Local\Android\Sdk'):
            env['ANDROID_HOME'] = r'C:\Users\Administrator\AppData\Local\Android\Sdk'
        subprocess.run(build_cmd, check=True, cwd=ROOT, env=env)
    if not args.skip_register:
        if not token:
            print('缺少构建令牌（环境变量 GUARD_BUILD_TOKEN 或 --token-file），已生成构建包但未登记后台', file=sys.stderr)
            return 2
        print('== 3/3 自动登记 CoreBuild ==')
        subprocess.run(reg_cmd, check=True, cwd=ROOT)
    print('发布流程完成')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
