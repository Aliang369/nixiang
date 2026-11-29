#!/usr/bin/env python3
# 雷霆战机 1.30.5 · 主脚本取出 + XXTEA 解密 + 按 System.register 切模块
#
# 用途：给 verify_patch.js 准备"真实战斗核心源码"，让玩法补丁能在 Node 里
#       对着原封不动的模块代码跑断言（不是靠读文档猜）。
#
# 用法：
#   python3 04_scripts/雷霆战机/ltzj_js_verify/extract_and_split.py \
#       --apk 02_apks/雷霆战机/ltzj_1.30.5_official.apk --out /tmp/ltzj_js
# 产物：
#   <out>/index.js          解密后的主脚本（明文 System.register 全量）
#   <out>/mods/<Module>.ts  每个模块一段，供 harness 逐个 eval
import argparse, os, re, subprocess, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
DECRYPT = os.path.join(ROOT, "04_scripts", "雷霆战机", "ltzj_decrypt_jsc_13005.py")
ENTRY = "assets/assets/main/index.a4fb4.jsc"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    os.makedirs(os.path.join(a.out, "mods"), exist_ok=True)
    raw = os.path.join(a.out, "index.jsc")
    with zipfile.ZipFile(a.apk) as z:
        data = z.read(ENTRY)
    open(raw, "wb").write(data)
    js = os.path.join(a.out, "index.js")
    subprocess.run([sys.executable, DECRYPT, raw, js], check=True)
    src = open(js, encoding="utf-8", errors="surrogateescape").read()
    pat = re.compile(r'System\.register\("chunks:///_virtual/([^"]+)"')
    ms = list(pat.finditer(src))
    if not ms:
        raise SystemExit("no System.register found —— 包版本不对或密钥变了")
    for i, m in enumerate(ms):
        end = ms[i + 1].start() if i + 1 < len(ms) else len(src)
        name = re.sub(r"[^\w.\-]", "_", m.group(1))
        open(os.path.join(a.out, "mods", name), "w", encoding="utf-8",
             errors="surrogateescape").write(src[m.start():end])
    print("modules", len(ms), "->", os.path.join(a.out, "mods"))
    for need in ("EnemyMgr.ts", "Boss.ts", "PlatformMgrBase.ts", "XPlane.ts", "BattleMgr.ts"):
        p = os.path.join(a.out, "mods", need)
        print(("OK  " if os.path.exists(p) else "MISS") + " " + need)


if __name__ == "__main__":
    main()
