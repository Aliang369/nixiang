#!/usr/bin/env python3
"""Guard 核心构建工具（模板唯一入口）。

子命令：
  prepare  [--version 1.0.0] [--games gyzw] [--host-cert-sha256 <64hex>]
           --header <guard_params.h> --state <state.json> [--seed <64hex>]
  finalize --state <state.json> --menu-apk <menu.apk> --hook-so <hook.so>
           --guard-so <libstarryguard.so> --hook-name libxxx_hook.so
           --package <pkg> --pin-out <starry_guard_pin.json>
           [--register-out <register_guard_build.json>]
           [--url https://auth.xgmfyx.cn] [--token <build token>]
           [--key <menu_core_ed25519.key>] [--dev-skip-register]
  finalize --state <state.json> --template-only --guard-so <libstarryguard.so>
           --template-source <StarlightCatalog.java> ...
  verify      --apk <final.apk> [--game-dir <private game dir> | --registered-file <json>]
           [--public-key <core_public_key.json>] [--apksigner <path>] [--release]
  --init-key 生成/读取核心签名密钥并写 guard/core_public_key.json
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import hmac
import io
import json
import os
import secrets
import struct
import subprocess
import sys
import time
import urllib.request
import zipfile
from datetime import datetime, timezone

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_KEY = os.path.normpath(os.path.join(ROOT, '..', '01_tools', 'menu_core_ed25519.key'))
DEFAULT_TOKEN_FILE = os.path.normpath(os.path.join(ROOT, '..', '01_tools', 'guard_build_token.txt'))
PUBLIC_KEY_JSON = os.path.join(ROOT, 'guard', 'core_public_key.json')
DEFAULT_URL = 'https://auth.xgmfyx.cn'
DEFAULT_HOST_CERT = '83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d'
CACHE_VERSION = 2

LABELS = [
    ('CORE_KEY', 'guard-core-build-key-v1'),
    ('SBOX', 'guard-sbox-v1|'),
    ('ROUND', 'guard-round-v1|'),
    ('DEVICE', 'guard-device-v1|'),
    ('CACHE_KEY', 'guard-cache-key-v1|'),
    ('CACHE', 'guard-cache-v1|'),
    ('MAGIC', 'guard-magic-v1'),
    ('PROOF', 'guard-proof-v1|'),
    ('SESSION', 'guard-session-v1|'),
    ('ENC', 'enc|'),
    ('MAC', 'mac|'),
    ('RESP', 'resp'),
]

NATIVE_METHODS = [
    ('CORE_BUILD_ID', 'nativeCoreBuildId'),
    ('CORE_VERSION', 'nativeCoreVersion'),
    ('WATERMARK', 'nativeWatermark'),
    ('VERIFY_CORE', 'nativeVerifyCore'),
    ('SELF_TEST', 'nativeSelfTest'),
    ('BEGIN_HANDSHAKE', 'nativeBeginHandshake'),
    ('ACTIVATE_SESSION', 'nativeActivateSession'),
    ('SIGN_REQUEST', 'nativeSignRequest'),
    ('ENCRYPT_CACHE', 'nativeEncryptCache'),
    ('DECRYPT_CACHE', 'nativeDecryptCache'),
    ('DECRYPT_RESPONSE', 'nativeDecryptResponse'),
]


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while True:
            b = f.read(1 << 20)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical(manifest: dict) -> bytes:
    clean = {k: v for k, v in manifest.items() if k != 'signature'}
    return json.dumps(clean, ensure_ascii=False, sort_keys=True, separators=(',', ':')).encode('utf-8')


def load_private(path: str):
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    if not os.path.exists(path):
        raise SystemExit('核心签名私钥不存在: %s（先执行 --init-key 生成）' % path)
    raw = open(path, encoding='utf-8').read().strip()
    return Ed25519PrivateKey.from_private_bytes(bytes.fromhex(raw))


def load_public(path: str) -> bytes:
    with open(path, encoding='utf-8') as f:
        obj = json.load(f)
    pub = bytes.fromhex(obj['public_key_hex'])
    if len(pub) != 32:
        raise SystemExit('核心公钥长度错误: %s' % path)
    return pub


def init_key(path: str) -> str:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    from cryptography.hazmat.primitives.serialization import Encoding, NoEncryption, PrivateFormat, PublicFormat
    if os.path.exists(path):
        priv = Ed25519PrivateKey.from_private_bytes(bytes.fromhex(open(path, encoding='utf-8').read().strip()))
    else:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        priv = Ed25519PrivateKey.generate()
        with open(path, 'w', encoding='utf-8') as f:
            f.write(priv.private_bytes(Encoding.Raw, PrivateFormat.Raw, NoEncryption()).hex() + '\n')
        try:
            os.chmod(path, 0o600)
        except Exception:
            pass
    pub = priv.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw).hex()
    os.makedirs(os.path.dirname(PUBLIC_KEY_JSON), exist_ok=True)
    with open(PUBLIC_KEY_JSON, 'w', encoding='utf-8') as f:
        json.dump({'public_key_hex': pub, 'algorithm': 'ed25519'}, f, indent=2)
    return pub


def derive_order(seed: bytes) -> list[int]:
    stream = hmac.new(seed, b'guard-layer-order-v1', hashlib.sha256).digest()
    order = list(range(12))
    for i in range(11, 0, -1):
        j = stream[(11 - i) % len(stream)] % (i + 1)
        order[i], order[j] = order[j], order[i]
    return order


def gen_header(core_build_id: str, core_version: str, seed: bytes, watermark: str, pubkey: bytes) -> str:
    mask = hmac.new(seed, b'guard-seed-mask-v1', hashlib.sha256).digest()
    a = bytes(x ^ y for x, y in zip(seed, mask))
    variant = int.from_bytes(seed[:4], 'big')
    wm_tag = hmac.new(seed, b'guard-watermark-v1|' + watermark.encode('utf-8'), hashlib.sha256).digest()[:16]
    order = derive_order(seed)
    order_check = hmac.new(seed, b'guard-order-check-v1', hashlib.sha256).digest()[0]
    label_mask = hmac.new(seed, b'guard-label-mask-v1', hashlib.sha256).digest()

    def arr(name: str, data: bytes, decl: str = 'static const unsigned char') -> str:
        vals = ', '.join('0x%02x' % b for b in data)
        return '%s %s[%d] = {%s};' % (decl, name, len(data), vals)

    lines = [
        '#pragma once',
        '/* Auto-generated by tools/guard_build.py — do not commit secrets from production builds. */',
        '#define GUARD_CORE_BUILD_ID "%s"' % core_build_id,
        '#define GUARD_CORE_VERSION "%s"' % core_version,
        '#define GUARD_PARAMS_VARIANT %dU' % variant,
        '#define GUARD_CACHE_VERSION %d' % CACHE_VERSION,
        '#define GUARD_ORDER_CHECK 0x%02x' % order_check,
        arr('GUARD_SEED_A', a),
        arr('GUARD_SEED_B', mask),
        arr('GUARD_WM_TAG', wm_tag),
        arr('GUARD_CORE_PUBKEY', pubkey),
        '#define GUARD_WATERMARK "%s"' % watermark.replace('"', ''),
        'static const unsigned char GUARD_LAYER_ORDER[12] = {%s};' % ', '.join(str(x) for x in order),
        arr('GUARD_LABEL_MASK', label_mask),
    ]
    for name, raw in LABELS:
        raw_b = raw.encode('utf-8')
        enc = bytes(b ^ label_mask[i % len(label_mask)] for i, b in enumerate(raw_b))
        lines.append('#define GUARD_LBL_%s_LEN %d' % (name, len(raw_b)))
        lines.append(arr('GUARD_LBL_%s' % name, enc))
    lines.append('struct GuardEncLabel { const unsigned char* data; unsigned int len; };')
    lines.append('static const GuardEncLabel GUARD_LABELS[%d] = {%s};' % (
        len(LABELS), ', '.join('{GUARD_LBL_%s, GUARD_LBL_%s_LEN}' % (n, n) for n, _ in LABELS)))
    for i, (key, method) in enumerate(NATIVE_METHODS):
        suffix = hmac.new(seed, ('guard-jni-symbol-v1|' + method).encode('utf-8'), hashlib.sha256).hexdigest()[:8]
        lines.append('#define GUARD_FN_%s guardjn_%s_%s' % (key, method, suffix))
    lines.append('')
    return '\n'.join(lines)


def prepare(args) -> dict:
    seed_hex = (args.seed or '').strip()
    if seed_hex:
        seed = bytes.fromhex(seed_hex)
        if len(seed) != 32:
            raise SystemExit('seed 必须是 32 字节 hex')
    else:
        seed = secrets.token_bytes(32)
    host_cert = (args.host_cert_sha256 or '').strip().lower()
    if len(host_cert) != 64 or any(c not in '0123456789abcdef' for c in host_cert):
        raise SystemExit('host_cert_sha256 必须是 64 位 hex（宿主 APK 签名证书 SHA-256）')
    games = [g.strip() for g in (args.games or '').split(',') if g.strip()]
    if not games:
        raise SystemExit('games 不能为空')
    now = int(time.time())
    stamp = datetime.fromtimestamp(now, timezone.utc).strftime('%Y%m%d%H%M%S')
    core_build_id = 'gcb_%s_%s' % (stamp, seed[:4].hex())
    watermark = 'wm_%s_%s' % (stamp, seed[4:7].hex())
    pubkey = load_public(args.public_key)
    header = gen_header(core_build_id, args.version, seed, watermark, pubkey)
    os.makedirs(os.path.dirname(os.path.abspath(args.header)), exist_ok=True)
    with open(args.header, 'w', encoding='utf-8', newline='\n') as f:
        f.write(header)
    state = {
        'schema': 2,
        'seed': seed.hex(),
        'core_build_id': core_build_id,
        'core_version': args.version,
        'games': games,
        'watermark': watermark,
        'host_certs': [host_cert],
        'build_time': now,
        'params_variant': int.from_bytes(seed[:4], 'big'),
        'layer_order': derive_order(seed),
        'header': os.path.abspath(args.header),
        'verify_key': hmac.new(seed, b'guard-core-build-key-v1', hashlib.sha256).hexdigest(),
        'core_hash': hashlib.sha256(b'guard-core-v1|' + seed).hexdigest(),
    }
    os.makedirs(os.path.dirname(os.path.abspath(args.state)), exist_ok=True)
    with open(args.state, 'w', encoding='utf-8') as f:
        json.dump(state, f, ensure_ascii=False, indent=2)
    return {
        'core_build_id': core_build_id,
        'core_version': args.version,
        'watermark': watermark,
        'params_variant': state['params_variant'],
        'verify_key': state['verify_key'],
        'host_cert_sha256': host_cert,
        'header': state['header'],
        'state': os.path.abspath(args.state),
    }


def register_build(url: str, token: str, payload: dict) -> tuple[bool, str]:
    req = urllib.request.Request(
        url.rstrip('/') + '/v1/admin/native-menu/guard-builds/register',
        data=json.dumps(payload, ensure_ascii=False).encode('utf-8'),
        headers={'Content-Type': 'application/json', 'X-Guard-Build-Token': token},
        method='POST',
    )
    try:
        with urllib.request.urlopen(req, timeout=20) as resp:
            body = resp.read().decode('utf-8', 'replace')
            return resp.status == 200, body
    except Exception as exc:
        msg = str(exc)
        if hasattr(exc, 'read'):
            try:
                msg += ' ' + exc.read().decode('utf-8', 'replace')
            except Exception:
                pass
        return False, msg


def finalize(args) -> dict:
    with open(args.state, encoding='utf-8') as f:
        state = json.load(f)
    seed = bytes.fromhex(state['seed'])
    priv = load_private(args.key)
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
    pub_hex = priv.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw).hex()
    declared = load_public(args.public_key).hex()
    if pub_hex != declared:
        raise SystemExit('签名私钥与 core_public_key.json 不匹配')

    if not os.path.exists(args.guard_so):
        raise SystemExit('guard so 不存在: %s' % args.guard_so)
    guard_sha = sha256_file(args.guard_so)
    guard_size = os.path.getsize(args.guard_so)
    artifacts = {
        'guard.so': {'name': os.path.basename(args.guard_so), 'size': guard_size, 'sha256': guard_sha},
    }
    hook_hash = None
    if args.template_only:
        if not args.template_source or not os.path.exists(args.template_source):
            raise SystemExit('template-only 需要 --template-source 文件')
        template_hash = sha256_file(args.template_source)
        manifest = {
            'schema': 2,
            'core_build_id': state['core_build_id'],
            'core_version': state['core_version'],
            'template_hash': template_hash,
            'guard_hash': guard_sha,
            'games': state['games'],
            'watermark': state['watermark'],
            'build_time': state['build_time'],
            'params_variant': state['params_variant'],
            'host_certs': state['host_certs'],
            'artifacts': artifacts,
        }
    else:
        for p in (args.menu_apk, args.hook_so):
            if not p or not os.path.exists(p):
                raise SystemExit('finalize 缺少输入: %s' % p)
        if not args.hook_name or not args.package:
            raise SystemExit('finalize 需要 --hook-name 与 --package')
        menu_sha = sha256_file(args.menu_apk)
        menu_size = os.path.getsize(args.menu_apk)
        hook_sha = sha256_file(args.hook_so)
        hook_size = os.path.getsize(args.hook_so)
        hook_hash = hook_sha
        artifacts = {
            'menu.apk': {'name': 'menu.apk', 'size': menu_size, 'sha256': menu_sha},
            'hook': {'name': args.hook_name, 'size': hook_size, 'sha256': hook_sha},
            'guard.so': {'name': os.path.basename(args.guard_so), 'size': guard_size, 'sha256': guard_sha},
        }
        manifest = {
            'schema': 2,
            'core_build_id': state['core_build_id'],
            'core_version': state['core_version'],
            'template_hash': menu_sha,
            'guard_hash': guard_sha,
            'hook_hash': hook_sha,
            'games': state['games'],
            'watermark': state['watermark'],
            'build_time': state['build_time'],
            'params_variant': state['params_variant'],
            'host_certs': state['host_certs'],
            'artifacts': artifacts,
        }
    manifest_bytes = canonical(manifest)
    signature = priv.sign(manifest_bytes).hex()
    register_payload = {
        'core_build_id': state['core_build_id'],
        'core_version': state['core_version'],
        'manifest': manifest,
        'signature': signature,
        'core_hash': state['core_hash'],
        'verify_key': state['verify_key'],
        'watermark': state['watermark'],
        'games': state['games'],
    }
    out_dir = os.path.dirname(os.path.abspath(args.state))
    manifest_path = os.path.join(out_dir, 'core_manifest.json')
    with open(manifest_path, 'w', encoding='utf-8') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
    reg_path = args.register_out or os.path.join(out_dir, 'register_guard_build.json')
    os.makedirs(os.path.dirname(os.path.abspath(reg_path)), exist_ok=True)
    with open(reg_path, 'w', encoding='utf-8') as f:
        json.dump(register_payload, f, ensure_ascii=False, indent=2)
    pin_path = args.pin_out
    if not args.template_only:
        if not pin_path:
            raise SystemExit('需要 --pin-out')
        game_id = args.game_id or state['games'][0]
        pin = {
            'schema': 2,
            'game_id': game_id,
            'package': args.package,
            'core_build_id': state['core_build_id'],
            'core_version': state['core_version'],
            'watermark': state['watermark'],
            'manifest_b64': base64.b64encode(manifest_bytes).decode('ascii'),
            'signature': signature,
        }
        os.makedirs(os.path.dirname(os.path.abspath(pin_path)), exist_ok=True)
        with open(pin_path, 'w', encoding='utf-8') as f:
            json.dump(pin, f, ensure_ascii=False, indent=2)
    registered = False
    reg_msg = 'skipped'
    if not args.dev_skip_register:
        token = (args.token or os.environ.get('GUARD_BUILD_TOKEN') or '').strip()
        if not token:
            try:
                token = open(DEFAULT_TOKEN_FILE, encoding='utf-8').read().strip()
            except OSError:
                token = ''
        if not token:
            reg_msg = 'missing build token (GUARD_BUILD_TOKEN / 01_tools/guard_build_token.txt)'
        else:
            registered, reg_msg = register_build(args.url, token, register_payload)
    marker = {
        'core_build_id': state['core_build_id'],
        'registered': bool(registered),
        'message': reg_msg[:2000],
        'url': args.url,
        'at': int(time.time()),
    }
    with open(os.path.join(out_dir, 'registered.json'), 'w', encoding='utf-8') as f:
        json.dump(marker, f, ensure_ascii=False, indent=2)
    print(json.dumps({
        'core_build_id': state['core_build_id'],
        'core_version': state['core_version'],
        'watermark': state['watermark'],
        'manifest': manifest_path,
        'register_payload': reg_path,
        'pin': pin_path,
        'guard_hash': guard_sha,
        'template_hash': manifest['template_hash'],
        'hook_hash': hook_hash,
        'registered': registered,
        'register_message': reg_msg,
    }, ensure_ascii=False, indent=2))
    if not registered and not args.dev_skip_register:
        raise SystemExit('自动登记失败：' + reg_msg[:400])
    if not registered and args.dev_skip_register:
        print('WARN: --dev-skip-register 产物不可作为正式包（verify --release 会拒绝）', file=sys.stderr)
    return register_payload


def _find_eocd(f, size: int) -> int:
    back = min(size, 22 + 65535 + 22)
    f.seek(size - back)
    tail = f.read(back)
    pos = tail.rfind(b'PK\x05\x06')
    while pos >= 0:
        if pos + 22 <= len(tail):
            clen = struct.unpack_from('<H', tail, pos + 20)[0]
            if pos + 22 + clen == len(tail):
                return size - back + pos
        pos = tail.rfind(b'PK\x05\x06', 0, pos)
    raise SystemExit('EOCD not found')


def read_apk_pair(apk_path: str, want_id: bytes) -> bytes | None:
    with open(apk_path, 'rb') as f:
        f.seek(0, 2)
        size = f.tell()
        eocd = _find_eocd(f, size)
        f.seek(eocd + 16)
        cd_off = struct.unpack('<I', f.read(4))[0]
        if cd_off < 24:
            return None
        f.seek(cd_off - 16)
        if f.read(16) != b'APK Sig Block 42':
            return None
        f.seek(cd_off - 24)
        block_size = struct.unpack('<Q', f.read(8))[0]
        start = cd_off - block_size - 8
        if start < 0:
            return None
        f.seek(start + 8)
        body = f.read(block_size - 24)
        p = 0
        while p + 12 <= len(body):
            ln = struct.unpack_from('<Q', body, p)[0]
            if ln < 4 or p + 8 + ln > len(body):
                break
            pid = body[p + 8:p + 12]
            if pid == want_id:
                return body[p + 12:p + 8 + ln]
            p += 8 + ln
    return None


def parse_container(blob: bytes) -> dict:
    if len(blob) < 10 or blob[:4] != b'XGYX':
        raise SystemExit('bad XGYX container magic')
    p = 4
    version, flags = struct.unpack_from('<HH', blob, p); p += 4
    glen = blob[p]; p += 1
    gid = blob[p:p + glen].decode('utf-8'); p += glen
    count = struct.unpack_from('<H', blob, p)[0]; p += 2
    entries = {}
    for _ in range(count):
        et = blob[p]; p += 1
        nl = struct.unpack_from('<H', blob, p)[0]; p += 2
        name = blob[p:p + nl].decode('utf-8'); p += nl
        dl = struct.unpack_from('<I', blob, p)[0]; p += 4
        digest = blob[p:p + 32]; p += 32
        data = blob[p:p + dl]; p += dl
        if hashlib.sha256(data).digest() != digest:
            raise SystemExit('XGYX entry sha256 mismatch: ' + name)
        entries[name] = data
    return {'version': version, 'flags': flags, 'game_id': gid, 'entries': entries}


def run_apksigner(apksigner: str, apk: str, require_no_v3: bool = False) -> str:
    min_sdk = '21'
    try:
        with zipfile.ZipFile(apk) as _z:
            _names = _z.namelist()
        if not any(n.startswith('META-INF/') and n.upper().endswith(('.SF', '.RSA', '.DSA', '.EC')) for n in _names):
            min_sdk = '24'
    except Exception:
        pass
    if os.name == 'nt' and apksigner.lower().endswith('.bat'):
        cmd = '"%s" verify --min-sdk-version %s --verbose --print-certs "%s"' % (apksigner, min_sdk, apk)
        r = subprocess.run(cmd, shell=True, capture_output=True, text=True)
    else:
        r = subprocess.run([apksigner, 'verify', '--min-sdk-version', min_sdk, '--verbose', '--print-certs', apk],
                           capture_output=True, text=True)
    out = (r.stdout or '') + (r.stderr or '')
    if r.returncode != 0 or 'Verifies' not in out or 'Verified using v2 scheme (APK Signature Scheme v2): true' not in out:
        raise SystemExit('apksigner verify failed: ' + out[:2000])
    # 默认仍要求带 v3（其他游戏的既有口径不变）；只有显式要求「与官方底包同形态」时
    # 才断言 v3 必须为 false —— 元气骑士 2026-12-27 三包对照实测：包内带 v3 即被判「非法包体」。
    if require_no_v3:
        if 'Verified using v3 scheme (APK Signature Scheme v3): false' not in out:
            raise SystemExit('v3 scheme must be disabled (official APK is v1+v2 only): ' + out[:2000])
    else:
        if 'Verified using v3 scheme (APK Signature Scheme v3): true' not in out:
            raise SystemExit('apksigner verify failed (v3 expected): ' + out[:2000])
    return out


def verify(args) -> dict:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    pub = load_public(args.public_key)
    out_lines = []
    cargo = read_apk_pair(args.apk, b'PPKD')
    if not cargo:
        cargo = read_apk_pair(args.apk, b'XGYX')
    if not cargo:
        raise SystemExit('PPKD/XGYX signing block pair missing')
    # ACE 保护游戏的 cargo 整包 XOR 混淆（pack --xor）；明文首 4 字节非魔数即先解密
    if cargo[:4] != b'XGYX':
        cargo = bytes(b ^ 0xA5 for b in cargo)
    container = parse_container(cargo)
    entries = container['entries']
    with zipfile.ZipFile(args.apk) as z:
        names = set(z.namelist())
        pin_bytes = entries.get('starry_guard_pin.json')
        if pin_bytes is None:
            if 'assets/starry_guard_pin.json' not in names:
                raise SystemExit('assets/starry_guard_pin.json missing from APK (unsigned/unpinned build?)')
            pin_bytes = z.read('assets/starry_guard_pin.json')
        pin = json.loads(pin_bytes.decode('utf-8'))
        top_guard = z.read('lib/arm64-v8a/libstarryguard.so') if 'lib/arm64-v8a/libstarryguard.so' in names else None
    menu_bytes = entries.get('menu.apk')
    if menu_bytes is None:
        raise SystemExit('XGYX menu.apk missing')
    with zipfile.ZipFile(io.BytesIO(menu_bytes)) as mz:
        inner_guard = mz.read('lib/arm64-v8a/libstarryguard.so')
    if top_guard is not None and inner_guard != top_guard:
        raise SystemExit('menu.apk inner libstarryguard.so != top-level guard.so')
    guard_bytes = top_guard if top_guard is not None else inner_guard
    if pin.get('schema') != 2:
        raise SystemExit('pin schema != 2')
    if args.game_id and pin.get('game_id') != args.game_id:
        raise SystemExit('pin game_id mismatch: %s != %s' % (pin.get('game_id'), args.game_id))
    if args.package and pin.get('package') != args.package:
        raise SystemExit('pin package mismatch: %s != %s' % (pin.get('package'), args.package))
    if container['game_id'] != pin.get('game_id'):
        raise SystemExit('XGYX container game_id mismatch')
    manifest_bytes = base64.b64decode(pin['manifest_b64'])
    sig = bytes.fromhex(pin['signature'])
    try:
        Ed25519PublicKey.from_public_bytes(pub).verify(sig, manifest_bytes)
    except Exception:
        raise SystemExit('CoreManifest Ed25519 signature verification failed')
    manifest = json.loads(manifest_bytes.decode('utf-8'))
    if canonical(manifest) != manifest_bytes:
        raise SystemExit('manifest bytes are not canonical JSON')
    if manifest.get('schema') != 2:
        raise SystemExit('manifest schema != 2')
    core_id = manifest.get('core_build_id')
    if pin.get('core_build_id') != core_id or pin.get('core_version') != manifest.get('core_version') \
            or pin.get('watermark') != manifest.get('watermark'):
        raise SystemExit('pin/manifest identity mismatch')
    if args.game_id and args.game_id not in (manifest.get('games') or []):
        raise SystemExit('game_id not in manifest games')
    if sha256_bytes(guard_bytes) != manifest.get('guard_hash'):
        raise SystemExit('libstarryguard.so sha256 != manifest guard_hash')
    if (core_id or '').encode() not in guard_bytes or (manifest.get('watermark') or '').encode() not in guard_bytes:
        raise SystemExit('guard.so embedding core_build_id/watermark mismatch')
    if sha256_bytes(menu_bytes) != manifest.get('template_hash'):
        raise SystemExit('menu.apk sha256 != manifest template_hash')
    hook_meta = (manifest.get('artifacts') or {}).get('hook') or {}
    hook_name = hook_meta.get('name') or ''
    hook_bytes = entries.get(hook_name)
    if hook_bytes is None:
        raise SystemExit('XGYX hook entry missing: ' + hook_name)
    if sha256_bytes(hook_bytes) != manifest.get('hook_hash') or len(hook_bytes) != hook_meta.get('size'):
        raise SystemExit('hook sha256/size != manifest')
    guard_meta = (manifest.get('artifacts') or {}).get('guard.so') or {}
    if len(guard_bytes) != guard_meta.get('size') or sha256_bytes(guard_bytes) != guard_meta.get('sha256'):
        raise SystemExit('guard.so size mismatch with manifest artifacts')
    if args.apksigner:
        out = run_apksigner(args.apksigner, args.apk, require_no_v3=getattr(args, "no_v3", False))
        signer_cert = ''
        for line in out.splitlines():
            if 'certificate SHA-256 digest:' in line:
                signer_cert = line.split(':', 1)[1].strip().lower()
                break
        if not signer_cert:
            raise SystemExit('cannot parse signer cert sha256 from apksigner')
        host_certs = [str(x).lower() for x in (manifest.get('host_certs') or [])]
        if signer_cert not in host_certs:
            raise SystemExit('APK signer cert %s not in manifest host_certs' % signer_cert)
    else:
        host_certs = []
        signer_cert = ''
    reg_file = args.registered_file
    if not reg_file and args.game_dir:
        reg_file = os.path.join(args.game_dir, 'build', 'guard', 'registered.json')
    if args.release:
        if not reg_file or not os.path.exists(reg_file):
            raise SystemExit('release verify requires registered.json marker')
        reg = json.load(open(reg_file, encoding='utf-8'))
        if not reg.get('registered') or reg.get('core_build_id') != core_id:
            raise SystemExit('release verify failed: CoreBuild not registered or core_build_id mismatch')
    result = {
        'core_build_id': core_id,
        'core_version': manifest.get('core_version'),
        'watermark': manifest.get('watermark'),
        'guard_hash': manifest.get('guard_hash'),
        'template_hash': manifest.get('template_hash'),
        'hook_hash': manifest.get('hook_hash'),
        'host_certs': host_certs,
        'signer_cert': signer_cert,
        'game_id': pin.get('game_id'),
        'menu_apk_entries': len(entries),
    }
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return result


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('command', nargs='?', default='prepare', choices=['prepare', 'finalize', 'verify', 'init-key'])
    ap.add_argument('--init-key', action='store_true')
    ap.add_argument('--private-key', default=DEFAULT_KEY)
    ap.add_argument('--key', default=DEFAULT_KEY)
    ap.add_argument('--public-key', default=PUBLIC_KEY_JSON)
    ap.add_argument('--version', default='1.0.0')
    ap.add_argument('--games', default='starry_self')
    ap.add_argument('--game-id', default='')
    ap.add_argument('--package', default='')
    ap.add_argument('--host-cert-sha256', default=os.environ.get('GUARD_HOST_CERT_SHA256', DEFAULT_HOST_CERT))
    ap.add_argument('--seed', default='')
    ap.add_argument('--header', default='')
    ap.add_argument('--state', default='')
    ap.add_argument('--menu-apk', default='')
    ap.add_argument('--hook-so', default='')
    ap.add_argument('--hook-name', default='')
    ap.add_argument('--guard-so', default='')
    ap.add_argument('--pin-out', default='')
    ap.add_argument('--register-out', default='')
    ap.add_argument('--template-only', action='store_true')
    ap.add_argument('--template-source', default='')
    ap.add_argument('--url', default=DEFAULT_URL)
    ap.add_argument('--token', default='')
    ap.add_argument('--dev-skip-register', action='store_true')
    ap.add_argument('--apk', default='')
    ap.add_argument('--game-dir', default='')
    ap.add_argument('--registered-file', default='')
    ap.add_argument('--apksigner', default=os.environ.get('NIXIANG_APKSIGNER', ''))
    ap.add_argument('--release', action='store_true')
    ap.add_argument('--no-v3', dest='no_v3', action='store_true',
                    help='要求签名不含 v3（与官方底包同形态；ACE 游戏带 v3 会被判非法包体）')
    args = ap.parse_args()
    if args.init_key or args.command == 'init-key':
        pub = init_key(args.private_key)
        print(json.dumps({'public_key_hex': pub, 'private_key_path': args.private_key}, ensure_ascii=False))
        return 0
    if args.command == 'prepare':
        if not args.header or not args.state:
            raise SystemExit('prepare 需要 --header 与 --state')
        print(json.dumps(prepare(args), ensure_ascii=False, indent=2))
        return 0
    if args.command == 'finalize':
        if not args.state:
            raise SystemExit('finalize 需要 --state')
        finalize(args)
        return 0
    if args.command == 'verify':
        if not args.apk:
            raise SystemExit('verify 需要 --apk')
        verify(args)
        return 0
    return 1


if __name__ == '__main__':
    raise SystemExit(main())
