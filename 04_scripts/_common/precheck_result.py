#!/usr/bin/env python3
"""离线校验安装目标绑定，原子写入机器预检结果；不访问设备、不签发授权。"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import tempfile


RC_STATUS = {0: 'PASS', 1: 'FAIL', 2: 'FAIL', 3: 'BLOCKED',
             4: 'NOT_PROVEN', 5: 'NOT_PROVEN', 6: 'FAIL',
             130: 'BLOCKED', 143: 'BLOCKED'}


def bound_serial(serial_file, install_stamp, serial, package):
    """仅证明目标字符串与安装回执一致，不推定实例唯一性或操作权限。"""
    target = Path(serial_file).read_text(encoding='utf-8').strip()
    if not re.fullmatch(r'[A-Za-z0-9_.:-]+', target) or target.startswith('-'):
        raise ValueError('设备目标为空或格式无效')
    if serial and serial != target:
        raise ValueError('预检目标与设备准备记录不同，未操作设备')
    lines = Path(install_stamp).read_text(encoding='utf-8').splitlines()
    if not lines or not re.match(r'^[0-9a-fA-F]{32}\s', lines[0]):
        raise ValueError('安装回执缺少产物指纹')
    fields = {}
    for line in lines[1:]:
        key, separator, value = line.partition('=')
        if separator and key in ('serial', 'package'):
            if key in fields:
                raise ValueError('安装回执存在重复身份字段')
            fields[key] = value
    if fields.get('serial') != target or fields.get('package') != package:
        raise ValueError('安装回执缺少或不匹配设备/应用绑定；旧回执不能自动放行')
    return target


def file_evidence(path, kind):
    """流式计算本次证据指纹，不保存或回传日志正文。"""
    source = Path(path)
    digest = hashlib.sha256()
    size = 0
    with source.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
            size += len(block)
    return {'kind': kind, 'path': str(source), 'size': size, 'sha256': digest.hexdigest()}


def build_result(game, package, serial, return_code, facts, log='', install_stamp=''):
    """退出码与证据分别表达；PASS 只允许用于证据完整的观察窗口。"""
    required = ['loaded', 'shown', 'observation_complete']
    if facts.get('hook_required'):
        required.append('hook_hit')
    if facts.get('auth_required'):
        required.append('auth_ok')
    missing = [key for key in required if facts.get(key) is not True]
    missing.extend(key for key, value in (('game', game), ('package', package),
                                          ('adb_serial', serial)) if not value)
    evidence = []
    if log and Path(log).is_file():
        record = file_evidence(log, 'runtime_log')
        evidence.append(record)
        if record['size'] == 0:
            missing.append('runtime_log')
    else:
        missing.append('runtime_log')
    if install_stamp:
        evidence.append(file_evidence(install_stamp, 'installation_receipt'))
    status = RC_STATUS.get(return_code, 'FAIL')
    if status == 'PASS' and missing:
        raise ValueError('拒绝写入缺证的 PASS: ' + ', '.join(missing))
    return {
        'schema_version': 1, 'kind': 'post_install_precheck',
        'generated_at': datetime.now(timezone.utc).isoformat(timespec='seconds'),
        'execution': {'return_code': return_code, 'result_recorded': True},
        'status': status,
        'scope': {'game': game, 'package': package, 'adb_serial': serial,
                  'device_identity_level': 'adb_target_only'},
        'facts': facts, 'evidence': evidence,
        'warnings': ['ADB 目标一致不证明雷电实例唯一或当前操作已获授权；机器预检不替代 L3 人工终审'],
        'missing': missing, 'reused': False,
        'next': {'human_test_allowed': status == 'PASS', 'l3_required': True},
    }


def write_result(path, result):
    """先完整写入再替换；写入失败时不留下可误读的半份回执。"""
    target = Path(path)
    payload = json.dumps(result, ensure_ascii=False, indent=2) + '\n'
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8',
                                         dir=target.parent, delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(payload)
        os.replace(temporary, target)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    bind = commands.add_parser('bind')
    bind.add_argument('--serial-file', required=True)
    bind.add_argument('--install-stamp', required=True)
    bind.add_argument('--serial', default='')
    bind.add_argument('--package', required=True)
    emit = commands.add_parser('emit')
    emit.add_argument('--output', default='')
    emit.add_argument('--latest', default='')
    emit.add_argument('--game', default='')
    emit.add_argument('--package', default='')
    emit.add_argument('--serial', default='')
    emit.add_argument('--return-code', type=int, required=True)
    emit.add_argument('--log', default='')
    emit.add_argument('--install-stamp', default='')
    for field in ('loaded', 'shown', 'observation-complete', 'hook-required',
                  'hook-hit', 'auth-required', 'auth-ok'):
        emit.add_argument('--' + field, type=int, choices=(0, 1), default=0)
    args = parser.parse_args(argv)
    try:
        if args.command == 'bind':
            print(bound_serial(args.serial_file, args.install_stamp, args.serial, args.package))
        else:
            facts = {field: bool(getattr(args, field)) for field in
                     ('loaded', 'shown', 'observation_complete', 'hook_required',
                      'hook_hit', 'auth_required', 'auth_ok')}
            result = build_result(args.game, args.package, args.serial, args.return_code,
                                  facts, args.log, args.install_stamp)
            if args.output:
                write_result(args.output, result)
            if args.latest:
                write_result(args.latest, result)
            print(json.dumps(result, ensure_ascii=False, separators=(',', ':')))
        return 0
    except (OSError, ValueError) as exc:
        print('ERROR: ' + str(exc), file=sys.stderr)
        return 3 if args.command == 'bind' else 6


if __name__ == '__main__':
    sys.exit(main())
