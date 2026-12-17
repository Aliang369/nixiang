# 星光菜单（原生 View 自绘）

Android 原生 View 自绘的 mod 菜单外壳：iOS 玻璃态 + 星光配色，左右结构（左侧五分组导航、右侧内容区），清单数据驱动，宿主协议与 UI 分离。本阶段交付界面、交互状态机与清单模型，不含游戏 hook、注入或改包。

## 工程结构

```text
menu-model/   纯 Java 清单模型与宿主契约（无 Android 依赖）
menu-ui/      Android Library：主题令牌、绘制工具、全部自绘控件与菜单外壳视图
app/          Android 应用外壳：星夜舞台背景、悬浮球、本地宿主与内置正式清单
```

- `menu-model`：`MenuManifest` / `MenuTab` / `MenuSection` / `MenuItem`（TOGGLE / SLIDER / CHOICE / INPUT / ACTION / NOTE）、`MenuState`、`MenuHost`、`AccountGateway` / `AccountResult` / `AccountRules`、`MenuStateMachine`（in-flight 合并、revision 单调、超时、输入校验）。
- `menu-ui`：`StarlightBackdropView`、`FloatingOrbView`、`MenuOverlayView`、`MenuPanelView`、`SidebarView`、`SideTabView`、`MenuMainView`、`MenuContentView`、`MenuContentBody`、`AccountPageView`、`AuthDialog`、`SettingsPageView`、`FeatureCardView`、`GlassSwitch`、`GlassSlider`、`SegmentedControl`、`GlassButton`、`GlassInput`、`ToastHost`、`ConfirmDialog`、`MenuController`。
- `app`：`MenuShellActivity`（含摇一摇恢复）、`LocalMenuHost`、`LocalAccountGateway`、`StarlightCatalog`（全部功能文案在 `app/src/main/res/values/strings.xml`）。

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

- 固定设计稿（两套，按屏幕方向选择）：横屏使用 `2400×1080`（20:9，420dpi 的 2.625 设计密度，即 914×411dp）设计画布，右侧两列卡片、单功能项占整行；竖屏使用 `1080×1920`（9:16，限制高度，手机竖屏上下露出背景）设计画布，右侧所有功能项单列整行铺满，左右结构、侧栏、品牌框、卡片尺寸与横屏保持同一套视觉规范。
- 适配方式：`MenuOverlayView` 按当前屏幕宽高选择横屏或竖屏设计画布，计算 `scale = min(可用宽/设计宽, 可用高/设计高)`（可用区扣除状态栏/导航栏安全区），整块画布等比缩放后在可用区内居中，超出部分露出宿主背景；点击坐标由系统 View 矩阵自动换算，缩放后热区一致。同一方向下所有分辨率只做等比缩放，布局、间距、字号、圆角完全一致。
- 视觉：整套菜单使用统一的半透明磨砂玻璃底：离屏抓取背景并降采样做栈式模糊，再叠加同一套半透明深夜蓝紫底色与轻顶部高光；侧栏、标题栏、内容区共享同一层玻璃，区域之间只用 1px 分隔线切割；标题栏下横线与侧栏右竖线均为两端渐隐的渐变细线，横线左右对齐内容区、竖线上下内缩。
- 玻璃底固定使用同一档：底色不透明度 0.80、模糊半径 18dp、降采样 8×；动态光效（Tab 选中光晕、卡片扫光）都预留了内边距或裁剪在自身圆角内，不会被左右边界切断。面板外框为连续 1.5dp 圆角描边 + 柔和外发光，并叠加缓慢旋转的流光渐变；开启态卡片和聚焦输入框的描边带轻微呼吸；面板收起后循环动画停止。面板外框在子视图之后绘制，不会被侧栏或主区域盖断。
- 左侧导航（横屏 152dp / 竖屏 142dp 宽，左右各 12dp 可见边距）：顶部为无边框品牌头（logo 40dp + 右侧「星光魔法」与 STARLIGHT GLASS 副标），其下账号状态「未登录」移出为独立整宽状态条，左右与品牌头、Tab 卡片对齐；五个 Tab（游戏功能、创意工坊、我的账号、菜单设置、使用条款）图标与文字并排、无图标底块、无左侧指示条，选中态为分组主题色淡底 + 描边 + 外发光；「创意工坊」当前为预留占位页，后续按具体游戏单独设计扩展内容；底部为「更多游戏」渐变玻璃按钮（logo + 文案 + 右箭头），点击打开 `https://xgmfyx.cn/`。
- 右侧布局：顶部只有主标题 + 正圆描边关闭按钮，没有英文 kicker、副标题和底部页脚；下面是可滚动内容区。
- 内容区（横屏两列卡片、竖屏单列整行）：每个分组内卡片一行两张，等宽均分；分组只有一个功能项时该卡片占满整行；「游戏功能」不显示分类标题，所有功能按清单顺序连续排列，包含开关、滑块、分段选择、输入框与动作按钮等完整控件样式；输入框绑定的保存动作合并在同一张卡片内，按钮位于卡片右上角；「创意工坊」为占位页，内容区垂直水平居中显示无背景占位内容。内容区左右各留 20dp、卡片间距 12dp，卡片内边距 14dp，卡片不会贴边或被裁；功能项描述固定单行显示，超出省略不换行。卡片不按功能配 icon，左侧不放状态圆点，状态由卡片描边与底色提亮表达；条款保留分组头；「我的账号」「菜单设置」为独立页面，不使用卡片列表。错误横幅、分组头、卡片均为半透明玻璃底 + 1px 描边（卡片描边内缩半像素，圆角与直边粗细一致）；动作按钮统一固定尺寸胶囊椭圆（主/次按钮等宽等高、同一字号）；选中态按分组主题色提亮；含开关（玻璃胶囊 + 高光球旋钮 + 开启星标）、滑块、分段选择、输入框、动作按钮与说明卡；按下有扫光与轻微缩放；Toast 与确认弹窗同为磨砂玻璃态。
- 我的账号页：在内容区垂直居中展示圆形品牌头像（右下角在线圆点）、标题与说明文案；未登录时并排显示「立即登录」（蓝色渐变主按钮）与「注册新账号」（描边玻璃次按钮），已登录时标题为昵称、说明为绑定邮箱并只保留单个「退出登录」按钮。账号状态变化后账号页与侧栏状态条同步刷新。
- 登录/注册窗口：账号页两个按钮都打开同一个居中磨砂玻璃弹窗（覆盖在面板之上，横屏内容超高时表单区可滚动，竖屏完整显示）；弹窗包含左上图标 + 标题 + 标签（官方通道 / QQ 邮箱验证）+ 副标、右上圆形关闭按钮，以及「账号登录 / 注册新账号」分段切换。账号登录：星光账号或邮箱 + 登录密码 + 立即登录；注册新账号：规则说明框、用户名、设置密码、再次输入密码确认、QQ 邮箱与行内「获取验证码」（发送后 60 秒倒计时）、6 位邮箱验证码、立即注册。表单校验规则：用户名 2~18 个字，不能含引号、尖括号、&、反斜杠，不能是邮箱或手机号；密码至少 8 位，仅允许字母、数字和 +-*/，至少包含两类，不能与用户名相同或高度相似，禁用 abc12345 这类常见密码；邮箱仅支持 @qq.com，验证码为 6 位数字、5 分钟内有效。错误文案显示在主按钮上方，成功/验证码发送结果走 Toast；注册成功自动登录并回到已登录账号页。
- 账号校验规则位于 `menu-model` 的 `AccountRules`（纯 Java，随 `verifyModel` 断言）；登录/注册/验证码/退出通过 `MenuHost.accountGateway()` 交给宿主实现，UI 不接触存储细节。
- 菜单设置页：内容区顶部左对齐排列两行功能卡片，样式与「游戏功能」行卡片一致（不居中）：左侧标题 + 单行说明（超出省略），右侧固定 78×34dp 胶囊椭圆按钮。「隐藏菜单」行按钮「隐藏」：点击后直接关闭菜单面板并隐藏悬浮球，只保留背景；同时注册加速度传感器监听，摇一摇（加速度合向量 ≥ 2g）后恢复并重新打开菜单到隐藏前的页面。「退出菜单」行按钮「退出」：关闭菜单面板、调用 `MenuController.close()`（触发 `MenuHost.close()` 释放宿主及已接入的修改功能），随后 `finishAndRemoveTask()` 并结束菜单进程。
- 状态反馈：成功 Toast、失败错误横幅与 Toast、错误描边、不可用禁用态、二次确认弹窗；操作进行中只禁用控件并展示忙碌态，不显示等待回执文案；10 秒超时按 `TIMEOUT` 处理。
- 连接状态：菜单内不展示任何连接状态板块与刷新连接入口。
- 滚动：内容仅通过触摸拖动上下滚动，不绘制无法拖动的假滚动条。
- 背景舞台（玻璃面板之外的宿主背景）：深夜蓝紫多层渐变、极光光斑、固定种子星点、行星光环、山形剪影与暗角。
- 悬浮球：使用 `menu-ui/src/main/res/drawable-nodpi/orb_icon.webp`（与 `mod菜单/starry-mod-menu` 原生菜单 FAB 同一份 176×176 图标），72dp 真实尺寸，按下缩放反馈。
- 应用图标与品牌图标：由桌面 `logo.png` 生成 `mipmap-*` 与自适应图标前景，侧栏品牌框与更多游戏按钮使用同一图标。

## 清单与宿主接入

`MenuHost` 提供 `hostInfo()`（能力列表）、`manifest()`、`initialState()`、`account()`、`accountGateway()`（登录/注册/验证码/退出）、异步 `invoke()`、状态与账号事件监听。能力标识见 `Capabilities`：`state.read`、`state.events`、`action.invoke`、`ui.close`、`settings.persist`。

接入新游戏只需实现一个 `MenuHost` 并提供该游戏的 `MenuManifest`，UI 层不引用任何具体功能项 id；宿主 `close()` 在退出菜单时被调用，应在此撤销全部已启用的修改功能。

当前 `LocalMenuHost` 的能力与状态如实反映本机条件：已持久化本地配置，玩法项修改保存到本地配置档案，未连接游戏时不会显示为已生效。`LocalAccountGateway` 在本地保存账号与会话：密码只保存随机盐 + SHA-256 哈希（绝不落盘明文），验证码 5 分钟内有效且使用后即清除；邮箱验证码为本地模式生成，通过 Toast 显示验证码便于离线联调，没有接入远程邮件服务。

## 验证

- `:menu-model:verifyModel`：清单校验、滑块取整、状态机 revision / 超时 / 并发合并、账号用户名/密码/确认密码/QQ 邮箱/验证码校验规则断言（47 项）。
- `:app:assembleDebug` 与 `:app:assembleRelease` 均构建通过；release 产物使用星光正式密钥签名。
- Android 虚拟机（API 34，1080×1920@480）上安装 release 包验证：横屏 1920×1080（横向设计稿等比缩放）与竖屏 1080×1920 下「我的账号」落地页、登录窗口、注册窗口均正常显示，横屏注册表单可上下滚动查看验证码与提交按钮，竖屏注册表单完整显示不滚动；点击「立即登录」/「注册新账号」打开对应模式的窗口并可分段切换；空表单提交显示行内校验错误；获取验证码 Toast 给出本地模式验证码并进入 60 秒倒计时；注册成功后自动登录、侧栏与账号页同步刷新；退出登录回到落地页；错误密码显示「账号或密码错误」行内错误；用户名与邮箱均可登录成功；既有游戏功能页、开关、滑块等未受影响。横屏与竖屏的「菜单设置」页只显示「隐藏菜单 / 退出菜单」两行功能卡片（顶部左对齐、标题 + 单行说明 + 右侧 78×34dp 胶囊按钮「隐藏」/「退出」），无旧设置控件；点击「立即隐藏」后菜单与悬浮球同时消失（界面树无悬浮球节点、截屏无菜单文字），通过 LDPlayer 摇一摇（`ldconsole rock --index 0`）后菜单恢复到菜单设置页；菜单关闭后悬浮球重新出现；点击「立即退出」后应用进程结束、前台回到桌面且无 FATAL 异常。
- 截图见 `preview/v10_*.png`、`preview/v11_*.png`。