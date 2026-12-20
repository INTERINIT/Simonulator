package org.interinit.simonulator;

import android.util.Log;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;

/** Keeps MAME's local bitbanger connected while the Simon phone power is cycled. */
final class SwitchBridge {
    private static final String TAG = "SimonSwitchBridge";
    private final Object lock = new Object();
    private String host;
    private int port;
    private boolean phonePower;
    private boolean stopped;
    private ServerSocket server;
    private Socket local;
    private Socket remote;
    private volatile int mobileNumber;

    SwitchBridge(String host, int port) {
        this.host = host;
        this.port = port;
    }

    int start() {
        try {
            server = new ServerSocket();
            server.setReuseAddress(true);
            server.bind(new InetSocketAddress("127.0.0.1", 0));
        } catch (Exception error) {
            Log.e(TAG, "Cannot bind local switch bridge", error);
            throw new IllegalStateException("无法启动交换机连接桥", error);
        }
        new Thread(this::listen, "Simon switch bridge listener").start();
        return server.getLocalPort();
    }

    void updateTarget(String address, int remotePort) {
        synchronized (lock) {
            host = address;
            port = remotePort;
        }
    }

    int mobileNumber() { return mobileNumber; }

    void setPhonePower(boolean enabled) {
        synchronized (lock) {
            if (phonePower == enabled) return;
            phonePower = enabled;
            closeRemote();
            if (enabled && !host.isEmpty()) new Thread(this::connectRemote, "Simon switch bridge connect").start();
            lock.notifyAll();
        }
    }

    void stop() {
        synchronized (lock) {
            stopped = true;
            closeRemote();
            close(local);
            close(server);
            lock.notifyAll();
        }
    }

    private void listen() {
        try {
            ServerSocket listener = server;
            Socket client = listener.accept();
            client.setTcpNoDelay(true);
            synchronized (lock) { local = client; }
            new Thread(() -> copyToRemote(client), "Simon switch bridge tx").start();
            copyToLocal(client);
        } catch (Exception error) {
            Log.i(TAG, "Bridge listener ended", error);
        } finally {
            stop();
        }
    }

    private void connectRemote() {
        String address;
        int remotePort;
        synchronized (lock) {
            if (stopped || !phonePower || host.isEmpty()) return;
            address = host;
            remotePort = port;
        }
        Socket socket = new Socket();
        try {
            socket.setTcpNoDelay(true);
            socket.connect(new InetSocketAddress(address, remotePort), 2500);
            synchronized (lock) {
                if (stopped || !phonePower) { close(socket); return; }
                closeRemote();
                remote = socket;
                lock.notifyAll();
            }
            Log.i(TAG, "Connected to switch " + address + ":" + remotePort);
        } catch (Exception error) {
            close(socket);
            Log.w(TAG, "Cannot connect to switch " + address + ":" + remotePort, error);
        }
    }

    private void copyToRemote(Socket client) {
        byte[] buffer = new byte[4096];
        try (InputStream input = client.getInputStream()) {
            int count;
            while ((count = input.read(buffer)) != -1) {
                int offset = 0;
                while (offset < count) {
                    Socket destination;
                    synchronized (lock) {
                        while (!stopped && (remote == null || !phonePower)) lock.wait();
                        if (stopped) return;
                        destination = remote;
                    }
                    try {
                        OutputStream output = destination.getOutputStream();
                        output.write(buffer, offset, count - offset);
                        output.flush();
                        offset = count;
                    } catch (Exception error) {
                        synchronized (lock) { if (remote == destination) closeRemote(); }
                        Log.i(TAG, "Switch output closed; waiting for next phone power cycle", error);
                    }
                }
            }
        } catch (Exception error) {
            Log.i(TAG, "Local bitbanger closed", error);
        }
    }

    private void copyToLocal(Socket client) {
        try (OutputStream output = client.getOutputStream()) {
            byte[] buffer = new byte[4096];
            byte[] greeting = new byte[16];
            Socket greeted = null;
            int greetingSize = 0;
            while (true) {
                Socket source;
                synchronized (lock) {
                    while (!stopped && remote == null) lock.wait();
                    if (stopped) return;
                    source = remote;
                }
                try {
                    int count = source.getInputStream().read(buffer);
                    if (count == -1) { synchronized (lock) { if (remote == source) closeRemote(); } continue; }
                    if (greeted != source) {
                        greeted = source;
                        greetingSize = 0;
                    }
                    for (int i = 0; i < count && greetingSize < greeting.length; i++) {
                        if (buffer[i] != '\n') { greeting[greetingSize++] = buffer[i]; continue; }
                        String line = new String(greeting, 0, greetingSize, java.nio.charset.StandardCharsets.US_ASCII).trim();
                        greetingSize = greeting.length;
                        if (line.matches("V [1][0-9]{3}")) {
                            synchronized (lock) { if (remote == source) mobileNumber = Integer.parseInt(line.substring(2)); }
                        }
                    }
                    output.write(buffer, 0, count);
                    output.flush();
                } catch (Exception error) {
                    synchronized (lock) { if (remote == source) closeRemote(); }
                    Log.i(TAG, "Switch link closed", error);
                }
            }
        } catch (Exception error) {
            Log.i(TAG, "Local bitbanger output closed", error);
        }
    }

    private void closeRemote() {
        close(remote);
        remote = null;
        mobileNumber = 0;
    }

    private static void close(java.io.Closeable stream) {
        if (stream == null) return;
        try { stream.close(); } catch (Exception ignored) { }
    }
}
