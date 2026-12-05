#!/usr/bin/env python3
"""PVZ2 4.3.0 binary Manifest wrapper.

Reuse the validated AXML patcher from the same framework, but bind the package
authority and add FOREGROUND_SERVICE because PVZ2's official Manifest lacks it.
"""
import importlib.util
import os
import sys


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: patch_zwdzjs2_binary_manifest.py <in.xml> <out.xml>")
    here = os.path.dirname(os.path.abspath(__file__))
    helper = os.path.abspath(os.path.join(
        here, "..", "追迹迷城", "patch_zjmc_binary_manifest_v5_minimal.py"))
    spec = importlib.util.spec_from_file_location("pvz2_axml_helper", helper)
    if spec is None or spec.loader is None:
        raise SystemExit("cannot load " + helper)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    mod.PROVIDER_AUTH = "com.popcap.pvz2cthdbk.starryinit"
    mod.PERM_WANTED = [
        "android.permission.SYSTEM_ALERT_WINDOW",
        "android.permission.FOREGROUND_SERVICE",
        "android.permission.FOREGROUND_SERVICE_SPECIAL_USE",
    ]
    mod.main()


if __name__ == "__main__":
    main()
