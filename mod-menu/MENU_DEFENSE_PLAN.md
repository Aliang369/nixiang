# 星光菜单防御方案 · 实施计划与落地记录（已实施 2026-12-18）

- 文档状态：**已实施并部署（2026-12-18）**；正常打包自动登记，后台「防御风控」Tab 用于紧急撤销/模式切换/最低版本/事件查看
- 日期：2026-12-18
- 代码范围：`mod-menu/` 客户端（当前 `app` 宿主 + `menu-ui`/`menu-model`，后续悬浮球寄宿到游戏包） + `mod菜单/starry-mod-menu/auth-server` 后台
- 前提：新版 mod 菜单尚未上线，无旧客户端兼容包袱；模板固定，后续只做单游戏适配；so 里的游戏功能参数不在本次保护范围。

## 0. 已确认决策

1. 信任锚放在**悬浮球 / 菜单核心（Menu Core）**上，不把核心密钥绑定到单一宿主；当前独立宿主阶段握手额外校验宿主 APK 签名证书 SHA-256 白名单（`host_certs`），未来寄宿游戏包时把对应游戏/改包签名证书登记进该核心或适配白名单即可。
2. 「客户端上报菜单清单」和「服务端加密下发配置」是两条独立通道；保留现有 report 上报，不抽走模板；加密下发只覆盖放行、解锁、条款、适配配置等运行数据。
3. 新版尚未上线，不考虑旧版客户端兼容/迁移；直接采用新体系。
4. 加密随机化：**按构建随机 + 按安装随机 + 按会话随机**；破解一个构建不自动破解下一个构建。
5. 混合方案：标准密码学内核（实际落地为 HMAC-SHA256 密钥流/认证/派生链 + Ed25519 核心清单验签，后续可叠加 AES-GCM/ChaCha20） + 自研 12 层变换/混淆/诱饵。
6. `starry_release.jks` 继续只作 APK 安装签名；新建独立「菜单核心密钥体系」，不复用 JKS 私钥做核心密钥。
7. native 开发成本已接受。
8. 模板固定、仅单游戏适配；后台不做动态模板管理，只做核心构建登记/撤销、游戏适配登记、密钥轮换、水印/风控、加密下发。

## 1. 目标、非目标与验收标准

### 1.1 目标

- 改包、换皮、改文案、改服务器地址、重新签名后：服务端拒绝下发配置/模板数据，本地缓存也无法解密。
- 复制缓存到其他设备：无法解密；抓包重放：被 nonce/时间戳/签名拦截。
- 正版客户端现有功能 100% 保留：账号登录、单设备互踢、免登录、免费功能、VIP、定制专属、积分解锁（含 VIP 免费）、使用条款后台配置、开屏 Toast、版本停用/禁止使用/登录解锁样式、悬浮球；离线免费功能的既有行为不削弱。
- 不强制 root 检测、不强制模拟器封禁、不强制 Play Integrity / Google 服务。
- 每次构建随机化，单构建被逆向不导致后续构建直接失守。

### 1.2 非目标

- 不保护 so 内游戏功能参数/功能逻辑，不阻止抓参数。
- 不阻止原封不动转发正版整包；该问题用账号/设备授权、水印、风控和封禁处理。
- 不追求对无限时间、无限算力的逆向绝对安全；目标是显著提高二改/倒卖门槛。

### 1.3 验收标准（全部通过才算完成）

- [ ] 后端现有 175+ 项测试全部通过；客户端 `verifyModel`、release 构建通过。
- [ ] 正版 APK 在 LDPlayer x86_64 与真机 arm64 上启动、功能回归全通过；启动耗时/内存无可见劣化，无 native 崩溃。
- [ ] 用 debug/其它证书重签名的 APK：请求被服务端拒绝（403/401），无法获取 config/entitlement/account-access/terms，缓存解密失败。
- [ ] 仅修改菜单模板/文案/资源的重打包 APK：CoreManifest/核心哈希校验失败，功能不可用。
- [ ] 把正版设备的加密缓存复制到另一台设备：native 解密失败，不白用。
- [ ] 重放旧请求：nonce/时间戳/签名校验拒绝。
- [ ] 连续生成 20 个不同 `guard_seed` 构建：全部通过功能回归，缓存互不通用，算法参数/格式不同。
- [ ] 所有现有功能逐项手测通过（账号、VIP、定制、积分、条款、版本停用、禁止、登录锁定、单设备互踢、横竖屏、悬浮球）。

## 2. 技术架构

### 2.1 组件

1. **Menu Core（菜单核心）**：悬浮球 + 菜单渲染 + 模板定义 + `libstarryguard.so` + `CoreManifest`。
2. **服务端 Guard 模块**：核心构建登记/挑战/请求签名校验、配置加密下发、水印/撤销。
3. **客户端 Guard JNI 层**：`GuardNative.java`（薄封装） + `app/src/main/cpp/` native 实现。
4. **加密缓存 Store**：替换明文 SharedPreferences 的加密文件容器。
5. **后台维护接口/页面**：核心构建列表（启用/撤销）、游戏适配登记、审计日志。

### 2.2 信任链

- 构建机/离线：`core_release_ed25519` 私钥签 `CoreManifest` 与 `GameAdaptation`；公钥内嵌 native + 服务端。
- 客户端启动：native 校验 CoreManifest 签名/核心资源/guard 哈希 → 服务端登记 CoreBuild 白名单。
- 联机：`POST /v1/guard/challenge` 取挑战 → native 用构建验证密钥 + 设备/安装因子算 proof → 换短期 `session_key`；后续请求用会话密钥签名。
- 改包/改模板：CoreManifest 验签/核心哈希/请求签名失败 → 服务端拒绝下发；缓存设备/核心因子不匹配 → 解密失败。
- 模板上报（保留）：`POST /v1/native-menu/report` 上报清单快照 JSON + 指纹；服务端登记版本、审核、放行、统计；不把模板下发给客户端。
- 配置下发（加密）：report/entitlement/account-access/points-unlock/terms/startup-toasts/游戏适配数据使用会话密钥 AEAD 加密 + 服务端签名；客户端 native 解密。

### 2.3 CoreManifest 结构（构建时签名）

```json
{
  "schema": 1,
  "core_build_id": "<build_id: 时间戳/序列+随机种子摘要>",
  "core_version": "1.0.0",
  "template_hash": "<模板/资源 sha256>",
  "guard_hash": "<libstarryguard.so sha256>",
  "games": ["starry_self"],
  "watermark": "<构建/渠道水印编码>",
  "build_time": 1790000000,
  "params_variant": "<流水线随机变体编号>",
  "signature": "<Ed25519(canonical JSON without signature)>"
}
```

### 2.4 请求签名规范（服务端/客户端共用）

请求头：

- `X-Core-Id: core_build_id`
- `X-Core-Build: core_version`
- `X-Device-Id: device_id`
- `X-Guard-Session: session_id`（通过 handshake 后）
- `X-Timestamp: unix_ms`（允许 ±120s）
- `X-Nonce: random 16+ hex`（服务端缓存防重放）
- `X-Signature: hex(HMAC_SHA256(session_key, canonical_request))`

规范化串：`METHOD\nPATH\nX-Timestamp\nX-Nonce\nSHA256(raw_body)\nX-Device-Id\nX-Core-Id`。

### 2.5 密钥层级

| 密钥 | 生成/保存 | 用途 |
|---|---|---|
| `starry_release.jks` | 现有正式签名密钥，离线保管 | 只做 APK 安装/升级签名 |
| `core_release_ed25519` 私钥/公钥 | 新生成；私钥只放离线/构建机，公钥嵌 native + 服务端 | 签 CoreManifest / GameAdaptation |
| `core_build_key`（每构建） | `guard_build.py` 由 guard_seed 派生/包装；服务端登记验证密钥 | challenge proof / 首次会话密钥包裹 |
| `install_seed`（每安装） | native 随机生成或 Android Keystore 包装，存私有文件 | 缓存密钥派生 / 请求签名因子 |
| `session_key`（每次会话） | 服务端随机 32B，经核心密钥包裹下发 | 请求签名、配置下发 AEAD |
| `cache_key` | HKDF(core_hash + device_id + install_seed + salt + version) | 本地 12 层缓存加解密 |

## 3. 12 层混合加密流水线（Native）

实际原语：native 内置 SHA-256 / HMAC-SHA256（标准向量自检）用于 HMAC-CTR 密钥流、Encrypt-then-MAC 和密钥派生链；核心清单 Ed25519 验签在服务端登记时执行；后续可在同一流水线上叠加 AES-GCM/ChaCha20。

| 层 | 名称 | 实现内容 |
|---|---|---|
| 1 | 核心验签 | 校验 CoreManifest Ed25519 签名、guard/模板哈希 |
| 2 | 构建指纹 | CoreBuildId/params_variant 加入 KDF 上下文 |
| 3 | 设备安装绑定 | Android ID/device_id + install_seed + salt |
| 4 | 多段密钥拼装 | HMAC-SHA256 派生链拼 core_hash、设备因子、服务端 salt、代码内分散 shares |
| 5 | 标准流加密+认证 | HMAC-SHA256-CTR 密钥流 + Encrypt-then-MAC 加密认证明文载荷 |
| 6 | 完整性 MAC | HMAC-SHA256 覆盖版本/nonce/密文/上下文，防降级重放 |
| 7 | 自研置换 | 构建随机 S-box / 字节置换表（运行时伪随机生成） |
| 8 | 12 轮 Feistel/ARX | 12 星座命名内部轮函数，轮密钥/移位/异或混合 |
| 9 | 自定义容器 | 魔数伪装、TLV、版本号、假字段/诱饵区 |
| 10 | 运行隔离 | 仅 native 解密、JNI 最小面、控制流平坦化、缓冲清零 |
| 11 | 轻量自检 | 关键代码哈希/调试注入检测（加分信号，不封禁模拟器/正常用户） |
| 12 | 水印 | 构建/渠道/账号水印 + 密钥版本，可服务端撤销轮换 |

### 3.1 随机化规则

- **每构建**：`guard_build.py` 生成随机 `guard_seed` → 流水线变体/层顺序、S-box 种子、轮常量、JNI 符号名、字符串加密 seed、诱饵字段、缓存格式与魔数；生成 `guard_params.h` 与 `CoreManifest`。
- **每安装**：native 随机 `install_seed`/`install_id`；首次注册绑定设备；缓存每次写入随机 nonce。
- **每会话**：服务端随机 challenge/nonce/session_key；同一请求重放失效。
- 生成器必须确定性可复现（同一 seed = 同一构建产物，便于排障）；服务端登记 CoreBuildId；不改变任何业务判定结果。

## 4. 实施任务清单（确认后逐项执行）

### 阶段 0：构建/密钥/原生基础

- [ ] 0.1 生成新的 `core_release_ed25519` 密钥对：私钥放工作区外离线位置（如 `../01_tools/menu_core_ed25519.key`，不入库）；公钥/ key_id 写 `mod-menu/guard/core_public_key.json` 和后台配置。
- [ ] 0.2 新增构建工具 `mod-menu/tools/guard_build.py`：生成随机 `guard_seed` → 输出 `build/guard/core_manifest.json`、`guard_params.h`、`core_manifest.sig`、`register_guard_build.json`（含 core_build_id 与验证材料）。
- [ ] 0.3 接入 NDK：`app/build.gradle` 增加 `externalNativeBuild.cmake`，ABI 过滤 `arm64-v8a`、`armeabi-v7a`、`x86_64`，NDK 27.0.12077973，CMake 4.1.1；新增 `app/src/main/cpp/CMakeLists.txt` 与 `libstarryguard` 源文件。
- [ ] 0.4 新增 `app/src/main/java/com/starry/menu/host/guard/GuardNative.java`（JNI 薄封装）与启动初始化 `GuardRuntime.java`；所有 native 调用 try/catch 防崩溃，失败安全降级但不绕过校验。
- [ ] 0.5 新增 `WATCH`/测试脚本：native 单元测试（JVM 外独立 C++ test 或命令行 selftest）验证 12 层 roundtrip/tamper/设备绑定。

### 阶段 1：核心身份、挑战握手、请求签名、服务端校验

- [ ] 1.1 后端新增模型/表（`app/models.py` 或 `native_menu_models.py` + `main.py` 建表）：
  - `MenuCoreBuild`：`id/core_build_id`、`core_version`、`manifest_json`、`signature`、`core_hash`、`verify_key`、`watermark`、`status`（active/revoked）、`created_at`、`revoked_at`。
  - `GuardChallenge`：`challenge`、`device_id`、`core_build_id`、`expires_at`、`used_at`。
  - `GuardSession`：`session_id`、`core_build_id`、`device_id`、`session_key_hash`/加密存储、`expires_at`、`revoked`。
- [ ] 1.2 新增 `app/services/guard_service.py`：CoreManifest 验签、core_build 注册/查询/撤销、issue_challenge、verify_proof/issue_session、verify_request_signature（nonce 防重放 + 时间窗 + 会话绑定 + 状态检查）、`GUARD_ENFORCE_MODE=off|log|enforce`。
- [ ] 1.3 新增 `app/routers/guard.py`：`POST /v1/guard/challenge`、`POST /v1/guard/session`、`POST /v1/admin/native-menu/guard-builds/register`、`GET /v1/admin/native-menu/guard-builds`、`POST /v1/admin/native-menu/guard-builds/{id}/revoke`；admin 接口走现有 `require_admin` + 审计。
- [ ] 1.4 给 `/v1/native-menu/*` 接口加 Guard 依赖/中间件（先 `log` 模式只记录不拦截；验证稳定后切 `enforce`）；豁免 `/v1/guard/*`、公开静态资源；401/403 返回统一错误码 `guard_required` / `guard_invalid` / `core_revoked`。
- [ ] 1.5 客户端 `GuardNative.java` 实现 JNI：`nativeVerifyCoreManifest`、`nativeBuildChallengeProof`、`nativeDeriveSessionKey`、`nativeSignRequest`、`nativeDeviceFingerprint`、`nativeCoreInfo`。
- [ ] 1.6 客户端网络层改造：`RemoteNativeMenuGateway.java` 启动时先握手（challenge/session），所有请求附带 2.4 签名头；session 过期自动重新握手；`RemoteAccountGateway` 登录/注册/心跳如纳入保护则同步带签名（保留未纳入接口不变）。
- [ ] 1.7 生产/本地注册脚本：`mod-menu/tools/register_guard_build.py`（读取 `register_guard_build.json` 调后台接口）；后台设置/native 页面显示 CoreBuild 列表（先 API/CLI，阶段 3 补 UI 也可）。
- [ ] 1.8 后端测试 `tests/test_guard_service.py`：CoreBuild 注册/撤销、challenge 过期/复用、错误签名、重放、log/enforce 模式、现有接口不回归。

### 阶段 2：12 层加密缓存 + 构建随机化

- [ ] 2.1 native 源码落地：`guard_crypto.cpp`（AES-GCM/HMAC/HKDF/Ed25519）、`guard_kdf.cpp`、`guard_sbox.cpp`、`guard_feistel.cpp`、`guard_container.cpp`、`guard_decoy.cpp`、`guard_integrity.cpp`、`guard_watermark.cpp`、`guard_jni.cpp`；按 3.1 生成参数编译。
- [ ] 2.2 新增客户端 `GuardCacheStore.java`：统一文件读写接口 `read(scope)`/`write(scope, json)`/`clear(scope)`；scope 至少含 `entitlement`、`terms`、`account`；写入 `files/guard/cache.json.enc` 原子临时文件替换；读取失败按空缓存处理并触发在线刷新。
- [ ] 2.3 替换明文存储点：
  - `RemoteNativeMenuGateway.java` 的 `CACHE_PREFS = starlight_native_menu` 改为 `GuardCacheStore`（entitlement + feature_rules + auth_mode）。
  - `TermsContent.java` 的 `starlight_terms` SharedPreferences 改为 `GuardCacheStore`。
  - `RemoteAccountGateway.java` 的 token/账号快照如纳入加密则改 `GuardCacheStore`；初始化顺序保证 `GuardRuntime.init` 先于 `LocalMenuHost` 构造。
- [ ] 2.4 清理逻辑：首次成功写加密缓存后删除旧明文 prefs 文件（新版本未上线，仅本机测试残留清理；不保留明文回退）。
- [ ] 2.5 构建工具集成：Gradle `preBuild` 调用 `guard_build.py`（或读取环境变量 `GUARD_SEED`）生成 `guard_params.h`；把 `CoreBuildId` 写入 `BuildConfig`/资源；发布构建必须指定新 seed 并登记后台。
- [ ] 2.6 测试：Native 加解密 roundtrip / 篡改 / 换设备 / 换核心 / 20 seeds 交叉测试；缓存读写性能 < 20ms；`verifyModel`、现有功能回归。

### 阶段 3：配置加密下发 + 水印/撤销 + 后台维护 UI

- [ ] 3.1 后端 `app/services/guard_crypto.py`：用 `session_key` 做 AES-GCM 加密 + 服务端签名封装 `{v, key_id, nonce, ciphertext, sig}`；错误/过期返回明确错误码。
- [ ] 3.2 应用到敏感响应：`report`、`entitlement`、`account-access`、`points-unlock`、`terms`、`startup-toasts` 的 `data` 字段加密；客户端 native `nativeDecryptResponse` 验签解密后再交给现有解析逻辑；请求仍保持明文业务体 + 签名（后续可再加密请求体）。
- [ ] 3.3 水印/撤销：CoreManifest watermark 随构建下发；服务端 CoreBuild 管理可撤销；撤销后该构建的 challenge/所有后续请求拒绝并提示升级正版；心跳/风控日志记录 core_build/device/IP。
- [ ] 3.4 后台 UI（轻量）：在「后台设置」或「游戏列表（新）」增加防御区块：CoreBuild 列表（版本/哈希/水印/状态/撤销按钮）+ 游戏适配登记列表（game_id/版本/状态）；不做动态模板编辑。
- [ ] 3.5 端到端验收：
  - [ ] 正版模拟器 + 真机：全部现有功能通过；账号单设备互踢/条款后台改/积分解锁/VIP/定制/免费/版本样式正常。
  - [ ] 重签名改包 APK：服务端拒绝 + 缓存解密失败，无法使用。
  - [ ] 复制缓存到另一设备：解密失败。
  - [ ] 旧请求重放：拒绝；撤销 CoreBuild：拒绝。
  - [ ] 生产部署前备份；部署后 health=200；必要时通过 `GUARD_ENFORCE_MODE=log` 观察后再切 `enforce`。

## 5. 文件变更地图

### 客户端（mod-menu）

- 新增：`tools/guard_build.py`、`tools/register_guard_build.py`、`guard/core_public_key.json`、`app/src/main/cpp/CMakeLists.txt`、`app/src/main/cpp/guard_*.cpp/.h`、`app/src/main/java/com/starry/menu/host/guard/GuardNative.java`、`GuardRuntime.java`、`GuardCacheStore.java`。
- 修改：`app/build.gradle`（NDK/CMake/abiFilters/BuildConfig seed）、`RemoteNativeMenuGateway.java`（握手/签名头/加密响应/加密缓存）、`RemoteAccountGateway.java`（账号缓存加密/签名头按范围）、`LocalMenuHost.java`（Guard 初始化/错误处理）、`TermsContent.java`（terms 缓存加密）、`menu-ui` 渲染层（仅读取已解密数据，不改 UI 功能）。
- 文档：`mod-menu/MENU_DEFENSE_PLAN.md`（本文件）。

### 后端（auth-server）

- 新增：`app/services/guard_service.py`、`app/services/guard_crypto.py`、`app/routers/guard.py`、`tests/test_guard_service.py`、`tests/test_guard_delivery.py`。
- 修改：`app/models.py`（或 `native_menu_models.py` 新增 3 表）、`app/main.py`（ensure_schema/注册路由）、`app/routers/native_menu.py`（Guard 依赖 + 响应加密）、`app/routers/client.py`（按需给账号接口加签名校验）、`app/routers/admin.py` 或 `native_menu.py`（CoreBuild 管理 API）、`static/admin/*`（防御列表 UI）、`docs/API.md`、`docs/NATIVE_MENU_REVIEW.md`、`README.md`。

## 6. 影响程度、优点与弊端

### 6.1 影响程度

- 功能：现有全部功能无行为变化；仅新增启动握手（一次，毫秒级）与请求头/响应解包。
- 兼容性：不限制模拟器/root；不强制 Play Integrity；用户无感。
- 体积：native so 约增加 0.3–1 MB（3 ABI）。
- 性能：启动/开菜单额外 <20ms 级；仅小体量配置加解密。
- 维护：模板固定情况下无需维护动态模板；只需 CoreBuild 注册/撤销、游戏适配登记、密钥轮换、水印/风控；构建机多一步 `guard_build.py` + 后台登记。
- 上线：新版尚未上线，可直接随首发版本发布，无需旧版兼容。

### 6.2 优点

- 改包/换皮拿不到服务端模板/配置且本地缓存解不开，直接打击二改倒卖。
- 悬浮球核心锚点与宿主解耦，未来寄宿任意游戏包无需重做身份体系。
- 标准密码学 + 自研 12 层混淆 + 构建/安装/会话随机化，逐版本提高破解成本。
- 功能完整性不受损，现有 175 项后端测试与客户端功能继续保留。

### 6.3 缺点与风险

- 高水平逆向在足够时间/算力下仍可能还原单构建；方案是提高门槛而非绝对安全。
- 核心签名私钥丢失/泄露风险：必须离线备份、分权管理；泄露后紧急轮换并撤销旧 CoreBuild。
- native ABI/ROM 兼容性风险：需真机 + 模拟器回归，加入安全失败诊断，避免误伤正版用户。
- 自研 12 层需要严谨测试与版本化，不能影响业务逻辑或导致正常构建无法解密。
- 原包原样倒卖需账号/设备授权 + 水印 + 风控配合，单靠加密不能解决。

## 7. 后台人工控制与自动化边界

### 7.1 每次打包自动完成（无需后台人工操作）

- 打包脚本/Gradle 自动生成新的 `guard_seed`、`CoreBuildId`、`guard_params.h`，重新生成缓存格式参数与随机变体。
- 自动签 `CoreManifest` 与当前游戏 `GameAdaptation`，自动把核心构建/游戏适配/水印信息通过**构建令牌**注册到后台（CI 构建机使用专用 build token，只有 register 权限，没有撤销/改配置权限）。
- 运行期自动完成：challenge 握手、session key 协商、请求签名、响应验签解密、12 层缓存加解密、设备/安装绑定、失败记录、心跳校验、版本水印上报。
- 正常发布流程不要求每次人工到后台点开关或登记：**打包完成并安装即可用**。

### 7.2 后台需要提供的人工控制（按优先级）

| 控制项 | 作用 | 自动化程度 | 建议优先级 |
|---|---|---|---|
| 核心构建列表/详情 | 查看 CoreBuildId、版本、构建时间、水印、哈希、使用设备数、状态 | 构建自动写入，人工查看/筛选 | P0 |
| 撤销/恢复 CoreBuild | 紧急停用泄露/被破解的构建，后续请求拒绝并提示升级 | 人工触发（后台按钮） | P0 |
| 防御模式开关 | `off / log / enforce` 切换；误伤时快速回退 `log` 或关闭，无需发版 | 人工切换 | P0 |
| 最低核心版本/强制升级 | 设置 `min_core_version`，老核心构建提示升级并限制下发 | 人工设置 | P0 |
| 游戏适配列表 | 按 game_id 查看适配版本、状态；支持单个游戏适配撤销/禁用 | 构建自动注册，人工可禁用/撤销 | P1 |
| 异常与拦截日志 | 查看 `bad_signature/challenge_expired/replay/cache_decrypt_failed/revoked_core` 等事件，按 CoreBuild/设备/IP 聚合 | 自动记录，人工查看 | P0 |
| 封禁与白名单 | 拉黑恶意设备/账号/IP；给个别误伤设备临时白名单 | 人工操作；风控可自动告警 | P1 |
| 水印/泄漏追踪 | 按水印编码查 CoreBuild/渠道/分发批次；联动撤销 | 水印自动写入，人工查询处理 | P1 |
| 密钥/构建令牌管理 | 轮换 build token、登记/吊销核心公钥、密钥版本管理 | 人工（低频） | P1 |
| 审计日志 | 记录 core 注册、撤销、模式切换、最低版本修改、手动封禁 | 自动记录 | P0 |

### 7.3 推荐的最小 MVP（第一阶段就要有）

1. 后台「防御核心」列表：CoreBuild 列表 + 状态 + 撤销按钮 + 搜索。
2. 总开关：防御模式（off/log/enforce）和 `min_core_version`，保存到 `site_settings`，通过限制级接口/后台 Tab 即时生效（无需重启服务）。
3. 异常日志查询：时间、CoreBuild、设备、IP、失败原因、次数。
4. 审计记录：谁在什么时间撤销/切换/改最低版本。
5. 其余游戏适配撤销、封禁白名单、水印查询可做第二阶段；不增加每游戏模板维护工作。

### 7.4 你后续的实际操作流程

1. 首次一次性配置：生成核心密钥、后台创建 build token、配置公钥。
2. 每次打包：执行打包命令 → 自动生成随机 seed、签名、注册 CoreBuild/游戏适配/水印，**不需要人工进后台**。
3. 日常：只在发现破解/泄露/误伤时，进后台撤销构建、切模式、设最低版本或封禁设备；平时全部自动。

## 8. 执行采用参数（已落地）

1. 核心签名密钥：新建独立 Ed25519 密钥对（推荐，默认）；私钥存放路径由你指定（默认工作区外 `../01_tools/menu_core_ed25519.key`）。
2. 首批 ABI：`arm64-v8a`、`armeabi-v7a`、`x86_64` 全部保留（默认）。
3. 水印粒度：构建版本 + 渠道 + 账号/购买者标识（默认先做构建版本 + 渠道，账号级预留字段）。
4. 防御模式：生产当前已设为 `enforce`（已在模拟器完整验证；新版尚未上线，如还有其他测试设备可在后台「防御风控」Tab 临时切 `log`/`off`）。
5. 客户端保护范围：所有 `/v1/native-menu/*` 请求签名 + 响应加密；本地缓存加密覆盖 entitlement、terms、账号登录态/资料。账号登录/注册/心跳接口暂未纳入 Guard 签名（菜单配置/下发主链路已全部覆盖）。

## 9. 实施记录（2026-12-18）

### 9.1 已上线内容

- 核心构建：`gcb_20261218130656_e9c9931e`（version 1.0.0，watermark `wm_20261218130656_dd570e`，状态 active）；旧构建 `gcb_20261218125612_9412ceff` 已撤销。
- 核心密钥：私钥 `../01_tools/menu_core_ed25519.key`、构建令牌 `../01_tools/guard_build_token.txt`（均在工作区外，不入库）；公钥 `mod-menu/guard/core_public_key.json` + 生产 `.env GUARD_CORE_PUBLIC_KEY`。
- 宿主证书绑定：当前 release APK 签名证书 SHA-256 `83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d` 写入核心清单 `host_certs`，握手 challenge/session proof 均绑定；重签名宿主（不同证书）返回 `403 host_cert_mismatch`。
- Native：`libstarryguard.so`（arm64-v8a / armeabi-v7a / x86_64），实现 SHA-256/HMAC、challenge proof、请求签名、12 层缓存编解码、响应解密、自检（SHA256/HMAC 向量 + 缓存 roundtrip/tamper/device 绑定）。
- 后台：新增表 `menu_core_builds` / `guard_challenges` / `guard_sessions` / `guard_events`；接口 `POST /v1/guard/challenge`、`POST /v1/guard/session`、`GET/POST /v1/admin/native-menu/guard-builds*`、`guard-settings`、`guard-events`；`/v1/native-menu/*` 统一 Guard 依赖（off/log/enforce）+ 有效会话响应加密。
- 后台新增独立 Tab「防御风控」（全中文）：页内二级 Tab 分「核心构建」与「拦截与事件」两张表；含核心构建列表/撤销/恢复、防御模式（关闭/观察记录/强制拦截）、最低核心版本、按事件类型/核心构建编号/设备编号筛选的拦截事件列表、自动审计日志。
- 生产部署：`/www/wwwroot/starlight-mod-auth`，部署前备份 `/root/starlight-mod-auth_before_guard_20261218130430.tgz`（app/static/.env）；当前防御模式 `enforce`。
- 客户端已接入：`menu-ui/src/main/java/com/starry/menu/host/guard/{GuardNative,GuardRuntime,GuardCacheStore}.java`、`app/src/main/java/com/starry/menu/host/GuardAccountCache.java`、`app/src/main/cpp/{guard.cpp,CMakeLists.txt,guard_params.h}`、`app/src/main/java/com/starry/menu/host/{RemoteNativeMenuGateway,RemoteAccountGateway,MenuShellActivity}.java`、`menu-ui/.../view/TermsContent.java`、`tools/{guard_build.py,register_guard_build.py}`。

### 9.2 验收证据

- 后端测试：`python -m unittest discover -s tests -p 'test_*.py'` → **178 tests OK**（含新增 Guard 全流程/篡改/重放/撤销/最低版本/宿主证书/后台 Tab 接线测试）。
- 客户端：`:menu-model:verifyModel`、`:app:assembleRelease` 均 BUILD SUCCESSFUL。
- 模拟器（LDPlayer x86_64）实测：正版 APK 在生产 `enforce` 下握手并正常拉取配置，CoreBuild `request_count=12`、加密缓存 `files/guard/ent.*.bin`/`terms.bin` 更新、旧明文 `starlight_native_menu.xml`/`starlight_terms.xml` 为空；未签名请求 `403 guard_required`；错误宿主证书 `403 host_cert_mismatch`；后台 `/admin/` 与 `/admin/js/guard.js` 返回 200。
- 每次打包自动流程（一条命令）：`python tools/build_guard_release.py --version 1.0.0 --games starry_self` → 内部依次执行 `guard_build.py new`（新随机 seed/CoreBuildId/水印/清单）→ `gradlew :app:assembleRelease --offline` → `register_guard_build.py` 自动登记，无需人工进后台（支持 `--dry-run` / `--skip-register`）。
- 紧急回滚：后台「防御风控」切 `log`/`off` 或撤销 CoreBuild；后台代码可解压备份 `/root/starlight-mod-auth_before_guard_20261218130430.tgz` 覆盖 `app/static/.env` 后重启 `starlight-mod-auth`。

### 9.3 后续可选（P1，不影响当前主链路）

- 游戏适配独立列表/单游戏禁用、设备/账号/IP 封禁与白名单、水印查询、构建令牌/核心公钥轮换界面。
- 账号登录/注册/心跳接口也纳入 Guard 请求签名（当前这些接口未签名，但菜单放行/配置/条款/缓存全部受保护）。
- native JNI 符号随机化/更强控制流混淆；每天/每构建随机已落地，若需要可再加 instruction-level 混淆。
