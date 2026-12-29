package com.music.bitchord.blood;

import java.io.Closeable;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.math.BigInteger;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.interfaces.RSAPrivateCrtKey;
import java.security.spec.RSAPublicKeySpec;
import java.util.Arrays;
import java.util.Base64;

/**
 * As much of `adb` as it takes to put an app on a watch: `adb pair`, and `adb install` over TLS. It knows nothing of
 * Android, so it can be tried against a real adbd anywhere. Every call waits, and closing the socket ends it.
 */
final class Adb implements Closeable {
    /** Why it can't go on, in a word that app/watch_install.blood has a sentence for, and what the watch said, if anything. */
    static final class Trouble extends IOException {
        final String word, detail;
        Trouble(String word, String detail) { super(word + " " + detail); this.word = word; this.detail = detail; }
    }

    interface Progress { void at(long bytes); }

    private static final int CNXN = 0x4e584e43, OPEN = 0x4e45504f, OKAY = 0x59414b4f, CLSE = 0x45534c43, WRTE = 0x45545257, STLS = 0x534c5453;
    private static final int VERSION = 0x01000001, MOST = 256 * 1024, HALF = 0, ABOUT = 1, ABOUT_SIZE = 8192;
    /** How long to wait for an answer, and for the watch to have unpacked the app. */
    static int answerMs = 15_000, installMs = 180_000;

    private final Socket socket;
    private final AdbTls line;
    private int most, streams, here, there;
    private boolean open;

    // Pairing.

    /**
     * Pairs with the watch that shows `code`, over a socket to the port it shows with it. Gives the name the watch goes by
     * when it lets this key in, as "adb-R5CT1234-x7Yz9A".
     */
    static String pair(Socket socket, String code, RSAPrivateCrtKey key) throws IOException {
        boolean halves = false;
        try {
            socket.setSoTimeout(answerMs);
            AdbTls line = new AdbTls(socket.getInputStream(), socket.getOutputStream(), key, certificate(key));
            AdbPairing both = new AdbPairing(AdbTls.join(code.getBytes(StandardCharsets.UTF_8), line.export("adb-label\0", 64)));
            packet(line, HALF, both.half);
            byte[] theirs = packet(line, HALF, 32, 32);
            both.agree(theirs);
            halves = true;
            byte[] about = new byte[ABOUT_SIZE], name = publicKey(key).getBytes(StandardCharsets.US_ASCII);
            System.arraycopy(name, 0, about, 1, name.length);
            packet(line, ABOUT, both.seal(about));
            byte[] who = both.unseal(packet(line, ABOUT, ABOUT_SIZE + 16, ABOUT_SIZE + 16));
            if (who[0] != 1) throw new Trouble("odd", "");
            int end = 1;
            while (end < who.length && who[end] != 0) end++;
            return new String(who, 1, end - 1, StandardCharsets.UTF_8);
        } catch (SocketTimeoutException e) {
            throw new Trouble("late", "");
        } catch (Trouble e) {
            throw e;
        } catch (GeneralSecurityException e) {
            // With another code each side makes another key, and can't read the other's.
            throw new Trouble(halves ? "code" : "odd", "");
        } catch (IOException e) {
            // The watch finds out first, and hangs up.
            throw new Trouble(halves ? "code" : "gone", "");
        }
    }
    private static void packet(AdbTls line, int kind, byte[] body) throws IOException {
        line.write(AdbTls.join(ByteBuffer.allocate(6).put((byte) 1).put((byte) kind).putInt(body.length).array(), body));
    }
    private static byte[] packet(AdbTls line, int kind, int least, int most) throws IOException {
        byte[] head = new byte[6];
        line.read(head);
        int size = ByteBuffer.wrap(head, 2, 4).getInt();
        if (head[0] != 1 || head[1] != kind || size < least || size > most) throw new Trouble("odd", "");
        byte[] body = new byte[size];
        line.read(body);
        return body;
    }

    // The line to a watch it is paired with.

    Adb(Socket socket, RSAPrivateCrtKey key) throws IOException {
        this.socket = socket;
        try {
            socket.setSoTimeout(answerMs);
            byte[] hello = "host::features=shell_v2,cmd".getBytes(StandardCharsets.US_ASCII);
            OutputStream out = socket.getOutputStream();
            out.write(message(CNXN, VERSION, MOST, hello));
            out.flush();
            byte[] head = new byte[24];
            for (int n = 0; n < 24; ) { int some = socket.getInputStream().read(head, n, 24 - n); if (some < 0) throw new Trouble("gone", ""); n += some; }
            // Without TLS it is somebody else, or debugging the old way, which this doesn't do.
            if (word(head, 0) != STLS || word(head, 12) != 0) throw new Trouble("odd", "");
            out.write(message(STLS, 0x01000000, 0, new byte[0]));
            out.flush();
            line = new AdbTls(socket.getInputStream(), out, key, certificate(key));
            // It looks at our certificate last, so only now it would hang up.
            byte[] m;
            try { m = heard(); } catch (AdbTls.Alert | EOFException e) { throw new Trouble("stranger", ""); }
            if (word(m, 0) != CNXN) throw new Trouble("stranger", "");
            most = Math.max(4096, Math.min(MOST, word(m, 8)));
        } catch (SocketTimeoutException e) { throw new Trouble("late", ""); }
    }
    @Override public void close() throws IOException { socket.close(); }

    /** What a command says, up to a few kilobytes. */
    String run(String command) throws IOException {
        StringBuilder said = new StringBuilder();
        try {
            socket.setSoTimeout(answerMs);
            begin("exec:" + command, said);
            while (open) listen(said);
        } catch (SocketTimeoutException e) { throw new Trouble("late", ""); }
        return said.toString();
    }

    /** Installs the app that `apk` has, which is `size` bytes long. */
    void install(InputStream apk, long size, Progress progress) throws IOException {
        StringBuilder said = new StringBuilder();
        try {
            socket.setSoTimeout(answerMs * 2);
            begin("exec:cmd package install -r -S " + size, said);
            byte[] some = new byte[most];
            for (long gone = 0; gone < size && open; ) {
                int n = 0, more;
                while (n < some.length && (more = apk.read(some, n, some.length - n)) > 0) n += more;
                if (n == 0) throw new Trouble("damaged", "");
                line.write(message(WRTE, here, there, n == some.length ? some : Arrays.copyOf(some, n)));
                // The next piece only when it has this one. It may also have given up.
                while (open && !listen(said)) { }
                gone += n;
                progress.at(gone);
            }
            socket.setSoTimeout(installMs);
            while (open && said.indexOf("Success") < 0 && said.indexOf("Failure") < 0) listen(said);
        } catch (SocketTimeoutException e) { throw new Trouble("late", ""); }
        if (said.indexOf("Success") < 0) throw refused(said.toString().trim());
    }
    /** What Android's installer means. */
    static Trouble refused(String said) {
        String[][] all = {
            {"UPDATE_INCOMPATIBLE", "key"}, {"SHARED_USER_INCOMPATIBLE", "key"}, {"INCONSISTENT_CERTIFICATES", "key"},
            {"INSUFFICIENT_STORAGE", "space"}, {"not enough space", "space"}, {"No space left", "space"},
            {"VERSION_DOWNGRADE", "newer"}, {"OLDER_SDK", "old"}, {"NO_MATCHING_ABIS", "old"}, {"MISSING_FEATURE", "nowatch"},
            {"USER_RESTRICTED", "forbidden"}, {"VERIFICATION_FAILURE", "forbidden"}, {"ABORTED", "forbidden"}};
        for (String[] one : all) if (said.contains(one[0])) return new Trouble(one[1], "");
        int from = said.indexOf('['), to = said.indexOf(']');
        String why = from >= 0 && to > from ? said.substring(from + 1, to) : said;
        return new Trouble("refused", why.length() > 120 ? why.substring(0, 120) : why);
    }

    private void begin(String service, StringBuilder said) throws IOException {
        here = ++streams;
        there = 0;
        open = true;
        line.write(message(OPEN, here, 0, (service + "\0").getBytes(StandardCharsets.UTF_8)));
        while (open && there == 0) listen(said);
        if (there == 0) throw new Trouble("refused", said.toString().trim());
    }
    /** Takes in one message of the stream that is open. True when the watch is ready for more. */
    private boolean listen(StringBuilder said) throws IOException {
        byte[] m = heard();
        int what = word(m, 0), from = word(m, 4), to = word(m, 8);
        // Of one that was closed.
        if (to != here) return false;
        if (what == OKAY) { there = from; return true; }
        if (what == WRTE) {
            if (said.length() < 8192) said.append(new String(m, 24, m.length - 24, StandardCharsets.UTF_8));
            line.write(message(OKAY, here, from, new byte[0]));
        }
        if (what == CLSE) { open = false; if (there != 0) line.write(message(CLSE, here, there, new byte[0])); }
        return false;
    }
    /** The next message, with its head. */
    private byte[] heard() throws IOException {
        byte[] head = new byte[24];
        line.read(head);
        int size = word(head, 12);
        if (word(head, 20) != ~word(head, 0) || size < 0 || size > 1 << 20) throw new Trouble("odd", "");
        byte[] body = new byte[size];
        line.read(body);
        return AdbTls.join(head, body);
    }
    private static int word(byte[] m, int at) { return ByteBuffer.wrap(m).order(ByteOrder.LITTLE_ENDIAN).getInt(at); }
    private static byte[] message(int what, int a, int b, byte[] body) {
        int sum = 0;
        for (byte x : body) sum += x & 255;
        return ByteBuffer.allocate(24 + body.length).order(ByteOrder.LITTLE_ENDIAN).putInt(what).putInt(a).putInt(b).putInt(body.length).putInt(sum).putInt(~what).put(body).array();
    }

    /** `android_pubkey_encode`: the key as the watch keeps it, worked out in advance for a small computer. */
    static String publicKey(RSAPrivateCrtKey key) {
        BigInteger n = key.getModulus(), word = BigInteger.ONE.shiftLeft(32);
        ByteBuffer b = ByteBuffer.allocate(524).order(ByteOrder.LITTLE_ENDIAN).putInt(64).putInt(word.subtract(n.modInverse(word)).intValue());
        b.put(AdbPairing.turned(n, 256)).put(AdbPairing.turned(BigInteger.ONE.shiftLeft(4096).mod(n), 256)).putInt(key.getPublicExponent().intValue());
        return Base64.getEncoder().encodeToString(b.array()) + " BitChord";
    }

    /** A certificate for the key, by the key. TLS wants one, and the watch looks only at the key in it. */
    static byte[] certificate(PrivateKey key) throws IOException {
        try {
            RSAPrivateCrtKey k = (RSAPrivateCrtKey) key;
            byte[] rsa = tag(0x30, new byte[] {6, 9, 0x2a, (byte) 0x86, 0x48, (byte) 0x86, (byte) 0xf7, 13, 1, 1, 11, 5, 0});
            byte[] name = tag(0x30, tag(0x31, tag(0x30, new byte[] {6, 3, 0x55, 4, 3}, tag(12, "BitChord".getBytes(StandardCharsets.US_ASCII)))));
            byte[] times = tag(0x30, tag(23, "200101000000Z".getBytes(StandardCharsets.US_ASCII)), tag(23, "491231235959Z".getBytes(StandardCharsets.US_ASCII)));
            byte[] open = KeyFactory.getInstance("RSA").generatePublic(new RSAPublicKeySpec(k.getModulus(), k.getPublicExponent())).getEncoded();
            byte[] body = tag(0x30, new byte[] {(byte) 0xa0, 3, 2, 1, 2, 2, 1, 1}, rsa, name, times, name, open);
            Signature s = Signature.getInstance("SHA256withRSA");
            s.initSign(key);
            s.update(body);
            return tag(0x30, body, rsa, tag(3, new byte[1], s.sign()));
        } catch (GeneralSecurityException e) { throw new IOException("no certificate", e); }
    }
    private static byte[] tag(int kind, byte[]... parts) {
        byte[] b = AdbTls.join(parts);
        int n = b.length;
        byte[] size = n < 128 ? new byte[] {(byte) n} : n < 256 ? new byte[] {(byte) 0x81, (byte) n} : new byte[] {(byte) 0x82, (byte) (n >> 8), (byte) n};
        return AdbTls.join(new byte[] {(byte) kind}, size, b);
    }

    /** A socket to there. */
    static Socket call(Socket socket, java.net.InetAddress host, int port) throws IOException {
        try { socket.connect(new InetSocketAddress(host, port), 8000); } catch (IOException e) { socket.close(); throw new Trouble("far", ""); }
        return socket;
    }
}
