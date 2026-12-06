#!/usr/bin/env python3
"""境界刀鸣 1.43.225036 外科组装（不重建官方 dex / resources.arsc）。

输入全部由参数给出；默认值只指向本机标准位置，便于直接复跑。
输出：08_output/境界刀鸣/境界刀鸣_1.43.225036_三功能_jjdm-releaseSigned.apk
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(os.environ.get("NIXIANG_ROOT", Path(__file__).resolve().parents[3]))
VER = "1.43.225036"
PKG = "com.blade.bd"

HH = {
    "lib/arm64-v8a/libhhld-rt.so": (0x5C270, b"\x00\x01\x3f\xd6", b"\x1f\x20\x03\xd5"),
    "lib/x86_64/libhhld-rt.so": (0x5F99D, b"\xff\x53\x08", b"\x0f\x1f\x00"),
}


def run(cmd):
    print("+", " ".join(str(x) for x in cmd))
    subprocess.run(cmd, check=True)


def make_manifest(base, work, apktool, java):
    work.mkdir(parents=True, exist_ok=True)
    mini = work / "mini_res.apk"
    with zipfile.ZipFile(base) as zin, zipfile.ZipFile(mini, "w") as zout:
        for item in zin.infolist():
            name = item.filename
            if name not in ("AndroidManifest.xml", "resources.arsc", "classes.dex") \
                    and not name.startswith("res/"):
                continue
            info = zipfile.ZipInfo(name, item.date_time)
            info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else item.compress_type
            info.external_attr = item.external_attr
            info.create_system = 3
            info.file_size = item.file_size
            with zin.open(item) as src, zout.open(info, "w") as dst:
                shutil.copyfileobj(src, dst, 4 * 1024 * 1024)

    dec = work / "mini_res_dec"
    if dec.exists():
        shutil.rmtree(dec)
    run([java, "-jar", apktool, "d", "-f", "-s", "-o", dec, mini])
    mf = dec / "AndroidManifest.xml"
    t = mf.read_text(encoding="utf-8")
    assert "com.bytedance.thanos.ThanosApplication" in t, "官方 Application 不是 ThanosApplication"
    assert "com.starry.magic.StarryInitProvider" not in t

    perms = []
    for p in ("SYSTEM_ALERT_WINDOW", "FOREGROUND_SERVICE", "FOREGROUND_SERVICE_SPECIAL_USE"):
        if p not in t:
            perms.append('    <uses-permission android:name="android.permission.%s"/>' % p)
    if perms:
        i = t.find("<uses-permission")
        if i < 0:
            i = t.find("<application")
        t = t[:i] + "\n".join(perms) + "\n" + t[i:]

    prov = """
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s.starryinit"
            android:exported="false" />
""" % PKG
    t = t.replace("</application>", prov + "\n    </application>", 1)
    svc = """
        <service
            android:name="com.starry.magic.menu.MenuService"
            android:enabled="true"
            android:exported="false"
            android:foregroundServiceType="specialUse"
            android:stopWithTask="false">
            <property
                android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"
                android:value="MOD menu overlay" />
        </service>
"""
    t = t.replace("</application>", svc + "\n    </application>", 1)
    mf.write_text(t, encoding="utf-8")

    patched = work / "mf_res.apk"
    run([java, "-jar", apktool, "b", "-f", dec, "-o", patched])
    with zipfile.ZipFile(patched) as z:
        return z.read("AndroidManifest.xml")


def stream_copy(zin, zout, item):
    info = zipfile.ZipInfo(item.filename, item.date_time)
    info.compress_type = zipfile.ZIP_STORED if item.filename == "resources.arsc" else item.compress_type
    info.external_attr = item.external_attr
    info.create_system = 3
    info.file_size = item.file_size
    with zin.open(item) as src, zout.open(info, "w") as dst:
        shutil.copyfileobj(src, dst, 4 * 1024 * 1024)


def assemble(base, starry_apk, so_x86, so_arm, killer_dex, work, mf):
    with zipfile.ZipFile(starry_apk) as sz:
        framework_dex = sz.read("classes.dex")

    extras = {
        "classes15.dex": (framework_dex, zipfile.ZIP_DEFLATED),
        "classes16.dex": (killer_dex.read_bytes(), zipfile.ZIP_DEFLATED),
        "lib/x86_64/libstarry_magic.so": (so_x86.read_bytes(), zipfile.ZIP_STORED),
        "lib/arm64-v8a/libstarry_magic.so": (so_arm.read_bytes(), zipfile.ZIP_STORED),
    }
    skip = set(extras)
    unsigned = work / "unsigned.apk"

    n_hh = 0
    with zipfile.ZipFile(base) as zin, zipfile.ZipFile(unsigned, "w", allowZip64=True) as zout:
        for item in zin.infolist():
            name = item.filename
            if name.startswith("META-INF/"):
                continue
            if name in HH:
                off, old, new = HH[name]
                data = zin.read(item)
                if data[off:off + len(old)] != old:
                    raise SystemExit("hhld patch miss %s @%#x: %s" % (name, off, data[off:off + len(old)].hex()))
                data = data[:off] + new + data[off + len(new):]
                info = zipfile.ZipInfo(name, item.date_time)
                info.compress_type = item.compress_type
                info.external_attr = item.external_attr
                info.create_system = 3
                zout.writestr(info, data)
                n_hh += 1
                print("hhld NOP", name, hex(off))
            elif name == "AndroidManifest.xml":
                info = zipfile.ZipInfo(name, item.date_time)
                info.compress_type = item.compress_type
                info.external_attr = item.external_attr
                info.create_system = 3
                zout.writestr(info, mf)
            elif name in skip:
                continue
            else:
                stream_copy(zin, zout, item)
        for name, (data, ctype) in extras.items():
            info = zipfile.ZipInfo(name, (2026, 12, 6, 0, 0, 0))
            info.compress_type = ctype
            info.create_system = 3
            zout.writestr(info, data)
    assert n_hh == 2, "hhld NOP 只命中 %d/2" % n_hh
    return unsigned


def verify(base, unsigned):
    with zipfile.ZipFile(base) as a, zipfile.ZipFile(unsigned) as b:
        assert hashlib.sha256(a.read("resources.arsc")).hexdigest() \
            == hashlib.sha256(b.read("resources.arsc")).hexdigest(), "arsc changed"
        inj = set(HH) | {"AndroidManifest.xml", "classes15.dex", "classes16.dex",
                         "lib/x86_64/libstarry_magic.so", "lib/arm64-v8a/libstarry_magic.so"}
        n = ok = 0
        for item in a.infolist():
            name = item.filename
            if name.startswith("META-INF/") or name in inj:
                continue
            n += 1
            if hashlib.sha256(a.read(item)).hexdigest() == hashlib.sha256(b.read(name)).hexdigest():
                ok += 1
        assert n == ok, "official entries changed %d/%d" % (ok, n)
        for name, (off, old, new) in HH.items():
            assert b.read(name)[off:off + len(new)] == new, "hhld NOP missing in output"
        names = set(b.namelist())
        for m in ("classes15.dex", "classes16.dex",
                  "lib/x86_64/libstarry_magic.so", "lib/arm64-v8a/libstarry_magic.so"):
            assert m in names, "missing " + m
        print("verify ok: official %d/%d, entries %d" % (ok, n, len(names)))


def sign(unsigned, out, work, zipalign, apksigner, ks, alias, password):
    out.parent.mkdir(parents=True, exist_ok=True)
    aligned = work / "aligned.apk"
    run([zipalign, "-f", "-p", "4", unsigned, aligned])
    run([apksigner, "sign", "--ks", ks, "--ks-key-alias", alias,
         "--ks-pass", "pass:" + password, "--key-pass", "pass:" + password,
         "--out", out, aligned])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", type=Path,
                    default=ROOT / ("02_apks/境界刀鸣/境界刀鸣_%s_taptap_official_from_device.apk" % VER))
    ap.add_argument("--starry-apk", type=Path,
                    default=ROOT / "13_scratch/jjdm_143_build/gradle_out/app/outputs/apk/release/app-release.apk")
    ap.add_argument("--so-x86", type=Path,
                    default=ROOT / "13_scratch/jjdm_143_build/ndk_libs/x86_64/libstarry_magic.so")
    ap.add_argument("--so-arm", type=Path,
                    default=ROOT / "13_scratch/jjdm_143_build/ndk_libs/arm64-v8a/libstarry_magic.so")
    ap.add_argument("--killer-dex", type=Path,
                    default=ROOT / "13_scratch/jjdm_143_build/killer_dex/classes.dex")
    ap.add_argument("--work", type=Path,
                    default=ROOT / "13_scratch/jjdm_143_build/assemble")
    ap.add_argument("--out", type=Path,
                    default=ROOT / ("08_output/境界刀鸣/境界刀鸣_%s_三功能_jjdm-releaseSigned.apk" % VER))
    ap.add_argument("--apktool", default=str(ROOT / "01_tools/apktool/apktool.jar"))
    ap.add_argument("--java", default=os.environ.get("JAVA") or shutil.which("java"))
    ap.add_argument("--build-tools",
                    default=os.environ.get("ANDROID_BUILD_TOOLS", str(
                        Path(os.environ.get("ANDROID_HOME", "")) / "build-tools/35.0.0")))
    ap.add_argument("--ks", default=str(ROOT / "01_tools/starry_release.jks"))
    ap.add_argument("--alias", default="starry")
    ap.add_argument("--ks-pass", default="starry2026")
    args = ap.parse_args()

    for p in (args.base, args.starry_apk, args.so_x86, args.so_arm, args.killer_dex):
        if not p.is_file():
            raise SystemExit("missing input: %s" % p)
    if not args.java:
        raise SystemExit("java not found")
    bt = Path(args.build_tools)
    zipalign = str(bt / "zipalign.exe")
    apksigner = str(bt / "apksigner.bat")

    args.work.mkdir(parents=True, exist_ok=True)
    print("base", args.base, args.base.stat().st_size)
    mf = make_manifest(args.base, args.work, args.apktool, args.java)
    print("manifest", len(mf))
    unsigned = assemble(args.base, args.starry_apk, args.so_x86, args.so_arm,
                        args.killer_dex, args.work, mf)
    print("unsigned", unsigned.stat().st_size)
    verify(args.base, unsigned)
    sign(unsigned, args.out, args.work, zipalign, apksigner,
         args.ks, args.alias, args.ks_pass)
    print("signed", args.out, args.out.stat().st_size)
    print("sha256", hashlib.sha256(args.out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
