# Sf3Inspect — v39 元数据/方法/字段导出（LibCpp2IL）

用途：在 Il2CppDumper 不支持当版 v39 记录布局时，导出「类型/字段（含偏移）+ 方法（含 VA/文件偏移/参数类型）」，
用于挂点定位与序言核对。

## 依赖（本机工具，未入 git）

- `01_tools/Cpp2IL_src`（LibCpp2IL 源码，AssetRipper/Cpp2IL 2022.1-pre）
- .NET SDK 10

## 构建

```bash
cp -r 04_scripts/暗影格斗3/tools/Sf3Inspect 01_tools/Sf3Inspect
# 或直接把 csproj 里的 ProjectReference 指向 01_tools/Cpp2IL_src/LibCpp2IL/LibCpp2IL.csproj
cd 01_tools/Sf3Inspect && dotnet build -c Release
```

## 用法

```bash
Sf3Inspect <libil2cpp.so> <global-metadata.dat> <UnityVersion> <outDir>
# 例：... 6000.3.11f1 out/
```

输出：`types_fields.tsv`（T/F 行）、`methods.tsv`（方法 VA + MapVirtualAddressToRaw 文件偏移 + 参数类型）。
