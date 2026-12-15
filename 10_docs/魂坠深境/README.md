# 魂坠深境 — 文档索引

包名：`com.chillyroom.containerofsoul.yw` · 现行 `1.1.8` / vc46
成品：`08_output/魂坠深境/魂坠深境_1.1.8_starry-newmenu-releaseSigned.apk`（949,189,755 B，md5 `6a6be8e6fc11867695d0735da8c6681e`）
源码：`mod菜单/starry-mod-menu/app/src/main/jni/Games/HzsjMod.{h,cpp}`（六功能运行时按名解析，正式包零 hook）
组装：`mod菜单/starry-mod-menu/scripts/surgical_hzsj_1.1.1.sh`
底包：`02_apks/魂坠深境/魂坠深境_1.1.8_taptap_official.apk`（948,212,394 B，md5 `c413bc14…`，勿删）

## 必读

| 文档 | 用途 |
|------|------|
| [版本适配_1.1.8_20261215.md](./版本适配_1.1.8_20261215.md) | 唯一现行技术文档：底包指纹、出包与注入面、静态验证、装机与 L3 |
| [路线锁定.md](./路线锁定.md) | 六功能挂点表与换版本必查三处 |
| [硬约束.md](./硬约束.md) | 当前硬约束 + 技术事实（货币 999、无敌 maxHealth） |
| [hzsj_menu_template.json](./hzsj_menu_template.json) | 后台菜单模板（template_id=hzsj，六项 feat_num 1–5、7） |
| [轮次台账.tsv](./轮次台账.tsv) | 本轮功能实测结果 |
| [正式包裁剪清单_20261215.json](./正式包裁剪清单_20261215.json) | 唯一正式包裁剪留档 |

## 脚本

| 路径 | 用途 |
|------|------|
| `04_scripts/魂坠深境/hzsj_build_dex.sh` | 菜单 dex（javac+R8，版本桩 1.1.8/46；每次从 HEAD 重编） |
| `04_scripts/魂坠深境/hzsj_build_so.sh` | native so（私有 `Android_hzsj.mk`，产物 `libs_hzsj/arm64-v8a/libstarry_magic.so`） |
| `mod菜单/.../scripts/surgical_hzsj_1.1.1.sh` | 出包唯一入口：manifest 注入 + classes3 A 轨改包 + classes5/6 + so/libc++ + 签名对齐 |
