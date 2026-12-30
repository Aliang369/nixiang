#!/usr/bin/env python3
"""公主连结 12.6.1 双架构载荷打包：XGYX cargo 含 arm64/x86_64 两套 hook、framework.dex 与 pin；schema2 manifest 记录两套哈希。"""
import argparse
import base64
import hashlib
import io
import json
import os
import sys
import time
import zipfile

GAME_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NIXIANG = os.path.dirname(os.path.dirname(os.path.dirname(GAME_DIR)))
sys.path.insert(0, os.path.join(NIXIANG, "mod-menu", "tools"))
import guard_build as gb
import xgyx_tool as xg

def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-dir", required=True)
    ap.add_argument("--game-id", required=True)
    ap.add_argument("--package", required=True)
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--menu-apk", required=True)
    ap.add_argument("--hook-so-arm64", required=True)
    ap.add_argument("--hook-so-x86", required=True)
    ap.add_argument("--guard-so-arm64", required=True)
    ap.add_argument("--guard-so-x86", required=True)
    ap.add_argument("--framework-dex", required=True)
    ap.add_argument("--cargo-out", required=True)
    ap.add_argument("--pin-out", required=True)
    ap.add_argument("--url", default="https://auth.xgmfyx.cn")
    ap.add_argument("--token", default="")
    ap.add_argument("--key", default=os.path.join(NIXIANG, "01_tools", "menu_core_ed25519.key"))
    ap.add_argument("--dev-skip-register", action="store_true")
    a = ap.parse_args()
    state_path = os.path.join(a.game_dir, "build", "guard", "state.json")
    state = json.load(open(state_path, encoding="utf-8"))
    menu_bytes = open(a.menu_apk, "rb").read()
    hook_arm = open(a.hook_so_arm64, "rb").read()
    hook_x86 = open(a.hook_so_x86, "rb").read()
    guard_arm = open(a.guard_so_arm64, "rb").read()
    guard_x86 = open(a.guard_so_x86, "rb").read()
    fw = open(a.framework_dex, "rb").read()
    with zipfile.ZipFile(a.menu_apk) as mz:
        names = set(mz.namelist())
    for abi, g in (("arm64-v8a", guard_arm), ("x86_64", guard_x86)):
        if ("lib/%s/libstarryguard.so" % abi) not in names:
            raise SystemExit("menu.apk missing guard for " + abi)
    meta = {
        "game_id": a.game_id, "container": "XGYX", "version": 1,
        "built_at": time.strftime("%Y-%m-%d %H:%M:%S"),
        "menu_apk_sha256": hashlib.sha256(menu_bytes).hexdigest(),
        "menu_apk_size": len(menu_bytes),
        "framework_sha256": hashlib.sha256(fw).hexdigest(),
        "framework_size": len(fw),
        "hooks": {
            "arm64-v8a": {"name": "libgzlj_hook-arm64-v8a.so", "sha256": hashlib.sha256(hook_arm).hexdigest(), "size": len(hook_arm)},
            "x86_64": {"name": "libgzlj_hook-x86_64.so", "sha256": hashlib.sha256(hook_x86).hexdigest(), "size": len(hook_x86)},
        },
    }
    meta_bytes = json.dumps(meta, ensure_ascii=False, indent=2).encode("utf-8")
    manifest = {
        "schema": 2,
        "core_build_id": state["core_build_id"],
        "core_version": state["core_version"],
        "template_hash": hashlib.sha256(menu_bytes).hexdigest(),
        "guard_hash": hashlib.sha256(guard_arm).hexdigest(),
        "guard_hashes": {"arm64-v8a": hashlib.sha256(guard_arm).hexdigest(), "x86_64": hashlib.sha256(guard_x86).hexdigest()},
        "hook_hash": hashlib.sha256(hook_arm).hexdigest(),
        "hook_hashes": {"arm64-v8a": hashlib.sha256(hook_arm).hexdigest(), "x86_64": hashlib.sha256(hook_x86).hexdigest()},
        "games": state["games"],
        "watermark": state["watermark"],
        "build_time": state["build_time"],
        "params_variant": state["params_variant"],
        "host_certs": state["host_certs"],
        "artifacts": {
            "menu.apk": {"name": "menu.apk", "size": len(menu_bytes), "sha256": hashlib.sha256(menu_bytes).hexdigest()},
            "hook": {"name": "libgzlj_hook-arm64-v8a.so", "size": len(hook_arm), "sha256": hashlib.sha256(hook_arm).hexdigest()},
            "guard.so": {"name": "libstarryguard-arm64-v8a.so", "size": len(guard_arm), "sha256": hashlib.sha256(guard_arm).hexdigest()},
        },
    }
    manifest_bytes = gb.canonical(manifest)
    priv = gb.load_private(a.key)
    signature = priv.sign(manifest_bytes).hex()
    pin = {
        "schema": 2,
        "game_id": a.game_id,
        "package": a.package,
        "core_build_id": state["core_build_id"],
        "core_version": state["core_version"],
        "watermark": state["watermark"],
        "manifest_b64": base64.b64encode(manifest_bytes).decode("ascii"),
        "signature": signature,
    }
    open(a.pin_out, "w", encoding="utf-8").write(json.dumps(pin, ensure_ascii=False, indent=2))
    out_dir = os.path.join(a.game_dir, "build", "guard")
    json.dump(manifest, open(os.path.join(out_dir, "core_manifest.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=2)
    reg_payload = {
        "core_build_id": state["core_build_id"],
        "core_version": state["core_version"],
        "manifest": manifest,
        "signature": signature,
        "core_hash": state["core_hash"],
        "verify_key": state["verify_key"],
        "watermark": state["watermark"],
        "games": state["games"],
    }
    registered = False
    reg_msg = "skipped"
    if not a.dev_skip_register:
        token = (a.token or os.environ.get("GUARD_BUILD_TOKEN") or "").strip()
        if not token:
            try:
                token = open(os.path.join(NIXIANG, "01_tools", "guard_build_token.txt"), encoding="utf-8").read().strip()
            except OSError:
                token = ""
        if not token:
            reg_msg = "missing build token"
        else:
            registered, reg_msg = gb.register_build(a.url, token, reg_payload)
    marker = {
        "core_build_id": state["core_build_id"],
        "registered": bool(registered),
        "message": reg_msg[:2000],
        "url": a.url,
        "at": int(time.time()),
    }
    json.dump(marker, open(os.path.join(out_dir, "registered.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=2)
    print(json.dumps({"core_build_id": state["core_build_id"], "watermark": state["watermark"], "registered": registered}, ensure_ascii=False))
    if not registered and not a.dev_skip_register:
        raise SystemExit("自动登记失败：" + reg_msg[:400])

    entries = [
        (1, "menu.apk", menu_bytes),
        (2, "libgzlj_hook-arm64-v8a.so", hook_arm),
        (3, "libgzlj_hook-x86_64.so", hook_x86),
        (4, "meta.json", meta_bytes),
        (5, "framework.dex", fw),
        (6, "starry_guard_pin.json", open(a.pin_out, "rb").read()),
    ]
    cargo = xg.pack_container(a.game_id, entries)
    cargo = bytes(b ^ 0xA5 for b in cargo)
    open(a.cargo_out, "wb").write(cargo)
    print("packed", a.cargo_out, len(cargo), "bytes, entries", len(entries))

if __name__ == "__main__":
    main()
