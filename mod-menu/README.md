# 星光菜单（原生 View 自绘）

> 状态：**模板已定稿（2026-12-18）**。未经用户明确同意，AI 不得改动本工程的代码、文案、布局、交互或构建配置。当前为独立宿主模板；接入游戏时每个游戏单独构建（等接入游戏阶段处理）。

Android 原生 View 自绘的 mod 菜单外壳：iOS 玻璃态 + 星光配色，左右结构（左侧五分组导航、右侧内容区），清单数据驱动，宿主协议与 UI 分离。本阶段交付界面、交互状态机与清单模型，不含游戏 hook、注入或改包。

## 工程结构

```text
menu-model/   纯 Java 清单模型与宿主契约（无 Android 依赖）
menu-ui/      Android Library：主题令牌、绘制工具、全部自绘控件与菜单外壳视图
app/          Android 应用外壳：星夜舞台背景、悬浮球、本地宿主与内置正式清单
```

- `menu-model`：`MenuManifest` / `MenuTab` / `MenuSection` / `MenuItem`（TOGGLE / SLIDER / CHOICE / INPUT / ACTION / NOTE）、`MenuState`、`MenuHost`、`AccountGateway` / `AccountResult` / `AccountRules`、`MenuStateMachine`（in-flight 合并、revision 单调、超时、输入校验）、`MenuManifestSnapshot`（清单快照 JSON）、`NativeMenuEntitlement`（按清单版本的放行结果）。
- `menu-ui`：`StarlightBackdropView`、`FloatingOrbView`、`MenuOverlayView`、`MenuPanelView`、`SidebarView`、`SideTabView`、`MenuMainView`、`MenuContentView`、`MenuContentBody`、`AccountPageView`、`AuthDialog`、`SettingsPageView`、`TermsDialog`、`FeatureCardView`、`GlassSwitch`、`GlassSlider`、`SegmentedControl`、`GlassButton`、`GlassInput`、`ToastHost`、`ConfirmDialog`、`MenuController`。
- `app`：`MenuShellActivity`（含摇一摇恢复）、`LocalMenuHost`、`RemoteAccountGateway`、`RemoteNativeMenuGateway`、`StarlightCatalog`（全部功能文案在 `app/src/main/res/values/strings.xml`）。

## 构建

### 独立宿主的架构选择

仅对直接调用 Gradle 的独立 `:app` 生效。未传参数时保留 `arm64-v8a`、`armeabi-v7a`、`x86_64`；显式传 `-PstandaloneAbiProfile=arm64-v8a`、`-PstandaloneAbiProfile=x86_64` 或 `-PstandaloneAbiProfile=dual`（两种 64 位架构同包）。其他值会在配置阶段报错。

例如在本目录执行 `bash gradlew --offline :app:assembleDebug -PstandaloneAbiProfile=dual`。参数只读取本次命令行，不从全局配置继承。此选项不改变发布、签发或加载工具的支持范围。详见[独立宿主回归](tests/abi-host/README.md)。

- 工具链：JDK 17、Gradle 8.13 wrapper、AGP 8.6.0；`compileSdk 35`、`targetSdk 35`、`minSdk 21`。
- 依赖：仅 Android framework API，无 AndroidX、无第三方库、无 WebView、无 Compose。
- 环境变量：`JAVA_HOME` 指向 JDK 17，`ANDROID_HOME` 指向 Android SDK；不写 `local.properties`。

```bash
./gradlew :menu-model:verifyModel
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

`assembleRelease` 开启 R8 混淆与资源裁剪，签名读取顺序：环境变量 `STARRY_KEYSTORE` / `STARRY_KEYSTORE_PASSWORD` / `STARRY_KEY_ALIAS` / `STARRY_KEY_PASSWORD`，其次根目录 `signing.properties`（不入库），最后默认使用 `../01_tools/starry_release.jks`（alias `starry`）。密钥文件不入库。

## 打包与防御登记（Guard v2）

- 客户端已接入悬浮球/菜单核心防御：`libstarryguard.so` 由 `app/src/main/cpp/guard.cpp` + 每构建生成的 `guard_params.h` 构建；模板与游戏私有 host 都走同一套 native/Java 源码。
- 共享引导校验层在 `bootstrap-shared/src/com/starry/magic/guard/`：`GuardEd25519`（纯 Java Ed25519 验签，RFC 8032 自检）、`GuardBoot`（读取 `assets/starry_guard_pin.json`、校验 XGYX 条目、Ed25519 CoreManifest、menu/hook/guard 哈希与宿主签名证书）。引导加载器在加载任何 hook/menu 前调用 `GuardBoot.verifyAndParse`，校验失败只记 `payload denied` 并停止加载（不崩溃游戏）。
- 每构建自动生成新 `guard_seed` → 新 `CoreBuildId` / `watermark` / `params_variant` / 12 层顺序 / 标签 XOR 掩码 / 随机 JNI 内部符号名；`CoreManifest`（schema 2）在产物生成后签发，覆盖 `menu.apk`（`template_hash`）、`libstarryguard.so`（`guard_hash`）、hook（`hook_hash`）、文件大小与 `host_certs`。`starry_guard_pin.json` 随受 APK v1/v2/v3 签名保护的 `assets/` 条目注入。
- 运行时：`GuardNative` 由 `JNI_OnLoad` + `RegisterNatives` 绑定（不再暴露 `Java_...` 导出），协议标签以构建级 XOR 密文存放并在运行时解码；缓存 v2 使用 seed 派生的 12 层随机顺序变换 + HMAC-SHA256-CTR/Encrypt-then-MAC；`entitlement / terms / account / 公告已读` 存 `files/guard/*.bin`，旧明文 prefs 只清不读。
- 设备绑定：SSAID 可用时每次启动重新计算 `device_id`；API 23+ 用 AndroidKeyStore 非导出 AES-GCM 密钥包装 `install_seed`（旧明文自动迁移，低版本/Keystore 异常回退私有明文并记日志）。
- 明确边界（不虚标）：seed 内嵌于 .so 可被逆向提取，`host_cert` 由客户端上报，没有 Play Integrity/硬件远程证明；不实现 OLLVM 级控制流平坦化，不宣称指令级偏移随机；`nativeSelfTest` 的层顺序/缓存/标签/Ed25519 自检失败会令 Guard 不可用。详细架构与限制见 `MENU_DEFENSE_PLAN.md`。

### 密钥与令牌（均不入库，必须妥善备份）

- 核心签名私钥：`../01_tools/menu_core_ed25519.key`；公钥：`guard/core_public_key.json`（同时写入 `GUARD_CORE_PUBKEY` 与引导校验层常量）
- 构建登记令牌：`../01_tools/guard_build_token.txt`（或环境变量 `GUARD_BUILD_TOKEN`）
- 构建登记地址：`https://auth.xgmfyx.cn/v1/admin/native-menu/guard-builds/register`
- 当前 release APK 签名证书 SHA-256：`83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d`；换签名证书打包时在游戏脚本/构建参数传入新证书摘要。

### 模板宿主一键打包（自动签名 + 自动登记）

```powershell
cd E:\nixiang\mod-menu
python tools\build_guard_release.py --version 1.0.0 --games starry_self
```

执行顺序：`guard_build.py prepare` 生成新 seed/header/state → `gradlew :app:assembleRelease --offline`（先清 `app/.cxx` 强制重编 native）→ 提取 guard.so → `guard_build.py finalize --template-only` 签发 schema 2 清单并自动登记。可选参数：`--games gameA,gameB`、`--host-cert-sha256 <64hex>`、`--dry-run`、`--skip-register`（仅开发，产物不可作正式包）、`--online`。

### 游戏私有工程接入（模板统一负责，后续游戏复用同一流程）

每个游戏只保留自己的目录/catalog/overlay/hook/薄包装脚本；构建时由 `build_payload.sh` 调用模板工具：

1. `python <repo>/mod-menu/tools/guard_build.py prepare --game-dir <私有工程> ... --header <host/src/main/cpp/guard_params.h> --state <build/guard/state.json>`：每次打包重新生成 seed/header；同步模板通用 host Java 与 `guard.cpp` 后清 `host/.cxx`、`host/build` 再 Gradle 构建并编译 hook。
2. `pack_guard_payload.py`（`04_scripts/{游戏}/pipeline.json` 的 `pack_payload`）：调用共享 `xgyx_tool.py pack` + `guard_build.py finalize`（schema 2 签名、写 `starry_guard_pin.json`、自动登记；默认登记失败即失败）。
3. `build_bootstrap.sh`：编译游戏 bootstrap + `mod-menu/bootstrap-shared/src` 共享校验类。
4. `merge_apk_<game>.py --pin <starry_guard_pin.json>`：把 pin 注入 `assets/` 后签名、插入 XGYX；`assemble_<game>.sh` 末尾执行 `guard_build.py verify --apk <final> --game-dir <私有工程> --release`（校验 manifest 签名、条目哈希、宿主证书、apksigner v1/v2/v3、后台登记标记）。

私有脚本不再各自维护 `guard_build_*.py` 或 `xgyx_tool.py` 副本。新游戏只需复制模板 `bootstrap` 调用 `GuardBoot.verifyAndParse`，并在自身流水线填入 game_id/package/hook 名/宿主证书。

### 游戏私有工程的两条跨游戏硬规则（2027-01-01 用户定）

1. **窗口硬件加速兜底（防菜单卡顿/掉帧，模板统一负责）**：模板 `menu-ui` 的 `com.starry.menu.ui.MenuWindowRender` 是跨游戏唯一权威实现；`MenuController` 构造时自动调用 `MenuWindowRender.install(context)`，在每个 Activity 窗口 addView 前（`onActivityCreated`/`onActivityStarted`）为缺少 `FLAG_HARDWARE_ACCELERATED` 的窗口补标志。原因：部分游戏官方 Manifest 给主 Activity 写 `android:hardwareAccelerated="false"`（如圣翼传说 `UnityPlayerActivity`、霓虹深渊2 `CustomAndroidActivity`），窗口默认软件渲染，挂在 DecorView 上的自绘菜单会每帧在主线程 CPU 光栅化掉帧。**新游戏私有 `OverlayHost` 不再需要单独手写 `enableHwAccel`**；存量游戏已有的私有 `enableHwAccel` 保留不合并（实现幂等，缺标志才补，互不冲突）。接入验收可在 logcat 查 `hw accel flag set on <游戏主Activity>`（TAG `StarryMenuRender` 或私有 TAG）。注意：该辅助只处理窗口渲染加速，若玩法定路径本身掉帧仍按游戏 native 热路径单独排查。
2. **「游戏功能」页单分组平铺**：私有 `StarlightCatalog` 的 `gameplayTab` 统一用模型层 **`MenuSection.single(id, title, items)`**（`menu-model` 的 `com.starry.menu.model.MenuSection` 静态方法）把功能项包成单个 `MenuSection`，功能顺序按点名单排列。原因：模板 `MenuContentBody` 在「游戏功能」页不画分组标题（`showSectionHeaders=false`），但对 `s > 0` 的后续 `MenuSection` 仍额外加 `12dp` 间距预留（叠在原有 `12dp` 卡片行距上变成 24dp），会在后续分组首行卡片上方产生可见空白。确需多分组展示的特殊游戏设计须先取得用户明确同意；改动 `sections` 结构会改变服务端 `fingerprint`，需提示用户在后台放行新版本并勾选放行全部功能。

### 排障/初始化

```powershell
python tools\guard_build.py --init-key      # 生成/读取核心签名私钥并写 guard/core_public_key.json
python tools\guard_build.py verify --apk <final.apk> --game-dir <私有工程> --release --apksigner <apksigner>
```

- 后台管理入口为「防御风控」Tab（核心构建 / 拦截与事件）；打包自动登记新 CoreBuild，后台不再需要人工登记。生产须保持 `guard.mode=enforce`；后台撤销核心构建或拦截请求后，客户端收到 403 校验拒绝会把当前菜单全部功能置为「禁止使用」并保持到下次联网恢复。

## 自绘与交互

- 固定设计稿（两套，按屏幕方向选择）：横屏使用 `2400×1080`（20:9，420dpi 的 2.625 设计密度，即 914×411dp）设计画布，右侧两列卡片、单功能项占整行；竖屏使用 `1080×1920`（9:16，限制高度，手机竖屏上下露出背景）设计画布，竖屏主面板上下各内缩 140dp 居中（面板高约 451dp），减少左侧导航中部空白并露出上下宿主背景，右侧所有功能项单列整行铺满，左右结构、侧栏、品牌框、卡片尺寸与横屏保持同一套视觉规范。
- 适配方式：`MenuOverlayView` 按当前屏幕宽高选择横屏或竖屏设计画布，计算 `scale = min(可用宽/设计宽, 可用高/设计高)`（可用区扣除状态栏/导航栏安全区），整块画布等比缩放后在可用区内居中，超出部分露出宿主背景；点击坐标由系统 View 矩阵自动换算，缩放后热区一致。同一方向下所有分辨率只做等比缩放，布局、间距、字号、圆角完全一致。
- 视觉：整套菜单使用统一的半透明磨砂玻璃底：离屏抓取背景并降采样做栈式模糊，再叠加同一套半透明深夜蓝紫底色与轻顶部高光；侧栏、标题栏、内容区共享同一层玻璃，区域之间只用 1px 分隔线切割；标题栏下横线与侧栏右竖线均为两端渐隐的渐变细线，横线左右对齐内容区、竖线上下内缩。
- 玻璃底固定使用同一档：底色不透明度 0.80、模糊半径 18dp、降采样 8×；动态光效（Tab 选中光晕、卡片扫光）都预留了内边距或裁剪在自身圆角内，不会被左右边界切断。面板外框为连续 1.5dp 圆角描边 + 柔和外发光，并叠加缓慢旋转的流光渐变；开启态卡片和聚焦输入框的描边带轻微呼吸；面板收起后循环动画停止。面板外框在子视图之后绘制，不会被侧栏或主区域盖断。
- 左侧导航（横屏 152dp / 竖屏 142dp 宽，左右各 12dp 可见边距）：顶部为无边框品牌头（logo 40dp + 右侧「星光魔法」与 STARLIGHT GLASS 副标），其下账号状态「未登录」移出为独立整宽状态条，左右与品牌头、Tab 卡片对齐；五个入口（游戏功能、创意工坊、我的账号、菜单设置、使用条款）图标与文字并排、无图标底块、无左侧指示条；前四个是 Tab，选中态为分组主题色淡底 + 描边 + 外发光；「使用条款」使用盾牌图标，点击直接打开条款窗口而不切换 Tab；「创意工坊」当前为预留占位页，后续按具体游戏单独设计扩展内容；底部为「更多游戏」渐变玻璃按钮（logo + 文案 + 右箭头），点击打开 `https://xgmfyx.cn/`。
- 右侧布局：顶部只有主标题 + 正圆描边关闭按钮，没有英文 kicker、副标题和底部页脚；下面是可滚动内容区。
- 内容区（横屏两列卡片、竖屏单列整行）：每个分组内卡片一行两张，等宽均分；分组只有一个功能项、或横屏某行只剩最后一张卡片时，该卡片占满整行；「游戏功能」不显示分类标题，所有功能按清单顺序连续排列，包含开关、滑块、分段选择、输入框与动作按钮等完整控件样式；输入框绑定的保存动作合并在同一张卡片内，按钮位于卡片右上角；「创意工坊」为占位页：内容区垂直水平居中展示自绘 sparkle 图标、暂未开放徽章、标题与说明；下方两行提示收进一张半透明磨砂提示卡（左侧圆角图标块 + 右侧标题与描述，行间 1px 分隔线），横屏单行、竖屏自动换行且完整显示不溢出。内容区左右各留 20dp、卡片间距 12dp，卡片内边距 14dp，卡片不会贴边或被裁；功能项描述固定单行显示，超出省略不换行。卡片不按功能配 icon，左侧不放状态圆点，状态由卡片描边与底色提亮表达；「我的账号」「菜单设置」为独立页面，不使用卡片列表；「使用条款」不再有页面内容，仅作为打开条款窗口的入口。错误横幅、分组头、卡片均为半透明玻璃底 + 1px 描边（卡片描边内缩半像素，圆角与直边粗细一致）；动作按钮统一固定尺寸胶囊椭圆（主/次按钮等宽等高、同一字号）；主动作按钮（如「应用」）为低饱和紫色玻璃胶囊（0xFF8B5CF6 淡底 + 顶部高光 + 淡紫描边 + 0xFFEDE7FF 文字，按下提亮），与主面板玻璃风格一致；选中态按分组主题色提亮；含开关（玻璃胶囊 + 高光球旋钮 + 开启星标）、滑块、分段选择、输入框、动作按钮与说明卡；按下有扫光与轻微缩放；Toast 与确认弹窗同为磨砂玻璃态。
- 我的账号页：未登录时在内容区垂直居中展示圆形品牌头像（右下角在线圆点）、标题与说明文案，并排显示「立即登录」（紫色渐变主按钮）与「注册新账号」（描边玻璃次按钮）。已登录时在内容区顶部对齐展示三块紫色磨砂玻璃区域（距顶部 16dp）：①顶部资料卡，左侧圆形头像（加载 `avatar_url`，加载中/失败回退品牌 logo，右下角在线圆点），右侧显示名与邮箱（超长省略）；②积分与会员等级两张并排统计卡，图标与标签在上、数值在下，积分金色强调，VIP 名称空时显示「普通用户」；③整行「退出登录」按钮（logout 图标 + 文案）。横屏 1920×1080 与竖屏 1080×1920 下三块均完整显示不裁切。账号状态变化后账号页与侧栏状态条同步刷新。
- 登录/注册窗口：账号页两个按钮都打开同一个居中磨砂玻璃弹窗（打开窗口时隐藏主菜单面板；窗口与主面板共用同一套磨砂动态玻璃规范：捕获背景并按 8× 降采样 + 18dp 模糊绘制磨砂底、叠加 0xFF121431（不透明度 0.80）与同款高光渐变，26dp 圆角、1.5dp 内缩描边、柔光，边框带与主面板相同的 12 秒循环流光（SweepGradient，关闭动效时回退静态描边），窗口隐藏时停止动画，不再绘制整屏深色蒙层；内饰统一为与主面板同一来源的紫色系（分段控件、图标圈、标签、输入聚焦色、主按钮与获取验证码按钮均为紫色渐变/描边）；横屏内容超高时表单区可滚动，竖屏完整显示）；弹窗包含左上图标 + 标题（登录模式无标签，注册模式保留「QQ 邮箱验证」标签）+ 副标、右上圆形关闭按钮，以及「账号登录 / 注册新账号」分段切换。输入框 `GlassInput` 在 `onMeasure` 中调用父类测量，使提示文字与输入文本按最终宽度生成布局（修复首次打开时提示词被按单字换行、旋转屏幕后才恢复的问题）。账号登录：星光账号或邮箱（提示「请输入星光账号或邮箱」）+ 登录密码（提示「请输入登录密码」，绝不本地明文保存）+ 立即登录；注册新账号：规则说明框、用户名、设置密码、再次输入密码确认、QQ 邮箱与行内「获取验证码」（发送后 60 秒倒计时）、6 位邮箱验证码、立即注册。表单校验规则：用户名 2~18 个字，不能含引号、尖括号、&、反斜杠，不能是邮箱或手机号；密码 6~128 位，不限制字符类型（与 WordPress 社区注册规则一致）；邮箱仅支持 @qq.com，验证码为 6 位数字、5 分钟内有效。错误文案显示在主按钮上方，成功/验证码发送结果走 Toast；关闭窗口或登录/注册成功后恢复主菜单原页面（注册/登录成功时回到已登录的账号页）。
- 账号校验规则位于 `menu-model` 的 `AccountRules`（纯 Java，随 `verifyModel` 断言）；登录/注册/验证码/退出通过 `MenuHost.accountGateway()` 交给宿主实现，UI 不接触存储细节。
- 菜单设置页：内容区顶部左对齐排列两行功能卡片，样式与「游戏功能」行卡片一致（不居中）：左侧标题 + 单行说明（超出省略），右侧固定 78×34dp 胶囊椭圆按钮。「隐藏菜单」行按钮「隐藏」：点击后直接关闭菜单面板并隐藏悬浮球，只保留背景；同时注册加速度传感器监听，摇一摇（加速度合向量 ≥ 2g）后恢复并重新打开菜单到隐藏前的页面。「退出菜单」行按钮「退出」：关闭菜单面板、调用 `MenuController.close()`（触发 `MenuHost.close()` 释放宿主及已接入的修改功能），随后 `finishAndRemoveTask()` 并结束菜单进程。
- 使用条款窗口：点击侧栏「使用条款」盾牌入口打开独立玻璃窗口，窗口位置与外观沿用主面板同一套规范（10dp 外边距、26dp 圆角、捕获背景的 8× 降采样磨砂模糊底 + 0xFF121431 不透明度 0.80 + 同款高光渐变、1.5dp 内缩描边、柔光，边框同样带 12 秒循环流光并在隐藏时停止），横屏时条款正文字号与行距放大（竖屏保持原字号），不再叠加整屏；窗口文案与联系邮箱从后台设置「使用条款配置」经 `GET /v1/native-menu/terms` 拉取并缓存到 `starlight_terms`（离线沿用上次缓存/内置默认），正文行数动态（后台最多 8 行）黑色蒙层；内饰统一为与主面板同源的紫色系（盾牌/标签/高亮竖条/邮箱/主按钮/直达按钮）；横屏左右分栏、竖屏上下堆叠。内容：顶部圆形 logo + 标题「星光游戏社区-条款」（19sp）+ 副标「请勿破坏游戏平衡-仅供内部测试-违规后果自负」+ 右上圆形关闭按钮与分隔线；左侧条款面板含盾牌图标、「使用条款」标题、安全说明标签、蓝色竖条高亮首行与放大后的正文/联系邮箱；右侧依次为蓝色渐变「同意条款」、描边玻璃「拒绝条款」、底部「更多游戏」卡片（logo + 标题 + 精品合集标签 + 胶囊「直达」按钮，无描述文案）。「同意条款」/右上关闭按钮/X 关闭窗口（同意后 Toast 提示），「拒绝条款」关闭窗口并退出菜单程序，「直达」用 `https://xgmfyx.cn/` 打开浏览器。窗口互斥与首次引导：每次程序进程启动后第一次点悬浮球打开菜单时直接弹出条款窗口而主菜单不出现（背景为菜单舞台，不额外绘制黑色蒙层），同意条款后才显示主菜单；之后从侧栏点击使用条款时主菜单隐藏、仅显示条款窗口，同意或关闭后主菜单恢复；首次条款窗口通过 X/返回/点外部关闭时整个菜单收起回到悬浮球，下次打开仍先弹条款；拒绝条款直接退出菜单程序。
- 状态反馈：成功 Toast、失败错误横幅与 Toast、错误描边、不可用禁用态、二次确认弹窗；操作进行中只禁用控件并展示忙碌态，不显示等待回执文案；10 秒超时按 `TIMEOUT` 处理。
- 连接状态：菜单内不展示任何连接状态板块与刷新连接入口。
- 滚动：内容仅通过触摸拖动上下滚动，不绘制无法拖动的假滚动条。
- 背景舞台（玻璃面板之外的宿主背景）：深夜蓝紫多层渐变、极光光斑、固定种子星点、行星光环、山形剪影与暗角。
- 悬浮球：使用 `menu-ui/src/main/res/drawable-nodpi/orb_icon.webp`（与 `mod菜单/starry-mod-menu` 原生菜单 FAB 同一份 176×176 图标），72dp 真实尺寸，按下缩放反馈；默认停靠左侧、纵向 1/3 位置。
- 应用图标与品牌图标：由桌面 `logo.png` 生成 `mipmap-*` 与自适应图标前景，侧栏品牌框与更多游戏按钮使用同一图标。

## 清单与宿主接入

`MenuHost` 提供 `hostInfo()`（能力列表）、`manifest()`、`initialState()`、`account()`、`accountGateway()`（登录/注册/验证码/退出）、异步 `invoke()`、状态与账号事件监听。能力标识见 `Capabilities`：`state.read`、`state.events`、`action.invoke`、`ui.close`、`settings.persist`。

接入新游戏只需实现一个 `MenuHost` 并提供该游戏的 `MenuManifest`，UI 层不引用任何具体功能项 id；宿主 `close()` 在退出菜单时被调用，应在此撤销全部已启用的修改功能。

当前 `LocalMenuHost` 的能力与状态如实反映本机条件：已持久化本地配置，玩法项修改保存到本地配置档案，未连接游戏时不会显示为已生效。`RemoteAccountGateway` 对接 `https://auth.xgmfyx.cn`：登录走 `POST /v1/auth/account-login`，注册走 `POST /v1/auth/send-code`（QQ 邮箱验证码）+ `POST /v1/auth/register`（用户名/邮箱/验证码/密码），成功后保存会话 token 与后台返回的账号快照（`wp_user_id`、`username`、`display_name`、`email`、`avatar_url`、`points`、`vip_level`、`vip_name`、`vip_exp_date`）。积分取 WP `usermeta.points`，头像按 Zibll 顺序解析（`custom_avatar` → `avatar_external` → `avatar_default_img`）。密码只在内存中参与本次请求、绝不落盘；设备号优先取 SSAID 哈希（`dev_` + 32 位小写十六进制），无 SSAID 时用本地随机号（`dev_` + 40 位）。账号登录按 `game_id` 校验后台 `auth_mode=account`，独立外壳默认 `starry_self`（后台测试游戏 id），可用 SharedPreferences `auth.game_id` 覆盖。退出登录只清本地会话（后台无登出接口，重新登录会撤销旧会话）。登录、注册与确认密码输入框均使用密码隐藏显示。

原生菜单上报与按版本放行：`LocalMenuHost` 启动时由 `RemoteNativeMenuGateway` 把当前菜单快照（`MenuManifestSnapshot` 固定字段顺序的 JSON）POST 到 `https://auth.xgmfyx.cn/v1/native-menu/report`，带 `game_id`（= manifest.gameId）、`device_id`、`app_version_name/app_version_code`。服务端按内容指纹去重；响应 `data.status`（pending/approved/rejected/retired/unknown）与 `data.allowed`（功能 key 数组）经 `NativeMenuEntitlement` 门控：只有 `approved` 且 key 在 allowed 里才放行，其余状态不可用并在卡片上显示原因（等待后台审核 / 审核未通过 / 该版本已停用 / 该功能未放行 / 未获后台授权）。`MenuController.isAvailable()` 叠加 `MenuHost.isFeatureAllowed()`（默认 true，向后兼容），`LocalMenuHost` 在 `invoke` 前同样门控。授权缓存按「本地快照 sha256」分键存 `starlight_native_menu` SharedPreferences，离线只复用同一清单版本的旧授权；每次点悬浮球打开菜单时再上报刷新。`/v1/native-menu/entitlement?game_id=&fingerprint=` 可按服务端指纹查当前放行。响应里的 `feature_rules` 下发每个功能的解锁方式（free/vip/custom/points）：登录后客户端通过 `POST /v1/native-menu/account-access` 拉取账号解锁状态（VIP 等级/定制命中/积分解锁 + 实时积分），未满足规则的功能显示对应角标与「会员专属 / 定制专属 / 积分解锁 ›」锁定行（控件隐藏、值保留）；「积分解锁 ›」弹确认框后调用 `POST /v1/native-menu/points-unlock`（服务端按 24 小时/永久扣社区积分并写本地日志），成功后自动刷新解锁状态与积分展示；未登录时仍统一显示「登录解锁 ›」与登录提示条，角标按规则显示 会员专属/定制专属/积分时效（永久显示「X 积分/永久」）；积分解锁功能的 VIP 会员免费使用，普通用户才需积分解锁；竖屏时角标放在卡片左上角独立一行（不再挤占标题），横屏保持标题后内联；后台在已发布版本取消放行勾选的功能与停止游戏同款「禁止使用」样式；版本不可用（待审核/审核未通过/已停用）同样为只读锁定行，右侧提示「版本停用」/「审核未通过」/「等待后台审核」，角标「当前不可用」；点会员专属/定制专属锁定按钮只弹「该功能为会员专属」「该功能为定制专属」；积分/通用确认弹窗为纯文字圆角卡片（无图标、无全屏黑色遮罩）。响应里的 `auth_mode`（off=免登录 / account=账号登录，缓存随授权一起存）驱动「账号登录模式」：账号登录模式下未登录账号时，全部非说明功能项与「停止游戏」同框架派生为只读行——控件隐藏不可操作、行内按钮为可点的「登录解锁 ›」（点击直接打开登录窗口 `AuthDialog`）、标题旁显示「免费 · 需登录」角标，功能列表顶部显示登录提示条「登录社区即可使用所有功能，VIP免积分，普通用户免费领积分使用」+「立即登录 ›」（同样点击打开登录窗口）；已保存的开关/滑条值保持原值仅不可操作。登录后解除登录门，仍按版本放行 `allowed` 与用户自身开关生效；退出登录回到锁定态；「停止游戏」优先于账号登录模式（统一显示「禁止使用」且不显示登录提示条）。同一账号同时只允许一台设备在线：第 2 台登录会撤销旧会话，旧设备在打开菜单/5 分钟心跳拉取账号状态收到 401 时自动清理本地登录态并提示「账号已在其他设备登录，本机已退出登录」。

新 mod 菜单数据上报：同一 `RemoteNativeMenuGateway` 在启动、每次打开菜单、账号登录/退出后立即、运行期每 5 分钟 POST `https://auth.xgmfyx.cn/v1/native-menu/presence`，带 `game_id`、`device_id`、账号会话 token（游客为空）、app 版本与 `manifest_fingerprint`。服务端只写 `native_menu_presence` / `native_menu_daily` 的游客/账号两态（无卡密）；账号 token 必须同游戏同设备且有效才记 account，否则记 guest；设备号形态非法直接 400。看板接口 `GET /v1/admin/native-menu/dashboard`，数据看板页底部显示「新 mod 菜单数据」。
- 开屏 Toast：`RemoteNativeMenuGateway.refreshAsync()` 在进程首次成功 `GET /v1/native-menu/startup-toasts?game_id=` 后经 `LocalMenuHost.StartupToastListener` 交 `MenuShellActivity`；程序启动（Activity onCreate）后数据到达即在根视图的 `StartupToastHost` 上按 sort_order 顺序显示纯文字 Toast（无 icon）每条 3 秒，本进程只播一次，失败下次打开菜单重试。与旧 `/v1/bootstrap` 的 startup_toasts 同源（同一查询函数）。
- 远程公告（新）：`RemoteNativeMenuGateway` 通过 `GET /v1/native-menu/announcements?game_id=` 拉取后台「远程公告（新）」按服务器时间筛好的生效公告（sort_order 升序）。只在进程首次同意「使用条款」（条款门）后触发一次，从侧栏再同意不触发；`AnnouncementDialog` 在 mod 主界面上方弹出玻璃公告卡（不绘制整屏黑色蒙版，全屏透明视图仍拦截触摸避免误点主界面；标题水平居中）：`countdown_seconds=0` 显示固定按钮「我知道了」，`>0` 隐藏按钮、显示「N 秒后自动关闭」并在倒计时归零后自动关闭；多条按排序逐条展示，全部关闭后才移除弹窗。`every_open` 每个程序进程弹一次（同使用条款），`once_device` 关闭后经 `GuardCacheStore` 记录已读公告 id 集合、下次不再弹；离线/拉取失败不弹公告、不阻塞菜单。
- 悬浮球拖动：`FloatingOrbView` 用系统 touchSlop 区分点击和拖动（未过阈值仍点击开菜单，拖动不触发 click）；拖动范围限制在安全区（左/右 14dp、上 10dp、下 16dp），松手 180ms 缓动吸附最近左/右边缘；纵向位置按可拖范围 0–1 比例记录到 `starlight_orb` SharedPreferences（side=L/R、y_ratio），重启/旋转后恢复，默认仍在右下角。

## 验证

- `:menu-model:verifyModel`：清单校验、滑块取整、状态机 revision / 超时 / 并发合并、账号用户名/密码/确认密码/QQ 邮箱/验证码校验规则与账号快照字段（含头像、积分）、原生菜单快照、按版本授权与解锁规则、远程公告字段归一化断言（97 项）。
- `:app:assembleDebug` 与 `:app:assembleRelease` 均构建通过；release 产物使用星光正式密钥签名。
- Android 虚拟机（API 34，1080×1920@480）上安装 release 包验证：横屏 1920×1080（横向设计稿等比缩放）与竖屏 1080×1920 下「我的账号」落地页、登录窗口、注册窗口均正常显示，横屏注册表单可上下滚动查看验证码与提交按钮，竖屏注册表单完整显示不滚动；点击「立即登录」/「注册新账号」打开对应模式的窗口并可分段切换；空表单提交显示行内校验错误；既有游戏功能页、开关、滑块等未受影响。横屏与竖屏的「菜单设置」页只显示「隐藏菜单 / 退出菜单」两行功能卡片（顶部左对齐、标题 + 单行说明 + 右侧 78×34dp 胶囊按钮「隐藏」/「退出」），无旧设置控件；点击「立即隐藏」后菜单与悬浮球同时消失（界面树无悬浮球节点、截屏无菜单文字），通过 LDPlayer 摇一摇（`ldconsole rock --index 0`）后菜单恢复到菜单设置页；菜单关闭后悬浮球重新出现；点击「立即退出」后应用进程结束、前台回到桌面且无 FATAL 异常。侧栏「使用条款」为盾牌图标，点击打开条款窗口（横屏左右分栏、竖屏上下堆叠均完整显示无溢出），窗口内标题/副标/全部条款行/联系邮箱/同意条款/拒绝条款/更多游戏（无描述）/直达均可见；点击「同意条款」关闭窗口并 Toast「已同意使用条款」；点击右上 X 关闭窗口；点击「直达」打开浏览器，返回后窗口仍在；点击「拒绝条款」关闭程序（pid 清零、前台回到桌面）。首次打开菜单直接弹出条款窗口（主界面不出现），同意后显示主菜单；在侧栏再点使用条款时主界面隐藏，关闭条款后主界面恢复；我的账号打开登录/注册窗口时主界面隐藏，关闭窗口后恢复主菜单账号页；首次条款窗口按返回键收起菜单并可再次弹出条款；隐藏菜单/摇一摇恢复/退出菜单在新窗口流下仍正常；上述流程在横屏 1920×1080 与竖屏 1080×1920 均验证通过。账号登录/注册窗口边框与背景已与主面板统一，登录模式不再显示「官方通道」标签（注册模式保留「QQ 邮箱验证」）；首次打开登录/注册窗口时输入框提示词横向单行完整显示（无需旋转屏幕），登录与注册各字段提示均验证；竖屏主面板上下各留 140dp 居中显示（面板高约 451dp），账号页与登录窗口在竖屏下布局正常。使用条款窗口与账号登录/注册窗口已具备与主面板一致的磨砂模糊底与动态流光边框（间隔 1.5 秒截屏比对边框像素有变化、窗口内部静态），账号窗口与账号落地页内饰全部改为紫色系渐变（分段控件、图标、标签、输入聚焦、主按钮、获取验证码、头像圈与登录按钮），登录密码提示为「请输入登录密码」。横屏「游戏功能」两列布局末尾的自定义参数卡片（第 7 张、单独占一行）已改为整行满宽显示，描述完整不截断，右上角「应用」按钮为低饱和紫色玻璃胶囊、点击无异常，前 6 项仍为两列等宽。
- 账号接口：生产实测账号登录成功（`game_id=starry_self`，返回 `points`、`email`、`avatar_url`、`vip_level=0` 与 token/grant2）；模拟器登录后「我的账号」按三块布局展示头像、用户名、邮箱、积分、普通用户与退出登录，横竖屏截图见 `preview/v17_01_account_logged_in_landscape.png`、`preview/v17_02_account_logged_in_portrait.png`。密码框 `password=true` 且文本显示为掩码。生产实测临时验证码 + `POST /v1/auth/register` 注册成功（自动获赠积分 20、返回 token/grant2），测试用户与相关记录随后已删除；QQ 邮箱验证码注册流程已由用户实测打通。
- 创意工坊占位页：横屏 1920×1080 与竖屏 1080×1920 模拟器实测提示卡完整显示，截图见 `preview/v18_01_workshop_landscape.png`、`preview/v18_02_workshop_portrait.png`。
- 截图见 `preview/v10_*.png`、`preview/v11_*.png`、`preview/v12_*.png`、`preview/v13_*.png`、`preview/v14_*.png`、`preview/v15_*.png`、`preview/v16_*.png`、`preview/v17_*.png`、`preview/v18_*.png`。
