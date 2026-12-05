#!/usr/bin/env python3
"""PVZ2 4.3.0 native self-exit guard patch.

The native frame path invokes AndroidGameApp.Device_ExitApp when startup
validation fails. The official method body is the final finish + SIGKILL +
System.exit sequence, so replace only that method with a no-op.
"""
import os
import sys


def fail(msg):
    raise SystemExit("ERROR: " + msg)


def main():
    if len(sys.argv) != 2:
        fail("usage: patch_zwdzjs2_exit.py <classes_dex_smali_root>")
    root = sys.argv[1]
    path = os.path.join(root, "com/popcap/pvz2cthddev/AndroidGameApp.smali")
    if not os.path.isfile(path):
        fail("missing " + path)

    text = open(path, encoding="utf-8").read()
    signature = ".method private Device_ExitApp()V"
    replacement = """.method private Device_ExitApp()V
    .registers 2

    return-void
.end method"""
    if replacement in text:
        print("[skip] Device_ExitApp already guarded")
        return

    start = text.find(signature)
    if start < 0:
        fail("Device_ExitApp method not found")
    end = text.find(".end method", start)
    if end < 0:
        fail("Device_ExitApp end marker not found")
    end += len(".end method")
    body = text[start:end]
    for needle in (
        "Landroid/os/Process;->killProcess(I)V",
        "Ljava/lang/System;->exit(I)V",
    ):
        if needle not in body:
            fail("method identity changed; missing " + needle)

    with open(path, "w", encoding="utf-8") as f:
        f.write(text[:start] + replacement + text[end:])
    print("[patch] AndroidGameApp.Device_ExitApp -> return-void")


if __name__ == "__main__":
    main()
