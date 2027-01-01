#!/usr/bin/env python3
"""现有管线的校验与输入证据契约；只计算事实，不执行阶段或维护另一套状态。"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil


RULE_TYPES = {'file_exists', 'not_exists', 'file_contains', 'json_equals'}


def resolve(root, value):
    path = Path(value.replace('\\', '/'))
    return path if path.is_absolute() else Path(root) / path


def md5_file(path):
    path = Path(path)
    before = path.stat()
    digest = hashlib.md5()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    after = path.stat()
    if (before.st_dev, before.st_ino, before.st_size, before.st_mtime_ns) != (
            after.st_dev, after.st_ino, after.st_size, after.st_mtime_ns):
        raise ValueError('读取期间文件变化: ' + str(path))
    return digest.hexdigest()


def rules_of(stage):
    rules = stage.get('verify', [])
    if not isinstance(rules, list):
        raise ValueError('verify 必须是规则列表')
    if not rules and stage.get('completion') != 'command':
        raise ValueError('空校验需要显式 completion=command；它不证明验收通过')
    for rule in rules:
        if not isinstance(rule, dict) or rule.get('type') not in RULE_TYPES:
            raise ValueError('未知或无效校验类型，不允许跳过')
        if not isinstance(rule.get('path'), str) or not rule['path']:
            raise ValueError('校验缺少有效 path')
        if rule['type'] == 'file_contains' and (
                not isinstance(rule.get('pattern'), str) or not rule['pattern']):
            raise ValueError('file_contains 需要非空 pattern')
        if rule['type'] == 'json_equals' and (
                not isinstance(rule.get('expected'), dict) or not rule['expected'] or
                not all(isinstance(key, str) and key for key in rule['expected'])):
            raise ValueError('json_equals 需要非空 expected 字段映射')
    return rules


def verify_rules(stage, root):
    reports = []
    for rule in rules_of(stage):
        path = resolve(root, rule['path'])
        kind = rule['type']
        try:
            if kind == 'file_exists':
                ok = path.is_file()
            elif kind == 'not_exists':
                ok = not path.exists()
            elif kind == 'file_contains':
                ok = rule['pattern'].encode('utf-8') in path.read_bytes()
            else:
                data = json.loads(path.read_text(encoding='utf-8'))
                ok = True
                for field, expected in rule['expected'].items():
                    value = data
                    for key in field.split('.'):
                        if not isinstance(value, dict) or key not in value:
                            ok = False
                            break
                        value = value[key]
                    ok = ok and type(value) is type(expected) and value == expected
        except (OSError, ValueError, UnicodeError):
            ok = False
        reports.append((ok, kind + ': ' + rule['path']))
    return reports


def declared_list(stage, field):
    values = stage.get(field, [])
    if not isinstance(values, list) or not all(isinstance(p, str) and p for p in values):
        raise ValueError(field + ' 必须是非空路径字符串列表')
    return values


def is_cleaned(data, root, path):
    target = resolve(root, path).resolve()
    for stage in data.get('stages', []):
        for paths in (stage.get('cleaned') or {}).values():
            if not isinstance(paths, list):
                continue
            for value in paths:
                # 历史通配清理记录不能替代明确的产物清理证据。
                if not isinstance(value, str) or any(c in value for c in '*?['):
                    continue
                removed = resolve(root, value).resolve()
                if target == removed or removed in target.parents:
                    return True
    return False


def capture_snapshot(stage, data, by_id, root, *, allow_cleaned=False):
    """源码、配置、检查脚本和上游产物分别记录，输入变化不靠文件时间判断。"""
    sources = {}
    excluded = [resolve(root, value).resolve() for value in declared_list(stage, 'input_excludes')]
    for value in declared_list(stage, 'input_paths') + declared_list(stage, 'preflight'):
        path = resolve(root, value)
        if path.is_symlink():
            raise ValueError('输入必须使用实际路径，不跟随链接: ' + value)
        if not path.exists():
            raise ValueError('缺少已声明输入: ' + value)
        candidates = sorted(path.rglob('*')) if path.is_dir() else [path]
        for file in candidates:
            absolute = file.resolve()
            if any(absolute == item or item in absolute.parents for item in excluded):
                continue
            if file.is_symlink():
                raise ValueError('输入必须使用实际路径，不跟随链接: ' + str(file))
            if file.is_file():
                sources[str(absolute)] = md5_file(file)
    prior = (stage.get('provenance') or {}).get('snapshot', {}).get('upstream', {})
    upstream = {}
    for dependency in stage.get('requires', []):
        parent = by_id.get(dependency)
        if parent is None:
            raise ValueError('前置阶段不存在: ' + dependency)
        paths = set((parent.get('artifacts') or {}).keys())
        paths.update(((parent.get('provenance') or {}).get('outputs') or {}).keys())
        for value in sorted(paths):
            if Path(value).name == 'pipeline.json' or value.endswith('.md'):
                continue
            path = resolve(root, value)
            key = str(path.resolve())
            if path.is_file():
                upstream[key] = md5_file(path)
            elif allow_cleaned and key in prior and is_cleaned(data, root, value):
                upstream[key] = prior[key]
            else:
                raise ValueError('所需上游产物不存在: ' + value)
    definition = {key: stage.get(key) for key in
                  ('command', 'requires', 'verify', 'completion', 'preflight',
                   'input_paths', 'input_excludes', 'input_params', 'input_tools',
                   'input_env', 'replay_safe', 'device_claim')}
    tools = {}
    for name in declared_list(stage, 'input_tools'):
        executable = shutil.which(name)
        if not executable:
            raise ValueError('所需工具不可用: ' + name)
        path = Path(executable).resolve()
        tools[name] = {'path': str(path), 'md5': md5_file(path)}
    definition['tools'] = tools
    # 只把指定环境项计入摘要，不将可能敏感的原值写入回执。
    definition['input_environment'] = {name: os.environ.get(name)
                                       for name in declared_list(stage, 'input_env')}
    definition['env'] = data.get('env', {})
    parameters = {}
    for field in declared_list(stage, 'input_params'):
        value = data
        for key in field.split('.'):
            if not isinstance(value, dict) or key not in value:
                raise ValueError('缺少输入参数: ' + field)
            value = value[key]
        parameters[field] = value
    definition['parameters'] = parameters
    encoded = json.dumps(definition, ensure_ascii=False, sort_keys=True, separators=(',', ':'))
    return {'schema_version': 1, 'definition_sha256': hashlib.sha256(encoded.encode('utf-8')).hexdigest(),
            'sources': sources, 'upstream': upstream}


def output_records(stage, root):
    outputs = {}
    for rule in rules_of(stage):
        value = rule['path']
        if (rule['type'] != 'not_exists' and Path(value).name != 'pipeline.json'
                and not value.endswith('.md')):
            outputs[value] = {'md5': md5_file(resolve(root, value))}
    return outputs


def assess(stage, data, by_id, root):
    """历史完成、当前复用和已清理分别表达；绝不补写构建来源。"""
    proof = stage.get('provenance')
    if not proof:
        bad = []
        for value, recorded in (stage.get('inputs') or {}).items():
            path = resolve(root, value)
            if not path.is_file():
                if not is_cleaned(data, root, value):
                    bad.append(value)
            elif md5_file(path) != recorded:
                bad.append(value)
        if bad:
            return 'STALE', bad
        return 'NOT_PROVEN', ['缺少执行时的输入证据']
    try:
        rules_of(stage)
        current = capture_snapshot(stage, data, by_id, root, allow_cleaned=True)
    except (OSError, ValueError) as exc:
        return 'STALE', [str(exc)]
    if current != proof.get('snapshot'):
        return 'STALE', ['源码、配置、阶段定义或上游输入已变化']
    absent = []
    for value, record in proof.get('outputs', {}).items():
        path = resolve(root, value)
        if not path.is_file():
            if is_cleaned(data, root, value):
                absent.append(value)
                continue
            return 'STALE', ['产物意外缺失: ' + value]
        if md5_file(path) != record.get('md5'):
            return 'STALE', ['产物指纹变化: ' + value]
    if absent:
        return 'CLEANED', absent
    failed = [message for ok, message in verify_rules(stage, root) if not ok]
    if failed:
        return 'STALE', failed
    return 'REUSABLE', []


def require_device_claim(stage, workspace, workdir, *, environ=None):
    """副作用入口只消费当前会话的即时占用；不自动选择、认领或授予操作许可。"""
    requirement = stage.get('device_claim')
    if requirement is None:
        return
    if (not isinstance(requirement, dict) or set(requirement) != {'serial_file'}
            or not isinstance(requirement['serial_file'], str) or not requirement['serial_file']):
        raise ValueError('device_claim 需要唯一明确的 serial_file')
    env = os.environ if environ is None else environ
    session = env.get('NIXIANG_SESSION')
    console = env.get('NIXIANG_LDPLAYER_CONSOLE')
    index = env.get('NIXIANG_LDPLAYER_INDEX', '')
    if not session or not console or not index.isascii() or not index.isdigit():
        raise ValueError('需要当前会话及明确的 NIXIANG_LDPLAYER_CONSOLE / NIXIANG_LDPLAYER_INDEX')
    from workspace_coord import owner, update_device_claim
    from ldplayer_identity import observe, emulator_serial
    owner(session)
    serial = emulator_serial(resolve(workdir, requirement['serial_file']).read_text(encoding='utf-8').strip())
    current = observe(console, int(index), serial=serial)
    update_device_claim(Path(workspace), session, current, 'check')


def descendants(stages, targets):
    selected = set(targets)
    while True:
        expanded = selected | {s['id'] for s in stages if selected.intersection(s.get('requires', []))}
        if expanded == selected:
            return selected
        selected = expanded
