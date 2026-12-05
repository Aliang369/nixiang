#!/usr/bin/env python3
"""Patch and assemble the two official dex files touched by Tltdk login.

Static patches:
  classes8: com/taptap/sdk/ui/ActivityHandler.authorize -> throw force-web
  classes:  com/game/apkverify/Check.getSignInfo -> official certificate tuple
  classes:  com/game/apkverify/Check.getAPKCharacteristic -> Java equivalent
  classes:  com/quicksdk/utility/k.a(Context) -> official certificate MD5
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
from pathlib import Path


CERT_SUBJECT = "CN=su chao, OU=Avalon, O=Avalon, L=CD, ST=SC, C=CN"
CERT_MD5_UPPER = "33BA733E4873BC1053FDB9AB6CEB8515"
CERT_SHA1_UPPER = "0DF06EBC544B69A6819EB94F705D7792166D06E4"
CHECK_SALT = "526b7295424a894979a5bf5c4a9c3123"


def replace_method(text: str, header: str, body: str, label: str) -> str:
    start = text.find(header)
    if start < 0:
        raise SystemExit(f"缺少方法锚点: {label}: {header}")
    end = text.find(".end method", start)
    if end < 0:
        raise SystemExit(f"方法没有 .end method: {label}")
    end += len(".end method")
    patched = text[:start] + body.rstrip() + text[end:]
    return patched


def check_patched(text: str) -> None:
    if "native getSignInfo" in text or "native getAPKCharacteristic" in text:
        raise SystemExit("Check 仍含目标 native 方法声明")
    for needle in (
        CERT_SUBJECT,
        CERT_MD5_UPPER,
        CERT_SHA1_UPPER,
        CHECK_SALT,
        "getAPKCharacteristic",
    ):
        if needle not in text:
            raise SystemExit(f"Check 补丁回读缺常量/方法: {needle}")
    if text.count("aput-object v2, v0, v1") != 4:
        raise SystemExit("Check.getSignInfo 四元组 aput 次数不是 4")


def assemble(smali_dir: Path, out_dex: Path, smali_jar: Path, java: Path) -> None:
    if out_dex.exists():
        out_dex.unlink()
    cmd = [str(java), "-jar", str(smali_jar), "assemble", "-o", str(out_dex), str(smali_dir)]
    proc = subprocess.run(cmd, text=True, capture_output=True)
    if proc.returncode != 0:
        print(proc.stdout[-4000:])
        print(proc.stderr[-4000:])
        raise SystemExit(f"smali assemble 失败: {smali_dir}")
    if not out_dex.is_file() or out_dex.read_bytes()[:4] != b"dex\n":
        raise SystemExit(f"输出不是合法 dex: {out_dex}")


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoded", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--smali-jar", required=True)
    ap.add_argument("--java", required=True)
    args = ap.parse_args()

    decoded = Path(args.decoded).resolve()
    work = Path(args.work).resolve()
    out_dir = Path(args.out_dir).resolve()
    smali_jar = Path(args.smali_jar).resolve()
    java = Path(args.java).resolve()

    for required in (
        decoded / "smali/com/game/apkverify/Check.smali",
        decoded / "smali/com/quicksdk/utility/k.smali",
        decoded / "smali_classes8/com/taptap/sdk/ui/ActivityHandler.smali",
        smali_jar,
        java,
    ):
        if not required.is_file():
            raise SystemExit(f"缺少输入: {required}")

    if work.exists():
        shutil.rmtree(work)
    out_dir.mkdir(parents=True, exist_ok=True)

    shutil.copytree(decoded / "smali", work / "classes")
    shutil.copytree(decoded / "smali_classes8", work / "classes8")

    activity = work / "classes8/com/taptap/sdk/ui/ActivityHandler.smali"
    text = activity.read_text(encoding="utf-8")
    force_web = """\
.method public authorize(Lcom/taptap/sdk/LoginRequest;)V
    .locals 2
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Ljava/lang/Exception;
        }
    .end annotation

    new-instance v0, Landroid/content/ActivityNotFoundException;

    const-string v1, "starry_force_web_login"

    invoke-direct {v0, v1}, Landroid/content/ActivityNotFoundException;-><init>(Ljava/lang/String;)V

    throw v0
.end method"""
    text = replace_method(
        text,
        ".method public authorize(Lcom/taptap/sdk/LoginRequest;)V",
        force_web,
        "ActivityHandler.authorize",
    )
    activity.write_text(text, encoding="utf-8")

    check = work / "classes/com/game/apkverify/Check.smali"
    text = check.read_text(encoding="utf-8")
    sign_info = f"""\
.method public static getSignInfo(Ljava/lang/Object;)[Ljava/lang/String;
    .locals 3

    const/4 v0, 0x4

    new-array v0, v0, [Ljava/lang/String;

    const/4 v1, 0x0

    const-string v2, "{CERT_SUBJECT}"

    aput-object v2, v0, v1

    const/4 v1, 0x1

    const-string v2, "{CERT_SUBJECT}"

    aput-object v2, v0, v1

    const/4 v1, 0x2

    const-string v2, "{CERT_MD5_UPPER}"

    aput-object v2, v0, v1

    const/4 v1, 0x3

    const-string v2, "{CERT_SHA1_UPPER}"

    aput-object v2, v0, v1

    return-object v0
.end method"""
    characteristic = f"""\
.method public static getAPKCharacteristic(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;
    .locals 4

    invoke-static {{p0}}, Lcom/game/apkverify/Check;->getSignInfo(Ljava/lang/Object;)[Ljava/lang/String;

    move-result-object v0

    const/4 v1, 0x3

    aget-object v0, v0, v1

    new-instance v1, Ljava/lang/StringBuilder;

    invoke-direct {{v1}}, Ljava/lang/StringBuilder;-><init>()V

    invoke-virtual {{v1, v0}}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    invoke-virtual {{v1, p1}}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    const-string v2, "{CHECK_SALT}"

    invoke-virtual {{v1, v2}}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    invoke-virtual {{v1}}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v0

    invoke-static {{v0}}, Lcom/quicksdk/utility/k;->a(Ljava/lang/String;)Ljava/lang/String;

    move-result-object v0

    return-object v0
.end method"""
    text = replace_method(
        text,
        ".method public static native getSignInfo(Ljava/lang/Object;)[Ljava/lang/String;",
        sign_info,
        "Check.getSignInfo",
    )
    text = replace_method(
        text,
        ".method public static native getAPKCharacteristic(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
        characteristic,
        "Check.getAPKCharacteristic",
    )
    check_patched(text)
    check.write_text(text, encoding="utf-8")

    k_file = work / "classes/com/quicksdk/utility/k.smali"
    text = k_file.read_text(encoding="utf-8")
    md5_const = f"""\
.method public static a(Landroid/content/Context;)Ljava/lang/String;
    .locals 1

    const-string v0, "{CERT_MD5_UPPER}"

    return-object v0
.end method"""
    text = replace_method(
        text,
        ".method public static a(Landroid/content/Context;)Ljava/lang/String;",
        md5_const,
        "com.quicksdk.utility.k.a(Context)",
    )
    k_file.write_text(text, encoding="utf-8")

    classes_dex = out_dir / "classes.dex"
    classes8_dex = out_dir / "classes8.dex"
    assemble(work / "classes", classes_dex, smali_jar, java)
    assemble(work / "classes8", classes8_dex, smali_jar, java)

    for p in (classes_dex, classes8_dex):
        if b"starry_force_web_login" in p.read_bytes() and p.name != "classes8.dex":
            raise SystemExit(f"force-web 串落错 dex: {p}")
    for needle in (b"33BA733E4873BC1053FDB9AB6CEB8515", b"0DF06EBC544B69A6819EB94F705D7792166D06E4"):
        if needle not in classes_dex.read_bytes():
            raise SystemExit(f"classes.dex 缺证书常量: {needle!r}")
    if b"starry_force_web_login" not in classes8_dex.read_bytes():
        raise SystemExit("classes8.dex 缺 starry_force_web_login")

    print(f"classes.dex  {classes_dex.stat().st_size} B sha256={digest(classes_dex)}")
    print(f"classes8.dex {classes8_dex.stat().st_size} B sha256={digest(classes8_dex)}")


if __name__ == "__main__":
    main()
