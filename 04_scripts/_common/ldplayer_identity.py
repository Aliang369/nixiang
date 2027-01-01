#!/usr/bin/env python3
"""只读核对指定雷电实例与 ADB 目标；不启动实例、不连接新设备、不签发授权。"""
from __future__ import annotations

import argparse
import csv
from datetime import datetime, timezone
import hashlib
import json
import locale
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import uuid


class IdentityError(ValueError):
    """身份缺证或观察冲突，不能自动选择设备。"""


def read_command(argv):
    """仅供本模块的固定只读命令使用，不提供任意命令转发接口。"""
    result = subprocess.run(argv, stdin=subprocess.DEVNULL, capture_output=True, timeout=15)
    if result.returncode:
        raise IdentityError(f'只读查询失败: {Path(argv[0]).name} rc={result.returncode}')
    try:
        return result.stdout.decode('utf-8-sig').strip()
    except UnicodeDecodeError:
        # Python 的 UTF-8 模式不改变 Windows 原生控制台程序的输出代码页。
        encoding = 'mbcs' if os.name == 'nt' else locale.getpreferredencoding(False)
        return result.stdout.decode(encoding, errors='strict').strip()


def parse_instances(text):
    """解析控制台 list2；未知结构和重复索引均拒绝，不能按端口规律猜映射。"""
    rows = {}
    for fields in csv.reader(text.splitlines()):
        if not fields or not any(value.strip() for value in fields):
            continue
        if len(fields) not in (7, 10):
            raise IdentityError('list2 字段数不支持')
        try:
            index, top, bound, running, player, vm = (int(fields[i]) for i in (0, 2, 3, 4, 5, 6))
        except ValueError as exc:
            raise IdentityError('list2 身份字段不是整数') from exc
        if index < 0 or index in rows or running not in (0, 1):
            raise IdentityError('list2 索引重复或状态无效')
        if running and (player <= 0 or vm <= 0):
            raise IdentityError('运行实例缺少进程身份')
        rows[index] = {'index': index, 'title': fields[1], 'window': top,
                       'bound_window': bound, 'running': bool(running),
                       'player_pid': player, 'vm_pid': vm}
    if not rows:
        raise IdentityError('控制台没有返回实例记录')
    return rows


def emulator_serial(value):
    value = value.strip()
    if not re.fullmatch(r'(?:emulator-[0-9]+|(?:127[.]0[.]0[.]1|localhost):[0-9]+)', value):
        raise IdentityError('目标不是可验证的本地模拟器端点，未查询该设备')
    return value


def boot_id(value):
    try:
        parsed = uuid.UUID(value.strip())
    except (ValueError, AttributeError) as exc:
        raise IdentityError('启动标识缺失或无效') from exc
    if parsed.int == 0:
        raise IdentityError('启动标识不能全零')
    return str(parsed)


def resource_key(host, installation, index):
    """安装目录规范化，使 ldconsole/dnconsole 及 ADB 别名共享资源键。"""
    directory = os.path.normcase(str(Path(installation).resolve()))
    payload = json.dumps([host.casefold(), directory, index], separators=(',', ':'))
    return 'ldplayer:' + hashlib.sha256(payload.encode('utf-8')).hexdigest()


def observe(console, index, *, serial=None, adb_host='127.0.0.1', adb_port=5037,
            runner=read_command):
    """交叉核对控制台路由与 ADB 启动标识；结果仅对当前观察有效。"""
    console = Path(console).resolve(strict=True)
    if console.name.casefold() not in ('ldconsole.exe', 'dnconsole.exe') or not console.is_file():
        raise IdentityError('必须指定实际的雷电控制台程序')
    adb = console.with_name('adb.exe')
    if not adb.is_file():
        raise IdentityError('缺少同一安装目录的 adb.exe，不替换正在使用的 ADB 服务')
    if type(index) is not int or index < 0:
        raise IdentityError('必须明确非负实例索引')
    if adb_host not in ('127.0.0.1', 'localhost', '::1') or not 1 <= adb_port <= 65535:
        raise IdentityError('只支持明确的本机 ADB 服务端点')
    chosen = emulator_serial(serial) if serial is not None else None
    before = parse_instances(runner([str(console), 'list2']))
    instance = before.get(index)
    if not instance or not instance['running']:
        raise IdentityError('指定实例未运行；不会自动启动或改选其他实例')

    def console_read(command):
        return runner([str(console), 'adb', '--index', str(index), '--command', command])

    canonical = emulator_serial(console_read('get-serialno'))
    target = chosen or canonical
    console_boot = boot_id(console_read('shell cat /proc/sys/kernel/random/boot_id'))
    prefix = [str(adb), '-H', adb_host, '-P', str(adb_port), '-s', target]
    if runner(prefix + ['get-state']).strip() != 'device':
        raise IdentityError('明确指定的 ADB 目标不在线')
    target_boot = boot_id(runner(prefix + ['shell', 'cat', '/proc/sys/kernel/random/boot_id']))
    if console_boot != target_boot:
        raise IdentityError('控制台实例与 ADB 目标的启动标识不一致')
    final_boot = boot_id(console_read('shell cat /proc/sys/kernel/random/boot_id'))
    after = parse_instances(runner([str(console), 'list2'])).get(index)
    generation = ('index', 'running', 'player_pid', 'vm_pid')
    if (after is None or any(after[key] != instance[key] for key in generation)
            or final_boot != console_boot):
        raise IdentityError('身份查询期间实例重启或发生变化，请先确认当前状态')
    host = socket.gethostname().casefold()
    if not host:
        raise IdentityError('本机身份不可用')
    return {
        'schema_version': 1, 'kind': 'ldplayer_identity', 'status': 'PASS',
        'observed_at': datetime.now(timezone.utc).isoformat(timespec='seconds'),
        'scope': {'host': host, 'installation': str(console.parent), 'index': index},
        'facts': {'resource_key': resource_key(host, console.parent, index),
                  'console': str(console), 'adb': str(adb), 'adb_host': adb_host,
                  'adb_port': adb_port, 'serial': target,
                  'aliases': sorted({canonical, target}), 'boot_id': target_boot,
                  'player_pid': instance['player_pid'], 'vm_pid': instance['vm_pid']},
        'evidence': ['list2-before-and-after', 'console-get-serialno',
                     'console-and-adb-boot-id', 'target-get-state'],
        'warnings': ['仅证明本次身份一致；占用和操作授权须另行核验'],
        'missing': [], 'reused': False, 'next': {'operation_authorized': False},
    }


def observe_many(console, indices, **kwargs):
    if not indices or len(indices) != len(set(indices)):
        raise IdentityError('实例索引不能为空或重复')
    results = [observe(console, index, **kwargs) for index in indices]
    generations = [(row['scope']['host'], row['facts']['boot_id']) for row in results]
    serials = [row['facts']['serial'] for row in results]
    if len(set(generations)) != len(results) or len(set(serials)) != len(results):
        raise IdentityError('多个实例映射到同一运行身份或目标，拒绝猜选')
    return results


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--console', type=Path, required=True)
    parser.add_argument('--index', type=int, action='append', required=True)
    parser.add_argument('--serial')
    parser.add_argument('--adb-host', default='127.0.0.1')
    parser.add_argument('--adb-port', type=int, default=5037)
    args = parser.parse_args(argv)
    if args.serial and len(args.index) != 1:
        parser.error('--serial 只能用于单个明确实例')
    try:
        rows = observe_many(args.console, args.index, serial=args.serial,
                            adb_host=args.adb_host, adb_port=args.adb_port)
        print(json.dumps({'schema_version': 1, 'status': 'PASS', 'instances': rows},
                         ensure_ascii=False, separators=(',', ':')))
        return 0
    except (OSError, ValueError, UnicodeError, subprocess.SubprocessError) as exc:
        print(json.dumps({'schema_version': 1, 'status': 'BLOCKED',
                          'missing': [str(exc)], 'instances': []}, ensure_ascii=False))
        return 3


if __name__ == '__main__':
    sys.exit(main())
