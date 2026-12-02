# 01 静态分析（1.46.1）

## 0. 输入指纹

| 文件 | 大小 (B) | md5 |
|---|---|---|
| apk | 2,831,247,819 | `2d9c110372f99748eabc732583fa66e1` |
| libil2cpp.so | 134,846,160 | `946ab2c04ea04efdf9084cb6361996a6` |
| global-metadata.dat | 27,137,852 | `383e034cac037aa2fddd4d9bcff0b062`（version 39） |

Unity 版本：`6000.3.11f1`（libunity.so 内版本串唯一命中）。

## 1. 工具链与 v39 记录结构实测

1) `11_proj_tools/Il2CppDumper_v39`（按 1.45.3 的 76 B TypeDefinition 实现）直接失败：

```
Initializing metadata...
System.IO.EndOfStreamException: Unable to read beyond the end of the stream.
   at Il2CppDumper.Metadata.FixIndexesV39() ...
```

2) 用两条结构约束反推真实布局（脚本：`probe*/insp* .py`，目录已随收尾清理）：

- 约束 A：`type.methodStart + method_count == 下一个 type 的 methodStart`
- 约束 B：`methods[methodStart .. +count]` 的 `declaringType` 全等于该 type

结论（命中率 1.000）：

| 记录 | 1.45.3 | 1.46.1 |
|---|---|---|
| TypeDefinition 大小 | 76 B | **82 B** |
| flags / fieldStart / methodStart | 0x10 / 0x14 / 0x18 | **0x16 / 0x1A / 0x1E** |
| eventStart / propertyStart / nested / interfaces / vtable / ifaceOffsets | +4 递增 | 0x22 / 0x26 / 0x2A / 0x2E / 0x32 / 0x36 |
| method_count..interface_offsets_count | 8×u16 | 0x3A..0x48 |
| bitfield / token | 0x44 / 0x48 | **0x4A / 0x4E** |
| parent | u16 @0x0C | **u32 TypeIndex @0x10**（Element/Object=56513 实测） |
| MethodDefinition | parameterStart u32@0x0C | **parameterStart u32@0x0E、token@0x18、paramCount u16@0x1E** |
| FieldDefinition | name@0, typeIndex u16@4, token u32@6 | **name@0, typeIndex u16@4, pad u16@6, token u32@8** |

派生物：`11_proj_tools/Il2CppDumper_v39b`（补丁副本，原目录未动）。它能解析镜像/类型/方法，但 dump.cs 在反编译早期中断 ⇒ **不作挂点证据**。

3) 最终工具链：**LibCpp2IL**（`01_tools/Cpp2IL_src`，原生支持 v39 变宽索引）+ 自写 **`01_tools/Sf3Inspect`**：

```
./01_tools/Sf3Inspect/bin/Release/net10.0/Sf3Inspect base/libil2cpp.so base/global-metadata.dat 6000.3.11f1 out/
→ types=26155 methods=178024；types_fields.tsv 123,769 行；methods.tsv 178,024 行
```

每行含：方法 token / 声明类型 / 方法名 / **VA / 文件偏移** / 参数个数 / 返回类型 / 参数类型串；类型行含字段名/类型/**字段偏移**/是否静态。

## 2. 四挂点

| 挂点 | file | VA | 首字 / 12 B | 1.45.3 常量 |
|---|---|---|---|---|
| `FJEKNKHKIMM.HNNAJDOECJM` | 0x654D688 | 0x6551688 | `ff8303d1 e83b00fd fd7b08a9` | 同（`kPrologueChangeLife`） |
| `ABDBPCCGAJP.CLJFHPDEHGB()` | 0x653604C | 0x653A04C | `0xA9BE57FE` | 同（`kInsValueGet`） |
| `ABDBPCCGAJP.LBDPKJMABCA(float)` | 0x65360C0 | 0x653A0C0 | `0xFC1D0FE8` | 同（`kInsValueSet`） |
| `UnityEngine.Time.set_timeScale` | 0x71C8E68 | 0x71CCE68 | `0xFC1E0FE8` | 同（`kInsSetTimeScale`） |

段映射（llvm-readelf -l）：LOAD#2 `Offset 0x30b9600 / VirtAddr 0x30bd600` ⇒ file = VA − 0x4000。

## 3. 语义反推

1) 形状唯一：全库 178,024 方法中形如 `(CJDJNHOONFB, PMGOJMDNEFD, ABDBPCCGAJP, string, Action<ABDBPCCGAJP>)` 的仅 5 个；`HNNAJDOECJM` 3,012 B（≈753 条指令；1.45.3 同函数 759 条）且 12 B 序言逐字节相同 ⇒ 同一函数。
2) ABI：`CJDJNHOONFB` 16 B 值类型（`HCGCHKGNBAG {int@0, ref@8}`）按值占 x1+x2；函数头实测：

```
6551688: d10383ff  sub sp, sp, #0xe0
655168c: fd003be8  str d8, [sp, #0x70]
6551690: a9087bfd  stp x29, x30, [sp, #0x80]
...
65516a8: f90007e2  str x2, [sp, #0x8]     ; 第 1 参后半溢出到栈
65516c8: aa0303f9  mov x25, x3            ; unit
65516c4: aa0403fb  mov x27, x4            ; container
65516c0: aa0503fd  mov x29, x5            ; string
65516bc: aa0603f6  mov x22, x6            ; Action
```

3) 容器 XOR：getter `0x653A04C`：

```
653a04c: a9be57fe  stp x30, x21, [sp, #-0x20]!
653a084: b9401273  ldr w19, [x19, #0x10]   ; 密文
653a09c: aa1f03e1  mov x1, xzr
653a0a0: b9400108  ldr w8, [x8]             ; 静态 key
653a0a4: 4a080260  eor w0, w19, w8          ; 解密
653a0a8: 97e1da13  bl 0x5db08f4             ; int → float 装箱
```

setter `0x653A0C0` 首字 `fc1d0fe8`（`str d8,[sp,#-0x30]!`），同法 `eor` 后 `str w,[x19,#0x10]`。

4) 单位字段：`FJEKNKHKIMM` 的 `0x68`/`0x70` 字段类型均为 `PMGOJMDNEFD`（＝伤害方法的 unit 参类型）；类内 `LJNODDBOJDH`（0x654E3DC）：

```
654eb70: f9401d19  ldr x25, [x8, #0x38]    ; 战斗管理器 left
654eb78: f8068c19  str x25, [x0, #0x68]!
654ebe4: f940211a  ldr x26, [x8, #0x40]    ; 战斗管理器 right
654ebec: f8070f3a  str x26, [x25, #0x70]!
```

并据 `self+0x60` bool 把两者分别写进 `self+0x38/+0x40`（NativeBattleHUD::SetModelLeft/Right 读的正是这两个）。

## 4. Java 锚点（1.46.1 槽位）

| 锚点 | 位置 | 计数 |
|---|---|---|
| `com.taptap.sdk.action` | classes2.dex | 1（全包唯一） |
| `Landroidx/multidex/MultiDexApplication;` | classes6.dex | 1 |
| 官方签名块 | META-INF/AYGD3.RSA（1300 B）+ .SF（596,387 B） | DER 845 B、`CN=sagely`、MD5 `c9950f9c…`（与 1.45.3 相同） |
| Application | `com.accesssdkwrapper.AccessSDKApplicationWrapper` | Manifest 未变 |

## 5. 明确未证

- `0x68/0x70` 与 left/right 模型槽同源、且 `+0x60` 会交换 `0x38/0x40`；「0x68=玩家」沿用 1.45.3 已被 L3 验证的口径，**镜像对局未证**。
