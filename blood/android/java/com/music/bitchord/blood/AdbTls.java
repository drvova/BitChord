package com.music.bitchord.blood;

import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.math.BigInteger;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.Signature;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECFieldFp;
import java.security.spec.ECGenParameterSpec;
import java.security.spec.ECParameterSpec;
import java.security.spec.ECPoint;
import java.security.spec.ECPublicKeySpec;
import java.security.spec.MGF1ParameterSpec;
import java.security.spec.PSSParameterSpec;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyAgreement;
import javax.crypto.Mac;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/**
 * The client's half of TLS 1.3 (RFC 8446), and only what a watch's debugging needs: P-256, AES-128-GCM, and a certificate of
 * our own. Pairing is bound to a secret taken out of the TLS session, and Android has no public call that gives it: Conscrypt's
 * is blocked for apps. The other way is to carry a second Conscrypt, which is megabytes.
 *
 * It is for `Adb` alone. Who the other side is isn't checked here: a watch makes its own certificate, and what proves it is
 * the one that shows the code is the pairing, `AdbPairing`.
 */
final class AdbTls {
    private static final int HANDSHAKE = 22, DATA = 23, ALERT = 21, SPEC = 20, MOST = 16384;
    /** What a server says instead of a random number when it wants another key first. */
    private static final byte[] RETRY = new BigInteger("cf21ad74e59a6111be1d8c021e65b891c2a211167abb8c5e079e09e2c8a8339c", 16).toByteArray();

    /** The other side ended it, and said why with this number. */
    static final class Alert extends IOException {
        final int number;
        Alert(int number) { super("TLS alert " + number); this.number = number; }
    }

    private final InputStream in;
    private final OutputStream out;
    private final MessageDigest said = digest();
    private Half reading, writing;
    private byte[] exporter;
    /** Of the handshake, what has come and wasn't looked at, and of the data. */
    private byte[] flight = new byte[0], data = new byte[0];
    private int at;

    /** One direction: its key, and how many records went. */
    private static final class Half {
        final byte[] secret, iv;
        final SecretKeySpec key;
        long count;
        Half(byte[] secret) throws GeneralSecurityException {
            this.secret = secret;
            key = new SecretKeySpec(expand(secret, "key", new byte[0], 16), "AES");
            iv = expand(secret, "iv", new byte[0], 12);
        }
        byte[] turn(int mode, byte[] head, byte[] body, int from, int size) throws GeneralSecurityException {
            byte[] nonce = iv.clone();
            for (int i = 0; i < 8; i++) nonce[11 - i] ^= (byte) (count >>> 8 * i);
            count++;
            Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
            c.init(mode, key, new GCMParameterSpec(128, nonce));
            c.updateAAD(head);
            return c.doFinal(body, from, size);
        }
    }

    /** Shakes hands. `certificate` is in DER, and `key` is its RSA key. */
    AdbTls(InputStream in, OutputStream out, PrivateKey key, byte[] certificate) throws IOException {
        this.in = in;
        this.out = out;
        try { shake(key, certificate); } catch (GeneralSecurityException | RuntimeException e) { throw new IOException("TLS failed", e); }
    }

    private void shake(PrivateKey key, byte[] certificate) throws IOException, GeneralSecurityException {
        KeyPairGenerator make = KeyPairGenerator.getInstance("EC");
        make.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair ours = make.generateKeyPair();
        ECPublicKey half = (ECPublicKey) ours.getPublic();
        byte[] point = join(new byte[] {4}, fixed(half.getW().getAffineX()), fixed(half.getW().getAffineY()));
        byte[] random = new byte[32];
        new SecureRandom().nextBytes(random);
        byte[] more = join(
            extension(0x2b, 2, 3, 4),
            extension(0x0a, 0, 2, 0, 0x17),
            extension(0x0d, 0, 8, 8, 4, 4, 3, 8, 5, 8, 6),
            new byte[] {0, 0x33, 0, 71, 0, 69, 0, 0x17, 0, 65}, point);
        byte[] hello = message(1, join(new byte[] {3, 3}, random, new byte[] {0, 0, 2, 0x13, 1, 1, 0}, two(more.length), more));
        said.update(hello);
        record(HANDSHAKE, hello);

        byte[] answer = next(2);
        ByteBuffer b = ByteBuffer.wrap(answer, 4, answer.length - 4);
        b.getShort();
        byte[] theirs = new byte[32];
        b.get(theirs);
        if (Arrays.equals(theirs, Arrays.copyOfRange(RETRY, RETRY.length - 32, RETRY.length))) throw new IOException("TLS wants another key");
        // Our own number, which was empty, comes back.
        b.get(new byte[b.get() & 255]);
        if (b.getShort() != 0x1301 || b.get() != 0) throw new IOException("TLS with another cipher");
        ECPoint far = null;
        boolean newest = false;
        b.getShort();
        while (b.remaining() >= 4) {
            int what = b.getShort() & 0xffff, size = b.getShort() & 0xffff;
            byte[] body = new byte[size];
            b.get(body);
            if (what == 0x2b) newest = size == 2 && body[0] == 3 && body[1] == 4;
            if (what == 0x33 && size == 69 && body[1] == 0x17 && body[4] == 4)
                far = new ECPoint(new BigInteger(1, Arrays.copyOfRange(body, 5, 37)), new BigInteger(1, Arrays.copyOfRange(body, 37, 69)));
        }
        if (!newest || far == null) throw new IOException("TLS older than 1.3");

        byte[] none = new byte[32], empty = digest().digest();
        byte[] secret = mac(expand(mac(none, none), "derived", empty, 32), agree(ours.getPrivate(), half.getParams(), far));
        byte[] now = soFar();
        Half write = new Half(expand(secret, "c hs traffic", now, 32));
        reading = new Half(expand(secret, "s hs traffic", now, 32));
        byte[] master = mac(expand(secret, "derived", empty, 32), none);

        next(8);
        byte[] ask = null, m = next(0);
        if (m[0] == 13) { ask = m; m = next(0); }
        // The certificate, and that its key is there. Nobody vouches for it, so there is nothing to compare it with.
        if (m[0] != 11) throw new IOException("TLS without a certificate");
        next(15);
        byte[] until = soFar();
        byte[] done = next(20);
        if (!MessageDigest.isEqual(Arrays.copyOfRange(done, 4, done.length), mac(expand(reading.secret, "finished", new byte[0], 32), until))) throw new IOException("TLS doesn't add up");
        if (flight.length > 0) throw new IOException("TLS says too much");

        now = soFar();
        Half later = new Half(expand(master, "c ap traffic", now, 32));
        reading = new Half(expand(master, "s ap traffic", now, 32));
        exporter = expand(master, "exp master", now, 32);
        writing = write;
        if (ask != null) {
            byte[] context = Arrays.copyOfRange(ask, 4, 5 + (ask[4] & 255));
            tell(11, join(context, three(certificate.length + 5), three(certificate.length), certificate, new byte[2]));
            byte[] spaces = new byte[64];
            Arrays.fill(spaces, (byte) ' ');
            Signature sign = pss();
            sign.initSign(key);
            sign.update(join(spaces, "TLS 1.3, client CertificateVerify\0".getBytes(StandardCharsets.US_ASCII), soFar()));
            byte[] signed = sign.sign();
            tell(15, join(new byte[] {8, 4}, two(signed.length), signed));
        }
        tell(20, mac(expand(write.secret, "finished", new byte[0], 32), soFar()));
        writing = later;
    }

    /** A secret that both sides, and nobody else, can take out of this session. */
    byte[] export(String label, int size) throws IOException {
        try {
            byte[] empty = digest().digest();
            return expand(expand(exporter, label, empty, 32), "exporter", empty, size);
        } catch (GeneralSecurityException e) { throw new IOException("TLS failed", e); }
    }

    /** Fills `into`. */
    void read(byte[] into) throws IOException {
        for (int n = 0; n < into.length; ) {
            if (at == data.length) {
                byte[] r = take();
                int kind = r[r.length - 1];
                // A ticket to come back with isn't needed. A change of keys comes after more bytes than are ever sent here.
                if (kind == HANDSHAKE) { if (r.length < 2 || r[0] != 4) throw new IOException("TLS says something odd"); continue; }
                data = Arrays.copyOf(r, r.length - 1);
                at = 0;
                continue;
            }
            int some = Math.min(into.length - n, data.length - at);
            System.arraycopy(data, at, into, n, some);
            n += some;
            at += some;
        }
    }

    void write(byte[] all) throws IOException {
        for (int n = 0; n < all.length; n += MOST) seal(DATA, all, n, Math.min(MOST, all.length - n));
        out.flush();
    }

    /** The next message of the handshake, which has to be a `kind`, or can be any with 0. */
    private byte[] next(int kind) throws IOException {
        while (flight.length < 4 || flight.length < 4 + size(flight)) {
            if (flight.length >= 4 && size(flight) > 1 << 17) throw new IOException("TLS says too much");
            byte[] r = take();
            if (r[r.length - 1] != HANDSHAKE) throw new IOException("TLS says something odd");
            flight = join(flight, Arrays.copyOf(r, r.length - 1));
        }
        byte[] m = Arrays.copyOf(flight, 4 + size(flight));
        flight = Arrays.copyOfRange(flight, m.length, flight.length);
        if (kind != 0 && m[0] != kind) throw new IOException("TLS says " + m[0] + " and not " + kind);
        said.update(m);
        return m;
    }
    private static int size(byte[] m) { return (m[1] & 255) << 16 | (m[2] & 255) << 8 | m[3] & 255; }

    /** The next record, opened, with what kind it is behind it. */
    private byte[] take() throws IOException {
        while (true) {
            byte[] head = all(5);
            int kind = head[0], size = (head[3] & 255) << 8 | head[4] & 255;
            if (size > MOST + 256) throw new IOException("not TLS");
            byte[] body = all(size);
            // Left over from older versions, and means nothing.
            if (kind == SPEC) continue;
            byte[] r;
            if (kind == DATA && reading != null) {
                try { r = reading.turn(Cipher.DECRYPT_MODE, head, body, 0, size); } catch (GeneralSecurityException e) { throw new IOException("TLS was tampered with", e); }
                int n = r.length;
                while (n > 0 && r[n - 1] == 0) n--;
                r = Arrays.copyOf(r, n);
            } else if (reading == null && (kind == HANDSHAKE || kind == ALERT)) r = join(body, new byte[] {(byte) kind});
            else throw new IOException("not TLS");
            if (r.length == 0) throw new IOException("TLS says nothing");
            if (r[r.length - 1] == ALERT) {
                int number = r.length < 3 ? 0 : r[1] & 255;
                if (number == 0) throw new EOFException("the watch ended it");
                throw new Alert(number);
            }
            return r;
        }
    }
    private byte[] all(int size) throws IOException {
        byte[] b = new byte[size];
        for (int n = 0; n < size; ) {
            int some = in.read(b, n, size - n);
            if (some < 0) throw new EOFException("the watch hung up");
            n += some;
        }
        return b;
    }

    private void tell(int kind, byte[] body) throws IOException {
        byte[] m = message(kind, body);
        said.update(m);
        for (int n = 0; n < m.length; n += MOST) seal(HANDSHAKE, m, n, Math.min(MOST, m.length - n));
        out.flush();
    }
    private void seal(int kind, byte[] from, int at, int size) throws IOException {
        byte[] body = new byte[size + 1];
        System.arraycopy(from, at, body, 0, size);
        body[size] = (byte) kind;
        byte[] head = join(new byte[] {DATA, 3, 3}, two(size + 17));
        try { out.write(join(head, writing.turn(Cipher.ENCRYPT_MODE, head, body, 0, size + 1))); } catch (GeneralSecurityException e) { throw new IOException("TLS failed", e); }
    }
    private void record(int kind, byte[] body) throws IOException {
        out.write(join(new byte[] {(byte) kind, 3, 1}, two(body.length), body));
        out.flush();
    }

    private byte[] soFar() {
        try { return ((MessageDigest) said.clone()).digest(); } catch (CloneNotSupportedException e) { throw new IllegalStateException(e); }
    }

    private static byte[] agree(PrivateKey ours, ECParameterSpec curve, ECPoint far) throws GeneralSecurityException, IOException {
        BigInteger p = ((ECFieldFp) curve.getCurve().getField()).getP(), x = far.getAffineX(), y = far.getAffineY();
        BigInteger right = x.multiply(x).add(curve.getCurve().getA()).multiply(x).add(curve.getCurve().getB());
        // A point beside the curve could be there to find out our key.
        if (x.compareTo(p) >= 0 || y.compareTo(p) >= 0 || y.multiply(y).subtract(right).mod(p).signum() != 0) throw new IOException("TLS with a bad key");
        KeyAgreement both = KeyAgreement.getInstance("ECDH");
        both.init(ours);
        both.doPhase(KeyFactory.getInstance("EC").generatePublic(new ECPublicKeySpec(far, curve)), true);
        return both.generateSecret();
    }

    private static Signature pss() throws GeneralSecurityException {
        Signature s;
        // Android's name for it, and Java's.
        try { s = Signature.getInstance("SHA256withRSA/PSS"); } catch (NoSuchAlgorithmException e) { s = Signature.getInstance("RSASSA-PSS"); }
        s.setParameter(new PSSParameterSpec("SHA-256", "MGF1", MGF1ParameterSpec.SHA256, 32, 1));
        return s;
    }

    static MessageDigest digest() {
        try { return MessageDigest.getInstance("SHA-256"); } catch (NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
    }
    static byte[] mac(byte[] key, byte[] text) throws GeneralSecurityException {
        Mac m = Mac.getInstance("HmacSHA256");
        m.init(new SecretKeySpec(key, "HmacSHA256"));
        return m.doFinal(text);
    }
    /** HKDF-Expand-Label. */
    private static byte[] expand(byte[] secret, String label, byte[] context, int size) throws GeneralSecurityException {
        byte[] name = ("tls13 " + label).getBytes(StandardCharsets.US_ASCII);
        return stretch(secret, join(two(size), new byte[] {(byte) name.length}, name, new byte[] {(byte) context.length}, context), size);
    }
    /** HKDF-Expand. */
    static byte[] stretch(byte[] secret, byte[] info, int size) throws GeneralSecurityException {
        byte[] all = new byte[0], last = all;
        for (int i = 1; all.length < size; i++) { last = mac(secret, join(last, info, new byte[] {(byte) i})); all = join(all, last); }
        return Arrays.copyOf(all, size);
    }

    static byte[] join(byte[]... parts) {
        ByteArrayOutputStream all = new ByteArrayOutputStream();
        for (byte[] p : parts) all.write(p, 0, p.length);
        return all.toByteArray();
    }
    private static byte[] two(int n) { return new byte[] {(byte) (n >> 8), (byte) n}; }
    private static byte[] three(int n) { return new byte[] {(byte) (n >> 16), (byte) (n >> 8), (byte) n}; }
    private static byte[] message(int kind, byte[] body) { return join(new byte[] {(byte) kind}, three(body.length), body); }
    private static byte[] extension(int what, int... body) {
        byte[] b = new byte[body.length];
        for (int i = 0; i < b.length; i++) b[i] = (byte) body[i];
        return join(two(what), two(b.length), b);
    }
    private static byte[] fixed(BigInteger n) {
        byte[] raw = n.toByteArray(), b = new byte[32];
        int size = Math.min(raw.length, 32);
        System.arraycopy(raw, raw.length - size, b, 32 - size, size);
        return b;
    }
}
