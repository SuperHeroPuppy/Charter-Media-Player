package network.supers.charter;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;

/** Small local discovery exchange. Pairing secrets are never sent over discovery. */
final class LibrarySyncDiscovery {
    private static final int PORT = 43742;

    static final class NotFoundException extends IOException {
        NotFoundException() { super("Couldn't find your computer. Make sure Windows Charter is waiting to connect and both devices use the same Wi-Fi."); }
    }

    private LibrarySyncDiscovery() { }

    static String find(AtomicBoolean cancelled, boolean emulator) throws IOException {
        Set<InetAddress> destinations = new LinkedHashSet<>();
        destinations.add(InetAddress.getByName("255.255.255.255"));
        if (emulator) destinations.add(InetAddress.getByName("10.0.2.2"));
        try {
            for (NetworkInterface network : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!network.isUp() || network.isLoopback()) continue;
                for (InterfaceAddress address : network.getInterfaceAddresses())
                    if (address.getBroadcast() != null) destinations.add(address.getBroadcast());
            }
        } catch (Exception ignored) { /* The general broadcast still works on Wi-Fi. */ }
        return findOnNetwork(cancelled, destinations, PORT, 20000);
    }

    static String findOnNetwork(AtomicBoolean cancelled, Set<InetAddress> destinations,
            int discoveryPort, long timeoutMillis) throws IOException {
        byte[] random = new byte[16];
        new SecureRandom().nextBytes(random);
        StringBuilder token = new StringBuilder(32);
        for (byte value : random) token.append(String.format(java.util.Locale.ROOT, "%02x", value & 255));
        String nonce = token.toString();
        byte[] request = ("CHARTER_DISCOVER_1 " + nonce + "\n").getBytes(StandardCharsets.US_ASCII);
        try (DatagramSocket socket = new DatagramSocket()) {
            socket.setBroadcast(true);
            socket.setSoTimeout((int)Math.max(1, Math.min(350, timeoutMillis)));
            long deadline = System.nanoTime() + timeoutMillis * 1_000_000L;
            long nextSend = 0;
            while (!cancelled.get() && System.nanoTime() < deadline) {
                if (System.nanoTime() >= nextSend) {
                    for (InetAddress destination : destinations) {
                        try { socket.send(new DatagramPacket(request, request.length, destination, discoveryPort)); }
                        catch (IOException ignored) { }
                    }
                    nextSend = System.nanoTime() + 1_000_000_000L;
                }
                byte[] buffer = new byte[512];
                DatagramPacket reply = new DatagramPacket(buffer, buffer.length);
                try {
                    socket.receive(reply);
                    String message = new String(reply.getData(), reply.getOffset(), reply.getLength(), StandardCharsets.UTF_8);
                    String[] fields = message.trim().split(" ", 4);
                    if (fields.length < 3 || !fields[0].equals("CHARTER_HERE_1") || !fields[1].equals(nonce)) continue;
                    int port;
                    try { port = Integer.parseInt(fields[2]); }
                    catch (NumberFormatException ignored) { continue; }
                    if (port > 0 && port <= 65535 && reply.getAddress().getAddress().length == 4)
                        return reply.getAddress().getHostAddress() + ":" + port;
                } catch (SocketTimeoutException ignored) { }
            }
        }
        if (cancelled.get()) throw new IOException("Connection cancelled");
        throw new NotFoundException();
    }
}
