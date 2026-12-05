#!/usr/bin/env python3
"""Independent static verification for the PVZ2 Starry package."""
import hashlib
import os
import subprocess
import sys
import tempfile
import zipfile


OFFICIAL_SHA = "3a1c2a8429a574573d07eb568753285b3b0be89e339c8fbc41e0c6351bd77986"
LIB_SRC_SHA = "a16dd0b856223b5760f0844231b89b9e9fa4289541daaeb2db9b9160fc542967"
SIGN_MD5 = "490eb8f6e7d146a1763b455ebbcc0fd9"


def fail(msg):
    raise SystemExit("ERROR: " + msg)


def sha_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def entry_hash(zf, name):
    h = hashlib.sha256()
    with zf.open(name) as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    if len(sys.argv) != 5:
        fail("usage: verify_zwdzjs2.py <final.apk> <official.apk> <so> <classes10.dex>")
    apk, base, so, menu_dex = sys.argv[1:]

    if sha_file(base) != OFFICIAL_SHA:
        fail("official base identity mismatch")
    if not os.path.isfile(apk):
        fail("final APK missing")

    changed = {
        "classes.dex",
        "classes7.dex",
        "classes8.dex",
        "AndroidManifest.xml",
        "META-INF/MANIFEST.MF",
    }
    removed = {
        "META-INF/RELKEY.SF",
        "META-INF/RELKEY.RSA",
        "META-INF/MANIFEST.MF",
    }
    added = {
        "classes10.dex",
        "lib/arm64-v8a/libstarry_magic.so",
        "lib/arm64-v8a/libc++_shared.so",
        "META-INF/STARRY.RSA",
        "META-INF/STARRY.SF",
    }

    with zipfile.ZipFile(base) as zb, zipfile.ZipFile(apk) as zo:
        bnames = set(zb.namelist())
        onames = set(zo.namelist())
        unexpected_removed = bnames - onames - removed
        if unexpected_removed:
            fail("unexpected removed entries: " + ", ".join(sorted(unexpected_removed)[:10]))
        unexpected_added = onames - bnames - added
        if unexpected_added:
            fail("unexpected added entries: " + ", ".join(sorted(unexpected_added)[:10]))

        for name in sorted(bnames & onames):
            if name in changed or name in added:
                continue
            if entry_hash(zb, name) != entry_hash(zo, name):
                fail("unexpected changed entry: " + name)

        libsrc = zo.read("lib/arm64-v8a/libSrc.so")
        if sha_bytes(libsrc) != LIB_SRC_SHA:
            fail("libSrc identity changed")
        c7 = zo.read("classes7.dex")
        c8 = zo.read("classes8.dex")
        c0 = zo.read("classes.dex")
        c10 = zo.read("classes10.dex")
        if SIGN_MD5.encode() not in c7:
            fail("TapSignKit fingerprint missing")
        if b"starry-menu:" not in c10:
            fail("menu stamp missing")
        if b"com/starry/magic/StarryInitProvider" not in c10:
            fail("StarryInitProvider missing")
        if b"Lcom/starry/magic/sign/SignSpoof;" in c0 or \
           b"Lcom/starry/magic/sign/SignSpoof;" in c7 or \
           b"Lcom/starry/magic/sign/SignSpoof;" in c8 or \
           b"Lcom/starry/magic/sign/SignSpoof;" in c10:
            fail("SignSpoof reference found")
        if sha_file(menu_dex) != sha_bytes(c10):
            fail("packaged classes10 mismatch")
        if sha_file(so) != sha_bytes(zo.read("lib/arm64-v8a/libstarry_magic.so")):
            fail("packaged libstarry_magic mismatch")

    aapt2 = os.path.expanduser("~/Library/Android/sdk/build-tools/36.0.0/aapt2")
    zipalign = os.path.expanduser("~/Library/Android/sdk/build-tools/36.0.0/zipalign")
    apksigner = os.path.expanduser("~/Library/Android/sdk/build-tools/36.0.0/apksigner")
    badging = subprocess.check_output([aapt2, "dump", "badging", apk], text=True)
    if "package: name='com.popcap.pvz2cthdbk'" not in badging:
        fail("aapt2 package identity mismatch")
    if "versionName='4.3.0'" not in badging or "versionCode='1910'" not in badging:
        fail("version identity mismatch")
    manifest = subprocess.check_output(
        [aapt2, "dump", "xmltree", "--file", "AndroidManifest.xml", apk],
        text=True, errors="replace")
    for needle in (
        "com.starry.magic.StarryInitProvider",
        "com.popcap.pvz2cthdbk.starryinit",
        "com.starry.magic.menu.MenuService",
        "android.permission.FOREGROUND_SERVICE",
    ):
        if needle not in manifest:
            fail("manifest missing " + needle)
    if "androidx.core.app.CoreComponentFactory" not in manifest:
        fail("official appComponentFactory was not preserved")
    if subprocess.run([zipalign, "-c", "-p", "4", apk],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
        fail("zipalign check failed")
    cert = subprocess.check_output([apksigner, "verify", "--print-certs", apk],
                                   text=True, stderr=subprocess.STDOUT)
    if "CN=StarryMagic" not in cert:
        fail("signature is not the Starry key")

    with tempfile.TemporaryDirectory(prefix="zwdzjs2_verify.") as tmp:
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        baksmali = os.path.join(root, "01_tools", "smali", "baksmali")
        with zipfile.ZipFile(apk) as zo:
            for dex_name, cls, out in (
                ("classes.dex", "Lcom/popcap/pvz2cthddev/AndroidGameApp;", "c0"),
                ("classes7.dex", "Lcom/taptap/sdk/kit/internal/utils/TapSignKit;", "c7"),
                ("classes8.dex", "Lcom/taptap/sdk/login/impl/data/model/LoginTypes$Companion;", "c8"),
            ):
                dex = os.path.join(tmp, dex_name)
                with open(dex, "wb") as f:
                    f.write(zo.read(dex_name))
                outdir = os.path.join(tmp, out)
                subprocess.check_call([baksmali, "d", dex, "--classes", cls,
                                       "-o", outdir], stdout=subprocess.DEVNULL)
        c7sm = os.path.join(tmp, "c7/com/taptap/sdk/kit/internal/utils/TapSignKit.smali")
        c8sm = os.path.join(tmp, "c8/com/taptap/sdk/login/impl/data/model/LoginTypes$Companion.smali")
        c0sm = os.path.join(tmp, "c0/com/popcap/pvz2cthddev/AndroidGameApp.smali")
        gameapp = open(c0sm, encoding="utf-8").read()
        start = gameapp.find(".method private Device_ExitApp()V")
        if start < 0:
            fail("Device_ExitApp method missing")
        end = gameapp.find(".end method", start)
        body = gameapp[start:end]
        if "Landroid/os/Process;->killProcess(I)V" in body or \
           "Ljava/lang/System;->exit(I)V" in body or \
           "return-void" not in body:
            fail("Device_ExitApp guard mismatch")
        if SIGN_MD5 not in open(c7sm, encoding="utf-8").read():
            fail("TapSignKit smali body mismatch")
        if "LoginTypes;->WEB" not in open(c8sm, encoding="utf-8").read():
            fail("LoginTypes WEB smali body mismatch")

    print("PASS package=" + apk)
    print("PASS size=" + str(os.path.getsize(apk)))
    print("PASS sha256=" + sha_file(apk))


if __name__ == "__main__":
    main()
