<!-- GENERATED: 由 04_scripts/_common/gen_state_index.py 生成，禁止手改 -->

# 跨游戏状态索引

> **本文件是生成物**：手工修改会在下次生成时被覆盖（`preflight` 用 `--check` 校验）。
> 真源＝`10_docs/_state/games/*.md` 头部的 frontmatter（`game`/`status`/`updated`/`one_line`）。
> 只放**当前工作集**：`status: active|blocked`（且未超 --stale-days 挂起闸），或近 14 天有更新，最多 50 行。
> 全量索引见 [`archive_index.md`](archive_index.md)（共 143 个游戏），逐个详情见 `games/{游戏}.md`。
> 改状态＝改对应 `games/{游戏}.md` 的 frontmatter，然后跑：`python3 04_scripts/_common/gen_state_index.py`

## 当前工作集

| 游戏 | 最近更新 | 状态与摘要 |
|---|---|---|
| [无限升级](games/无限升级.md) | 2026-12-25 | 🟡 2026-12-25 星光版增量改包：经验倍率滑块 1–1000（只改 native 上限），以模拟器现装星光版为底只换 libstarry_magic.so；同签名覆盖安装 + 预检 PASS_TO_HUMAN；现网热更 2,861,056 未适配走 PINNED，待用户 L3 |
| [武侠挂机录](games/武侠挂机录.md) | 2026-12-25 | ⚠️ 原版实为远程 H5 链接启动器，战斗由服务器结算；纯客户端无法真实实现无敌/秒杀，用户 2026-12-25 要求停止并收尾。 |
| [光阴之外](games/光阴之外.md) | 2026-12-19 | 🟡 1.0.5 TapTap 官方原版：XGYX 签名块 + 薄引导星光版已交付，热更 0.0.0.37 四锚点 splice、TapTap 网页登录、四项功能与放行门控已实机验证 |
| [封神阿拉德](games/封神阿拉德.md) | 2026-12-14 | 🟡 星空版 v1b 已实现并同签名覆盖装机：无敌/无限技能/伤害倍率三项在单人 PvE 经用户实测通过；下一阶段做组队/PvP 门控与收尾 |
| [幻想九霄](games/幻想九霄.md) | 2026-12-09 | 🟡 1.0.212 TapTap 星光版：HotFix.dll 40fc3162，强制走位 4 点 IL 补丁，so d79f0bb9；雷电与小米真机验证通过 |
| [斗破苍穹](games/斗破苍穹.md) | 2026-12-09 | ⚠️ 去卡密已交付并装机（同签包 md5 e328e127…，门禁不再拉起、登录/助手正常）；进服被卖家服务端拒绝（TCP 通、97ms 结束会话），卖家后端 WS 9999 全挂，待卖家确认 |
| [魔法奇录](games/魔法奇录.md) | 2026-12-04 | ⚠️ 2026-12-04 热更后广告系统重写，服务端按自收 start/end 时间差校验广告时长（协议无时间戳），免广告无法用客户端手段绕过；已回退补丁基线，结论见技术文档 §6.1 |
| [战双帕弥什](games/战双帕弥什.md) | 2026-12-03 | 🟡 com.kurogame.haru.hero 4.9.1 TapTap：无敌最终定论=客户端侧不可行（服务端权威全仿真完整战斗，五路线实测证伪：伤害清零/状态拦截/定怪/怪不攻击/生命抬升均 (0)）｜结算弹窗=网络回包触发；全量方法索引→RVA 映射已打通（methodPointers@0xa44e450）｜详见 10_docs/战双帕弥什/弹窗触发链分析.md、结算对账分析.md、功能开发交接.md §16 |
| [模拟三国城](games/模拟三国城.md) | 2026-11-30 | 🟡 1.09 TapTap 星光包：免广告（GDScript 接管 AD_mokuai 信号链）+ 无限铜币/元宝（autoload 反射 GameServer），真机三项实测通过 |
| [无悔华夏4399](games/无悔华夏4399.md) | 2026-11-27 | 🟡 3.8.305 无壳星光包已出并清装，RVA 按 2a1d493e… 重标 40 常量，用户实测 11 项功能全部正常 |
| [笑傲江湖：群侠传](games/笑傲江湖_群侠传.md) | 2026-11-26 | ⚠️ 判停：战斗为服务器权威重放制（客户端只上传指令时间线+randomSeed，服务器用属性快照重放裁决），无敌/秒杀客户端无效，加速无独立价值 ⇒ 不交付功能包，仅留技术结论 |
| [阿比斯少年冒险团](games/阿比斯少年冒险团.md) | 2026-11-21 | 🟡 v2.1 三问题修复已交付并用户实测通过（倍率只对玩家来源生效 / 无敌改为伤害同帧拦截+属性兜底 / 无限技能两桩补开关透传）⇒ 唯一正式包 abssnmxt_2.36_v1.1.apk md5 33551ecb…(1,133,647,158 B) |
| [公主连结](games/公主连结.md) | 2026-12-31 | ✅ bilibili 12.6.1/vc366 新 mod-menu 私有工程 gzlj（ACE 兼容形态：官方字节保真 + classes.dex 等长薄引导 + XGYX 载荷 + Guard v2 构建级随机），两项功能已移植，雷电模拟器-2 装机预检 PASS_TO_HUMAN，用户人工验收通过 |
| [植物大战僵尸2](games/植物大战僵尸2.md) | 2026-12-31 | ✅ 4.3.42（vc1935）TapTap 原版正式版工程 zwdzjs2（game_id=zwdzjs2，显示名 植物大战僵尸2）两功能交付：无限阳光/放置无CD；从 4.3.42 定制版 zwdzjs2-dz 移植；Guard v2 构建级随机，emulator-5556 装机预检 PASS_TO_HUMAN |
| [火力苏打](games/火力苏打.md) | 2026-12-31 | ✅ 1.42.2327580 追踪部位：HitablePoint 解析修复后用户实测正常；已删诊断日志重编干净版并覆盖安装，人工复测全部通过，已收尾交付 |
| [山海幻境](games/山海幻境.md) | 2026-12-30 | ✅ 4.6/vc81 TapTap 新菜单 shhj 已交付：Guard v2 双架构 active（gcb_20261230150208_ef85fbe4），三项功能用户人工实测通过。 |
| [蛮荒大陆](games/蛮荒大陆.md) | 2026-12-30 | ✅ 1.0/vc1 com.hegu.dnf.test（定制 mhdldj）：无限泰拉+无限神月盲盒已交付（新菜单5 tab/Guard v2 新构建/Helper 直购），用户验收通过 |
| [冒险与征途](games/冒险与征途.md) | 2026-12-29 | ✅ TapTap 1.5.9/vc159 新菜单 mxyzt 星光版已交付：四项功能、女枪无人机 _count 指数放大/卡死修复、Guard v2 active；用户人工实测通过 |
| [境界刀鸣私服](games/境界刀鸣私服.md) | 2026-12-29 | ✅ 1.27.174003 私服原版双架构星光版（arm64-v8a + x86_64）已交付：手机 96f0d883 与雷电-2 emulator-5558 均安装加载成功，Guard v2 active（gcb_20261229122354_9b3d429c），三项功能用户人工实测通过。 |
| [蛋壳战机](games/蛋壳战机.md) | 2026-12-29 | ✅ 国服1.7.0(vc77) 收官：新mod-menu私有工程 dkzj、Guard v2 core gcb_20261229140618_0c91227a、四项功能用户终审PASS |
| [跑跑卡丁车](games/跑跑卡丁车.md) | 2026-12-29 | ✅ ppkdc2 道具清单补齐 31 项（官方 TEffectItem/TRandomItemRate 数据，修正 10003 飞碟/10005 水炸弹）；Guard v2 新构建 active、预检 PASS、用户 L3 通过（功能都测试完没有问题），已收尾 |
| [追迹迷城](games/追迹迷城.md) | 2026-12-29 | ✅ 1.0.20261221/vc108501 正式包已交付：Guard/hook/menu 启动预检通过，17/17 挂点成功，五项功能与 TapTap 登录经用户人工验收正常。 |
| [霓虹深渊2](games/霓虹深渊2.md) | 2026-12-29 | ✅ 2026.12.23/vc1042：正式版 nhsy2（12 项）已交付；定制版 nhsy2-dz（4 项：无敌/无限跳/武器升级/解锁全部角色）已交付，Guard v2 新构建，用户验收通过 |
| [元气骑士](games/元气骑士.md) | 2026-12-28 | ✅ 8.9.0 TapTap ACE 兼容星光版已交付：官方字节保真+PPKD 载荷；热更 V14 按 IL 结构扫描内存绕过 SignatureSelfCheck（不绑长度/偏移）；预检 PASS_TO_HUMAN，用户 L3 六功能实测通过 |
| [境界刀鸣](games/境界刀鸣.md) | 2026-12-28 | ✅ 1.43.225036 直装包：三功能 + TapTap 官方签名过检 + 强制网页登录，真机验收通过 |
| [境界刀鸣九游](games/境界刀鸣九游.md) | 2026-12-28 | ✅ 1.45.225098 九游官方版已用新 mod-menu 私有工程 jjdm-jy 构建、Guard v2 active（gcb_20261228151740_ea118b7a）、装 emulator-5558，三项功能用户实测通过并完成收尾。 |
| [异环](games/异环.md) | 2026-12-28 | ✅ 1.6.0 星光版 yh：修复热更库失配（按指纹等待受支持 libUnreal，支持 1.6.0/1.6.8 两版 63 钩）；正式包 md5 715a3c39 / sha256 29a083cd；预检 PASS_TO_HUMAN、六项用户实测通过 |
| [战魂铭人](games/战魂铭人.md) | 2026-12-28 | ✅ 3.9.0（vc20690 / hotfix 3.9.0.2）新菜单星光版已交付：8 功能全部保留、用户实测通过；正式包 1,089,546,202 B（md5 1633cc970da59466252655755fb5dd26），Guard v2 构建级随机 core=gcb_20261227153735_0130051d |
| [魂坠深境](games/魂坠深境.md) | 2026-12-28 | ✅ 1.2.0/vc408 新 mod-menu 私有工程 hzsj 已交付：装机 emulator-5558（异签卸载重装），用户 L3 六项实测通过 |
| [流放地牢](games/流放地牢.md) | 2026-12-27 | ✅ 1.0 TapTap 原版新 mod-menu 私有工程 lfdl：新增秒杀（开启时不叠加伤害倍率、对所有敌方生效），原四项功能保持；Guard v2 新构建 gcb_20261227134847_3c4b3c8f 已登记装机，PASS_TO_HUMAN，用户人工实测全部通过，已交付 |
| [阿瑞斯病毒](games/阿瑞斯病毒.md) | 2026-12-27 | ✅ 2.0.0/vc50 星光版已交付：按文档方法原样复刻，五项功能人工验收通过，Guard v2 新 seed 已登记。 |
| [贪吃蛇无尽大作战](games/贪吃蛇无尽大作战.md) | 2026-12-26 | ✅ 3.56.5 TapTap 原版新菜单星光版 tcswjdzz 已交付：Guard v2、3.58.2 热更 splice、TapTap 网页登录路由与四项功能人工验收全部通过 |
| [东方归言录](games/东方归言录.md) | 2026-12-25 | ✅ 6.6.0/vc92 新菜单 dfgyl 星光版已交付：三项功能、Guard v2 gcb_20261224180747_6bbef21b active、用户人工验收全部正常。 |
| [消消英雄2](games/消消英雄2.md) | 2026-12-25 | ✅ 1.2.29/vc195 新菜单 xxyx2 星光版已交付；三项功能含 1–10x 伤害滑块；Guard v2 最终构建 active；人工验收通过 |
| [遇见](games/遇见.md) | 2026-12-25 | ✅ 2.0.3.0/vc2030 yujian 星光版已交付：四项1:1、Guard v2 gcb_20261224154201_36093a9c active、启动预检 PASS、用户人工验收全部正常；唯一正式包 MD5 0be45da2… / SHA-256 ad2be17e… |
| [伊莫](games/伊莫.md) | 2026-12-24 | ✅ 1.2.0 TapTap 原版新菜单星光版 yimo/ym：Guard v2 构建级随机 12 层、TapTap 内嵌网页登录、Lua 直写 eModel:SetVelocity 移速、六项人工验收通过 |
| [勇士之心](games/勇士之心.md) | 2026-12-24 | ✅ 1.0.7 星光版（XGYX 签名块 + 薄引导）：入口合理化（killer-only appComponentFactory + YszxInitProvider + libsecret 2 处补丁）+ evalString splice + 11 项功能 + 结算上报合理化；唯一正式包 勇士之心_1.0.7_xgyx-releaseSigned.apk md5 57e999ff… |
| [月圆之夜](games/月圆之夜.md) | 2026-12-23 | ✅ 1.6.30.5/vc415 星光版正式交付：1:1 照斌哥包过检测（EasySafe/TapToast/SDK 串全照抄、除 META-INF 外 ZIP 条目与官方一致、pin 走 XGYX 签名块），上报游戏名 月圆之夜，百倍伤害默认 1；用户人工实测三项功能通过 |
| [生存33天](games/生存33天.md) | 2026-12-23 | ✅ TapTap 1.0.26（vc60，热更 222）新 mod-menu sc33 星光版：原五项 + 战斗加速 1–5×，Guard v2 随机构建，用户人工实测全部正常 |
| [白银之城](games/白银之城.md) | 2026-12-23 | ✅ 1.0.0.0/vc52 星光版正式交付：TapTap 网页登录+官方DER签名校验、17 hook/5项功能，Guard v2 构建 gcb_20261223102450_94bca102，用户人工验收通过 |
| [圣翼传说](games/圣翼传说.md) | 2026-12-22 | ✅ 7.8.16 定制1 新菜单 sycs1：9 项功能（新增自动钓鱼、必出稀有鱼与物品）用户实测通过；Guard core gcb_20261222094437_abd32fec active；正式包 md5 8ce549ca…；构建/装机/预检 PASS，已交付收官 |
| [旷野征途](games/旷野征途.md) | 2026-12-22 | ✅ 5.6/vc56 新菜单 kyzt 星光版已交付：7 项功能 + TapTap 登录；Guard v2 构建级随机；更新免疫双 hook；积分补账 + cheatBansEnabled=false 封号放行；用户人工验收通过 |
| [保卫萝卜4](games/保卫萝卜4.md) | 2026-12-21 | ✅ 4399 渠道 1.4.1（com.feiyu.luobo4.m4399）：bwlb4 星光版已交付，唯一正式包 md5 466bdb98… / sha256 3f4a7acb…；Guard gcb_20261220161845_da6eb8d4 active；四项功能与首屏悬浮球用户人工实测通过 |
| [疾风骑士](games/疾风骑士.md) | 2026-12-21 | ✅ 70.0.4 新菜单 jfqs：15 项功能；TapTap 静态改包；XGYX/Guard v2 C 构建已交付，用户人工验收通过 |
| [保卫萝卜1](games/保卫萝卜1.md) | 2026-12-20 | ✅ 2.0.19 星空版 bwlb 已交付：官方原版底包、四项功能用户实测「功能都没问题了」；Guard core gcb_20261220093346_dc123732 active；正式包 md5 a67e57ae… / sha256 ffcdf914…（92064203 B） |
| [保卫萝卜2](games/保卫萝卜2.md) | 2026-12-20 | ✅ 5.2.8 星光版 bwlb2 已交付：唯一正式包 131580587 B，md5 ce296aac…，sha256 52a23e33…；Guard gcb_20261220104737_3aa6babc active；用户人工实测四项通过 |
| [保卫萝卜3](games/保卫萝卜3.md) | 2026-12-20 | ✅ 4399 渠道 6.4.1（com.feiyu.carrot3.m4399）：bwlb3 星光版已交付，唯一正式包 md5 95e1164d… / sha256 c5fafdbb…；Guard gcb_20261220134440_74451f10 active；用户人工实测四项通过 |
| [迷雾大陆](games/迷雾大陆.md) | 2026-12-20 | ✅ 16.0.0 / 热更 80fa3+e70de：新菜单第三套私有工程 mwdl 已交付，七项功能用户 L3「功能都没问题了」，Guard core gcb_20261219125730_a4b50d3c active，正式包 md5 b643f2bf… / sha256 18c04eb2… |
| [弓箭传说2](games/弓箭传说2.md) | 2026-12-17 | ✅ 1.2.0 星光版三功能已交付（game_id=gjcs2） |
| [独奏骑士](games/独奏骑士.md) | 2026-12-17 | ✅ 1.1.782/vc241 星光版交付：新挂点 0x20BC4DC 重定位、L1 与预检 PASS_TO_HUMAN、三项功能用户实测通过；正式包 md5 d70da929… / sha256 bf6dc0ef… |

> ⏸ 4 个 active/blocked 已超 45 天无更新，视为挂起、不进工作集：农场守护者、动物大联盟、虚无之刃、命运（详见 `archive_index.md`）
> ⏸ 1 个近 14 天有更新但超出 50 行上限，只在 `archive_index.md`：黑子的篮球：街头对决

> 本表之外的游戏＝近 14 天无更新、超出 50 行上限或已挂起，全部在 [`archive_index.md`](archive_index.md)。

## 基础设施与经验

- [状态目录规则](games/README.md)
- [基础设施与工作区历史](games/infrastructure.md)
- [挂起与候选经验](pending_experience.md)
- [规范普查（2026-10-27）：规则文档清单/冲突/问题](规范普查_20261027.md)

## 历史来源

- [整理前 current 完整快照](history/current_before_rules_optimization_20260905.md)
- [拆分前完整快照](history/current_before_split_20260920.md)
- [2026-10-27 去重压缩前全文](history/current_before_compact_20261027.md)
