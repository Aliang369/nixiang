# 星光菜单（原生 View 自绘）

Android 原生 View 自绘的 mod 菜单外壳：iOS 玻璃态 + 星光配色，左右结构（左侧五分组导航、右侧内容区），清单数据驱动，宿主协议与 UI 分离。本阶段交付界面、交互状态机与清单模型，不含游戏 hook、注入或改包。

## 工程结构

```text
menu-model/   纯 Java 清单模型与宿主契约（无 Android 依赖）
menu-ui/      Android Library：主题令牌、绘制工具、全部自绘控件与菜单外壳视图
app/          Android 应用外壳：星夜舞台背景、悬浮球、本地宿主与内置正式清单
```

- `menu-model`：`MenuManifest` / `MenuTab` / `MenuSection` / `MenuItem`（TOGGLE / SLIDER / CHOICE / INPUT / ACTION / NOTE）、`MenuState`、`MenuHost`、`MenuStateMachine`（in-flight 合并、revision 单调、超时、输入校验）。
- `menu-ui`：`StarlightBackdropView`、`FloatingOrbView`、`MenuOverlayView`、`MenuPanelView`、`SidebarView`、`SideTabView`、`MenuMainView`、`MenuContentView`、`MenuContentBody`、`FeatureCardView`、`GlassSwitch`、`GlassSlider`、`SegmentedControl`、`GlassButton`、`GlassInput`、`ToastHost`、`ConfirmDialog`、`MenuController`。
- `app`：`MenuShellActivity`、`LocalMenuHost`、`StarlightCatalog`（全部功能文案在 `app/src/main/res/values/strings.xml`）。

## 构建

- 工具链：JDK 17、Gradle 8.13 wrapper、AGP 8.6.0；`compileSdk 35`、`targetSdk 35`、`minSdk 21`。
- 依赖：仅 Android framework API，无 AndroidX、无第三方库、无 WebView、无 Compose。
- 环境变量：`JAVA_HOME` 指向 JDK 17，`ANDROID_HOME` 指向 Android SDK；不写 `local.properties`。

```bash
./gradlew :menu-model:verifyModel
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

`assembleRelease` 开启 R8 混淆与资源裁剪，签名读取顺序：环境变量 `STARRY_KEYSTORE` / `STARRY_KEYSTORE_PASSWORD` / `STARRY_KEY_ALIAS` / `STARRY_KEY_PASSWORD`，其次根目录 `signing.properties`（不入库），最后默认使用 `../01_tools/starry_release.jks`（alias `starry`）。密钥文件不入库。

## 自绘与交互

- 固定设计稿（两套，按屏幕方向选择）：横屏使用 `2400×1080`（20:9，420dpi 的 2.625 设计密度，即 914×411dp）设计画布，右侧两列卡片、单功能项占整行；竖屏使用 `1080×1920`（9:16，限制高度，手机竖屏上下露出背景）设计画布，右侧所有功能项单列整行铺满，左右结构、侧栏、品牌框、Hero、卡片尺寸与横屏保持同一套视觉规范。
- 适配方式：`MenuOverlayView` 按当前屏幕宽高选择横屏或竖屏设计画布，计算 `scale = min(可用宽/设计宽, 可用高/设计高)`（可用区扣除状态栏/导航栏安全区），整块画布等比缩放后在可用区内居中，超出部分露出宿主背景；点击坐标由系统 View 矩阵自动换算，缩放后热区一致。同一方向下所有分辨率只做等比缩放，布局、间距、字号、圆角完全一致。
- 视觉：整套菜单使用统一的半透明磨砂玻璃底：离屏抓取背景并降采样做栈式模糊，再叠加同一套半透明深夜蓝紫底色与轻顶部高光；侧栏、标题栏、内容区共享同一层玻璃，区域之间只用 1px 分隔线切割；标题栏下横线与侧栏右竖线均为两端渐隐的渐变细线，横线左右对齐内容区、竖线上下内缩。
- 玻璃质感三档（清透 / 标准 / 浓郁）调整底色不透明度、模糊半径与描边亮度；动态光效（Tab 选中光晕、卡片扫光、Hero 光晕与扫光）都预留了内边距或裁剪在自身圆角内，不会被左右边界切断。面板外框为连续 1.5dp 圆角描边 + 柔和外发光，并叠加缓慢旋转的流光渐变；开启态卡片和聚焦输入框的描边带轻微呼吸；菜单收起或开启「减少动效」时这些循环动画停止。面板外框在子视图之后绘制，不会被侧栏或主区域盖断。
- 左侧导航（横屏 152dp / 竖屏 142dp 宽，左右各 12dp 可见边距）：顶部为无边框品牌头（logo 40dp + 右侧「星光魔法」与 STARLIGHT GLASS 副标），其下账号状态「未登录」移出为独立整宽状态条，左右与品牌头、Tab 卡片对齐；五个 Tab（游戏功能、创意工坊、我的账号、菜单设置、使用条款）图标与文字并排、无图标底块、无左侧指示条，选中态为分组主题色淡底 + 描边 + 外发光；「创意工坊」当前为预留占位页，后续按具体游戏单独设计扩展内容；底部为「更多游戏」渐变玻璃按钮（logo + 文案 + 右箭头），点击打开 `https://xgmfyx.cn/`。
- 右侧布局：顶部只有主标题 + 正圆描边关闭按钮，没有英文 kicker、副标题和底部页脚；下面是可滚动内容区。
- 内容区（横屏两列卡片、竖屏单列整行）：每个分组内卡片一行两张，等宽均分；非游戏页里分组只有一个功能项时该卡片占满整行；「游戏功能」去掉顶部 Hero 与分类标题，所有功能按清单顺序连续排列，包含开关、滑块、分段选择、输入框与动作按钮等完整控件样式；输入框绑定的保存动作合并在同一张卡片内，按钮位于卡片右上角。内容区左右各留 20dp、卡片间距 12dp，卡片内边距 14dp，卡片不会贴边或被裁；功能项描述固定单行显示，超出省略不换行。卡片不按功能配 icon，左侧不放状态圆点，状态由卡片描边与底色提亮表达；账号/设置/条款仍保留各自 Hero 与分组头。Hero 卡、错误横幅、分组头、卡片均为半透明玻璃底 + 1px 描边（卡片描边内缩半像素，圆角与直边粗细一致）；动作按钮统一固定尺寸胶囊椭圆（主/次按钮等宽等高、同一字号）；选中态按分组主题色提亮；含开关（玻璃胶囊 + 高光球旋钮 + 开启星标）、滑块、分段选择、输入框、动作按钮与说明卡；按下有扫光与轻微缩放；Toast 与确认弹窗同为磨砂玻璃态。
- 状态反馈：成功 Toast、失败错误横幅与 Toast、错误描边、不可用禁用态、二次确认弹窗；操作进行中只禁用控件并展示忙碌态，不显示等待回执文案；10 秒超时按 `TIMEOUT` 处理。
- 连接状态：菜单内不展示任何连接状态板块与刷新连接入口（游戏功能/我的账号中的相关分组与动作均已移除）。
- 减少动效：关闭星点、扫光、悬浮球与过渡动画的动效变化（玻璃底与描边保持静态）。
- 滚动：内容仅通过触摸拖动上下滚动，不绘制无法拖动的假滚动条。
- 背景舞台（玻璃面板之外的宿主背景）：深夜蓝紫多层渐变、极光光斑、固定种子星点、行星光环、山形剪影与暗角。
- 悬浮球：使用 `menu-ui/src/main/res/drawable-nodpi/orb_icon.webp`（与 `mod菜单/starry-mod-menu` 原生菜单 FAB 同一份 176×176 图标），72dp 真实尺寸，按下缩放反馈。
- 应用图标与品牌图标：由桌面 `logo.png` 生成 `mipmap-*` 与自适应图标前景，侧栏品牌框与更多游戏按钮使用同一图标。

## 清单与宿主接入

`MenuHost` 提供 `hostInfo()`（能力列表）、`manifest()`、`initialState()`、`account()`、异步 `invoke()`、状态与账号事件监听。能力标识见 `Capabilities`：`state.read`、`state.events`、`action.invoke`、`ui.close`、`settings.persist`。

接入新游戏只需实现一个 `MenuHost` 并提供该游戏的 `MenuManifest`，UI 层不引用任何具体功能项 id；`MenuPreferenceKeys` 是外壳与宿主约定的偏好项 id（玻璃质感、减少动效、档案名称）。

当前 `LocalMenuHost` 的能力与状态如实反映本机条件：已持久化本地配置与界面偏好，连接状态为未连接，账号为未登录；玩法项修改保存到本地配置档案，未连接游戏时不会显示为已生效。

## 验证

- `:menu-model:verifyModel`：清单校验、滑块取整、状态机 revision / 超时 / 并发合并断言。
- `:app:assembleDebug` 与 `:app:assembleRelease` 均构建通过；release 产物使用星光正式密钥签名。
- Android 虚拟机（API 36）上安装 release 包验证：1080×2400@420 竖屏（竖屏设计 1080×1920，缩放 1.0 后居中、上下露出背景，右侧单列卡片整行、放大显示）、2400×1080@420 横屏（横屏设计 2400×1080，安全区缩放约 0.88，两列卡片、单功能项整行）、960×540@240 小横屏（缩放 0.4，与横屏设计比例一致）；玻璃透出模糊背景、连续外框、品牌框内 logo/星光魔法/未登录标签、更多游戏按钮打开浏览器、四个分组切换、开关、滑块、分段选择、输入校验失败回执、二次确认、恢复默认、减少动效、不可用项禁用、圆形关闭按钮均正常。
- 截图见 `preview/v9_*.png`。
