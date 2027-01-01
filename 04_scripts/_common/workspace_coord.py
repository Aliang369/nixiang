#!/usr/bin/env python3
"""按会话协调开工、写入范围和 Git 操作；不把运行状态写入跟踪文件。"""
from __future__ import annotations

import argparse
import contextlib
import datetime as dt
import hashlib
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import re
import subprocess as sp
import sys
import tempfile
import time
import unicodedata

ROOT = Path(__file__).resolve().parents[2]
HOST = {'darwin': 'mac', 'win32': 'win'}.get(sys.platform, sys.platform)
SESSION = re.compile(r'[A-Za-z0-9][A-Za-z0-9_.-]{0,79}')


class Busy(Exception):
    """资源已有持有者或需要先确认归属，不能自动接管。"""


def local(root):
    tmp = root / '.tmp'
    if tmp.is_symlink() or (tmp / 'coord').is_symlink():
        raise Busy('本地协调目录不能是符号链接')
    tmp.mkdir(exist_ok=True)
    try:
        with (tmp / '.gitignore').open('x', encoding='utf-8', newline='') as f:
            f.write('*\n')
    except FileExistsError:
        pass
    folder = tmp / 'coord'
    folder.mkdir(exist_ok=True)
    return folder


@contextlib.contextmanager
def gate(folder, name, wait=5):
    """内核在进程退出时释放字节锁；锁文件不删，避免不同进程锁到不同 inode。"""
    import errno
    if os.name == 'nt':
        import msvcrt
    else:
        import fcntl
    with (folder / (name + '.lock')).open('a+b') as fh:
        if not fh.tell():
            fh.write(b'0')
            fh.flush()
        fh.seek(0)
        until = time.monotonic() + wait
        while True:
            try:
                if os.name == 'nt':
                    msvcrt.locking(fh.fileno(), msvcrt.LK_NBLCK, 1)
                else:
                    fcntl.lockf(fh, fcntl.LOCK_EX | fcntl.LOCK_NB, 1)
                break
            except OSError as exc:
                if exc.errno not in (errno.EACCES, errno.EAGAIN, errno.EDEADLK):
                    raise
                if time.monotonic() >= until:
                    raise Busy(f'{name} 正忙，稍后再试') from exc
                time.sleep(.08)
        yield


def replace_text(path, content):
    payload = content.encode('utf-8')
    if path.exists() and path.read_bytes() == payload:
        return False
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        temp = Path(tmp.name)
        try:
            tmp.write(payload)
            tmp.close()
            os.replace(temp, path)
        finally:
            temp.unlink(missing_ok=True)
    return True


def git(root, *args):
    return sp.check_output(['git', '--no-pager', '--no-optional-locks', '--literal-pathspecs',
                            *args], cwd=root, encoding='utf-8', errors='replace').strip('\n')


def normalized(path):
    return unicodedata.normalize('NFC', path).casefold()


def relative(root, value):
    name = value.replace('\\', '/')
    path = PurePosixPath(name)
    if (not path.parts or path.is_absolute() or PureWindowsPath(value).drive or
            '..' in path.parts or path.parts[0].casefold() in ('.git', '.tmp') or
            any(c in name for c in '\t\n\r:') or
            not (root / path).resolve().is_relative_to(root)):
        raise ValueError(f'只接受仓库内的相对路径：{value}')
    if any(part.endswith((' ', '.')) for part in path.parts):
        raise ValueError(f'路径结尾不兼容 Windows：{value}')
    if (root / path).resolve() != (root / path):
        raise ValueError(f'请用实际路径认领，不使用链接别名：{value}')
    return path.as_posix()


def resources(root, game, paths):
    result = [relative(root, p) for p in paths]
    if game:
        if '/' in game or '\\' in game or relative(root, game) != game:
            raise ValueError('游戏名必须是单个目录名')
        if normalized(game) in ('_common', '_state', '_templates', 'tools', '双机协作'):
            raise ValueError('公共目录请用 --path 认领')
        result.extend(relative(root, p) for p in (f'10_docs/{game}', f'04_scripts/{game}',
                      f'08_output/{game}', f'10_docs/_state/games/{game}.md'))
    if not result:
        raise ValueError('至少指定 --game 或 --path')
    return sorted(set(result))


def overlaps(a, b):
    left, right = normalized(a) + '/', normalized(b) + '/'
    return left.startswith(right) or right.startswith(left)


def legacy(root):
    return root / '10_docs/双机协作/本轮归属.tsv'


def legacy_check(root, paths, own_legacy=False):
    table = legacy(root)
    if not table.exists():
        return
    rows = [s.split('\t') for s in table.read_text(encoding='utf-8-sig').splitlines() if s.strip()]
    for row in rows:
        game = row[0]
        if not any(overlaps(a, b) for a in paths for b in resources(root, game, [])):
            continue
        if len(row) != 4:
            raise Busy(f'[{game}] 占用行格式错误，禁止写')
        if not own_legacy or row[1] != HOST:
            count = sum(s[0] == game for s in rows)
            raise Busy(f'[{game}] 旧表由 {row[1]} 占用（{count} 行），禁止写；确认原会话已释放')


def registry(root, read_only=False):
    shared = os.environ.get('NIXIANG_CLAIMS_DIR')
    if shared:
        folder = Path(shared)
        if not folder.is_absolute() or not folder.is_dir():
            raise Busy('共享锁目录不可用；不降级为本机锁')
        return folder.resolve()
    return root / '.tmp' / 'coord' if read_only else local(root)


def owner(session):
    if not SESSION.fullmatch(session or '') or session.endswith('.'):
        raise ValueError('需要稳定的会话 ID（字母、数字、点、下划线和短横线）')
    return HOST + ':' + session


def claim_name(who):
    return 'nx-claim-' + hashlib.sha256(who.encode()).hexdigest() + '.json'


def records(folder):
    rows = {}
    for file in folder.glob('nx-claim-*.json'):
        record = json.loads(file.read_text(encoding='utf-8'))
        if (not isinstance(record, dict) or not isinstance(record.get('owner'), str) or
                not isinstance(record.get('since'), str) or not isinstance(record.get('paths'), list) or
                not record['paths'] or not all(isinstance(p, str) and p for p in record['paths']) or
                file.name != claim_name(record['owner'])):
            raise Busy(f'损坏的认领：{file.name}')
        rows[record['owner']] = record
    return rows


def device_records(folder):
    """设备与路径共用登记目录和 claims 锁；损坏记录不能静默忽略。"""
    rows = {}
    for file in folder.glob('nx-device-*.json'):
        if file.is_symlink():
            raise Busy('设备占用记录不能是符号链接')
        row = json.loads(file.read_text(encoding='utf-8'))
        key = row.get('key', '') if isinstance(row, dict) else ''
        if (not re.fullmatch(r'ldplayer:[0-9a-f]{64}', key) or
                file.name != 'nx-device-' + key.split(':')[1] + '.json' or
                not isinstance(row.get('owner'), str) or not row['owner'] or
                not isinstance(row.get('since'), str) or
                not isinstance(row.get('host'), str) or
                not isinstance(row.get('generation'), dict) or
                not all(row['generation'].get(k) for k in ('boot_id', 'player_pid', 'vm_pid'))):
            raise Busy('损坏的设备占用记录: ' + file.name)
        rows[key] = row
    return rows


def update_device_claim(root, session, identity, action='claim'):
    """identity 由即时只读查询产生；占用不授予任何设备写操作权限。"""
    if action not in ('claim', 'check'):
        raise ValueError('设备占用动作无效')
    who = owner(session)
    facts = identity['facts']
    key, host = facts['resource_key'], identity['scope']['host']
    if not re.fullmatch(r'ldplayer:[0-9a-f]{64}', key):
        raise ValueError('设备资源键无效')
    generation = {name: facts[name] for name in ('boot_id', 'player_pid', 'vm_pid')}
    folder = registry(root, read_only=action == 'check')
    if not folder.is_dir():
        raise Busy('当前会话尚未认领设备')
    with gate(folder, 'claims'):
        rows = device_records(folder)
        for other_key, row in rows.items():
            if (row['host'] == host and row['generation']['boot_id'] == generation['boot_id']
                    and other_key != key):
                raise Busy('另一实例键映射到相同启动身份，不能分别占用')
        existing = rows.get(key)
        if existing and existing['owner'] != who:
            raise Busy('目标设备已由其他会话占用，不能自动接管')
        if existing and existing['generation'] != generation:
            raise Busy('设备运行身份已变化；持有者须先释放旧占用再重新认领')
        if action == 'check' and not existing:
            raise Busy('当前会话尚未认领目标设备')
        if action == 'claim':
            record = {'key': key, 'host': host, 'owner': who, 'generation': generation,
                      'aliases': sorted(set(facts['aliases'])),
                      'since': existing['since'] if existing else dt.datetime.now().isoformat(timespec='seconds')}
            replace_text(folder / ('nx-device-' + key.split(':')[1] + '.json'),
                         json.dumps(record, ensure_ascii=False) + '\n')
    return {'schema_version': 1, 'kind': 'device_claim', 'status': 'PASS',
            'scope': identity['scope'],
            'facts': {'owner': who, 'resource_key': key, 'generation': generation,
                      'serial': facts['serial'], 'action': action},
            'evidence': identity['evidence'], 'missing': [], 'reused': False,
            'warnings': ['占用核验不等于用户已批准安装、卸载、清数据或其他设备操作'],
            'next': {'operation_authorized': False}}


def release_device_claim(root, session, key):
    """只释放持有者明确指定的设备；离线实例也可释放，不查询或关闭设备。"""
    who = owner(session)
    if not re.fullmatch(r'ldplayer:[0-9a-f]{64}', key or ''):
        raise ValueError('释放需要完整的设备资源键')
    folder = registry(root, read_only=True)
    if not folder.is_dir():
        raise Busy('当前会话未持有目标设备')
    with gate(folder, 'claims'):
        record = device_records(folder).get(key)
        if not record or record['owner'] != who:
            raise Busy('当前会话未持有目标设备，未释放任何占用')
        (folder / ('nx-device-' + key.split(':')[1] + '.json')).unlink()
    return {'schema_version': 1, 'kind': 'device_claim', 'status': 'PASS',
            'facts': {'owner': who, 'resource_key': key, 'action': 'release'},
            'next': {'operation_authorized': False}}


def device_action(root, args):
    if args.game or args.path or args.done or args.sync or args.handoff or args.require_device:
        raise ValueError('设备占用必须与路径认领、同步和其他动作分开')
    if args.device_action == 'release':
        if args.console or args.index is not None or args.serial:
            raise ValueError('释放只接受 --device-key，不重新查询设备')
        result = release_device_claim(root, args.session, args.device_key)
    else:
        if not args.console or args.index is None or args.device_key:
            raise ValueError('认领或检查需要 --console 和 --index，不接受缓存身份文件')
        from ldplayer_identity import observe
        identity = observe(args.console, args.index, serial=args.serial,
                           adb_host=args.adb_host, adb_port=args.adb_port)
        result = update_device_claim(root, args.session, identity, args.device_action)
    print(json.dumps(result, ensure_ascii=False, separators=(',', ':')))


def check_conflicts(rows, who, paths):
    for other, row in rows.items():
        if other != who:
            for held in row['paths']:
                if any(overlaps(held, p) for p in paths):
                    raise Busy(f'{held} 由 {other} 占用，禁止写')


@contextlib.contextmanager
def git_section(root):
    with gate(local(root), 'git'):
        yield


def check_paths(root, paths, session=None):
    """暂存和归档已持有本地 Git 锁；共享资源还需检查其他机器的认领。"""
    names = [relative(root, p) for p in paths]
    folder = registry(root)
    who = owner(session) if session else None
    with gate(folder, 'claims'):
        rows = records(folder)
        check_conflicts(rows, who, names)
        legacy_check(root, names, own_legacy=not session)
        check_ownership(rows, who, names)


def check_ownership(rows, who, paths):
    if who is None:
        return
    held = rows.get(who, {}).get('paths', [])
    for path in paths:
        if not any((normalized(path) + '/').startswith(normalized(p) + '/') for p in held):
            raise Busy(f'{path} 未由 {who} 认领')


@contextlib.contextmanager
def maintenance(root, *, scripts=False):
    """看板需要空闲窗口；脚本清单只与公共脚本的其他写者互斥。"""
    folder = registry(root)
    with git_section(root), gate(folder, 'claims'):
        rows = records(folder)
        if scripts:
            session = os.environ.get('NIXIANG_SESSION')
            who = owner(session) if session else None
            check_conflicts(rows, who, ['04_scripts/_common'])
            check_ownership(rows, who, ['04_scripts/_common/scripts_index.tsv'])
        elif rows or device_records(folder):
            raise Busy('仍有活动会话，稍后集中刷新')
        yield


def daily_check(root, args):
    folder = local(root)
    stamp = folder / (HOST + '-full')
    # 入口或环境配置变化后当天也需重检；不缓存设备在线状态。
    sources = (root / 'AGENTS.md', root / '04_scripts/双机协作/twin_status.sh',
               root / '04_scripts/_common/env.sh', root / '04_scripts/_common/.env.local')
    with gate(folder, 'check', 30):
        version = [p.stat().st_mtime_ns if p.is_file() else None for p in sources]
        today = json.dumps([dt.date.today().isoformat(), version])
        if args.handoff or not stamp.exists() or stamp.read_text() != today:
            stamp.unlink(missing_ok=True)
            env = dict(os.environ, NIXIANG_ROOT=str(root), NIXIANG_DAILY='1',
                       NIXIANG_REQUIRE_DEVICE='0')
            sp.run(['bash', '04_scripts/双机协作/twin_status.sh', '--full'],
                   cwd=root, env=env, check=True)
            replace_text(stamp, today)
        else:
            print('CHECK=DAILY 今日完整检查已通过')
    if args.require_device or os.environ.get('NIXIANG_REQUIRE_DEVICE') == '1':
        if sp.check_output(['adb', 'get-state'], text=True, timeout=10).strip() != 'device':
            raise ValueError('目标设备离线或不唯一，请指定 ANDROID_SERIAL')


def remote_id(root):
    # 只保存推送目标的指纹，不能把远端地址和认证信息写进待推记录。
    urls = git(root, 'remote', 'get-url', '--push', '--all', 'origin')
    return hashlib.sha256(urls.encode()).hexdigest()


def set_pending(root, commit):
    marker = local(root) / 'pending-main'
    if commit == 'clear':
        marker.unlink(missing_ok=True)
        return
    if (git(root, 'branch', '--show-current') != 'main' or
            git(root, 'rev-parse', 'HEAD') != commit):
        raise Busy('提交已变化，未排入补推')
    replace_text(marker, json.dumps({'head': commit, 'origin': remote_id(root)}))


def sync_idle(root, active, handoff=False):
    """只在无并行写者、无本地改动时快进；绝不自动 stash 或重写历史。"""
    if active or git(root, 'status', '--porcelain', '--untracked-files=no'):
        print('SYNC=DEFERRED 工作区有写者或跟踪文件有改动，不拉取')
        if handoff:
            raise Busy('换机接手需要先完成同步，未认领')
        return
    if git(root, 'branch', '--show-current') != 'main':
        raise Busy('只允许在 main 协调同步')
    folder = local(root)
    stamp, pending = folder / 'sync-main', folder / 'pending-main'
    head = git(root, 'rev-parse', 'HEAD')
    if pending.exists():
        if json.loads(pending.read_text(encoding='utf-8')) != {'head': head, 'origin': remote_id(root)}:
            raise Busy('待推提交或远端目标已变化，先确认待推范围')
        print('SYNC=RETRY 上次网络失败，补推原提交', flush=True)
        env = dict(os.environ, NX_GIT_HELD='1', GIT_TERMINAL_PROMPT='0')
        retry = sp.run(['bash', '-c', 'source 04_scripts/_common/git_push_main.sh && push_main main'],
                       cwd=root, env=env)
        if retry.returncode == 3:
            raise Busy('本地与远端分叉，停止自动同步')
        retry.check_returncode()
        replace_text(stamp, head + ' ' + str(time.time()))
        return
    known = sp.run(['git', '--no-pager', 'rev-parse', '--verify', '--quiet', 'origin/main'],
                   cwd=root, stdout=sp.DEVNULL).returncode == 0
    if known:
        ahead, behind = map(int, git(root, 'rev-list', '--left-right', '--count', 'HEAD...origin/main').split())
        if ahead and behind:
            raise Busy('本地与远端分叉，必须先人工协调')
        if ahead:
            if handoff:
                raise Busy('本地仍有未推提交，暂不能换机接手')
            print(f'SYNC=DEFERRED 本地领先 {ahead} 个提交，未授权补推，不自动上传')
            return
    if known and not handoff and stamp.exists():
        last, when = stamp.read_text().split()
        if last == head and 0 <= time.time() - float(when) < 300:
            if git(root, 'rev-parse', 'origin/main') == head:
                print('SYNC=REUSED 5 分钟内已有同一提交的同步记录')
                return
    env = dict(os.environ, GIT_TERMINAL_PROMPT='0')
    sp.run(['git', '--no-pager', '-c', 'merge.autoStash=false', '-c', 'rebase.autoStash=false',
            'pull', '--ff-only', '--no-rebase', '--no-autostash', 'origin', 'main'],
           cwd=root, env=env, check=True)
    print('SYNC=OK 已快进或无需更新')
    replace_text(stamp, git(root, 'rev-parse', 'HEAD') + ' ' + str(time.time()))


def claim(root, args):
    who = owner(args.session)
    folder = registry(root)
    file = folder / claim_name(who)
    if args.game and args.name:
        raise ValueError('只指定一个游戏；其他共享文件用 --path')
    game = args.game or args.name
    paths = resources(root, game, args.path) if not args.done or game or args.path else []
    if args.mode == 'start':
        if args.done:
            raise ValueError('开工不能同时释放')
        daily_check(root, args)
    with git_section(root):
        if args.sync:
            with gate(folder, 'claims'):
                active = bool(records(folder) or device_records(folder))
            sync_idle(root, active, args.handoff)
        with gate(folder, 'claims'):
            rows = records(folder)
            held = set(rows.get(who, {}).get('paths', []))
            if args.done:
                if not held or not set(paths).issubset(held):
                    raise Busy('当前会话未持有指定资源，未释放任何占用')
                held.difference_update(paths or set(held))
                if not held:
                    file.unlink()
                    print('RELEASED', who)
                    return
            else:
                legacy_check(root, paths)
                check_conflicts(rows, who, paths)
                new = [p for p in paths if p not in held]
                if new:
                    dirty = git(root, '-c', 'core.quotepath=false', 'status', '--porcelain', '--', *new)
                    if dirty:
                        print(dirty)
                        if not args.accept_dirty:
                            raise Busy('目标存在未提交改动，确认归属后才可加 --accept-dirty')
                held.update(paths)
            data = {'owner': who, 'paths': sorted(held), 'since': rows.get(who, {}).get(
                    'since', dt.datetime.now().isoformat(timespec='seconds'))}
            replace_text(file, json.dumps(data, ensure_ascii=False) + '\n')
    output = local(root) / ('session-' + args.session + '-' + file.stem[-10:])
    output.mkdir(exist_ok=True)
    scope = 'shared' if os.environ.get('NIXIANG_CLAIMS_DIR') else 'local'
    print(f'CLAIM={who} SCOPE={scope} OUTPUT={output.relative_to(root).as_posix()}')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('mode', choices=('start', 'claim', 'list', 'legacy', 'git', 'guard', 'pending', 'device'))
    ap.add_argument('--root', type=Path, default=ROOT)
    ap.add_argument('--session', default=os.environ.get('NIXIANG_SESSION'))
    ap.add_argument('--game')
    ap.add_argument('--path', action='append', default=[])
    ap.add_argument('--done', action='store_true')
    ap.add_argument('--sync', action='store_true')
    ap.add_argument('--handoff', action='store_true')
    ap.add_argument('--require-device', action='store_true')
    ap.add_argument('--accept-dirty', action='store_true')
    ap.add_argument('--device-action', choices=('claim', 'check', 'release'), default='check')
    ap.add_argument('--console', type=Path)
    ap.add_argument('--index', type=int)
    ap.add_argument('--serial')
    ap.add_argument('--adb-host', default='127.0.0.1')
    ap.add_argument('--adb-port', type=int, default=5037)
    ap.add_argument('--device-key')
    ap.add_argument('name', nargs='?')
    argv = sys.argv[1:]
    split = argv.index('--') if '--' in argv else len(argv)
    args = ap.parse_intermixed_args(argv[:split])
    child = argv[split+1:]
    root = args.root.resolve(strict=True)
    if args.mode == 'list':
        folder = registry(root, read_only=True)
        for record in records(folder).values():
            print(record['owner'], record['since'], *record['paths'])
        for record in device_records(folder).values():
            print(record['owner'], record['since'], 'device=' + record['key'])
    elif args.mode == 'device':
        device_action(root, args)
    elif args.mode == 'pending':
        if os.environ.get('NX_GIT_HELD') != '1' or not args.name:
            ap.error('仅推送入口可更新待推标记')
        set_pending(root, args.name)
    elif args.mode == 'guard':
        check_paths(root, child, args.session)
    elif args.mode == 'git':
        with git_section(root):
            return sp.call(child, cwd=root, env=dict(os.environ, NX_GIT_HELD='1'))
    elif args.mode == 'legacy':
        folder = registry(root)
        with git_section(root), gate(folder, 'claims'):
            check_conflicts(records(folder), None, resources(root, args.game, []))
            return sp.call(child, cwd=root, env=dict(os.environ, NX_LEGACY_HELD='1'))
    else:
        if args.mode != 'start' and (args.sync or args.handoff or args.require_device):
            ap.error('同步、交接和设备检查仅适用于 --daily')
        claim(root, args)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Busy as exc:
        print('占用冲突:', exc)
        sys.exit(3)
    except (OSError, ValueError, sp.SubprocessError) as exc:
        print('协调失败:', exc, file=sys.stderr)
        sys.exit(1)
