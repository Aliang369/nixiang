#!/usr/bin/env python3
# script-policy: {"purpose":"战双帕弥什 · 调试通道（把命令写进 app 私有目录，读回 out.txt），避免为每次试探重装 APK","inputs":"命令文本","outputs":"设备上的 out.txt 内容","boundary":"只读写 app 自己的 files/zspms 目录，不改游戏数据","evidence":"13_scratch/zspms_ndk/jni/zspms_agent.cpp 命令协议"}
"""战双帕弥什 · 调试通道客户端。

  python zspms_channel.py send "ver"
  python zspms_channel.py send-file cmds.txt
  python zspms_channel.py read [--wait 3]

命令协议见 zspms_agent.cpp：cls / dump / enum / findm / ver
"""
import argparse, os, subprocess, sys, tempfile, time

SERIAL = "emulator-5554"
DIR = "/storage/emulated/0/Android/data/com.kurogame.haru.hero/files/zspms"
CMD = DIR + "/cmd.txt"
OUT = DIR + "/out.txt"


def adb(*args, **kw):
    return subprocess.run(["adb", "-s", SERIAL] + list(args), capture_output=True, text=True, **kw)


def push_text(text):
    fd, tmp = tempfile.mkstemp(suffix=".txt")
    os.close(fd)
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text if text.endswith("\n") else text + "\n")
    adb("shell", "mkdir -p %s" % DIR)
    r = adb("push", tmp, CMD)
    os.unlink(tmp)
    if r.returncode != 0:
        # Android 11+ 限制 adb 直接写 Android/data，退回 root 写
        with open(tmp + ".b", "w", encoding="utf-8", newline="\n") as f:
            f.write(text if text.endswith("\n") else text + "\n")
        adb("push", tmp + ".b", "/data/local/tmp/zspms_cmd.txt")
        adb("shell", "su -c 'mkdir -p %s; cp /data/local/tmp/zspms_cmd.txt %s; chmod 666 %s'" % (DIR, CMD, CMD))
        os.unlink(tmp + ".b")
    return True


def read_out(wait):
    # 等 out.txt 的 mtime 变化
    adb("shell", "su -c 'stat -c %%Y %s 2>/dev/null'" % OUT)
    time.sleep(wait)
    r = adb("shell", "su -c 'cat %s 2>/dev/null'" % OUT)
    return r.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["send", "send-file", "read", "cmd"])
    ap.add_argument("text", nargs="?")
    ap.add_argument("--wait", type=float, default=3.0)
    a = ap.parse_args()
    if a.action == "send":
        push_text(a.text or "")
        print(read_out(a.wait))
    elif a.action == "send-file":
        push_text(open(a.text, encoding="utf-8").read())
        print(read_out(a.wait))
    elif a.action == "read":
        print(read_out(a.wait))
    else:
        push_text(a.text or "")
        print(read_out(a.wait))


if __name__ == "__main__":
    main()
