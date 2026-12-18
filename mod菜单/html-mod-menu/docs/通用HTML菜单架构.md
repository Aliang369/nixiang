# 通用 HTML MOD 菜单架构设计 v1

> 日期：2026-12-16
> 状态：设计稿，配合 `prototype/index.html` 评审，不是可上线实现。
> 核心决策：一套 HTML 外壳 + 一套宿主协议 + 每游戏一个功能适配层；同一份外壳支持“游戏内嵌 WebView”和“独立悬浮 App”两种宿主。
>
> 路线参照：斌哥的 S 家族（异世界当欧皇 / 修仙王朝模拟器 / 暗影猎手）就是“HTML 菜单 + WebView 容器 + Java 桥”这套形态；本方案把它做成游戏无关的通用外壳，并补上独立悬浮宿主。

## 一、目标与非目标

### 目标

- 菜单的布局、视觉、交互、状态反馈和无障碍行为只维护一份。
- 换游戏只换菜单清单和功能适配层，不改 HTML 外壳。
- 两种宿主共用同一份页面；宿主差异被收在协议和宿主实现里。
- 对执行结果诚实：未连接、无权限、执行失败、未生效都不能显示成“已开启”。
- 原型可离线打开，不依赖服务器、外部字体或 CDN。

### 非目标

- 不在本阶段实现游戏 hook、JNI、注入、悬浮 App、卡密或后台。
- 不让 HTML 自动识别任意游戏并自动生成功能；那需要游戏侧适配或运行时分析。
- 不复制现有星光原生菜单，也不修改 `starry-mod-menu`。
- 不设计具体的商品、登录、支付或风控。

## 二、分层

```text
┌──────────────────────────────────────────┐
│            菜单清单（每个游戏提供）        │
│  tabs / sections / items / 控件约束        │
└──────────────────┬───────────────────────┘
                   ↓
┌──────────────────────────────────────────┐
│        通用 HTML 外壳（唯一一份）          │
│  渲染 / 交互 / 校验 / 状态机 / 无障碍        │
└──────────────────┬───────────────────────┘
                   ↓  版本化 JSON 消息
┌──────────────────────────────────────────┐
│              宿主桥                        │
│  内嵌 WebView 宿主 或 独立悬浮宿主          │
│  窗口 / 安全区 / 输入法 / 持久化 / 生命周期  │
└──────────────────┬───────────────────────┘
                   ↓  只允许清单声明的 actionId
┌──────────────────────────────────────────┐
│          游戏功能适配层（每个游戏一个）      │
│  actionId → 该游戏实际的修改/查询实现        │
└──────────────────────────────────────────┘
```

边界一句话：**HTML 只做菜单，宿主只做承载与转发，适配层只做本游戏功能。**

## 三、两类宿主

| | 内嵌 WebView 宿主 | 独立悬浮宿主 |
|---|---|---|
| 运行位置 | 被修改的游戏进程内 | 独立 App；与游戏之间可选 IPC |
| 显示方式 | Activity decorView 中的 WebView/容器，或 Dialog | 系统悬浮窗 WebView |
| 页面来源 | APK 内本地 assets，经 AssetLoader 加载 | App 内本地 assets |
| 优势 | 延迟低、生命周期跟随游戏、无需额外进程 | 不重打每个游戏包、统一入口 |
| 限制 | 每游戏仍要注入外壳和适配层 | 无适配器时只能展示，不能真实改游戏；需悬浮窗权限 |
| 功能执行 | 同进程适配器直接调用本游戏实现 | 需已建立的进程间通道/伴侣适配器；未连接则明确降级 |

共同遵循：

1. 同一套 HTML/CSS/JS 和同一套消息协议；不允许为某个宿主复制页面分支。
2. 宿主负责窗口、坐标、安全区、输入法、返回键、生命周期、触摸和本地存储。
3. 页面不直接申请权限、不读文件、不调用游戏函数、不拼接原生命令。
4. 页面不根据游戏名做 if/else；所有差异来自清单和宿主能力。

### 3.1 内嵌 WebView 宿主建议

- 在游戏 Activity 的 decorView 上挂载全屏透明容器，或在需要时使用 Dialog；与 WB 的原生挂载思路类似，但不复用其代码。
- 页面通过 `WebViewAssetLoader` 从本地 assets 加载，生产环境不使用 `file://` 或远程 URL。
- JS ↔ 原生优先用 `WebViewCompat.addWebMessageListener`（限制 origin 和 main frame）；旧 WebView 才退回受白名单约束的 `addJavascriptInterface`。
- 原生到页面用 `postWebMessage` 投递；页面未就绪时宿主排队，收到 `ui.ready` 后再 flush。
- 宿主为页面提供安全区、屏幕尺寸、键盘高度、主题和当前游戏 ID；不把 Activity/Context 暴露给 JS。

### 3.2 独立悬浮宿主建议

- 宿主是独立 App，负责悬浮窗权限、前台服务、窗口拖动和系统栏避让，内部加载同一份本地页面。
- 页面关闭/收起由宿主命令控制；系统返回键先关面板，不直接杀进程。
- 通过受认证的通道连接游戏内适配器（具体用 Binder、AIDL、socket 还是伴侣进程，留到实现阶段决定）。
- **找不到适配器时，宿主必须把能力报告为只读/不可用**；页面显示“当前没有该游戏的功能适配”，不能假装开关有效。
- 悬浮窗如果覆盖其他应用，必须遵守 Android 的悬浮窗和后台限制，不能把权限当成功能已接入的证明。

## 四、清单格式

清单由宿主或适配层提供，是纯 JSON；外壳不执行清单里的代码。

```json
{
  "schemaVersion": 1,
  "game": { "id": "demo.game", "name": "示例游戏" },
  "menu": {
    "title": "星光菜单",
    "subtitle": "本地演示 · 未连接真实游戏",
    "theme": "starlight"
  },
  "tabs": [
    {
      "id": "gameplay",
      "label": "玩法",
      "icon": "spark",
      "sections": [
        {
          "id": "combat",
          "title": "玩法增强",
          "items": [
            {
              "id": "combat.one_hit",
              "type": "toggle",
              "actionId": "gameplay.one_hit",
              "label": "秒杀",
              "description": "仅作演示，不对应真实游戏功能",
              "default": false,
              "risk": "low",
              "requires": []
            },
            {
              "id": "combat.damage",
              "type": "slider",
              "actionId": "gameplay.damage",
              "label": "伤害倍率",
              "description": "拖动后由适配器返回实际生效值",
              "min": 1, "max": 100, "step": 1, "unit": "x",
              "default": 10,
              "risk": "medium"
            }
          ]
        }
      ]
    }
  ]
}
```

### 4.1 控件类型

| type | 值 | 典型交互 |
|---|---|---|
| `toggle` | boolean | 点击立即提交；显示 busy/applied/error |
| `slider` | number | 拖动更新预览，释放或停止输入后提交；宿主返回值覆盖预览 |
| `choice` | string | 分段选择，选中后提交 |
| `input` | string | 提交一次文本；长度和格式由清单限制 |
| `action` | 无持久值 | 执行一次操作，可配确认和危险色 |
| `note` | 无 | 只读说明/状态，不产生 action |

每个条目必须有稳定的 `id`；产生副作用的条目必须有 `actionId`。`actionId` 在同一清单内唯一，由宿主白名单校验。

### 4.2 公共字段

| 字段 | 说明 |
|---|---|
| `label` / `description` | 页面展示文字；宿主负责本地化 |
| `risk` | `low` / `medium` / `high`；高风险需确认 |
| `requires` | 需要的能力，如 `state.read`；缺失时禁用并说明原因 |
| `default` | 首次进入的展示值，不代表已执行成功 |
| `confirm` | `none` / `once`；危险动作建议必须确认 |
| `tags` | 可选的短标签，如“推荐”“实验” |
| 展示提示 | `icon`、`tag`、`buttonLabel`、`tone`、`placeholder`、`unit` 等只影响外观，不改变动作语义；缺少时使用外壳默认样式 |

## 五、宿主协议（v1）

### 5.1 启动握手

页面先发 `menu.bootstrap`：

```json
{
  "protocol": 1,
  "type": "request",
  "requestId": "boot-1",
  "op": "menu.bootstrap",
  "payload": {}
}
```

宿主一次返回宿主信息、游戏信息、清单和初始状态：

```json
{
  "protocol": 1,
  "type": "response",
  "requestId": "boot-1",
  "ok": true,
  "result": {
    "host": {
      "kind": "embedded",
      "displayMode": "panel",
      "capabilities": ["state.read", "state.events", "action.invoke", "ui.close"],
      "safeArea": { "top": 0, "right": 0, "bottom": 0, "left": 0 }
    },
    "game": { "id": "demo.game", "name": "示例游戏" },
    "manifest": { },
    "state": { "revision": 1, "items": { } }
  }
}
```

### 5.2 请求动作

页面只发送清单里出现过的 `actionId`：

```json
{
  "protocol": 1,
  "type": "request",
  "requestId": "act-17",
  "op": "action.invoke",
  "actionId": "gameplay.damage",
  "payload": { "value": 25 }
}
```

成功响应必须带权威状态：

```json
{
  "protocol": 1,
  "type": "response",
  "requestId": "act-17",
  "ok": true,
  "result": {
    "state": { "revision": 2, "items": { "combat.damage": { "value": 25, "status": "applied" } } }
  }
}
```

失败时：

```json
{
  "protocol": 1,
  "type": "response",
  "requestId": "act-17",
  "ok": false,
  "error": {
    "code": "UNAVAILABLE",
    "message": "当前游戏没有接入这个功能"
  }
}
```

### 5.3 事件

宿主可以主动推送状态，例如服务端撤销了权限、游戏断开或功能被游戏重置：

```json
{
  "protocol": 1,
  "type": "event",
  "event": "state.changed",
  "payload": { "state": { "revision": 3, "items": { "combat.one_hit": { "value": false, "status": "revoked" } } } }
}
```

### 5.4 规则

- `requestId` 唯一；响应按 ID 匹配，不按到达顺序猜测。
- 同一 action 同时只允许一个 in-flight；重复点击合并或忽略，不重复下发。
- 默认超时 10 秒；超时显示失败/未知，不假装成功。
- `action.invoke` 必须在宿主侧再次校验 actionId、参数类型、范围和权限。
- `state.revision` 单调递增；旧 revision 的响应不能覆盖新状态。
- 只传输 JSON-safe 值；不传函数、二进制或任意命令字符串。
- 错误码至少覆盖：`UNAVAILABLE`、`INVALID_ARGUMENT`、`BUSY`、`TIMEOUT`、`DENIED`、`INTERNAL`。

### 5.5 能力协商

| capability | 作用 | 缺失时 |
|---|---|---|
| `state.read` | 读取初始/当前状态 | 只显示默认值和只读提示 |
| `state.events` | 接收状态变化 | 操作后只依赖响应 |
| `action.invoke` | 真正执行动作 | 禁用所有带 actionId 的控件 |
| `ui.close` | 页面请求关闭面板 | 关闭按钮交给宿主处理 |
| `settings.persist` | 记忆 UI 偏好 | 只保存在页面内存 |

宿主能力不是游戏功能授权；即使有 `action.invoke`，适配层仍可拒绝某个动作。

## 六、适配层契约

每个游戏实现一个薄适配层，最少做三件事：

1. 返回该游戏的清单和初始状态；
2. 登记允许的 `actionId`，把输入转换成该游戏的实际操作；
3. 返回执行后的权威状态，或明确错误。

建议接口（语言随宿主，不要求 Java）：

```text
getManifest(gameId) -> Manifest
getState(gameId) -> State
invoke(gameId, actionId, payload) -> Result<State>
subscribe(gameId) -> StateEvent stream
```

适配层禁止：

- 把偏移、RVA、JNI 方法名或包名写进 HTML；
- 接受任意数字 slot 并直接透传；
- 在没有权限/没有连接时返回成功；
- 因 UI 点击而静默改变其他功能状态。

## 七、安全边界

- **本地资源**：正式版不允许远程 HTML、远程脚本或 eval；CSP 默认 `default-src 'self'`，生产版再收紧到无 inline。
- **消息白名单**：宿主只接受已声明的 op、actionId 和类型；未知消息直接拒绝。
- **内容转义**：清单里的文字以文本节点渲染，不把不可信字段塞进 `innerHTML`。
- **权限**：页面不能申请悬浮窗、读存储、安装 APK 或执行 shell；这些都是宿主自身的事。
- **认证**：独立宿主的跨进程通道需要认证和重放保护；签名/包名只能作为辅助条件，不能只靠包名。
- **秘密**：HTML 不放卡密、服务端密钥、证书私钥或调试后门。
- **危险动作**：高风险动作必须确认，并在 UI 上显示影响范围；执行失败不重试到无限循环。

## 八、视觉规范（本原型采用）

沿用现行星光色的有效值，不使用已作废的旧紫色：

| Token | 值 | 用途 |
|---|---|---|
| 深夜底 | `#0E0F23` / `#141834` | 页面和面板的深空底 |
| 星夜底 | `#1A1B3A` | 中层背景 |
| 品牌紫 | `#8B5CF6` | 选中、开态、主按钮 |
| 品牌深紫 | `#7C3AED` | 渐变末端、按下态 |
| 品牌柔紫 | `#A78BFA` | 描边、高光、次级强调 |
| 星光白 | `#F4F0FF` / `#E8E8F5` | 主文字 |
| 次级文字 | `#B8B8D4` | 描述 |
| 弱化文字 | `#7A7A9E` | 辅助说明 |
| 成功 | `#7EE0A0` | 已连接/已应用 |
| 危险 | `#E07E7E` | 失败/危险操作 |

玻璃规则：

- 用多层半透明面板、1px 亮边、内高光和柔和外阴影；不使用大面积纯白。
- iOS 感来自层级、圆角、留白和克制的动效，不复制苹果图标或商标。
- 背景模糊只作用在面板层；低端 WebView/不支持 `backdrop-filter` 时退回半透明实底。
- 动效支持 `prefers-reduced-motion`；开关、滑块和按钮都有键盘焦点。
- 触控目标不小于 44×44 CSS px；单手可操作的面板最大宽度约 420px。

## 九、原型如何映射到正式实现

| 原型 | 正式实现 |
|---|---|
| 页面中的演示功能 | 清单 + MockHostAdapter；不接真实游戏 |
| 两个宿主切换 | 只切换模拟宿主能力/边框，页面和控件完全复用 |
| 本地保存 | 浏览器 localStorage 的演示替代；正式由宿主持久化 |
| Toast/失败/锁定 | 页面状态机；正式由协议响应和事件驱动 |
| 左侧分组导航 | 外壳自带；分组、配色与标题由清单驱动 |
| 关闭/悬浮球 | 预览用；正式由宿主窗口和生命周期实现 |

## 十、后续接入顺序

1. 设计评审通过后，选一个已有授权和适配方案的游戏。
2. 先做内嵌宿主最小闭环：本地页面 → 清单 → 一个开关动作 → 权威状态回写。
3. 用同一页面接独立悬浮宿主，确认页面零改动、仅宿主能力不同。
4. 再加第二个游戏，验证“只增加清单和适配层”的目标。
5. 宿主、注入、签名和上线流程另行设计，不与本原型混在一起。

## 十一、本阶段明确不做

- 真实游戏 hook、偏移定位、JNI 注入、免广告/数值修改；
- APK 打包、签名、安装、云端配置和支付；
- 独立 App 或系统悬浮窗实现；
- 反检测、绕过校验或规避风控。