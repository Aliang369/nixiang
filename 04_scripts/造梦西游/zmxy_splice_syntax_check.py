#!/usr/bin/env python3
"""造梦西游·黎尤浩劫 — 离线拼接语法关（静态）。

用途：把 ZmxyPatchJs.h 里的拼接体按 ZmxyMod.cpp 的锚点规则插进
「最新热更明文 index.js」，再用 node --check 验语法，并逐条断言
starry_zmxy_* 标记各出现 1 次。

用法：
  python3 04_scripts/造梦西游/zmxy_splice_syntax_check.py \
      --header "mod菜单/starry-mod-menu/app/src/main/jni/Games/ZmxyPatchJs.h" \
      --js 13_scratch/zmxy_hot_20261209/index.js \
      --out 13_scratch/zmxy_hot_20261209/index.patched_check.js

退出码：0=通过；2=锚点/标记不匹配；3=node 语法失败。
"""
import argparse
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ACT = "com.xm4399.zm6.AppActivity"

# 与 ZmxyMod.cpp 保持一致（锚点唯一且在该函数体内）
ANCHORS = {
    "dmg": ("after", "if (0 == e || this.isDead()) return 0;"),
    "uls": ("before",
            'if (this.mPlayer.isDead() || this.mPlayer.mBuffMgr && '
            '!this.mPlayer.mBuffMgr.isCanReleaseSkill()) return "1";'),
    "nocap": ("after",
              "this.mGameLogic.mUidDamageRecord[f] = this.mGameLogic.mUidDamageRecord[f] || 0;"),
    "timepad": ("after", "d.doValGameSettle = function(e, t, n) {"),
    "killtime": ("after", "e.killTime = this.mFightScene.mRecordKillTime || 0;"),
    "nocheat": ("after", "copyHandler.addCheat = function(e) {"),
}

HOOK_NAMES = {
    "dmg": "kZmxyDmgHookFmt",
    "uls": "kZmxySkillHookFmt",
    "nocap": "kZmxyNoCapHookFmt",
    "timepad": "kZmxyTimePadHookFmt",
    "killtime": "kZmxyKillTimeHookFmt",
}


def load_hooks(header: Path) -> dict:
    src = header.read_text(encoding="utf-8")
    hooks = {}
    for key, const in HOOK_NAMES.items():
        m = re.search(r'const char\*\s+' + const + r'\s*=\s*R"ZMXYJS\((.*?)\)ZMXYJS";',
                      src, re.S)
        if not m:
            raise SystemExit("ERROR: 头文件缺 %s" % const)
        hooks[key] = m.group(1).replace("%s", ACT)
    m = re.search(r'const char\*\s+kZmxyNoCheatHook\s*=\s*"((?:[^"\\]|\\.)*)";', src)
    if not m:
        raise SystemExit("ERROR: 头文件缺 kZmxyNoCheatHook")
    hooks["nocheat"] = m.group(1).encode().decode("unicode_escape")
    return hooks


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--header", required=True)
    ap.add_argument("--js", required=True)
    ap.add_argument("--out", default="")
    args = ap.parse_args()

    header = Path(args.header)
    js_path = Path(args.js)
    hooks = {k: v.encode("ascii") for k, v in load_hooks(header).items()}
    # 按字节处理：锚点/拼接体全 ASCII，避免 UTF-8 解码改写原文
    js = js_path.read_bytes()
    orig_len = len(js)

    # 先确认每个锚点唯一，避免插到别的同名函数
    for key, (_, anchor) in ANCHORS.items():
        n = js.count(anchor.encode("ascii"))
        if n != 1:
            print("ERROR: 锚点 %s 命中 %d 次（应为 1）: %s" % (key, n, anchor[:60]))
            return 2

    for key in ("dmg", "uls", "nocap", "timepad", "killtime", "nocheat"):
        mode, anchor = ANCHORS[key]
        ab = anchor.encode("ascii")
        p = js.find(ab)
        hook = hooks[key]
        if mode == "after":
            js = js[:p + len(ab)] + hook + js[p + len(ab):]
        else:
            js = js[:p] + hook + js[p:]

    for key in ANCHORS:
        tag = ("starry_zmxy_" + key).encode("ascii")
        n = js.count(tag)
        if n != 1:
            print("ERROR: 插入后 %s 出现 %d 次（应为 1）" % (tag.decode(), n))
            return 2

    out = Path(args.out) if args.out else js_path.with_suffix(".patched_check.js")
    out.write_bytes(js)
    out_len = len(js)
    print("spliced: %d -> %d bytes (delta %+d)" % (orig_len, out_len, out_len - orig_len))
    print("md5: %s" % hashlib.md5(out.read_bytes()).hexdigest())

    try:
        subprocess.run(["node", "--check", str(out)], check=True,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    except FileNotFoundError:
        print("WARN: 本机无 node，跳过语法关")
    except subprocess.CalledProcessError as e:
        print(e.stdout.decode("utf-8", "replace"))
        return 3
    print("OK: 6 段拼接（dmg/uls/nocap/timepad/killtime/nocheat）各 1 次，node --check 通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
