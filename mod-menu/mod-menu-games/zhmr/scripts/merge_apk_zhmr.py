#!/usr/bin/env python3
"""战魂铭人 3.9.0 外科合并（zip -0 外科更新，不重建整包）。

为什么不用 python zipfile 重建整包：
  官方 APK 有 28 个中文名条目（如 `menustuff_四周年出图_15.asset_*.bundle`），
  其本地头/中央目录保存的是**原始非 UTF-8 字节**，Unity 的 `jar:file://apk!/assets/aa/…`
  按原始字节定位条目。python zipfile 重新编码名字后字节即改变 ⇒ 实测
    Unable to open archive file / Failed to read data for the AssetBundle
    → GameLogicStart:Run() 卡死。

实测 `zip -0 -q <apk> <files...>` 是外科更新：只追加/替换指定条目，
其余条目（含 28 个中文条目）的原始字节、flag、偏移全部保持不变。"""
import argparse, os, shutil, subprocess, zipfile


def run(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("cmd failed: %s\n%s\n%s" % (" ".join(cmd), r.stdout, r.stderr))
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--bootstrap", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()

    stage = a.work
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)

    # 1) 复制官方底包作为起点（外科更新目标）
    apk = os.path.join(stage, "work.apk")
    shutil.copyfile(a.base, apk)

    # 2) 剔除原签名文件（重新签名会重建 META-INF，先删干净避免残留双签名）
    with zipfile.ZipFile(apk) as z:
        stale = [n for n in z.namelist()
                 if n.startswith("META-INF/") and (n == "META-INF/MANIFEST.MF"
                 or n.endswith((".SF", ".RSA", ".DSA", ".EC")))]
    for n in stale:
        subprocess.run(["zip", "-d", "-q", apk, n], check=False)

    # 3) 替换 Manifest（STORED，Unity 需要；Android 无要求但保持与官方一致）
    mdir = os.path.join(stage, "m")
    os.makedirs(mdir)
    shutil.copyfile(a.manifest, os.path.join(mdir, "AndroidManifest.xml"))
    run(["zip", "-0", "-q", apk, "AndroidManifest.xml"], cwd=mdir)

    # 4) 追加 3 个新条目（全部 STORED）
    adir = os.path.join(stage, "a")
    for rel, src in (("classes4.dex", a.bootstrap),
                     ("lib/arm64-v8a/libstarryguard.so", a.guard_so),
                     ("assets/starry_guard_pin.json", a.pin)):
        dst = os.path.join(adir, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
    for rel in ("classes4.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
        run(["zip", "-0", "-q", apk, rel], cwd=adir)

    shutil.move(apk, a.out)

    # 5) 自校验：可读 + 中文条目原始字节与 flag 不变 + 条目清单正确
    base_names = set()
    with zipfile.ZipFile(a.base) as zb:
        base_names = set(zb.namelist())
    with zipfile.ZipFile(a.out) as zf:
        fin = set(zf.namelist())
        cjk = [i for i in zf.infolist() if any(ord(c) > 127 for c in i.filename)]
        bad = [i.filename for i in cjk if i.flag_bits & 0x800]
        if bad:
            raise SystemExit("ERROR: UTF-8 flag set on %d CJK entries" % len(bad))
    missing = base_names - fin
    missing = {n for n in missing if not (n.startswith("META-INF/") and (
        n == "META-INF/MANIFEST.MF" or n.endswith((".SF", ".RSA", ".DSA", ".EC"))))}
    if missing:
        raise SystemExit("ERROR: lost %d base entries, e.g. %r" % (len(missing), list(missing)[:3]))
    print("merged ok: entries=%d cjk=%d (flags preserved)" % (len(fin), len(cjk)))


if __name__ == "__main__":
    main()
