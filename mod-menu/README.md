# 星光菜单（原生 View 自绘）

Android 原生 View 自绘的 mod 菜单外壳：iOS 玻璃态 + 星光配色，左右结构（左侧四分组导航、右侧内容区），清单数据驱动，宿主协议与 UI 分离。本阶段交付界面、交互状态机与清单模型，不含游戏 hook、注入或改包。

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

- 视觉：整套菜单使用统一的半透明磨砂玻璃底：离屏抓取背景并降采样做栈式模糊，再叠加同一套半透明深夜蓝紫底色与轻顶部高光；侧栏、标题栏、内容区共享同一层玻璃，区域之间只用 1px 分隔线切割。
- 玻璃质感三档（清透 / 标准 / 浓郁）调整底色不透明度、模糊半径与描边亮度；动态光效（Tab 选中光晕、卡片扫光、Hero 光晕与扫光）都预留了内边距或裁剪在自身圆角内，不会被左右边界切断。面板外框为连续 1.5dp 圆角描边 + 柔和外发光，在子视图之后绘制，不会被侧栏或主区域盖断。
- 左侧导航：顶部品牌框内左侧为 logo，右侧上方「星光魔法」、下方账号状态标签（当前未登录，数据来自账号快照）；四个 Tab 图标与文字并排、无图标底块、无左侧指示条，选中态为分组主题色淡底 + 描边 + 外发光；底部为「更多游戏」渐变玻璃按钮（logo + 文案 + 右箭头），点击打开 `https://xgmfyx.cn/`。
- 右侧布局：顶部只有主标题 + 正圆描边关闭按钮，没有英文 kicker、副标题和底部页脚；下面是可滚动内容区。
- 内容区：Hero 卡、错误横幅、分组头、卡片网格，全部为半透明玻璃底 + 1px 描边；选中态按分组主题色提亮；宽屏双列、窄屏单列；含开关、滑块、分段选择、输入框、动作按钮与说明卡；按下有扫光与轻微缩放；Toast 与确认弹窗同为磨砂玻璃态。
- 状态反馈：忙碌回执、成功 Toast、失败错误横幅与 Toast、错误描边、不可用禁用态、二次确认弹窗；10 秒超时按 `TIMEOUT` 处理。
- 减少动效：关闭星点、扫光、悬浮球与过渡动画的动效变化（玻璃底与描边保持静态）。
- 响应式：侧栏宽度按标签与品牌框内容实测计算；矮屏切换紧凑品牌框、紧凑「更多游戏」按钮与 44–56dp 的 Tab 高度；主区域面板高度 < 430dp 切换紧凑标题栏；内容区视口 < 300dp 切换紧凑 Hero；内容宽度 ≥ 560dp 双列卡片，否则单列；面板圆角与边距随横竖屏和高度调整；按状态栏 / 导航栏 / 输入法安全区留边；面板内部空白区域消费点击，只有面板外遮罩点击才收起菜单。
- 滚动：内容仅通过触摸拖动上下滚动，不绘制无法拖动的假滚动条。
- 背景舞台（玻璃面板之外的宿主背景）：深夜蓝紫多层渐变、极光光斑、固定种子星点、行星光环、山形剪影与暗角。
- 悬浮球：使用 `menu-ui/src/main/res/drawable-nodpi/orb_icon.webp`（与 `mod菜单/starry-mod-menu` 原生菜单 FAB 同一份 176×176 图标），72dp，按下缩放反馈。
- 应用图标与品牌图标：由桌面 `logo.png` 生成 `mipmap-*` 与自适应图标前景，侧栏品牌框与更多游戏按钮使用同一图标。
- 触控目标不小于 44dp。

## 清单与宿主接入

`MenuHost` 提供 `hostInfo()`（能力列表）、`manifest()`、`initialState()`、`account()`、异步 `invoke()`、状态与账号事件监听。能力标识见 `Capabilities`：`state.read`、`state.events`、`action.invoke`、`ui.close`、`settings.persist`。

接入新游戏只需实现一个 `MenuHost` 并提供该游戏的 `MenuManifest`，UI 层不引用任何具体功能项 id；`MenuPreferenceKeys` 是外壳与宿主约定的偏好项 id（玻璃质感、减少动效、档案名称）。

当前 `LocalMenuHost` 的能力与状态如实反映本机条件：已持久化本地配置与界面偏好，连接状态为未连接，账号为未登录；玩法项修改保存到本地配置档案，未连接游戏时不会显示为已生效。

## 验证

- `:menu-model:verifyModel`：清单校验、滑块取整、状态机 revision / 超时 / 并发合并断言。
- `:app:assembleDebug` 与 `:app:assembleRelease` 均构建通过；release 产物使用星光正式密钥签名。
- Android 虚拟机（API 36）上安装 release 包验证：1080×2400@420dpi 竖屏、960×540@240dpi 小横屏；四个分组切换、半透明磨砂玻璃透出模糊背景、连续外框、品牌框内 logo/标题/未登录标签、并排 Tab 与 44dp 以上触控目标、更多游戏按钮打开浏览器、侧栏空白点击不误关闭、面板外点击收起、无假滚动条、开关、滑块拖动、分段选择、输入校验失败回执、二次确认取消与确认、恢复默认、减少动效、横屏双列卡片、不可用项禁用、圆形关闭按钮。
- 截图见 `preview/v4_*.png`。
