#!/usr/bin/env bash
# 遇见第一阶段硬停门：抓点总结与四项原文证据必须已落盘；不启动星光版。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DOC="$ROOT/10_docs/遇见/技术文档.md"
[ -s "$DOC" ] || { echo "FAIL: missing $DOC" >&2; exit 1; }
check(){ grep -Fq -- "$1" "$DOC" || { echo "FAIL: missing evidence token: $1" >&2; exit 1; }; }
for token in '0x3f2f3c' '0x4a8068' 'PlayerRole::Update' 'HurtInfo' 'slot1 无敌' 'slot2 百倍伤害' 'slot3 无限技能' 'slot4 移动速度' '239dd8c4a0206fd1e3fb60840b182b9fc11583fe5cb1c65e030bbf7c0b4edee6' '0d1ed12283e5bd9b15414b7ef30b192335390da8ad71872baf0506795988d62c' 'd7d4715fc891f343730cddb43f5d9a96e49f432aa42a74a90f0512da68f4d497' '0590c51e67cf2320025379587729450a669551f38a9e4e063763918579140a9d' 'OriginalSignatureApp' 'checkApkFile'; do check "$token"; done
echo 'PASS: 遇见第一阶段抓点总结、四项 Lua 原文哈希、两处原生桩与检测初查已落盘；按约定硬停，等待用户提供官方原版。'
