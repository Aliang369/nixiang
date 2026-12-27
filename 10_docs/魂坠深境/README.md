# 魂坠深境 — 文档索引

包名：`com.chillyroom.containerofsoul.yw` · 现行 `1.2.0` / vc408（新 mod-menu 私有工程 hzsj）
成品：`08_output/魂坠深境/魂坠深境_1.2.0_hzsj-releaseSigned.apk`（968,859,387 B，md5 `b4668abdd7ebf6f32a84fdf39f5baf41`）
源码：`mod-menu/mod-menu-games/hzsj/native/HzsjMod.{h,cpp}`（六功能运行时按名解析、正式包零 hook）+ `HzsjEntry.cpp` + `Includes/Il2cppInitGate.h`
组装：`mod-menu/mod-menu-games/hzsj/scripts/assemble_hzsj.sh`
底包：`02_apks/魂坠深境/魂坠深境_1.2.0_taptap_official.apk`（967,640,352 B，md5 `42c1744d…`，勿删）

## 必读

| 文档 | 用途 |
|------|------|
| [版本适配_1.2.0_20261228.md](./版本适配_1.2.0_20261228.md) | 唯一现行技术文档：底包指纹、换版判定、私有工程结构、TapTap 改包法、Guard v2、装机与预检 |
| [路线锁定.md](./路线锁定.md) | 六功能挂点表（1.2.0 实测偏移）、反向判据、换版必查三处 |
| [硬约束.md](./硬约束.md) | 当前硬约束 + 技术事实（货币 999、无敌 maxHealth、就绪门） |
| [hzsj_menu_template.json](./hzsj_menu_template.json) | 后台菜单模板（template_id=hzsj，六项 feat_num 1–5、7） |
| [轮次台账.tsv](./轮次台账.tsv) | 本轮功能实测结果 |
| [正式包裁剪清单_20261228.json](./正式包裁剪清单_20261228.json) | 唯一正式包裁剪留档 |

## 脚本（`04_scripts/魂坠深境/`）

| 路径 | 用途 |
|---|---|
| `fetch_installed_official_hzsj.sh` | 从 emulator-5558 只读拉取 TapTap 官方原版到 02_apks/魂坠深境 |
| `patch_hzsj_manifest_120.py` | binary AndroidManifest 改包：appComponentFactory + HzsjInitProvider |
| `install_hzsj.sh` | 装机（`HZSJ_ALLOW_UNINSTALL=1` 授权异签卸载重装） |
| `hzsj_static_gates.sh` | 正式包静态门禁（Guard/XGYX/代码清洁/模板隔离/pre_install_gate/check_release_apk） |
| `hzsj_runtime_startup.sh` | 装机后运行证据预检（只读 logcat 锚点） |
| `pipeline.json` | 本轮阶段与产物登记 |

## 私有工程（`mod-menu/mod-menu-games/hzsj/`）

`host/`（StarlightCatalog/HzsjMenuHost/HzsjOverlayHost/TapLoginForceWeb + 模板通用 host 同步）、`bootstrap/`（HzsjInitProvider/HzsjPayloadLoader/HzsjResourceContext/HzsjHooks/StarryAppComponentFactory）、`native/`（HzsjMod/HzsjEntry/GameConfig + Includes/Unity/xDL/Dobby）、`scripts/`（patch_hzsj_tap_dex / build_bootstrap / build_payload / build_hook / pack_payload / assemble_hzsj / merge_apk_hzsj / prepare_killer_smali）。
