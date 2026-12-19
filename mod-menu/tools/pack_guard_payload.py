#!/usr/bin/env python3
"""统一打包 XGYX 载荷 + 签发 schema 2 CoreManifest + 生成 pin 资产 + 自动登记。"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(cmd: list[str]) -> int:
    print('[pack_guard]', ' '.join(cmd))
    return subprocess.run(cmd, check=False).returncode


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--game-dir', required=True)
    ap.add_argument('--game-id', required=True)
    ap.add_argument('--package', required=True)
    ap.add_argument('--version', default='1.0.0')
    ap.add_argument('--menu-apk', required=True)
    ap.add_argument('--hook-so', required=True)
    ap.add_argument('--hook-name', required=True)
    ap.add_argument('--guard-so', required=True)
    ap.add_argument('--cargo-out', required=True)
    ap.add_argument('--pin-out', required=True)
    ap.add_argument('--url', default='https://auth.xgmfyx.cn')
    ap.add_argument('--token', default='')
    ap.add_argument('--key', default=os.path.join(ROOT, 'tools', '..', '..', '01_tools', 'menu_core_ed25519.key'))
    ap.add_argument('--dev-skip-register', action='store_true')
    a = ap.parse_args()
    game_dir = os.path.abspath(a.game_dir)
    py = sys.executable
    xgyx = os.path.join(ROOT, 'tools', 'xgyx_tool.py')
    guard = os.path.join(ROOT, 'tools', 'guard_build.py')
    state = os.path.join(game_dir, 'build', 'guard', 'state.json')
    reg = os.path.join(game_dir, 'build', 'guard', 'register_guard_build.json')
    if not os.path.exists(state):
        print('缺少 Guard state，先运行 build_payload（prepare）: ' + state, file=sys.stderr)
        return 1
    rc = run([py, xgyx, 'pack', '--menu-apk', a.menu_apk, '--hook-so', a.hook_so,
              '--out', a.cargo_out, '--game-id', a.game_id])
    if rc != 0:
        return rc
    cmd = [py, guard, 'finalize', '--state', state, '--menu-apk', a.menu_apk,
           '--hook-so', a.hook_so, '--guard-so', a.guard_so, '--hook-name', a.hook_name,
           '--package', a.package, '--game-id', a.game_id, '--pin-out', a.pin_out,
           '--register-out', reg, '--url', a.url, '--key', a.key]
    if a.token:
        cmd += ['--token', a.token]
    if a.dev_skip_register:
        cmd += ['--dev-skip-register']
    return run(cmd)


if __name__ == '__main__':
    raise SystemExit(main())
