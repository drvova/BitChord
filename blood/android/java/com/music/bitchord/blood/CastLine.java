package com.music.bitchord.blood;

import android.annotation.SuppressLint;
import java.io.IOException;
import java.io.InputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Proxy;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.security.GeneralSecurityException;
import java.security.cert.X509Certificate;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;

/**
 * One TLS connection to a Chromecast. It made its certificate itself, so there is nothing to check that against: this takes
 * any, and so it goes to addresses of a home network and nowhere else. net/chromecast.c calls it, on a thread of its own.
 */
final class CastLine {
    private static final int DIAL_MS = 5000;

    @SuppressLint("CustomX509TrustManager")
    private static final class Any implements X509TrustManager {
        @SuppressLint("TrustAllX509TrustManager")
        @Override public void checkClientTrusted(X509Certificate[] chain, String how) {}
        @SuppressLint("TrustAllX509TrustManager")
        @Override public void checkServerTrusted(X509Certificate[] chain, String how) {}
        @Override public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[0]; }
    }

    private final SSLSocket socket;
    private final InputStream in;

    CastLine(int ip, int port) throws IOException, GeneralSecurityException {
        InetAddress to = InetAddress.getByAddress(new byte[] { (byte) (ip >>> 24), (byte) (ip >>> 16), (byte) (ip >>> 8), (byte) ip });
        boolean shared = ip >>> 22 == (100 << 2 | 1); // 100.64/10
        if (!to.isSiteLocalAddress() && !to.isLinkLocalAddress() && !to.isLoopbackAddress() && !shared) throw new IOException("not at home");
        SSLContext context = SSLContext.getInstance("TLS");
        context.init(null, new TrustManager[] { new Any() }, null);
        Socket plain = new Socket(Proxy.NO_PROXY);
        try {
            plain.connect(new InetSocketAddress(to, port), DIAL_MS);
            plain.setTcpNoDelay(true);
            plain.setSoTimeout(DIAL_MS);
            socket = (SSLSocket) context.getSocketFactory().createSocket(plain, to.getHostAddress(), port, true);
            socket.startHandshake();
            in = socket.getInputStream();
        } catch (IOException | RuntimeException e) {
            plain.close();
            throw e;
        }
    }

    /** How much came, 0 when nothing did in `ms`, -1 when it is over. */
    int read(byte[] out, int ms) {
        try {
            socket.setSoTimeout(Math.max(1, ms));
            return in.read(out);
        } catch (SocketTimeoutException e) {
            return 0;
        } catch (IOException e) {
            return -1;
        }
    }

    boolean write(byte[] data) {
        try {
            socket.getOutputStream().write(data);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    void close() {
        try { socket.close(); } catch (IOException e) { /* It is gone either way. */ }
    }
}
