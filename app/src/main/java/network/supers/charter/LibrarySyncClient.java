package network.supers.charter;

import org.json.JSONObject;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.List;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.zip.CRC32;

/** Receives one paired local-network library snapshot; the sender never chooses a path. */
final class LibrarySyncClient {
    private static final byte[] MAGIC = "CHARTER_SYNC_1\n".getBytes(StandardCharsets.US_ASCII);

    interface Events {
        void connected();
        void progress(int completed, int total);
    }

    static final class Received {
        final File file;
        final String title, artist;
        final long size;
        final boolean video, liked, blacklisted, starred;

        Received(File file, JSONObject info) {
            this.file = file;
            title = info.optString("title", file.getName());
            artist = info.optString("artist", "");
            size = info.optLong("size", 0);
            video = info.optBoolean("video", false);
            liked = info.optBoolean("liked", false);
            blacklisted = info.optBoolean("blacklisted", false);
            starred = info.optBoolean("starred", false);
        }
    }

    private LibrarySyncClient() { }

    static final class Session {
        final AtomicBoolean cancelled = new AtomicBoolean(false);
        private final ArrayBlockingQueue<String> codes = new ArrayBlockingQueue<>(1);
        private Socket socket;

        synchronized void attach(Socket value) throws IOException {
            if (cancelled.get()) { value.close(); throw new IOException("Connection cancelled"); }
            socket = value;
        }
        synchronized void detach() { socket = null; }
        synchronized void cancel() {
            cancelled.set(true);
            codes.offer("CANCEL");
            if (socket != null) try { socket.close(); } catch (IOException ignored) { }
        }
        void submitCode(String code) { codes.offer(code); }
    }

    static boolean validAddress(String address) {
        if (address.isEmpty()) return true;
        if (!address.matches("[A-Za-z0-9.-]+(?::[0-9]{1,5})?")) return false;
        int colon = address.lastIndexOf(':');
        if (colon < 0) return true;
        try { int port = Integer.parseInt(address.substring(colon + 1)); return port > 0 && port <= 65535; }
        catch (NumberFormatException error) { return false; }
    }

    static void transfer(File appFiles, String address, List<Received> received,
            Session session, Events events) throws Exception {
        AtomicBoolean cancelled = session.cancelled;
        String host = address.trim();
        int port = 43741;
        int colon = host.lastIndexOf(':');
        if (colon >= 0) {
            port = Integer.parseInt(host.substring(colon + 1));
            host = host.substring(0, colon);
        }
        if (host.isEmpty() || port < 1 || port > 65535)
            throw new IOException("Enter a valid PC address");
        File directory = new File(appFiles, "synced_media");
        if (!directory.isDirectory() && !directory.mkdirs())
            throw new IOException("Could not create synced media storage");
        try (Socket socket = new Socket()) {
            session.attach(socket);
            socket.connect(new InetSocketAddress(host, port), 8000);
            socket.setSoTimeout(30000);
            DataInputStream input = new DataInputStream(socket.getInputStream());
            DataOutputStream output = new DataOutputStream(socket.getOutputStream());
            byte[] magic = new byte[MAGIC.length];
            input.readFully(magic);
            if (!java.util.Arrays.equals(magic, MAGIC))
                throw new IOException("The PC is not running Charter Library synchronize");
            events.connected();
            String code = session.codes.poll(120, TimeUnit.SECONDS);
            if (cancelled.get() || code == null || !code.matches("[0-9]{6}"))
                throw new IOException("Pairing cancelled or timed out");
            output.write(code.getBytes(StandardCharsets.US_ASCII));
            output.flush();
            byte[] reply = new byte[2];
            input.readFully(reply);
            if (!"OK".equals(new String(reply, StandardCharsets.US_ASCII)))
                throw new IOException("The pairing code did not match");
            int count = input.readInt();
            if (count < 0 || count > 100000)
                throw new IOException("Invalid library size");
            events.progress(0, count);
            for (int index = 0; index < count; ++index) {
                if (cancelled.get()) throw new IOException("Transfer cancelled");
                int metadataLength = input.readInt();
                if (metadataLength < 2 || metadataLength > 65536)
                    throw new IOException("Invalid media metadata");
                byte[] json = new byte[metadataLength];
                input.readFully(json);
                JSONObject info = new JSONObject(new String(json, StandardCharsets.UTF_8));
                String id = info.optString("id", "");
                if (!id.matches("[0-9a-f]{16}")) throw new IOException("Invalid media ID");
                String originalName = info.optString("name", "");
                String ext = extension(originalName);
                long size = info.optLong("size", -1);
                if (size < 0) throw new IOException("Invalid media size");
                File destination = new File(directory, id + ext);
                File temporary = new File(directory, id + ext + ".part");
                CRC32 crc = new CRC32();
                try {
                    try (FileOutputStream file = new FileOutputStream(temporary)) {
                        byte[] buffer = new byte[65536];
                        long remaining = size;
                        while (remaining > 0) {
                            if (cancelled.get()) throw new IOException("Transfer cancelled");
                            int chunk = input.read(buffer, 0, (int)Math.min(buffer.length, remaining));
                            if (chunk < 0) throw new EOFException("Windows disconnected during transfer");
                            file.write(buffer, 0, chunk);
                            crc.update(buffer, 0, chunk);
                            remaining -= chunk;
                        }
                        file.getFD().sync();
                    }
                    long expectedCrc = Integer.toUnsignedLong(input.readInt());
                    if (crc.getValue() != expectedCrc)
                        throw new IOException("File checksum did not match: " + originalName);
                    Files.move(temporary.toPath(), destination.toPath(),
                            StandardCopyOption.REPLACE_EXISTING);
                    received.add(new Received(destination, info));
                    output.writeByte('K');
                    output.flush();
                    events.progress(index + 1, count);
                } finally {
                    if (temporary.exists()) temporary.delete();
                }
            }
        } finally { session.detach(); }
    }

    private static String extension(String name) throws IOException {
        int dot = name.lastIndexOf('.');
        if (dot < 0) throw new IOException("A media filename has no extension");
        String ext = name.substring(dot).toLowerCase(java.util.Locale.ROOT);
        if (!ext.matches("\\.[a-z0-9]{1,6}"))
            throw new IOException("Invalid media filename extension");
        return ext;
    }
}
