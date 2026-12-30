import pathlib, shutil, subprocess, sys, tempfile, zipfile
root, base, menu, so, libcxx, apktool, out = map(pathlib.Path, sys.argv[1:])
work = pathlib.Path(tempfile.mkdtemp(prefix="mhdl_dj_"))
_ = apktool  # 兼容管线参数；Manifest 走 stdlib 二进制补丁，避免重编混淆资源
try:
    # 只改写二进制 Manifest；官方 resources.arsc 与其余 ZIP 条目原样透传

    manifest_in = work / "AndroidManifest.xml"
    manifest_out = work / "AndroidManifest.patched.xml"
    with zipfile.ZipFile(base) as zin:
        manifest_in.write_bytes(zin.read("AndroidManifest.xml"))
    subprocess.run([sys.executable, str(root / "04_scripts/蛮荒大陆/mhdl_dj_patch_manifest.py"), str(manifest_in), str(manifest_out)], check=True)
    binary_manifest = manifest_out.read_bytes()
    with zipfile.ZipFile(base) as zin, zipfile.ZipFile(menu) as mz, zipfile.ZipFile(out, "w", allowZip64=True) as zout:
        base_names = set(zin.namelist())
        used = []
        for n in base_names:
            if n.startswith("classes") and n.endswith(".dex"):
                tail = n[7:-4]
                used.append(int(tail) if tail.isdigit() else 1)
        next_idx = max(used or [1]) + 1
        menu_dex = []
        for n in sorted(mz.namelist()):
            if n.startswith("classes") and n.endswith(".dex"): menu_dex.append(mz.read(n))
        replacements = {"AndroidManifest.xml": binary_manifest, "lib/armeabi-v7a/libstarry_magic.so": so.read_bytes(), "lib/armeabi-v7a/libc++_shared.so": libcxx.read_bytes()}
        for item in zin.infolist():
            n = item.filename
            if n.startswith("META-INF/") or n in replacements: continue
            zout.writestr(item, zin.read(item))
        for data in menu_dex:
            name = "classes" + str(next_idx) + ".dex"
            while name in base_names: next_idx += 1; name = "classes" + str(next_idx) + ".dex"
            zout.writestr(name, data, compress_type=zipfile.ZIP_DEFLATED)
            next_idx += 1
        for name, data in replacements.items():
            zout.writestr(name, data, compress_type=zipfile.ZIP_STORED if name == "AndroidManifest.xml" else zipfile.ZIP_DEFLATED)
    print("assembled", out)
finally:
    shutil.rmtree(work, ignore_errors=True)
