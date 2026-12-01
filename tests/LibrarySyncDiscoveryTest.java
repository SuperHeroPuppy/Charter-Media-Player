package network.supers.charter;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.concurrent.atomic.AtomicBoolean;

/** Runs with a regular JDK and loopback sockets; no emulator or app is opened. */
public final class LibrarySyncDiscoveryTest {
    private static Thread responder(DatagramSocket server, boolean validPort) {
        Thread thread = new Thread(() -> {
            try {
                DatagramPacket request = new DatagramPacket(new byte[128], 128);
                server.receive(request);
                String text = new String(request.getData(), 0, request.getLength(), StandardCharsets.US_ASCII);
                String nonce = text.trim().split(" ")[1];
                byte[] stale = ("CHARTER_HERE_1 stale 12345 Test\n").getBytes(StandardCharsets.US_ASCII);
                server.send(new DatagramPacket(stale, stale.length, request.getSocketAddress()));
                byte[] reply = ("CHARTER_HERE_1 " + nonce + " " +
                        (validPort ? "43751" : "0") + " Test computer\n").getBytes(StandardCharsets.US_ASCII);
                server.send(new DatagramPacket(reply, reply.length, request.getSocketAddress()));
            } catch (IOException error) { throw new RuntimeException(error); }
        });
        thread.start();
        return thread;
    }

    public static void main(String[] arguments) throws Exception {
        InetAddress loopback = InetAddress.getByName("127.0.0.1");
        try (DatagramSocket server = new DatagramSocket(0, loopback)) {
            Thread reply = responder(server, true);
            String address = LibrarySyncDiscovery.findOnNetwork(new AtomicBoolean(),
                    Collections.singleton(loopback), server.getLocalPort(), 2000);
            if (!address.equals("127.0.0.1:43751")) throw new AssertionError("Stale reply was accepted");
            reply.join();
        }
        try (DatagramSocket server = new DatagramSocket(0, loopback)) {
            Thread reply = responder(server, false);
            try {
                LibrarySyncDiscovery.findOnNetwork(new AtomicBoolean(), Collections.singleton(loopback),
                        server.getLocalPort(), 300);
                throw new AssertionError("Invalid port was accepted");
            } catch (LibrarySyncDiscovery.NotFoundException expected) { }
            reply.join();
        }
        try (DatagramSocket server = new DatagramSocket(0, loopback)) {
            AtomicBoolean cancelled = new AtomicBoolean();
            Thread cancel = new Thread(() -> {
                try { Thread.sleep(100); } catch (InterruptedException ignored) { }
                cancelled.set(true);
            });
            long start = System.nanoTime();
            cancel.start();
            try {
                LibrarySyncDiscovery.findOnNetwork(cancelled, Collections.singleton(loopback),
                        server.getLocalPort(), 20000);
                throw new AssertionError("Cancellation was ignored");
            } catch (IOException expected) { }
            if ((System.nanoTime() - start) / 1_000_000 > 1500)
                throw new AssertionError("Cancellation took too long");
            cancel.join();
        }
        System.out.println("Passed: discovery exchange, stale reply rejection, invalid port rejection, cancellation.");
    }
}
