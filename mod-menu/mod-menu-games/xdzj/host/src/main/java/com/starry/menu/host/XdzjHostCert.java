package com.starry.menu.host;

import java.io.File;
import java.io.RandomAccessFile;
import java.security.MessageDigest;

/**
 * 直接解析 APK v2 签名块（ID 0x7109871a）取首签名者证书 SHA-256。
 * 用于 Killer 签名回灌后，Guard 后端会话仍上报真实的 APK 签名证书（星光证书）而非被回灌的 PM 证书。
 */
public final class XdzjHostCert {
    private XdzjHostCert() { }

    private static long le32(byte[] b, int p) {
        return ((long) b[p] & 0xffL)
                | (((long) b[p + 1] & 0xffL) << 8)
                | (((long) b[p + 2] & 0xffL) << 16)
                | (((long) b[p + 3] & 0xffL) << 24);
    }

    private static long le64(byte[] b, int p) {
        return le32(b, p) | (le32(b, p + 4) << 32);
    }

    private static long readU32(RandomAccessFile raf) throws Exception {
        byte[] b = new byte[4];
        raf.readFully(b);
        return le32(b, 0);
    }

    private static String hex(byte[] data) {
        StringBuilder sb = new StringBuilder(64);
        for (byte x : data) {
            int v = x & 0xff;
            sb.append(Character.forDigit(v >>> 4, 16)).append(Character.forDigit(v & 15, 16));
        }
        return sb.toString();
    }

    public static String apkV2SignerCertSha256(File f) throws Exception {
        if (f == null || !f.isFile()) return null;
        RandomAccessFile raf = new RandomAccessFile(f, "r");
        try {
            long fsize = raf.length();
            if (fsize < 1024L) return null;
            int tailLen = (int) Math.min(fsize, 65557L + 24L);
            raf.seek(fsize - tailLen);
            byte[] tail = new byte[tailLen];
            raf.readFully(tail);

            int idx = -1;
            for (int i = tailLen - 22; i >= 0; i--) {
                if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) {
                    idx = i;
                    break;
                }
            }
            if (idx < 0) return null;
            long cdOff = le32(tail, idx + 16);
            if (cdOff < 64L || cdOff > fsize) return null;

            raf.seek(cdOff - 24L);
            byte[] foot = new byte[24];
            raf.readFully(foot);
            byte[] magic = {'A','P','K',' ','S','i','g',' ','B','l','o','c','k',' ','4','2'};
            for (int i = 0; i < 16; i++) {
                if (foot[i + 8] != magic[i]) return null;
            }
            long sizeFoot = le64(foot, 0);
            long blockStart = cdOff - sizeFoot - 8L;
            if (blockStart <= 0L || blockStart >= cdOff - 24L) return null;

            raf.seek(blockStart);
            byte[] head = new byte[8];
            raf.readFully(head);
            if (le64(head, 0) != sizeFoot) return null;

            long blockEnd = cdOff - 24L;
            long p = blockStart + 8L;
            while (p < blockEnd - 12L) {
                raf.seek(p);
                byte[] ph = new byte[12];
                raf.readFully(ph);
                long pairLen = le64(ph, 0);
                long pairId = le32(ph, 8);
                if (pairLen < 4L || pairLen > (blockEnd - p)) return null;
                if (pairId == 0x7109871aL) {
                    long vs = p + 12L;
                    raf.seek(vs);
                    readU32(raf);
                    readU32(raf);
                    readU32(raf);
                    long digLen = readU32(raf);
                    raf.seek(raf.getFilePointer() + digLen);
                    readU32(raf);
                    long certLen = readU32(raf);
                    if (certLen <= 0L || certLen > 65536L) return null;
                    byte[] der = new byte[(int) certLen];
                    raf.readFully(der);
                    return hex(MessageDigest.getInstance("SHA-256").digest(der));
                }
                p += 8L + pairLen;
            }
            return null;
        } finally {
            raf.close();
        }
    }
}
