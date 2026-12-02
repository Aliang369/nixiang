# 暗影格斗3 1.46.1 基线取证（from device f9a116a2）

- 采集时间：2026-12-02 22:27–22:35 (Asia/Shanghai)
- 设备：OPD2404 / Android 16 / arm64-v8a / serial f9a116a2（root: ksu, uid=0）
- 包名：com.wanda.sf3.wd
- 设备安装路径：/data/app/~~DKCBYDvi2gZqKnkX2M7YbQ==/com.wanda.sf3.wd-HgvJSLqo9xKe1r31lbyIjA==/base.apk
- 底包绝对路径：/Users/aliang/Documents/nixiang/02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk
- 性质：只读拉取，未安装、未卸载、未清数据、未启动游戏；设备端未写入任何文件。

## 1. 设备握手（device_ready）

命令：

    cd /Users/aliang/Documents/nixiang
    bash 04_scripts/暗影格斗3/device_ready_sf3.sh

输出（原样）：

    serial=f9a116a2
    model=OPD2404
    android=16
    abi=arm64-v8a
    package=com.wanda.sf3.wd
    package_path=/data/app/~~DKCBYDvi2gZqKnkX2M7YbQ==/com.wanda.sf3.wd-HgvJSLqo9xKe1r31lbyIjA==/base.apk
    root=uid=0(root) gid=0(root) groups=0(root) context=u:r:ksu:s0
    state_file=/Users/aliang/Documents/nixiang/04_scripts/暗影格斗3/.device_serial

结论：package_path 与任务给定 base.apk 路径逐字一致。

## 2. 只读拉取（fetch_official）

命令：

    mkdir -p 02_apks/暗影格斗3      # 目录原本不存在，脚本自身也会 mkdir -p；未改动脚本
    bash 04_scripts/暗影格斗3/fetch_official_sf3.sh

输出（原样，节选关键行）：

    ==> 直接只读拉取: /data/app/~~DKCBYDvi2gZqKnkX2M7YbQ==/com.wanda.sf3.wd-HgvJSLqo9xKe1r31lbyIjA==/base.apk
    .../base.apk: 1 file pulled, 0 skipped. 40.7 MB/s (2831247819 bytes in 66.351s)
    package=com.wanda.sf3.wd
    versionName=1.46.1
    versionCode=911
    installer=com.android.packageinstaller
    primaryCpuAbi=arm64-v8a
    serial=f9a116a2
    remote=/data/app/~~DKCBYDvi2gZqKnkX2M7YbQ==/com.wanda.sf3.wd-HgvJSLqo9xKe1r31lbyIjA==/base.apk
    output=/Users/aliang/Documents/nixiang/02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk
    size=2831247819
    sha256=1722a8dee614659fb20363c35fac7a9d4fa5a80c43753700d0b9f0e90fe31842
    md5=2d9c110372f99748eabc732583fa66e1
    signer=CN=sagely, OU=atr, O=szu, L=sz, ST=gd, C=cn
    signer_sha256=b147f6a485dfaa6dcb9154e5e5190d342264b0568566749df0aa38cfe55e76e3
    meta=/Users/aliang/Documents/nixiang/04_scripts/暗影格斗3/official_apk.json

脚本内置校验全部通过：

- 单 base APK（PATH_COUNT=1，无 split）
- 本地 size == 设备 stat -c %s
- 本地 sha256 == 设备 sha256sum
- unzip -t 完整性通过
- 签名者 SHA-256 ≠ 斌哥包指纹 11491cb6...（因此判为 TapTap 原版，脚本未拦截）

备注：installer=com.android.packageinstaller 表示侧载安装（非 TapTap 商店直装），但证书链与签名指纹为原版 sagely 证书，与 1.45.3 基线 signer_sha256 完全一致。

## 3. 底包指纹

| 项 | 值 |
|---|---|
| 绝对路径 | /Users/aliang/Documents/nixiang/02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk |
| size (bytes) | 2,831,247,819（2700.1 MiB） |
| md5 | 2d9c110372f99748eabc732583fa66e1 |
| sha256 | 1722a8dee614659fb20363c35fac7a9d4fa5a80c43753700d0b9f0e90fe31842 |
| versionName | 1.46.1 |
| versionCode | 911 |
| package | com.wanda.sf3.wd |
| primaryCpuAbi | arm64-v8a |
| minSdk/targetSdk | targetSdkVersion=30（清单内 compileSdkVersion=30） |

## 4. ZIP 结构（python zipfile 只读扫描）

命令：

    unzip -l 02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk | tail -1

输出：

    ZIP_ENTRIES=5039
    ZIP64_SENTINEL_ENTRIES=0
    EOCD_SIG=504b0506
    EOCD_CD_SIZE=465333 EOCD_CD_OFFSET=2830782464 (0xFFFFFFFF means zip64)
    EOCD_TOTAL_ENTRIES=5039
    ZIP64_LOCATOR_SIG=4d455441   ← 该偏移落在中央目录内（"META"），即不存在 0x07064b50 zip64 locator
    EXTRA_IDS AndroidManifest.xml -> []
    EXTRA_IDS classes.dex -> []
    EXTRA_IDS classes2.dex -> []
    HAS_MANIFEST=True

结论：**非 ZIP64**。5039 条目 < 65535；CD offset/size 为真实 32 位值；无条目录入 0xFFFFFFFF 哨兵；无 0xFFFFFFFF 结束记录；无 zip64 locator/EOCD64 记录。后续外科 zip 组装可直接沿用标准中央目录（不需要 zip64 重写）。

## 5. lib/arm64-v8a/*.so（31 个，md5 为解压后内容）

| # | 名称 | 解压大小 (B) | md5 |
|---|---|---|---|
| 1 | libil2cpp.so | 134,846,160 | 946ab2c04ea04efdf9084cb6361996a6 |
| 2 | libunity.so | 28,090,600 | 91f30481b6d85c31f6fa07385bdf11b5 |
| 3 | libbanzai-v8.so | 19,632,016 | f183b1d8f60e1632f4d39fb7c718f449 |
| 4 | libtapsdkcore.so | 4,605,352 | 9d84dda8267c5b88005a8e8366b186f9 |
| 5 | libutil.so | 2,806,824 | 32a62be4d1ddde5aa439fbd6b7070001 |
| 6 | libjson.so | 1,047,984 | a55c17cfa95d7b53216de2a30ad3afe4 |
| 7 | libCtaApiLib.so | 939,544 | 850fa89175d87fbbec32ebba600f5b4c |
| 8 | libthemis.so | 907,448 | 7639bb7318224988325891dbbd86a1ee |
| 9 | libEncryptorP.so | 75,744 | 6672917d731392ca79e40be8d60d0a3b |
| 10 | libCrashSight.so | 736,504 | 86a5c9c8933f5f0472a2300658da91a6 |
| 11 | libmsaoaidsec.so | 688,128 | 3068263e206187a37ef9676d5afb1112 |
| 12 | libmsaoaidauth.so | 421,888 | ed5f1ac3616db1f40367ebc097f968f8 |
| 13 | libsecsdk.so | 442,368 | 48bcd0fa0d81520695166921e71dde04 |
| 14 | libcore.so | 416,648 | 4b0b4e792b2670e8f0f5bab8d47aa08b |
| 15 | libplt-base.so | 373,056 | c66f36893d34d26dabece843f2a3441d |
| 16 | libnanoid.so | 357,768 | e786b0de9aa3b89068ed0c173ec2d784 |
| 17 | libaccess.so | 345,384 | 82ee8142fa3a5996cb5eb7bd4a43677e |
| 18 | libturingad.so | 308,616 | 1096bb4b83a1f88986158ee1ffd27e66 |
| 19 | libtanId.so | 235,952 | 600f6b8da8d1f84d7b0174594e11f7e4 |
| 20 | libterrain.so | 256,176 | 6624ccfc14d1f7878e7dd2e4808af3c8 |
| 21 | libcpp.so | 176,104 | 7dad26fcca3bfe85df53a45a046959e9 |
| 22 | libti-monitor.so | 115,872 | 21a5f0fda08b1a30d5a87bb089f478ca |
| 23 | libsgcore.so | 92,360 | 60a410f96202304734bd0bae07be575d |
| 24 | libdata.so | 438,872 | f5f56283d4f53c330c0a1ca153a24c85 |
| 25 | libluster.so | 39,568 | 21426e124d547a557ce705814ade16e1 |
| 26 | libzlib.so | 23,104 | fbd372e7d0e6859f71dbe709f8c07a53 |
| 27 | libzeus_direct_dex.so | 14,160 | f74d098b5fe48f145e467f143d34c356 |
| 28 | libpangleflipped.so | 10,064 | 434d37351670d7088135a188fb16eff5 |
| 29 | libShanYCore.so | 9,920 | 94365e21342e0b19d04af9113c8d615e |
| 30 | libmain.so | 6,696 | 7f8409347402a1175f914c282b2b4c22 |
| 31 | lib_burst_generated.so | 3,848 | f6c5cde18a3e440dc089710b7459b107 |

（按文件大小降序排；原始扫描顺序见 tools/zipscan.py 输出。）

## 6. global-metadata.dat

包内路径：assets/bin/Data/Managed/Metadata/global-metadata.dat（全包唯一 global-metadata.dat）

| 项 | 值 |
|---|---|
| 解压大小 | 27,137,852 B（25.88 MiB） |
| md5 | 383e034cac037aa2fddd4d9bcff0b062 |
| magic | 0xFAB11BAF（前 4 字节小端 af1bb1fa） |
| version | 39（第 5–8 字节 27000000 小端） |
| 前 8 字节 hex | af1bb1fa27000000 |

结论：IL2CPP metadata v39（Unity 6 世代）。与 1.45.3 基线相比版本号已变，后续 Metadata 解析器需支持 v39 布局。

## 7. 签名取证

命令：

    keytool -printcert -file META-INF/AYGD3.RSA
    openssl pkcs7 -inform DER -in META-INF/AYGD3.RSA -print_certs -outform PEM -out cert.pem
    openssl x509 -in cert.pem -outform DER -out cert.der
    md5 -q cert.der ; shasum -a 1 cert.der ; shasum -a 256 cert.der
    /Users/aliang/Library/Android/sdk/build-tools/36.0.0/apksigner verify --print-certs --verbose <apk>

META-INF 内签名相关文件：

| 文件 | 大小 (B) | md5 |
|---|---|---|
| META-INF/AYGD3.RSA | 1,300 | ad4bcefce727028d9be584d77171df75 |
| META-INF/AYGD3.SF | 596,387 | —（含 5,036 条 Name: 摘要） |
| META-INF/MANIFEST.MF | — | — |

证书：

| 项 | 值 |
|---|---|
| DN / 所有者 | CN=sagely, OU=atr, O=szu, L=sz, ST=gd, C=cn |
| 发布者 | 同上（自签名） |
| 序列号 | 26161c7a |
| 有效期 | 2020-03-11 → 2074-12-13 |
| 密钥算法 | RSA 2048 / SHA256withRSA |
| 证书 DER 大小 | 845 B |
| 证书 DER md5 | c9950f9c3790803c7ccf42470142afe7 |
| 证书 SHA-1 | 90:78:E7:87:FB:52:46:BF:D1:47:19:33:43:CF:79:44:DA:DC:8F:D8 |
| 证书 SHA-256 | b147f6a485dfaa6dcb9154e5e5190d342264b0568566749df0aa38cfe55e76e3 |
| 公钥 SHA-256 | d1f62449ae07e828b671ffa81203dadc45dad6c8a5d90cc60bb8ee5c7ebd5b87 |

apksigner 结论：

    Verified using v1 scheme (JAR signing): false
    Verified using v2 scheme (APK Signature Scheme v2): true
    Verified using v3 scheme: false
    Verified using v3.1 scheme: false
    Verified using v4 scheme: false
    Number of signers: 1

对照 1.45.3 基线（official_apk.json）：signer_sha256 相同（b147f6a4…），确认同一原厂签名链。

补充说明（v1=false 的原因，实测）：APK 共 5039 个 zip 条目，而 META-INF/AYGD3.SF 只含 5036 条 Name: 摘要，
即有 3 个条目未被 v1 JAR 签名覆盖。apksigner 因此把 v1 判为未通过，但 v2 块完整覆盖全部内容并校验通过
（Android 7.0+ 以 v2 为准，安装/校验正常）。这也说明：**不能用 v1 摘要增删文件**，任何外科改动都必须重签
v1+v2（走 sf3_sign.sh），否则 v2 校验失败。

## 8. AndroidManifest 关键属性（自写 AXML 解析，只读）

命令：

    aapt2 dump xmltree --file AndroidManifest.xml <apk>

输出：

    ELEMENT=manifest attrs=9
       versionCode                    = 911
       versionName                    = 1.46.1
       targetSdkVersion               = 30
       installLocation                = 0
       compileSdkVersion              = 30
       compileSdkVersionCodename      = 26
       package                        = com.wanda.sf3.wd
       platformBuildVersionCode       = 36
       platformBuildVersionName       = 16
    ELEMENT=application attrs=20
       theme                          = @0x7f0d012e
       label                          = @0x7f0c003c
       icon                           = @0x7f0a0000
       name                           = **com.accesssdkwrapper.AccessSDKApplicationWrapper**
       debuggable                     = false
       allowBackup                    = true
       restoreAnyVersion              = true
       hardwareAccelerated            = true
       supportsRtl                    = true
       banner                         = @0x7f060057
       extractNativeLibs              = true
       fullBackupContent              = @0x7f0f0000
       usesCleartextTraffic           = true
       resizeableActivity             = false
       networkSecurityConfig          = @0x7f0f000a
       appCategory                    = 0
       appComponentFactory            = androidx.core.app.CoreComponentFactory
       requestLegacyExternalStorage   = true
       allowNativeHeapPointerTagging  = false
       enableOnBackInvokedCallback    = true

要点：application android:name 不是 UnityPlayerActivity 的默认壳，而是 TapTap 侧 AccessSDK 包装类 AccessSDKApplicationWrapper；appComponentFactory 已被 androidx 接管。extractNativeLibs=true 意味着 .so 会解压到 lib 目录，动态改 so 后签名重装成立。

## 9. 供静态分析的解包

| 文件 | 大小 (B) | md5 |
|---|---|---|
| lib/arm64-v8a/libil2cpp.so | 134,846,160 | 946ab2c04ea04efdf9084cb6361996a6 |
| assets/bin/Data/Managed/Metadata/global-metadata.dat | 27,137,852 | 383e034cac037aa2fddd4d9bcff0b062 |


提取方式（流式，md5 边写边算，与包内条目一致）：

    unzip -p <apk> <entry> > <file>

## 10. 复现入口

    cd /Users/aliang/Documents/nixiang
    bash 04_scripts/暗影格斗3/device_ready_sf3.sh
    bash 04_scripts/暗影格斗3/fetch_official_sf3.sh
    unzip -l 02_apks/暗影格斗3/暗影格斗3_1.46.1_taptap_official_from_device.apk | tail -1
    unzip -p <apk> <entry> > <file>
    aapt2 dump xmltree --file AndroidManifest.xml <apk>

判据：size/md5/sha256 与 §3 表一致即复现成功。
