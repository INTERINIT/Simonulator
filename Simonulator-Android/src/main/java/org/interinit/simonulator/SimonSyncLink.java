package org.interinit.simonulator;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;

/** Connects the native virtual serial port after the switch has paired it with a PC. */
final class SimonSyncLink {
    private final String host, token;
    private final int port;
    private final Thread worker;
    private boolean stopped;
    private Socket remote;
    private LocalSocket serial;

    SimonSyncLink(String host, int port, String token) {
        this.host = host;
        this.port = port;
        this.token = token;
        worker = new Thread(this::run, "Simon Link PC");
        worker.start();
    }

    synchronized void stop() {
        stopped = true;
        close(serial);
        close(remote);
        worker.interrupt();
    }

    private void run() {
        while (!Thread.currentThread().isInterrupted()) {
            try (Socket gateway = new Socket(); LocalSocket uart = new LocalSocket()) {
                synchronized (this) {
                    if (stopped) return;
                    remote = gateway;
                    serial = uart;
                }
                gateway.connect(new InetSocketAddress(host, port), 2500);
                gateway.setTcpNoDelay(true);
                gateway.setSoTimeout(100_000);
                OutputStream toGateway = gateway.getOutputStream();
                InputStream fromGateway = gateway.getInputStream();
                toGateway.write(("SYNC SIMON " + token + "\n").getBytes(StandardCharsets.US_ASCII));
                String reply = readLine(fromGateway);
                if (reply.startsWith("V ")) reply = readLine(fromGateway);
                if (!reply.equals("OK")) throw new IOException("Sync pairing rejected");
                gateway.setSoTimeout(0);

                uart.connect(new LocalSocketAddress("org.interinit.simonulator.linkpc"));
                Thread transmit = new Thread(() -> {
                    try { copy(uart.getInputStream(), toGateway); }
                    catch (IOException ignored) { /* Either side may close the serial session. */ }
                    finally { close(gateway); }
                }, "Simon Link PC TX");
                transmit.start();
                try { copy(fromGateway, uart.getOutputStream()); }
                finally {
                    close(uart);
                    close(gateway);
                }
            } catch (IOException ignored) { /* Re-pair if the switch or the PC drops the link. */ }
            try { Thread.sleep(1200); }
            catch (InterruptedException e) { return; }
        }
    }

    private static String readLine(InputStream source) throws IOException {
        ByteArrayOutputStream result = new ByteArrayOutputStream();
        for (int i = 0; i < 64; ++i) {
            int ch = source.read();
            if (ch == -1) throw new EOFException();
            if (ch == '\n') return result.toString(StandardCharsets.US_ASCII.name()).trim();
            result.write(ch);
        }
        throw new IOException("Invalid sync response");
    }

    private static void copy(InputStream source, OutputStream destination) throws IOException {
        byte[] bytes = new byte[4096];
        int count;
        while ((count = source.read(bytes)) != -1) destination.write(bytes, 0, count);
    }

    private static void close(Closeable resource) {
        if (resource != null) {
            try { resource.close(); }
            catch (IOException ignored) { /* Closing is best effort. */ }
        }
    }
}
