# 无限升级 定制版索引

> 本目录只放定制包（非官服正常版 wxsj）的文档、菜单模板与交付清单；官服正常版见上级 `星光版实现与挂点.md`。

| 包 / 线 | 形态 | 文档 |
|---|---|---|
| wxsjdz1（断网版） | 12.10701 / vc1647，包名 `com.xingzuodaoshi.infinityOffline`，16 项 | `wxsjdz1落地_断网版_20261115.md`、`wxsjdz1适配_断网版_对账_20261115.md`、`去卡密_断网版_20261115.md`、`断网版_拆解_20261115.md`、`断网版_core.bundle_DLL判定_20261115.md`、`星空探针_断网版_20261115.md`、`wxsjdz1_menu_template.json` |
| wxsjdz1（定制1 21 槽） | 13.101 / vc1650，19 功能 + 2 分组，注册表路线（`Wxsjdz1New*`，tag `wxsjdz1_new`） | `13101_wxsjdz1_21槽落地_20261120.md`、`正式包裁剪清单_20261120.json` |
| wxsjdz2 | 12.10701 / vc1644，14 项（11 项 + 投掷物/技能伤害/转生无条件） | `wxsjdz2复刻与三功能方案_20261027.md`、`wxsjdz2_menu_template.json`、`清理清单_20261027*.json` |
| vc1637（11.266018） | 15 项星空版 / 16 项屏蔽版；含运行时签名轨与载荷加固 | `v11重建方案_20261026.md`、`签名轨_运行时替换_20261104.md`、`防封开关范围_20261003.md`、`防御加固_vc1637_20261027.md`、`去加固_待办_20261027.md`、`wxsj_vc1637_menu_template.json`、`正式包裁剪清单_{20261003,vc1637_20260929,vc1637_hardened_20261026}.json` |

复用要点（跨版本仍然成立）：

- 功能号与 `authGameId` 必须同形态：wxsjdz1 / wxsjdz2 / wxsj 各自独立，不互相顶替。
- 菜单模板按「模板 JSON 5 字段」规范写，功能项只写真实 `feat_num` 与纯功能名。
- 投掷物 / 技能伤害 / 转生无条件 三项的落点（`SkillAssets::GetBulletAmount`、`get_damage`+`GetSafeDamage`、`LegacyCell` 13 处）在 `wxsjdz2复刻与三功能方案_20261027.md`。
- 断网版依赖第三方包名与删权限的坑（`INTERNET`、硬编码 ini 路径）在 `wxsjdz1*_断网版` 两份文档。
