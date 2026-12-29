package com.starry.magic.guard;

import android.app.Application;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Build;
import android.util.Base64;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipInputStream;

/** 引导层载荷校验：XGYX + assets/starry_guard_pin.json + Ed25519 CoreManifest + 哈希/宿主证书绑定。 */
public final class GuardBoot {
    private static final String BLOCK_ID = "XGYX";
    /** 兼容块 ID：部分游戏（元气骑士）必须用官方容器 id PPKD，否则被游戏侧判非法包体。 */
    private static final String FALLBACK_BLOCK_ID = "PPKD";
    private static final String PIN_ASSET = "starry_guard_pin.json";
    private static final String CORE_PUBKEY_HEX = "fe22783e158441baf37a498db384feee1dea127867f6a639095b30eb9da13d04";
    private static final char[] HEX = "0123456789abcdef".toCharArray();
    private static boolean sEdTested;
    private static boolean sEdOk;

    private GuardBoot() { }

    public static final class Config {
        public final String gameId;
        public final String hookEntryName;
        public final String menuEntryName;
        public final String metaEntryName;
        public Config(String gameId, String hookEntryName) {
            this(gameId, hookEntryName, "menu.apk", "meta.json");
        }
        public Config(String gameId, String hookEntryName, String menuEntryName, String metaEntryName) {
            this.gameId = gameId;
            this.hookEntryName = hookEntryName;
            this.menuEntryName = menuEntryName;
            this.metaEntryName = metaEntryName;
        }
    }

    public static final class Result {
        public final byte[] menuBytes;
        public final byte[] hookBytes;
        public final byte[] metaBytes;
        public final String coreBuildId;
        public final String coreVersion;
        public final String watermark;
        Result(byte[] menuBytes, byte[] hookBytes, byte[] metaBytes, String coreBuildId, String coreVersion, String watermark) {
            this.menuBytes = menuBytes; this.hookBytes = hookBytes; this.metaBytes = metaBytes;
            this.coreBuildId = coreBuildId; this.coreVersion = coreVersion; this.watermark = watermark;
        }
    }

    private static String deviceAbi() {
        String[] abis = Build.SUPPORTED_ABIS;
        if (abis != null) {
            for (String abi : abis) {
                if ("arm64-v8a".equals(abi) || "x86_64".equals(abi)) return abi;
            }
        }
        return "arm64-v8a";
    }

    public static Result verifyAndParse(Application app, Config cfg) throws Exception {
        if (app == null || cfg == null || cfg.gameId == null || cfg.hookEntryName == null) throw new IllegalStateException("bad config");
        if (!edSelfTest()) throw new IllegalStateException("ed25519_selftest_failed");
        String apkPath = app.getApplicationInfo().sourceDir;
        if (apkPath == null || apkPath.isEmpty()) throw new IllegalStateException("sourceDir missing");
        // 块 ID：元气骑士改用官方自带的 PPKD 容器 id（XGYX 会游戏侧被判非法包体）；其余游戏仍用 XGYX。
        byte[] block = readSigningBlock(new File(apkPath), BLOCK_ID);
        if (block == null) block = readSigningBlock(new File(apkPath), FALLBACK_BLOCK_ID);
        if (block == null) throw new IllegalStateException(BLOCK_ID + "/" + FALLBACK_BLOCK_ID + " signing block missing");
        // ACE 静态扫描签名块：cargo 整包 XOR 混淆后写入。以明文魔数为判据自动识别，
        // 兼容未混淆的旧包（明文首 4 字节即 XGYX），无需额外开关。
        if (block.length >= 4 && !(block[0] == 'X' && block[1] == 'G' && block[2] == 'Y' && block[3] == 'X')) {
            block = xorAll(block, CARGO_XOR_KEY);
        }
        Container c = parseContainer(block);
        if (!cfg.gameId.equals(c.gameId)) throw new IllegalStateException("container game id mismatch");

        byte[] pinRaw = c.entries.get(PIN_ASSET);
        if (pinRaw == null) pinRaw = readAsset(app, PIN_ASSET);
        JSONObject pin = new JSONObject(new String(pinRaw, StandardCharsets.UTF_8));
        if (pin.optInt("schema", 0) != 2) throw new IllegalStateException("pin schema invalid");
        if (!cfg.gameId.equals(pin.optString("game_id", ""))) throw new IllegalStateException("pin game_id mismatch");
        if (!app.getPackageName().equals(pin.optString("package", ""))) throw new IllegalStateException("pin package mismatch");
        byte[] manifest = Base64.decode(pin.optString("manifest_b64", ""), Base64.DEFAULT);
        byte[] sig = fromHex(pin.optString("signature", ""));
        if (manifest == null || manifest.length == 0 || sig == null || sig.length != 64) throw new IllegalStateException("pin manifest/signature missing");
        if (!GuardEd25519.verify(fromHex(CORE_PUBKEY_HEX), manifest, sig)) throw new IllegalStateException("core manifest signature invalid");
        JSONObject m = new JSONObject(new String(manifest, StandardCharsets.UTF_8));
        if (m.optInt("schema", 0) != 2) throw new IllegalStateException("manifest schema invalid");
        String coreId = m.optString("core_build_id", "");
        String coreVersion = m.optString("core_version", "");
        String watermark = m.optString("watermark", "");
        if (coreId.isEmpty() || !coreId.equals(pin.optString("core_build_id", ""))
                || !coreVersion.equals(pin.optString("core_version", ""))
                || !watermark.equals(pin.optString("watermark", ""))) {
            throw new IllegalStateException("pin/manifest identity mismatch");
        }
        JSONArray games = m.optJSONArray("games");
        boolean gameOk = false;
        if (games != null) for (int i = 0; i < games.length(); i++) if (cfg.gameId.equals(games.optString(i))) gameOk = true;
        if (!gameOk) throw new IllegalStateException("game not in manifest");

        String abi = deviceAbi();
        byte[] menu = c.entries.get(cfg.menuEntryName);
        byte[] hook = c.entries.get("libjjdm_sf_hook-" + abi + ".so");
        byte[] meta = c.entries.get(cfg.metaEntryName);
        if (menu == null || hook == null) throw new IllegalStateException("payload entries missing for " + abi);
        String guardEntry = "lib/" + abi + "/libstarryguard.so";
        byte[] topGuard = readApkEntry(apkPath, guardEntry);
        byte[] innerGuard = readZipEntryBytes(menu, guardEntry);
        if (innerGuard == null) throw new IllegalStateException("inner guard.so missing for " + abi);
        if (topGuard != null && !MessageDigest.isEqual(innerGuard, topGuard)) throw new IllegalStateException("inner guard.so mismatch");
        byte[] guardBytes = topGuard != null ? topGuard : innerGuard;
        byte[] hostCert = hostCertSha256(app);
        String hostCertHex = toHex(hostCert);
        JSONArray certs = m.optJSONArray("host_certs");
        if (!certListed(certs, hostCertHex)) {
            // 签名 killer 已在加载器内先把 PackageManager 的签名替换成官方证书，
            // 此时 GET_SIGNING_CERTIFICATES 读到的是官方证书，与清单绑定的 Starry 证书不符。
            // 正确做法：不信 PackageManager，改为直接解析本 APK 的 v2 签名块取真实签名证书。
            String realHex = toHex(apkSignerCertSha256(new File(app.getApplicationInfo().sourceDir)));
            if (!certListed(certs, realHex)) throw new IllegalStateException("host_cert_mismatch");
        }
        if (!toHex(sha256(menu)).equals(m.optString("template_hash", ""))) throw new IllegalStateException("menu.apk hash mismatch");
        String guardHash = toHex(sha256(guardBytes));
        String hookHash = toHex(sha256(hook));
        JSONObject guardHashes = m.optJSONObject("guard_hashes");
        JSONObject hookHashes = m.optJSONObject("hook_hashes");
        if (guardHashes != null && !guardHash.equalsIgnoreCase(guardHashes.optString(abi, ""))) {
            throw new IllegalStateException("guard.so hash mismatch for " + abi);
        }
        if (hookHashes != null && !hookHash.equalsIgnoreCase(hookHashes.optString(abi, ""))) {
            throw new IllegalStateException("hook hash mismatch for " + abi);
        }
        if (guardHashes == null && !guardHash.equals(m.optString("guard_hash", ""))) throw new IllegalStateException("guard.so hash mismatch");
        if (hookHashes == null && !hookHash.equals(m.optString("hook_hash", ""))) throw new IllegalStateException("hook hash mismatch");
        JSONObject artifacts = m.optJSONObject("artifacts");
        if (artifacts != null) {
            JSONArray hooks = artifacts.optJSONArray("hooks");
            JSONObject hookMeta = null;
            if (hooks != null) {
                for (int i = 0; i < hooks.length(); i++) {
                    JSONObject o = hooks.optJSONObject(i);
                    if (o != null && abi.equals(o.optString("abi", ""))) hookMeta = o;
                }
            } else {
                hookMeta = artifacts.optJSONObject("hook");
            }
            if (hookMeta != null && hookHashes == null && (hookMeta.optLong("size", -1) != hook.length
                    || !hookMeta.optString("sha256", "").equalsIgnoreCase(hookHash))) {
                throw new IllegalStateException("hook artifact metadata mismatch");
            }
            JSONArray guards = artifacts.optJSONArray("guards");
            JSONObject guardMeta = null;
            if (guards != null) {
                for (int i = 0; i < guards.length(); i++) {
                    JSONObject o = guards.optJSONObject(i);
                    if (o != null && abi.equals(o.optString("abi", ""))) guardMeta = o;
                }
            } else {
                guardMeta = artifacts.optJSONObject("guard.so");
            }
            if (guardMeta != null && guardHashes == null && (guardMeta.optLong("size", -1) != guardBytes.length
                    || !guardMeta.optString("sha256", "").equalsIgnoreCase(guardHash))) {
                throw new IllegalStateException("guard artifact metadata mismatch");
            }
        }
        return new Result(menu, hook, meta, coreId, coreVersion, watermark);
    }

    private static synchronized boolean edSelfTest() {
        if (!sEdTested) { sEdOk = GuardEd25519.selfTest(); sEdTested = true; }
        return sEdOk;
    }

    private static byte[] readAsset(Context app, String name) throws IOException {
        InputStream in = app.getAssets().open(name);
        try { return readLimited(in, 256 * 1024); } finally { try { in.close(); } catch (Throwable ignored) { } }
    }

    private static byte[] readApkEntry(String apkPath, String name) throws IOException {
        ZipFile zf = new ZipFile(apkPath);
        try {
            ZipEntry e = zf.getEntry(name);
            if (e == null) return null;
            InputStream in = zf.getInputStream(e);
            try { return readLimited(in, 16 * 1024 * 1024); } finally { try { in.close(); } catch (Throwable ignored) { } }
        } finally { try { zf.close(); } catch (Throwable ignored) { } }
    }

    private static byte[] readZipEntryBytes(byte[] zipBytes, String name) throws IOException {
        ZipInputStream zin = new ZipInputStream(new java.io.ByteArrayInputStream(zipBytes));
        try {
            ZipEntry e;
            while ((e = zin.getNextEntry()) != null) {
                if (name.equals(e.getName())) return readLimited(zin, 16 * 1024 * 1024);
            }
            return null;
        } finally { try { zin.close(); } catch (Throwable ignored) { } }
    }

    private static byte[] readLimited(InputStream in, int max) throws IOException {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        int n;
        while ((n = in.read(buf)) > 0) {
            bos.write(buf, 0, n);
            if (bos.size() > max) throw new IOException("entry too large");
        }
        return bos.toByteArray();
    }

    private static final class Container {
        String gameId;
        int version;
        int flags;
        final Map<String, byte[]> entries = new HashMap<String, byte[]>();
    }

    /** cargo 整包 XOR 密钥：与 mod-menu/tools/xgyx_tool.py 的 --xor 一致（8.8.1 验证过的 0xA5）。 */
    private static final int CARGO_XOR_KEY = 0xA5;

    private static byte[] xorAll(byte[] b, int key) {
        byte[] out = new byte[b.length];
        for (int i = 0; i < b.length; i++) out[i] = (byte) (b[i] ^ key);
        return out;
    }

    private static Container parseContainer(byte[] b) throws Exception {
        if (b.length < 10 || b[0] != 'X' || b[1] != 'G' || b[2] != 'Y' || b[3] != 'X') throw new IllegalStateException("bad XGYX magic");
        int p = 4;
        Container c = new Container();
        c.version = u16(b, p); p += 2;
        c.flags = u16(b, p); p += 2;
        int gameLen = b[p++] & 0xff;
        if (p + gameLen > b.length) throw new IllegalStateException("bad game id");
        c.gameId = new String(b, p, gameLen, StandardCharsets.UTF_8); p += gameLen;
        if (p + 2 > b.length) throw new IllegalStateException("bad count");
        int count = u16(b, p); p += 2;
        for (int i = 0; i < count; i++) {
            if (p + 1 + 2 > b.length) throw new IllegalStateException("truncated entry");
            p++;
            int nameLen = u16(b, p); p += 2;
            if (p + nameLen + 4 + 32 > b.length) throw new IllegalStateException("truncated entry header");
            String name = new String(b, p, nameLen, StandardCharsets.UTF_8); p += nameLen;
            long dataLen = u32(b, p); p += 4;
            byte[] want = new byte[32];
            System.arraycopy(b, p, want, 0, 32); p += 32;
            if (dataLen < 0 || dataLen > 64L * 1024 * 1024 || p + dataLen > b.length) throw new IllegalStateException("bad data len");
            byte[] data = new byte[(int) dataLen];
            System.arraycopy(b, p, data, 0, (int) dataLen); p += (int) dataLen;
            if (!MessageDigest.isEqual(want, sha256(data))) throw new IllegalStateException("entry sha256 mismatch: " + name);
            c.entries.put(name, data);
        }
        return c;
    }

    private static byte[] readSigningBlock(File apk, String wantId) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apk, "r");
        try {
            long size = raf.length();
            int back = (int) Math.min(size, 22 + 65535 + 22);
            raf.seek(size - back);
            byte[] tail = new byte[back];
            raf.readFully(tail);
            int eocd = -1;
            for (int i = tail.length - 22; i >= 0; i--) {
                if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                    int clen = u16(tail, i + 20);
                    if (i + 22 + clen == tail.length) { eocd = i; break; }
                }
            }
            if (eocd < 0) throw new IllegalStateException("EOCD not found");
            long eocdAbs = size - back + eocd;
            raf.seek(eocdAbs + 16);
            byte[] four = new byte[4];
            raf.readFully(four);
            long cdOff = u32(four, 0) & 0xffffffffL;
            if (cdOff < 24) return null;
            raf.seek(cdOff - 24);
            byte[] footer = new byte[24];
            raf.readFully(footer);
            long blockSize = u64(footer, 0);
            byte[] magic = new byte[16];
            System.arraycopy(footer, 8, magic, 0, 16);
            if (!"APK Sig Block 42".equals(new String(magic, StandardCharsets.US_ASCII))) return null;
            long start = cdOff - blockSize - 8;
            if (start < 0 || blockSize < 24 || blockSize > 64L * 1024 * 1024) return null;
            raf.seek(start);
            byte[] hdr = new byte[8];
            raf.readFully(hdr);
            if (u64(hdr, 0) != blockSize) return null;
            int bodyLen = (int) (blockSize - 24);
            byte[] body = new byte[bodyLen];
            raf.seek(start + 8);
            raf.readFully(body);
            int p = 0;
            byte[] want = wantId.getBytes(StandardCharsets.US_ASCII);
            while (p + 12 <= body.length) {
                long len = u64(body, p);
                if (len < 4 || len > body.length - p - 8) break;
                boolean match = true;
                for (int i = 0; i < 4; i++) if (body[p + 8 + i] != want[i]) { match = false; break; }
                if (match) {
                    byte[] val = new byte[(int) len - 4];
                    System.arraycopy(body, p + 12, val, 0, val.length);
                    return val;
                }
                p += 8 + (int) len;
            }
            return null;
        } finally { raf.close(); }
    }

    private static boolean certListed(JSONArray certs, String hex) {
        if (certs == null || hex == null) return false;
        for (int i = 0; i < certs.length(); i++) {
            if (hex.equalsIgnoreCase(certs.optString(i, ""))) return true;
        }
        return false;
    }

    /**
     * 从 APK 的 v2 签名块（0x7109871a）解析出签名证书的 DER，返回其 SHA-256。
     * 不经过 PackageManager，因此不受签名 killer 替换结果影响。
     */
    private static byte[] apkSignerCertSha256(File apk) {
        try {
            byte[] block = readSigningBlockById(apk, 0x7109871a);
            if (block == null) throw new IllegalStateException("v2 block missing");
            // signer sequence: uint32 len -> signer; signer: len-prefixed 3 sequences
            int p = 0;
            long signerSeqLen = u32(block, p); p += 4;
            long signerLen = u32(block, p); p += 4;
            if (signerLen <= 0 || p + signerLen > block.length) throw new IllegalStateException("bad signer length");
            long signedDataLen = u32(block, p); p += 4;
            if (signedDataLen <= 0 || p + signedDataLen > block.length) throw new IllegalStateException("bad signed data");
            int sdStart = p;
            int q = sdStart;
            long digestsLen = u32(block, q); q += 4 + (int) digestsLen;
            long certsLen = u32(block, q); q += 4;
            if (certsLen <= 0) throw new IllegalStateException("no certificates");
            long certLen = u32(block, q); q += 4;
            if (certLen <= 0 || certLen > certsLen) throw new IllegalStateException("bad certificate length");
            byte[] der = new byte[(int) certLen];
            System.arraycopy(block, q, der, 0, (int) certLen);
            return sha256(der);
        } catch (Throwable t) {
            throw new IllegalStateException("apk signer cert digest failed: " + t.getMessage());
        }
    }

    private static byte[] hostCertSha256(Context context) {
        try {
            PackageManager pm = context.getPackageManager();
            String pkg = context.getPackageName();
            Signature[] sigs;
            if (Build.VERSION.SDK_INT >= 28) {
                PackageInfo info = pm.getPackageInfo(pkg, PackageManager.GET_SIGNING_CERTIFICATES);
                sigs = info.signingInfo == null ? null : info.signingInfo.getApkContentsSigners();
            } else {
                PackageInfo info = pm.getPackageInfo(pkg, PackageManager.GET_SIGNATURES);
                sigs = info.signatures;
            }
            if (sigs == null || sigs.length == 0 || sigs[0] == null) throw new IllegalStateException("no signer");
            return sha256(sigs[0].toByteArray());
        } catch (Exception e) {
            throw new IllegalStateException("host cert digest failed");
        }
    }

    private static byte[] sha256(byte[] data) {
        try {
            return MessageDigest.getInstance("SHA-256").digest(data == null ? new byte[0] : data);
        } catch (Exception e) {
            throw new IllegalStateException("sha256 unavailable");
        }
    }

    /** 按 4 字节 id（小端存储）读取 APK Signing Block 中的某一对内容。 */
    private static byte[] readSigningBlockById(File apk, int wantId) throws Exception {
        RandomAccessFile raf = new RandomAccessFile(apk, "r");
        try {
            long size = raf.length();
            int back = (int) Math.min(size, 22 + 65535 + 22);
            raf.seek(size - back);
            byte[] tail = new byte[back];
            raf.readFully(tail);
            int eocd = -1;
            for (int i = tail.length - 22; i >= 0; i--) {
                if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                    int clen = u16(tail, i + 20);
                    if (i + 22 + clen == tail.length) { eocd = i; break; }
                }
            }
            if (eocd < 0) return null;
            long cdOff = u32(tail, eocd + 16) & 0xffffffffL;
            if (cdOff < 24) return null;
            raf.seek(cdOff - 24);
            byte[] footer = new byte[24];
            raf.readFully(footer);
            long blockSize = u64(footer, 0);
            byte[] magic = new byte[16];
            System.arraycopy(footer, 8, magic, 0, 16);
            if (!"APK Sig Block 42".equals(new String(magic, StandardCharsets.US_ASCII))) return null;
            long start = cdOff - blockSize - 8;
            if (start < 0 || blockSize < 24 || blockSize > 64L * 1024 * 1024) return null;
            int bodyLen = (int) (blockSize - 24);
            byte[] body = new byte[bodyLen];
            raf.seek(start + 8);
            raf.readFully(body);
            int p = 0;
            while (p + 12 <= body.length) {
                long len = u64(body, p);
                if (len < 4 || len > body.length - p - 8) break;
                int id = (int) u32(body, p + 8);
                if (id == wantId) {
                    byte[] val = new byte[(int) len - 4];
                    System.arraycopy(body, p + 12, val, 0, val.length);
                    return val;
                }
                p += 8 + (int) len;
            }
            return null;
        } finally { raf.close(); }
    }

    private static String toHex(byte[] data) {
        StringBuilder sb = new StringBuilder(data.length * 2);
        for (byte x : data) { int v = x & 0xff; sb.append(HEX[v >>> 4]).append(HEX[v & 15]); }
        return sb.toString();
    }

    private static byte[] fromHex(String s) {
        if (s == null) return null;
        s = s.trim();
        if ((s.length() & 1) != 0) return null;
        byte[] out = new byte[s.length() / 2];
        for (int i = 0; i < out.length; i++) {
            int hi = Character.digit(s.charAt(i * 2), 16);
            int lo = Character.digit(s.charAt(i * 2 + 1), 16);
            if (hi < 0 || lo < 0) return null;
            out[i] = (byte) ((hi << 4) | lo);
        }
        return out;
    }

    private static int u16(byte[] b, int p) { return (b[p] & 0xff) | ((b[p + 1] & 0xff) << 8); }
    private static long u32(byte[] b, int p) {
        return (b[p] & 0xffL) | ((b[p + 1] & 0xffL) << 8) | ((b[p + 2] & 0xffL) << 16) | ((b[p + 3] & 0xffL) << 24);
    }
    private static long u64(byte[] b, int p) {
        long v = 0;
        for (int i = 7; i >= 0; i--) v = (v << 8) | (b[p + i] & 0xffL);
        return v;
    }
}
