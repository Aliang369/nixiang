# 02 构建（1.46.1）

## 1. 源码改动（只改该游戏私有件）

`Games/Sf3Mod.cpp`

| 项 | 1.45.3 | 1.46.1 |
|---|---|---|
| 伤害入口 | `0x5F51968` `IKHOBFONGIE.OGFLOMPOMCI` | `0x654D688` `FJEKNKHKIMM.HNNAJDOECJM` |
| 容器 getter | `0x5F3AAE8` `LJMJLLJNEMK.JDMGBLEBMAJ` | `0x653604C` `ABDBPCCGAJP.CLJFHPDEHGB` |
| 容器 setter | `0x5F3AB5C` `LJMJLLJNEMK.JBEFILOFEKD` | `0x65360C0` `ABDBPCCGAJP.LBDPKJMABCA` |
| timeScale | `0x6BB5C6C` | `0x71C8E68` |
| 单位类 / 字段 | `HJGEAPMLNAF` / 0x68,0x70 | `PMGOJMDNEFD` / 0x68,0x70（未变） |
| 序言常量 | 4 B + 12 B | **完全相同**（未改） |
| 死地址常量（定怪期遗留） | 12 个 | 删除（无引用） |

`Games/Sf3Mod.h` / `Sf3Entry.cpp`：仅版本注释；菜单三项、`tag=sf3`、`authGameId=aygd3` 未动。

脚本：`surgical_sf3_1.46.1.sh`（VERSION/底包 md5/dex 槽位）、`sf3_sign.sh`（VERSION + il2cpp/metadata 断言）、`sf3_build_killer_smali.sh`、`sf3_install.sh`、`pipeline.json`。

## 2. 产物指纹

| 产物 | 大小 | md5 |
|---|---|---|
| `08_output/暗影格斗3/暗影格斗3_1.46.1_surgical-releaseSigned.apk` | 2,833,623,771 | `bfbe3d0812158fd719dc6c1bf17f1b19` |
| 未签名 | 2,833,053,788 | `072fb121dfeb3b1a073be9bae924a89d` |
| `libstarry_magic.so` | 192,184 | `a2838cd59f449ae83d777601a19316a4` |
| `classes8.dex` | 672,816 | `e1ab53c837b58d32536dafcd6572e50d` |
| `classes2.dex`（改 action） | — | `efa9eb01423ebaaf5ad7b5acdfc1747b` |
| `classes6.dex`（改父类） | — | `2cce7d6646523204aa409bbdc27e85ce` |
| `classes9.dex`（killer） | 13,928 | `93845adfea433c3e5b16b7d61d13235a` |

so 自检：12 字节序言 `ff8303d1 e83b00fd fd7b08a9` 在 .rodata 命中 1 次；`ABDBPCCGAJP`/`PMGOJMDNEFD`/`HNNAJDOECJM`/`CLJFHPDEHGB`/`LBDPKJMABCA` 各 ≥1 次；旧名 `LJMJLLJNEMK`/`IKHOBFONGIE` 0 次；`定怪` 0 次。

## 3. 门禁

| 门禁 | 结果 |
|---|---|
| `sf3_sign.sh` 五库断言 | 5/5 PASS（il2cpp `946ab2c0…`、metadata `383e034c…`、access `82ee8142…`、cpp `7dad26fc…`、core `4b0b4e79…`） |
| 外科 zip 自检 | 5033 条原始条目字节不变；5043 条总；zip64 归一化 798 条 |
| `pre_install_gate.sh` | PASS（JNI 18/18） |
| `check_release_code_clean.sh --cpp Sf3Mod.cpp` | 干净 |
| `preflight.sh`（改过的脚本） | 7 PASS / 0 FAIL |

## 4. 复现

```bash
bash 04_scripts/暗影格斗3/sf3_build_so.sh
bash 04_scripts/暗影格斗3/sf3_build_killer_smali.sh
bash 04_scripts/暗影格斗3/surgical_sf3_1.46.1.sh
bash 04_scripts/暗影格斗3/sf3_sign.sh
```
