#!/usr/bin/env python3
"""境界刀鸣私服私有 Guard v2 正式包校验：与公共 guard_build.py verify 同逻辑，只把 guard 条目改为 lib/x86_64/libstarryguard.so（不改公共工具）。"""
import argparse
import base64
import hashlib
import io
import json
import os
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NIXIANG = os.path.dirname(os.path.dirname(os.path.dirname(ROOT)))
sys.path.insert(0, os.path.join(NIXIANG, "mod-menu", "tools"))
import guard_build as gb

GUARD_ENTRIES = ["lib/arm64-v8a/libstarryguard.so", "lib/x86_64/libstarryguard.so"]
GUARD_ABIS = ["arm64-v8a", "x86_64"]

def run_apksigner(apksigner: str, apk: str) -> str:
    min_sdk = "21"
    if os.name == "nt" and apksigner.lower().endswith(".bat"):
        cmd = '"%s" verify --min-sdk-version %s --verbose --print-certs "%s"' % (apksigner, min_sdk, apk)
        r = subprocess.run(cmd, shell=True, capture_output=True, text=True)
    else:
        r = subprocess.run([apksigner, "verify", "--min-sdk-version", min_sdk, "--verbose", "--print-certs", apk], capture_output=True, text=True)
    out = (r.stdout or "") + (r.stderr or "")
    if r.returncode != 0 or "Verifies" not in out or "Verified using v2 scheme (APK Signature Scheme v2): true" not in out:
        raise SystemExit("apksigner verify failed: " + out[:2000])
    if "Verified using v3 scheme (APK Signature Scheme v3): true" not in out:
        raise SystemExit("apksigner verify failed (v3 expected): " + out[:2000])
    return out

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", required=True)
    ap.add_argument("--game-dir", required=True)
    ap.add_argument("--game-id", required=True)
    ap.add_argument("--package", required=True)
    ap.add_argument("--apksigner", required=True)
    ap.add_argument("--release", action="store_true")
    a = ap.parse_args()
    pub = gb.load_public(gb.PUBLIC_KEY_JSON)
    cargo = gb.read_apk_pair(a.apk, b"XGYX")
    if not cargo:
        raise SystemExit("XGYX signing block pair missing")
    if cargo[:4] != b"XGYX":
        cargo = bytes(b ^ 0xA5 for b in cargo)
    container = gb.parse_container(cargo)
    entries = container["entries"]
    with zipfile.ZipFile(a.apk) as z:
        names = set(z.namelist())
        pin_bytes = entries.get("starry_guard_pin.json")
        if pin_bytes is None:
            if "assets/starry_guard_pin.json" not in names:
                raise SystemExit("assets/starry_guard_pin.json missing from APK")
            pin_bytes = z.read("assets/starry_guard_pin.json")
        pin = json.loads(pin_bytes.decode("utf-8"))
        top_guards = {e: z.read(e) for e in GUARD_ENTRIES if e in names}
    menu_bytes = entries.get("menu.apk")
    if menu_bytes is None:
        raise SystemExit("XGYX menu.apk missing")
    with zipfile.ZipFile(io.BytesIO(menu_bytes)) as mz:
        inner_guards = {e: mz.read(e) for e in GUARD_ENTRIES if e in mz.namelist()}
    if not inner_guards:
        raise SystemExit("menu.apk missing libstarryguard.so")
    for abi in GUARD_ABIS:
        ge = "lib/%s/libstarryguard.so" % abi
        if ge not in top_guards: raise SystemExit("top-level guard.so missing for " + abi)
        if ge not in inner_guards: raise SystemExit("menu.apk inner guard.so missing for " + abi)
    for e, b in top_guards.items():
        if inner_guards.get(e) != b:
            raise SystemExit("menu.apk inner libstarryguard.so != top-level guard.so: " + e)
    guard_entries = top_guards if top_guards else inner_guards
    guard_bytes = guard_entries["lib/arm64-v8a/libstarryguard.so"]
    if pin.get("schema") != 2:
        raise SystemExit("pin schema != 2")
    if pin.get("game_id") != a.game_id:
        raise SystemExit("pin game_id mismatch")
    if pin.get("package") != a.package:
        raise SystemExit("pin package mismatch")
    if container["game_id"] != pin.get("game_id"):
        raise SystemExit("XGYX container game_id mismatch")
    manifest_bytes = base64.b64decode(pin["manifest_b64"])
    sig = bytes.fromhex(pin["signature"])
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    try:
        Ed25519PublicKey.from_public_bytes(pub).verify(sig, manifest_bytes)
    except Exception:
        raise SystemExit("CoreManifest Ed25519 signature verification failed")
    manifest = json.loads(manifest_bytes.decode("utf-8"))
    if gb.canonical(manifest) != manifest_bytes:
        raise SystemExit("manifest bytes are not canonical JSON")
    if manifest.get("schema") != 2:
        raise SystemExit("manifest schema != 2")
    core_id = manifest.get("core_build_id")
    if pin.get("core_build_id") != core_id or pin.get("core_version") != manifest.get("core_version") \
            or pin.get("watermark") != manifest.get("watermark"):
        raise SystemExit("pin/manifest identity mismatch")
    if a.game_id not in (manifest.get("games") or []):
        raise SystemExit("game_id not in manifest games")
    guard_hashes = manifest.get("guard_hashes")
    if guard_hashes:
        for abi in GUARD_ABIS:
            entry = "lib/%s/libstarryguard.so" % abi
            if entry not in guard_entries: raise SystemExit("guard entry missing for " + abi)
            if gb.sha256_bytes(guard_entries[entry]) != guard_hashes.get(abi):
                raise SystemExit("libstarryguard.so sha256 != manifest guard_hashes for " + abi)
    elif gb.sha256_bytes(guard_bytes) != manifest.get("guard_hash"):
        raise SystemExit("libstarryguard.so sha256 != manifest guard_hash")
    for entry, b in guard_entries.items():
        if (core_id or "").encode() not in b or (manifest.get("watermark") or "").encode() not in b:
            raise SystemExit("guard.so embedding core_build_id/watermark mismatch: " + entry)
    if gb.sha256_bytes(menu_bytes) != manifest.get("template_hash"):
        raise SystemExit("menu.apk sha256 != manifest template_hash")
    artifacts = manifest.get("artifacts") or {}
    hook_hashes = manifest.get("hook_hashes") or {}
    for abi in GUARD_ABIS:
        hook_name = "libshhj_hook-%s.so" % abi
        hook_bytes = entries.get(hook_name)
        if hook_bytes is None: raise SystemExit("XGYX hook entry missing: " + hook_name)
        if gb.sha256_bytes(hook_bytes) != hook_hashes.get(abi):
            raise SystemExit("hook hash missing/mismatch for " + abi)
    hooks = artifacts.get("hooks") or []
    if hooks:
        for hm in hooks:
            abi = hm.get("abi") or ""
            hook_name = hm.get("name") or ""
            hook_bytes = entries.get(hook_name)
            if hook_bytes is None:
                raise SystemExit("XGYX hook entry missing: " + hook_name)
            if gb.sha256_bytes(hook_bytes) != hm.get("sha256") or len(hook_bytes) != hm.get("size"):
                raise SystemExit("hook sha256/size != manifest for " + abi)
            if gb.sha256_bytes(hook_bytes) != (manifest.get("hook_hashes") or {}).get(abi, ""):
                raise SystemExit("hook hash mismatch for " + abi)
    else:
        hook_meta = artifacts.get("hook") or {}
        hook_name = hook_meta.get("name") or ""
        hook_bytes = entries.get(hook_name)
        if hook_bytes is None:
            raise SystemExit("XGYX hook entry missing: " + hook_name)
        if gb.sha256_bytes(hook_bytes) != manifest.get("hook_hash") or len(hook_bytes) != hook_meta.get("size"):
            raise SystemExit("hook sha256/size != manifest")
    guards = artifacts.get("guards") or []
    if guards:
        if sorted(g.get("abi") for g in guards) != sorted(GUARD_ABIS):
            raise SystemExit("guard artifact ABI list mismatch")
        for gm in guards:
            abi = gm.get("abi")
            entry = "lib/%s/libstarryguard.so" % abi
            b = guard_entries.get(entry)
            if b is None or len(b) != gm.get("size") or gb.sha256_bytes(b) != gm.get("sha256"):
                raise SystemExit("guard artifact size/sha256 mismatch for " + str(abi))
    else:
        guard_meta = artifacts.get("guard.so") or {}
        if len(guard_bytes) != guard_meta.get("size") or gb.sha256_bytes(guard_bytes) != guard_meta.get("sha256"):
            raise SystemExit("guard.so size mismatch with manifest artifacts")
    out = run_apksigner(a.apksigner, a.apk)
    signer_cert = ""
    for line in out.splitlines():
        if "certificate SHA-256 digest:" in line:
            signer_cert = line.split(":", 1)[1].strip().lower()
            break
    if not signer_cert:
        raise SystemExit("cannot parse signer cert sha256 from apksigner")
    host_certs = [str(x).lower() for x in (manifest.get("host_certs") or [])]
    if signer_cert not in host_certs:
        raise SystemExit("APK signer cert %s not in manifest host_certs" % signer_cert)
    reg_file = os.path.join(a.game_dir, "build", "guard", "registered.json")
    if a.release:
        if not os.path.exists(reg_file):
            raise SystemExit("release verify requires registered.json marker")
        reg = json.load(open(reg_file, encoding="utf-8"))
        if not reg.get("registered") or reg.get("core_build_id") != core_id:
            raise SystemExit("release verify failed: CoreBuild not registered or core_build_id mismatch")
    result = {
        "core_build_id": core_id,
        "core_version": manifest.get("core_version"),
        "watermark": manifest.get("watermark"),
        "guard_hash": manifest.get("guard_hash"),
        "template_hash": manifest.get("template_hash"),
        "hook_hash": manifest.get("hook_hash"),
        "host_certs": host_certs,
        "signer_cert": signer_cert,
        "game_id": pin.get("game_id"),
        "guard_entries": sorted(guard_entries),
        "guard_hashes": manifest.get("guard_hashes"),
        "hook_hashes": manifest.get("hook_hashes"),
        "menu_apk_entries": len(entries),
    }
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
