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

- 背景：深夜蓝紫多层渐变、极光光斑、固定种子星点、行星光环、山形剪影与暗角。
- 玻璃面板：离屏抓取背景并降采样做栈式模糊，叠加玻璃渐变、流光描边、面板极光与闪烁星点；三档玻璃质感（清透 / 标准 / 浓郁）实时切换模糊半径与透光。
- 左侧导航：四个分组（游戏功能、我的账号、菜单设置、使用条款），分组主题色分别为紫、金、青、粉；选中态带渐变底、指示条、外发光与图标主题色。
- 右侧内容：Hero 卡、错误横幅、分组头、卡片网格；宽屏双列、窄屏单列；卡片含开关、滑块、分段选择、输入框、动作按钮与说明卡；按下有扫光与轻微缩放。
- 状态反馈：忙碌回执、成功 Toast、失败错误横幅与 Toast、错误描边、不可用禁用态、二次确认弹窗；10 秒超时按 `TIMEOUT` 处理。
- 减少动效：关闭极光、星点、流光、扫光、悬浮球浮动与过渡动画。
- 响应式：宽度 ≥ 720dp 展开侧栏并双列卡片，否则折叠为图标栏单列；高度 < 560dp 隐藏页脚与副标题；按状态栏 / 导航栏 / 输入法安全区留边。
- 触控目标不小于 44dp。

## 清单与宿主接入

`MenuHost` 提供 `hostInfo()`（能力列表）、`manifest()`、`initialState()`、`account()`、异步 `invoke()`、状态与账号事件监听。能力标识见 `Capabilities`：`state.read`、`state.events`、`action.invoke`、`ui.close`、`settings.persist`。

接入新游戏只需实现一个 `MenuHost` 并提供该游戏的 `MenuManifest`，UI 层不引用任何具体功能项 id；`MenuPreferenceKeys` 是外壳与宿主约定的偏好项 id（玻璃质感、减少动效、档案名称）。

当前 `LocalMenuHost` 的能力与状态如实反映本机条件：已持久化本地配置与界面偏好，连接状态为未连接，账号为未登录；玩法项修改保存到本地配置档案，未连接游戏时不会显示为已生效。

## 验证

- `:menu-model:verifyModel`：清单校验、滑块取整、状态机 revision / 超时 / 并发合并断言。
- `:app:assembleDebug` 与 `:app:assembleRelease` 均构建通过；release 产物使用星光正式密钥签名。
- Android 虚拟机（API 36，1080×2400）上安装 release 包验证：四个分组切换、开关、滑块拖动、分段选择、输入校验失败回执、二次确认取消与确认、恢复默认、减少动效（静止画面像素差为 0）、横屏展开侧栏与双列卡片、不可用项禁用。
- 截图见 `preview/final_*.png`。
