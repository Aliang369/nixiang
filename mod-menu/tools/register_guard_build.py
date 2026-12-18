#!/usr/bin/env python3
"""Register the generated guard core build with the auth server using the build token."""
from __future__ import annotations

import argparse
import json
import os
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PAYLOAD = os.path.join(ROOT, 'build', 'guard', 'register_guard_build.json')


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--url', default='https://auth.xgmfyx.cn')
    ap.add_argument('--token', default=os.environ.get('GUARD_BUILD_TOKEN', ''))
    ap.add_argument('--payload', default=DEFAULT_PAYLOAD)
    args = ap.parse_args()
    if not args.token:
        print('缺少构建令牌：--token 或环境变量 GUARD_BUILD_TOKEN', file=sys.stderr)
        return 2
    with open(args.payload, encoding='utf-8') as f:
        payload = json.load(f)
    req = urllib.request.Request(
        args.url.rstrip('/') + '/v1/admin/native-menu/guard-builds/register',
        data=json.dumps(payload, ensure_ascii=False).encode('utf-8'),
        headers={'Content-Type': 'application/json', 'X-Guard-Build-Token': args.token},
        method='POST',
    )
    try:
        with urllib.request.urlopen(req, timeout=20) as resp:
            body = resp.read().decode('utf-8', 'replace')
            print(body)
            return 0 if resp.status == 200 else 1
    except Exception as exc:
        print('登记失败:', exc, file=sys.stderr)
        if hasattr(exc, 'read'):
            try:
                print(exc.read().decode('utf-8', 'replace'), file=sys.stderr)
            except Exception:
                pass
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
