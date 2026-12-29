package com.music.bitchord.blood;

import java.math.BigInteger;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/**
 * How a phone and a watch agree on a key when all they share is a code of six digits: SPAKE2 over Ed25519, as BoringSSL
 * does it, which is what adb uses. Somebody in between gets one guess, and then the watch wants a new code.
 *
 * BigInteger takes a little longer for some numbers than for others. Each is used once, for a code that is used once, so
 * there is nothing to add up over many tries.
 */
final class AdbPairing {
    private static final BigInteger ONE = BigInteger.ONE, ZERO = BigInteger.ZERO, TWO = BigInteger.valueOf(2), EIGHT = BigInteger.valueOf(8);
    private static final BigInteger P = ONE.shiftLeft(255).subtract(BigInteger.valueOf(19));
    private static final BigInteger D = BigInteger.valueOf(-121665).multiply(BigInteger.valueOf(121666).modInverse(P)).mod(P);
    /** The number of points in the group. */
    private static final BigInteger L = ONE.shiftLeft(252).add(new BigInteger("27742317777372353535851937790883648493"));
    private static final BigInteger[] BASE = point(BigInteger.valueOf(4).multiply(BigInteger.valueOf(5).modInverse(P)).mod(P), false);
    /** What hides each side's half. Nobody knows how they were reached from the base point, which is the idea of it. */
    private static final BigInteger[] M = open(bytes("5ada7e4bf6ddd9adb6626d32131c6b5c51a1e347a3478f53cfcf441b88eed12e"));
    private static final BigInteger[] N = open(bytes("10e3df0ae37d8e7a99b5fe74b44672103dbddcbd06af680d71329a11693bc778"));

    /** What goes to the other side. */
    final byte[] half;
    private final BigInteger mine, code;
    private final byte[] hash;
    private SecretKeySpec key;
    private long sent, heard;

    AdbPairing(byte[] password) throws GeneralSecurityException {
        hash = MessageDigest.getInstance("SHA-512").digest(password);
        byte[] any = new byte[64];
        new SecureRandom().nextBytes(any);
        mine = little(any).mod(L).multiply(EIGHT);
        // The same number for the group, and one that eight goes into: `password_scalar_hack` in BoringSSL.
        BigInteger k = little(hash).mod(L);
        for (int i = 0; i < 3; i++) if (k.testBit(i)) k = k.add(L.shiftLeft(i));
        code = k;
        half = close(add(times(BASE, mine), times(M, code)));
    }

    /** Takes in the other side's half. After it `seal` and `unseal` work, if both had the same password. */
    void agree(byte[] theirs) throws GeneralSecurityException {
        BigInteger[] q = theirs.length == 32 ? open(theirs) : null;
        if (q == null) throw new GeneralSecurityException("not a point");
        BigInteger[] mask = times(N, code);
        mask[0] = P.subtract(mask[0]);
        byte[] shared = close(times(add(q, mask), mine));
        MessageDigest all = MessageDigest.getInstance("SHA-512");
        for (byte[] part : new byte[][] {"adb pair client\0".getBytes(StandardCharsets.US_ASCII), "adb pair server\0".getBytes(StandardCharsets.US_ASCII), half, theirs, shared, hash}) {
            all.update(ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).putLong(part.length).array());
            all.update(part);
        }
        byte[] info = "adb pairing_auth aes-128-gcm key".getBytes(StandardCharsets.US_ASCII);
        key = new SecretKeySpec(AdbTls.stretch(AdbTls.mac(new byte[32], all.digest()), info, 16), "AES");
    }
    byte[] seal(byte[] text) throws GeneralSecurityException { return turn(Cipher.ENCRYPT_MODE, sent++, text); }
    byte[] unseal(byte[] text) throws GeneralSecurityException { return turn(Cipher.DECRYPT_MODE, heard++, text); }
    private byte[] turn(int mode, long count, byte[] text) throws GeneralSecurityException {
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(mode, key, new GCMParameterSpec(128, ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN).putLong(count).array()));
        return c.doFinal(text);
    }

    // Points of the curve as X, Y and Z, which stand for X/Z and Y/Z.

    private static BigInteger[] point(BigInteger y, boolean odd) {
        BigInteger yy = y.multiply(y);
        BigInteger xx = yy.subtract(ONE).multiply(D.multiply(yy).add(ONE).modInverse(P)).mod(P);
        BigInteger x = xx.modPow(P.add(BigInteger.valueOf(3)).shiftRight(3), P);
        if (x.multiply(x).subtract(xx).mod(P).signum() != 0) x = x.multiply(TWO.modPow(P.subtract(ONE).shiftRight(2), P)).mod(P);
        if (x.multiply(x).subtract(xx).mod(P).signum() != 0) return null;
        if (x.testBit(0) != odd) x = P.subtract(x).mod(P);
        return new BigInteger[] {x, y, ONE};
    }
    private static BigInteger[] add(BigInteger[] a, BigInteger[] b) {
        BigInteger z = a[2].multiply(b[2]).mod(P), zz = z.multiply(z).mod(P);
        BigInteger x = a[0].multiply(b[0]).mod(P), y = a[1].multiply(b[1]).mod(P), e = D.multiply(x).mod(P).multiply(y).mod(P);
        BigInteger f = zz.subtract(e), g = zz.add(e), cross = a[0].add(a[1]).multiply(b[0].add(b[1])).subtract(x).subtract(y).mod(P);
        return new BigInteger[] {z.multiply(f).mod(P).multiply(cross).mod(P), z.multiply(g).mod(P).multiply(y.add(x)).mod(P), f.multiply(g).mod(P)};
    }
    private static BigInteger[] times(BigInteger[] a, BigInteger n) {
        BigInteger[] sum = {ZERO, ONE, ONE};
        for (int i = n.bitLength() - 1; i >= 0; i--) { sum = add(sum, sum); if (n.testBit(i)) sum = add(sum, a); }
        return sum;
    }
    private static byte[] close(BigInteger[] a) {
        BigInteger z = a[2].modInverse(P), x = a[0].multiply(z).mod(P), y = a[1].multiply(z).mod(P);
        if (x.testBit(0)) y = y.setBit(255);
        return turned(y, 32);
    }
    private static BigInteger[] open(byte[] raw) {
        BigInteger y = little(raw);
        boolean odd = y.testBit(255);
        return point(y.clearBit(255).mod(P), odd);
    }
    private static BigInteger little(byte[] raw) {
        byte[] b = new byte[raw.length];
        for (int i = 0; i < b.length; i++) b[i] = raw[b.length - 1 - i];
        return new BigInteger(1, b);
    }
    /** A number with its smallest byte first. */
    static byte[] turned(BigInteger n, int size) {
        byte[] raw = n.toByteArray(), b = new byte[size];
        for (int i = 0; i < size && i < raw.length; i++) b[i] = raw[raw.length - 1 - i];
        return b;
    }
    private static byte[] bytes(String hex) {
        byte[] b = new BigInteger("1" + hex, 16).toByteArray();
        return Arrays.copyOfRange(b, b.length - 32, b.length);
    }
}
