package com.starry.magic.guard;

import java.math.BigInteger;
import java.security.MessageDigest;
import java.util.Arrays;

/** 纯 Java Ed25519 验签（BigInteger，实现 RFC 8032 verify；无第三方依赖，Java 8/Android 兼容）。 */
public final class GuardEd25519 {
    private static final BigInteger P = BigInteger.ONE.shiftLeft(255).subtract(BigInteger.valueOf(19));
    private static final BigInteger L = BigInteger.ONE.shiftLeft(252).add(new BigInteger("27742317777372353535851937790883648493"));
    private static final BigInteger ZERO = BigInteger.ZERO;
    private static final BigInteger ONE = BigInteger.ONE;
    private static final BigInteger TWO = BigInteger.valueOf(2);
    private static final BigInteger D = BigInteger.valueOf(-121665)
            .multiply(BigInteger.valueOf(121666).modInverse(P)).mod(P);
    private static final BigInteger I = TWO.modPow(P.subtract(ONE).shiftRight(2), P);
    private static final byte[] BASE_ENC = hex("5866666666666666666666666666666666666666666666666666666666666666");

    private static final class Point {
        final BigInteger x, y, z, t;
        Point(BigInteger x, BigInteger y, BigInteger z, BigInteger t) { this.x = x; this.y = y; this.z = z; this.t = t; }
    }

    private static final Point IDENTITY = new Point(ZERO, ONE, ONE, ZERO);

    private GuardEd25519() { }

    static byte[] hex(String s) {
        int n = s.length() / 2;
        byte[] out = new byte[n];
        for (int i = 0; i < n; i++) out[i] = (byte) Integer.parseInt(s.substring(i * 2, i * 2 + 2), 16);
        return out;
    }

    static BigInteger fromLe(byte[] b, int off, int len) {
        byte[] r = new byte[len];
        for (int i = 0; i < len; i++) r[i] = b[off + len - 1 - i];
        return new BigInteger(1, r);
    }

    static byte[] toLe(BigInteger v) {
        byte[] out = new byte[32];
        BigInteger x = v;
        for (int i = 0; i < 32; i++) { out[i] = (byte) (x.intValue() & 0xff); x = x.shiftRight(8); }
        return out;
    }

    private static Point add(Point p, Point q) {
        BigInteger a = p.y.subtract(p.x).multiply(q.y.subtract(q.x)).mod(P);
        BigInteger b = p.y.add(p.x).multiply(q.y.add(q.x)).mod(P);
        BigInteger c = D.multiply(TWO).multiply(p.t).multiply(q.t).mod(P);
        BigInteger d = TWO.multiply(p.z).multiply(q.z).mod(P);
        BigInteger e = b.subtract(a).mod(P);
        BigInteger f = d.subtract(c).mod(P);
        BigInteger g = d.add(c).mod(P);
        BigInteger h = b.add(a).mod(P);
        return new Point(e.multiply(f).mod(P), g.multiply(h).mod(P), f.multiply(g).mod(P), e.multiply(h).mod(P));
    }

    private static Point mul(Point p, BigInteger s) {
        Point r = IDENTITY;
        Point base = p;
        for (int i = 0; i < s.bitLength(); i++) {
            if (s.testBit(i)) r = add(r, base);
            base = add(base, base);
        }
        return r;
    }

    private static Point negate(Point p) {
        return new Point(p.x.negate().mod(P), p.y, p.z, p.t.negate().mod(P));
    }

    private static Point decode(byte[] enc) {
        if (enc == null || enc.length != 32) return null;
        byte[] b = Arrays.copyOf(enc, 32);
        boolean sign = (b[31] & 0x80) != 0;
        b[31] &= 0x7f;
        BigInteger y = fromLe(b, 0, 32);
        if (y.compareTo(P) >= 0) return null;
        BigInteger y2 = y.multiply(y).mod(P);
        BigInteger u = y2.subtract(ONE).mod(P);
        BigInteger v = D.multiply(y2).add(ONE).mod(P);
        BigInteger x2 = u.multiply(v.modInverse(P)).mod(P);
        BigInteger x = x2.modPow(P.add(BigInteger.valueOf(3)).shiftRight(3), P);
        if (!x.multiply(x).mod(P).equals(x2)) {
            x = x.multiply(I).mod(P);
            if (!x.multiply(x).mod(P).equals(x2)) return null;
        }
        if (x.signum() == 0 && sign) return null;
        if (x.testBit(0) != sign) x = P.subtract(x).mod(P);
        if (x.testBit(0) != sign) return null;
        return new Point(x, y, ONE, x.multiply(y).mod(P));
    }

    private static byte[] encode(Point p) {
        BigInteger zinv = p.z.modInverse(P);
        BigInteger x = p.x.multiply(zinv).mod(P);
        BigInteger y = p.y.multiply(zinv).mod(P);
        byte[] out = toLe(y);
        if (x.testBit(0)) out[31] |= 0x80;
        return out;
    }

    /** RFC 8032 Ed25519 验签：sig = R(32) || S(32), pk 32B, msg 任意。 */
    public static boolean verify(byte[] pk, byte[] msg, byte[] sig) {
        try {
            if (pk == null || pk.length != 32 || sig == null || sig.length != 64) return false;
            BigInteger s = fromLe(sig, 32, 32);
            if (s.compareTo(L) >= 0) return false;
            Point a = decode(pk);
            if (a == null) return false;
            byte[] renc = Arrays.copyOfRange(sig, 0, 32);
            Point r = decode(renc);
            if (r == null) return false;
            Point base = decode(BASE_ENC);
            if (base == null) return false;
            MessageDigest md = MessageDigest.getInstance("SHA-512");
            md.update(sig, 0, 32);
            md.update(pk, 0, 32);
            md.update(msg == null ? new byte[0] : msg);
            byte[] h = md.digest();
            BigInteger k = fromLe(h, 0, 64).mod(L);
            Point lhs = mul(base, s);
            Point rhs = add(r, mul(a, k));
            return Arrays.equals(encode(lhs), encode(rhs));
        } catch (Throwable t) {
            return false;
        }
    }

    /** 固定 RFC 8032 测试向量自检；失败时引导层应 fail closed。 */
    public static boolean selfTest() {
        byte[] pk = hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        byte[] sig = hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
                + "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
        byte[] msg = new byte[0];
        if (!verify(pk, msg, sig)) return false;
        byte[] bad = Arrays.copyOf(sig, sig.length);
        bad[0] ^= 0x01;
        return !verify(pk, msg, bad);
    }
}
