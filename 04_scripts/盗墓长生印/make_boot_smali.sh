#!/usr/bin/env bash
# 04_scripts/盗墓长生印/make_boot_smali.sh — 由 boot_src 生成 boot_smali（可复现）
set -euo pipefail
NIXIANG="${NIXIANG:-/Users/aliang/Documents/nixiang}"
JH="${JAVA_HOME:-$HOME/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home}"
export JAVA_HOME="$JH"; export PATH="$JH/bin:$PATH"
AJ="$HOME/Library/Android/sdk/platforms/android-35/android.jar"
D8="$HOME/Library/Android/sdk/build-tools/36.0.0/d8"
DIR="$NIXIANG/04_scripts/盗墓长生印"
W="${TMPDIR:-/tmp}/dmcy_boot.$$"
rm -rf "$W"; mkdir -p "$W/cls" "$W/dx"
javac -source 8 -target 8 -cp "$AJ" -d "$W/cls" "$DIR/boot_src/com/starry/boot/Strap.java" 2>/dev/null
"$D8" --min-api 24 --output "$W/dx" "$W/cls/com/starry/boot/"*.class >/dev/null
bash "$NIXIANG/01_tools/smali/baksmali" d "$W/dx/classes.dex" -o "$W/sm" >/dev/null
rm -rf "$DIR/boot_smali/com/starry"
mkdir -p "$DIR/boot_smali"
cp -r "$W/sm/com" "$DIR/boot_smali/"
grep -c "setReadOnly" "$DIR/boot_smali/com/starry/boot/Strap.smali"
rm -rf "$W"
echo "[done] boot_smali updated"
