# 星光菜单 Guard 防御（现行实现）

> 状态：**已实现（schema 2 / cache v2）**。模板唯一实现，游戏私有工程只做配置与薄包装；打包自动生成新核心、签发清单、登记后台并校验，无需人工进后台登记。

## 1. 组件与边界

- 模板：`mod-menu/app/src/main/cpp/guard.cpp` + 构建期生成 `guard_params.h`；`menu-ui/.../guard/{GuardNative,GuardRuntime,GuardCacheStore}`；`bootstrap-shared/src/com/starry/magic/guard/{GuardEd25519,GuardBoot}`；`tools/{guard_build.py,xgyx_tool.py,pack_guard_payload.py,verify}`。
- 游戏私有工程：`mod-menu/mod-menu-games/<game>/` 独立 Gradle 工程，只保留游戏 catalog/overlay/host、hook、bootstrap 引导类、资源和薄包装脚本；构建时单向同步模板通用文件到私有 host 忽略目录，模板不回写游戏代码。共享脚本/引导校验层不复制到每个游戏。
- 保护范围：菜单载荷加载（menu/hook/guard）、握手与请求签名、下发配置/条款响应加解密、entitlement/terms/account/公告已读缓存、放行门控。游戏功能逻辑与 JS/so 本身不在加密范围（原目标如此）。
- 不在范围/不宣称：Play Integrity、硬件远程证明、OLLVM 控制流平坦化、指令级地址随机。`host_cert` 仍由客户端上报，seed 在设备上可被提取；方案目标是消除免签名替换与低成本改包，非无限算力绝对安全。

## 2. 自动打包链路

1. `build_payload.sh` 调 `guard_build.py prepare`：每次打包生成新 32B `guard_seed` → 新 `CoreBuildId`、`watermark`、`params_variant`、12 层顺序、标签 XOR 掩码、每方法随机 JNI 内部符号名；写私有 `guard_params.h` 与 `build/guard/state.json`。随后清 `host/.cxx`/`host/build`，同步模板通用 Java 与 `guard.cpp`，Gradle 编译 host（menu.apk 内含 `lib/arm64-v8a/libstarryguard.so`）并编译 hook。
2. `pack_payload`（`04_scripts/<game>/pipeline.json`）：`pack_guard_payload.py` 调共享 `xgyx_tool.py pack` 生成 `cargo.bin`；调 `guard_build.py finalize` 计算 `menu.apk`/`hook.so`/`guard.so` 的大小与 sha256，生成 schema 2 `CoreManifest`，用离线 `01_tools/menu_core_ed25519.key` Ed25519 签名，写 `build/guard/{core_manifest.json,register_guard_build.json,registered.json}`；用构建令牌自动登记后台，失败默认退出非 0（仅 `--dev-skip-register` 调试，产物会被 `verify --release` 拒绝）。同时生成 `starry_guard_pin.json`（canonical manifest 字节 base64 + 签名 + game_id/package/core 信息）。
3. `build_bootstrap.sh`：编译游戏 bootstrap 与 `bootstrap-shared`（`GuardEd25519/GuardBoot`）。
4. `assemble_*.sh`：`merge_apk_*.py` 把 `assets/starry_guard_pin.json` 作为新 ZIP 条目注入（重复报错）；组装、zipalign、v1/v2/v3 签名、插入 XGYX；随后 `guard_build.py verify --apk <final> --game-dir <私有工程> --release --apksigner <apksigner>` 校验：pin 资产存在、Ed25519 签名、canonical manifest、条目大小/哈希、宿主证书与签名证书 SHA-256 一致、apksigner v1/v2/v3 通过、登记标记 registered=true 且 core_build_id 一致。任一步失败不产生可交付正式包。

## 3. CoreManifest schema 2 与 pin

canonical JSON（UTF-8、`sort_keys=True,separators=(",",":")`）字段：

```json
{
  "schema": 2,
  "core_build_id": "gcb_<UTC时间戳>_<seed前4字节>",
  "core_version": "1.0.0",
  "template_hash": "sha256(menu.apk)",
  "guard_hash": "sha256(libstarryguard.so)",
  "hook_hash": "sha256(hook.so)",
  "games": ["<game_id>"],
  "watermark": "wm_<时间戳>_<seed字节4..7>",
  "build_time": 1790000000,
  "params_variant": 1234567890,
  "host_certs": ["<宿主签名证书 SHA-256>"],
  "artifacts": {
    "menu.apk": {"name": "menu.apk", "size": 1, "sha256": "..."},
    "hook": {"name": "lib<game>_hook.so", "size": 1, "sha256": "..."},
    "guard.so": {"name": "libstarryguard.so", "size": 1, "sha256": "..."}
  }
}
```

- `assets/starry_guard_pin.json`：`schema=2`、`game_id`、`package`、`core_build_id`、`core_version`、`watermark`、`manifest_b64`（canonical manifest 原始字节）、`signature`（hex）。位于受 APK 签名保护的 ZIP 条目中。
- 模板独立宿主使用 `finalize --template-only`（`template_hash=sha256(StarlightCatalog.java)`、无 hook/pin），登记与自检逻辑相同。

## 4. 引导层校验与失败行为

`GyzwPayloadLoader` / `Zwdzjs2PayloadLoader` 调用 `GuardBoot.verifyAndParse(app, Config(gameId, hookEntryName))`：

1. `GuardEd25519.selfTest()`（RFC 8032 测试向量 + 篡改拒绝）必须通过。
2. 读取 APK 签名块 XGYX，解析容器并校验条目自带 sha256、容器 game_id。
3. 读 `assets/starry_guard_pin.json`，校验 schema/game_id/package 与运行期一致；用内嵌公钥 `GUARD_CORE_PUBKEY`（与 `guard/core_public_key.json` 一致）验签 canonical manifest。
4. 校验 manifest 的 core_build_id/core_version/watermark 与 pin 一致、games 含本游戏、`host_certs` 含运行期 PackageManager 计算出的签名证书 SHA-256。
5. 校验 XGYX `menu.apk` sha256=`template_hash`、hook sha256/size=`hook_hash`、顶层 `lib/arm64-v8a/libstarryguard.so`=`guard_hash`，且 menu.apk 内 guard.so 与顶层逐字节一致。
6. 全部通过才返回字节给 loader 释放、`System.load(hook)`、DexClassLoader 加载 menu、反射 overlay init；任一失败记录 `payload denied: <reason>` 并直接 return（不加载 hook/menu/悬浮球，不崩溃游戏）。

## 5. Native Guard v2 实现

- 每构建随机：`guard_seed` → verify_key（`HMAC(seed,"guard-core-build-key-v1")`）、S-box/轮密钥、缓存头 magic/variant/order 校验字节、水印 tag；`GUARD_LAYER_ORDER[12]` 为 seed 派生的 12 层置换；所有协议标签（core-key/sbox/round/device/cache-key/cache/magic/proof/session/enc/mac/resp）以每构建 XOR 掩码密文放在 `guard_params.h`，运行时解码；JNI 方法由 `JNI_OnLoad` + `RegisterNatives` 绑定到每构建随机命名且隐藏导出的静态函数，动态符号仅 `JNI_OnLoad`。
- 12 层变换（顺序随构建）：S-box、反转、左旋/右旋、3 种 ARX 字节轮、XOR keystream、nibble swap、位置 XOR、反转+XOR；加密按 `GUARD_LAYER_ORDER`、解密逆序，逆变换均在 `nativeSelfTest` 与缓存 roundtrip 中验证。
- 缓存 v2：`HMAC-SHA256-CTR` 流加密 + Encrypt-then-MAC（`guard-cache-v1|scope|core_build_id|nonce|ct`），12 层变换覆盖 `ct||tag`；头部含 4B seed 派生 magic、版本 2、variant、WM tag、nonce、长度、随机长度诱饵。旧 v1 缓存解密失败按空缓存重新在线拉取。
- 响应加密：`HMAC-SHA256-CTR` + `payload_tag("resp")`；请求签名：`HMAC-SHA256(session_key, METHOD|path|ts|nonce|body_sha|device_id|core_build_id)`。
- 自检：SHA256/HMAC 标准向量、层顺序合法置换、标签非空/可解码、缓存 roundtrip/篡改拒绝/换设备拒绝；`GuardRuntime.init` 要求 selftest == `ok`，否则 `available=false`（功能按未放行处理）。

## 6. 设备绑定与缓存

- `device_id`：SSAID 可用时每次启动重新计算 `dev_ + sha256("ver=v5|ssaid="+ssaid)[:32]`；仅 SSAID 不可用时回退本地随机持久化。
- `install_seed`：API 23+ 用 AndroidKeyStore（alias `starry_guard_install`，AES-256-GCM，不可导出）包装存 `starlight_guard`；首次读到旧明文自动迁移；API 21-22 或 Keystore 异常回退私有明文并打日志，不阻断启动。
- 缓存 scope：`entitlement + 清单指纹`、`terms`、`account`、公告已读集合；明文 `starlight_native_menu`/`starlight_terms` 只清不读；`device_id`/`auth.game_id` 保留明文。
- 失败安全：Guard 不可用/被拒绝时 entitlement 为空，功能不可用；`RemoteNativeMenuGateway` 收到 401/403 的 `guard_required/guard_invalid/core_revoked/core_unknown/core_version_too_low/host_cert_mismatch/invalid_proof/guard_replay` 强制全禁并写入加密缓存直到下次在线恢复。

## 7. 后台

- 路由/表/响应字段不变；`app/services/guard_service.py` 在 register 时校验 Ed25519 签名、host_certs 白名单、schema 2 `template_hash/guard_hash/hook_hash`/artifacts/大小/一致性（schema 1 仍兼容模板旧模式与测试）。无数据库迁移、无后台 UI/静态页面改动；现有「防御风控 → 核心构建/拦截与事件」展示自动登记记录。
- 生产必须保持 `guard.mode=enforce`（后台「防御风控」设置；缺省回退 `log` 时不拦截未签名请求且响应不加密，Guard 等同失效）。构建令牌仅用于登记（`X-Guard-Build-Token`），与管理员令牌、签名私钥分离。
- 协商与校验：challenge 120s 一次性、session 12h、请求时间窗 ±120s、nonce 会话内防重放 180s、响应按 session_key 加密封装。

## 8. 构建/校验命令

```powershell
# 模板宿主
python mod-menu\tools\build_guard_release.py --version 1.0.0 --games starry_self

# 游戏完整流水线（各阶段自动 prepare/finalize/register/verify）
bash 04_scripts/pipeline.sh 光阴之外 run build_payload
bash 04_scripts/pipeline.sh 光阴之外 run pack_payload
bash 04_scripts/pipeline.sh 光阴之外 run build_bootstrap
bash 04_scripts/pipeline.sh 光阴之外 run assemble

# 独立发布校验
python mod-menu\tools\guard_build.py verify --apk <final.apk> --game-dir <私有工程> --game-id <id> --package <pkg> --release --apksigner <apksigner>
```

- 负向验收：替换 XGYX 内 menu.apk/hook 或重算容器 sha 后 `verify` 必须失败；不同构建的 guard.so/param header 互不通用（seed 派生的层顺序/标签/magic/密钥不同、guard_hash 不同）；`nativeSelfTest` 失败时功能不可用。
- 密钥轮换：更换 Ed25519 密钥需同时更新 `guard/core_public_key.json`、服务端 `GUARD_CORE_PUBLIC_KEY` 与 `GuardBoot` 内嵌公钥常量；构建令牌轮换仅更新 `01_tools/guard_build_token.txt`/env 与服务端。
