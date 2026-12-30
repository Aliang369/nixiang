# Unity Mono 游戏：UnityMain 线程接入与受管 Helper（跨游戏通用）

> 适用：Unity 4/5.x Android **Mono**（非 IL2CPP）游戏的私有 mod-menu 接入。先例：`10_docs/蛮荒大陆/实现与交付.md`（2026-12-30）。

## 1. 线程模型（必核对）

- Android 进程里 `Android UI 线程`（pid 的 comm 为包名）和 Unity 的 `UnityMain` 线程（`/proc/<pid>/task/<tid>/comm == UnityMain`）可能**不是同一个线程**；Unity 场景与 Mono 管理代码运行在 `UnityMain`。
- **禁止**在 Android UI 线程 / Java Handler 线程调用 `mono_compile_method`、触发 Mono 类初始化、或对 Mono JIT 编译出的 C# 方法做 DobbyHook。表现：`UnityMain` 在 `mono_runtime_invoke`/类初始化内死循环打印 `houdini ... arm backtrace`，游戏主线程卡死（黑屏只剩悬浮球），precheck 只扫 FATAL/ANR 可能误判 PASS。
- 验证要统计证据 logcat 中 `arm backtrace` 行数，并看业务日志；不要只看 `post_install_precheck` 结论。

## 2. 推荐接入路径

1. **只钩原生函数**：用 DobbyHook 挂 `libmono.so` 导出的 `mono_runtime_invoke`（libmono 用 `dlopen(RTLD_NOLOAD)` 在已加载后安装；Java 侧每 50ms tick 重试直到装上，只做原子开关同步，不做 Mono 调用）。
2. **在 UnityMain 上跑 tick**：在 `mono_runtime_invoke` 的替换函数里先调用原函数（Dobby 给出的 orig 指针），返回路径上检查当前线程名（`prctl(PR_GET_NAME)` == `UnityMain`）、按 ~120ms 限频执行 `UnityMainTick`。所有 Mono API 调用（类/字段/方法解析、`mono_class_vtable`、字段读写、`mono_runtime_invoke` 调静态方法）都放在 `UnityMainTick` 或游戏自己回调到 UnityMain 的入口里。
3. **不要 DobbyHook Mono JIT 方法**：即使 `mono_compile_method` 成功、钩子装上，之后仍可能破坏 Mono 运行时（UnityMain 崩溃/黑屏）。改用**受管 Helper DLL**：
   - 独立 C# 源（`helper/MhdlHelper.cs`）用 csc 引用游戏 APK 内的 `mscorlib/System/System.Core/UnityEngine/UnityEngine.UI/Assembly-CSharp` 编译（`-nologo -noconfig -target:library -nostdlib+ -r:...`，避免 Git Bash 误转 `/` 参数用 `-` 前缀）；
   - 构建脚本把 DLL 转成 C 字节数组头嵌入 hook.so；运行时在 UnityMain 用 `mono_image_open_from_data_full`（need_copy=1）+ `mono_assembly_load_from_full` 从内存加载，`mono_class_from_name(image,"","MhdlHelper")` 找类并 `mono_runtime_invoke` 调 `SetEnabled(bool)/Tick()`（bool 参数传 1 字节 `uint8_t` 地址）；
   - Helper 通过 `Button.onClick.RemoveAllListeners()/AddListener(...)` 接管游戏按钮，或在 `Tick` 里轮询状态；改动通过游戏的 `LocalSave/LocalInventory/LocalServer` 公开静态方法落地并调用相应 `PushSynAll/PushMoneySync` 刷新 UI。
4. **访问单例陷阱**：Helper 里不要写 `Singleton<T>.instance`——其 getter 会懒创建并调用 `Init()`，可能提前创建/销毁 UIRoot 等导致启动崩溃。应反射只读静态字段 `s_instance`：`typeof(Singleton<T>).GetField("s_instance", BindingFlags.Static|NonPublic).GetValue(null)`，为 null 直接返回。

## 3. 构建/验证清单

- hook.so 只依赖 libmono 原生符号与 Dobby；Mono API 在 UnityMain tick 内使用。
- 数据写回后调用游戏自己的 `Flush + Push*` 同步，避免只改内存。
- 冷启验收：logcat 出现 `mono_runtime_invoke hooked`、`Mono API ready (unity main)`、`helper loaded`、`unity main ready`，且无重复 `arm backtrace`/FATAL/ANR。
- 对需要替换点击行为的付费/特权按钮：直接替换 `onClick` 监听并读当前 UI 层面板字段（如礼包列表/价格文本）完成扣费与发货，不要依赖单机 mock server 未实现的协议（auto-reply 只回成功空包）。
