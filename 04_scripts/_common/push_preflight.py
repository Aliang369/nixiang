#!/usr/bin/env python3
"""推送脚本门禁：内联和 Git 钩子共用同一提交范围、文件集合与成功回执。"""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess as sp
import sys

ROOT = Path(__file__).resolve().parents[2]
COMMON = ROOT / '04_scripts/_common'


def git(*args):
    return sp.check_output(['git', '--no-pager', '--no-optional-locks', *args], cwd=ROOT)


def script_paths(base, tip):
    # 新分支没有可比较的远端提交时检查整棵待推树，不能把无法读取的基线当作空差异。
    if base.strip('0'):
        raw = git('diff', '--no-renames', '--name-only', '-z', '--diff-filter=d',
                  base, tip, '--', '*.sh')
    else:
        raw = git('ls-tree', '-rz', '--name-only', tip)
    return [p.decode('utf-8') for p in raw.split(b'\0') if p.endswith(b'.sh')]


def signature(base, tip, files):
    # preflight 读取工作区；未提交内容不能替代真正待推的版本。
    if git('--literal-pathspecs', 'diff', '--name-only', '-z', tip, '--', *files):
        raise ValueError('待推脚本有未提交改动，无法用工作区代替待推版本')
    digest = hashlib.sha256((base + ':' + tip).encode())
    for name in files:
        digest.update(name.encode('utf-8') + b'\0')
        digest.update(hashlib.sha256((ROOT / name).read_bytes()).digest())
    # 共享检查的输入有在写改动时，不跨进程复用。
    if git('status', '--porcelain', '-z', '--untracked-files=normal', '--',
           '04_scripts/_common', 'mod菜单/starry-mod-menu/app/src',
           'mod菜单/starry-mod-menu/auth-server', 'AGENTS.md', 'skill', '10_docs'):
        return ''
    return digest.hexdigest()


def check(base, tip, receipt):
    files = script_paths(base, tip)
    if not files:
        print('[push] PREFLIGHT=SKIP（无待推 .sh）', file=sys.stderr)
        return ''
    before = signature(base, tip, files)
    if before and before == receipt:
        print('[push] PREFLIGHT=REUSED（同一推送，提交范围和输入未变）', file=sys.stderr)
        return before
    print(f'[push] 待推 .sh {len(files)} 个，运行 preflight', file=sys.stderr)
    sp.run(['bash', '04_scripts/_common/preflight.sh', *['./' + f for f in files]],
           cwd=ROOT, stdout=sys.stderr, check=True)
    after = signature(base, tip, files)
    if before != after:
        raise ValueError('校验期间输入发生变化，拒绝推送')
    return after


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--hook', action='store_true')
    ap.add_argument('--branch')
    args = ap.parse_args()
    try:
        if args.hook:
            for line in sys.stdin:
                _, tip, _, base = line.split()
                if tip.strip('0'):
                    check(base, tip, os.environ.get('NX_PUSH_CHECK', ''))
        elif args.branch:
            tip = git('rev-parse', '--verify', 'refs/heads/' + args.branch).decode().strip()
            upstream = 'refs/remotes/origin/' + args.branch
            base = git('for-each-ref', '--format=%(refname) %(objectname)', upstream).decode()
            base = dict(line.split() for line in base.splitlines()).get(upstream, '')
            # 标准输出只传递本次推送的回执，检查详情走标准错误。
            print(check(base, tip, ''))
        else:
            ap.error('请指定 --branch 或 --hook')
    except (OSError, ValueError, sp.CalledProcessError) as exc:
        print(f'[push] PREFLIGHT=FAIL: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
