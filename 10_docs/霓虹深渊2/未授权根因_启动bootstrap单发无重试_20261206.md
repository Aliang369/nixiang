# 霓虹深渊2 菜单「未授权，请先登录」根因定案（2026-12-06）

> 现象（用户原话）：菜单提示【未授权，请先登录】；弹窗/toast 都没弹；**小部分用户重启手机才恢复**，长期未找到根因。
> 结论：**不是服务端故障、不是卡密失效**，是**菜单 Java 层冷启动 bootstrap 单发 + 失败也置位 latch + 无重试 + 静默** 的代码缺陷（`NativeMenuController.fetchBootstrapOnce()`），叠加**冷启动网络竞态**触发。

## 1. 实测证据（r35 真机 f9a116a2）

| 时刻 | 事件 | 判读 |
|---|---|---|
| 冷启 #1（15:28） | `E AuthClient: java.net.SocketTimeoutException: failed to connect to auth.xgmfyx.cn/154.94.232.231 (port 443) from /192.168.10.7 (port 42936) after 15000ms` → `W StarryMagic: [V2] r=0` → 菜单「未授权」 | 单发请求 **15s 连接超时**，无 toast，`r=0` |
| 同机稍后 | 设备 shell 与 **app uid 11253** 直连 `154.94.232.231:443` 均 **404 / 0.25s 成功**；ping 0% loss / 81ms | 网络路径本身正常 ⇒ 失败是**启动瞬间**的竞态，不是链路坏 |
| 冷启 #2（15:35） | `AuthClient: ← 200 (1927 bytes)` → `[V2] s=1 m=3f7e` → `NativeMenu: [auth] verdict=ok device=dev_b2206b… grant_match=true` | 网络就绪后重试即成功 |
| 冷启 #3（预检 15:36） | `native menu shown mode=ACTIVITY` + `auth game_id synced: nhsy2` | 再次成功 |

## 2. 代码根因（`mod菜单/starry-mod-menu/app/src/main/java/com/starry/magic/menu/NativeMenuController.java`）

```java
private void fetchBootstrapOnce() {
    if (bootstrapFetched) return;
    bootstrapFetched = true;              // ★ 请求前就置位
    runAuth(() -> {
        ...
        String res = AuthClient.request(baseUrl, "GET", path, null, token); // 单发，无重试
        JSONObject json = new JSONObject(res);   // 失败时 res = {"ok":false,"message":"连接超时，请检查网络","data":null}
        JSONObject data = json.has("data") ? json.optJSONObject("data") : json;
        if (data == null) data = json;           // data 退化成 error json
        final List<String> gateToasts = applyBootstrapAuthGates(data); // ok:false ⇒ 不授权
        ... mainHandler.post(() -> { refreshAuthStatus(); ... });      // 状态仍「未授权」
    });
}
```

- `AuthClient.request()`（`auth/AuthClient.java`）：**单次** HttpURLConnection，`setConnectTimeout/ReadTimeout=15000`，任何异常 → `return errorJson(localizeException(e))`（消息如「连接超时，请检查网络」），**不重试**。
- `runAuth(body)`：只是丢到单线程 executor 跑一遍并 catch Throwable 打日志，**无重试**。
- **致命点**：`bootstrapFetched` 在**发请求前**就置 `true`，失败后**不复位**；全文件只有「重建菜单状态」处（第 596 行）才 `bootstrapFetched=false`。⇒ 一次冷启动 bootstrap 超时，**本进程内所有后续 bootstrap 调用（504/513/523）被 `if (bootstrapFetched) return;` 直接短路，永不重试**。
- 失败分支**不弹 toast/popup**：toast 通道只播放「成功 bootstrap 返回的 announcements/startup_toasts」，连接错误消息只进了 error json、没上屏 ⇒ 用户只看到菜单静态文案「未授权，请先登录」。

## 3. 为什么「重启手机才恢复」/「小部分用户」

- 冷启动时菜单（Application/Provider → MenuService）在 **Unity 还没起、网络路径可能未就绪**时立即发 bootstrap；15s 内连不上即失败并**锁死整会话**。
- 对多数人网络瞬时未就绪只是偶发（重启 App 即好）；对「小部分用户」，其设备在启动瞬间长期处于坏路径（如 OPPO `vgate0` 网络加速隧道未建立 / 私有 DNS / 弱网切换 / 残留路由），**每次冷启都超时**，只有**重启手机**重建干净网络态后第一次 bootstrap 才成功 ⇒ 完全吻合「重启手机才恢复」。
- 本机当前 `vgate0`（172.30.220.2，OPPO 网络加速）存在，但路由表实测 app uid 走 `wlan0`（非 vgate0），故本次失败定性为**启动竞态**；`vgate0` 是「小部分用户持久坏路径」的强候选，非本次唯一因。

## 4. 修复方案（待用户批准——属共享菜单框架改动）

最小、向后兼容（只改失败分支，不动成功路径）：
1. **`bootstrapFetched` 改为「成功才置位」**：请求返回 ok 再 `bootstrapFetched=true`；失败保持 false。
2. **失败有界重试**：失败后 `mainHandler.postDelayed(this::fetchBootstrapOnce, backoff)`（如 3s/6s/12s/24s，最多 4 次），覆盖冷启动竞态。
3. **失败上屏**：首次失败弹 toast「连接超时，请检查网络 / 正在重试…」，避免静默。
4. （可选）首次 bootstrap 前用 `ConnectivityManager` 等 `NET_CAPABILITY_VALIDATED` 再发。

> 影响面：`NativeMenuController.java` 为**全游戏共享**菜单框架；改后所有后续出包的菜单 dex 都受益。按 §3.3「改框架须先经用户同意」，**未获批准前不改**。

## 5. 本轮结论

- 星光版本身功能正常：`install pass: ok=76 dead=0/81`、菜单弹出、`[V2] s=1`、`verdict=ok`、`PASS_TO_HUMAN`。
- 「未授权」是**框架 bootstrap 缺陷**（与本版底包/挂点无关），**重启 App 或手机即恢复**；根治需按 §4 改共享框架（待批准）。
