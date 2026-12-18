#!/usr/bin/env python3
"""生成并登记植物大战僵尸2私有 Guard 核心构建（不覆盖模板 guard_params.h / build）。"""
import importlib.util
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ZWDZJS2 = os.path.dirname(HERE)
NIXIANG = os.path.abspath(os.path.join(ZWDZJS2, "..", "..", ".."))
TEMPLATE_TOOLS = os.path.join(NIXIANG, "mod-menu", "tools")
HOST_CERT = "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"

def main():
    spec = importlib.util.spec_from_file_location("guard_build_template", os.path.join(TEMPLATE_TOOLS, "guard_build.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.DEFAULT_HEADER = os.path.join(ZWDZJS2, "host", "src", "main", "cpp", "guard_params.h")
    mod.DEFAULT_OUT = os.path.join(ZWDZJS2, "build", "guard")
    mod.CATALOG = os.path.join(ZWDZJS2, "host", "src", "main", "java", "com", "starry", "menu", "host", "StarlightCatalog.java")
    out = mod.build("1.0.0", ["zwdzjs2"], None, os.path.join(NIXIANG, "01_tools", "menu_core_ed25519.key"), HOST_CERT)
    print(json.dumps(out, ensure_ascii=False, indent=2))
    token_path = os.path.join(NIXIANG, "01_tools", "guard_build_token.txt")
    token = os.environ.get("GUARD_BUILD_TOKEN", "")
    if not token and os.path.exists(token_path):
        token = open(token_path, encoding="utf-8").read().strip()
    if not token:
        raise SystemExit("缺少 GUARD_BUILD_TOKEN / 01_tools/guard_build_token.txt")
    cmd = [sys.executable, os.path.join(TEMPLATE_TOOLS, "register_guard_build.py"),
           "--payload", os.path.join(mod.DEFAULT_OUT, "register_guard_build.json"),
           "--token", token]
    r = subprocess.run(cmd, cwd=NIXIANG)
    if r.returncode != 0:
        raise SystemExit(r.returncode)

if __name__ == "__main__":
    main()
