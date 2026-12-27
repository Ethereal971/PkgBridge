import app.pkgbridge.BridgeServer;
import app.pkgbridge.PkgHeader;
import java.io.*;
import java.net.*;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.file.*;

/** Runs the Android app's own BridgeServer over a socket. args: port file [cancel|lose bytes] */
public class PhoneSim {
    static volatile boolean finished;
    public static void main(String[] a) throws Exception {
        FileChannel ch = FileChannel.open(Paths.get(a[1]));
        long size = ch.size(), cancelAt = a.length > 3 && a[2].equals("cancel") ? Long.parseLong(a[3]) : Long.MAX_VALUE;
        long loseAt = a.length > 3 && a[2].equals("lose") ? Long.parseLong(a[3]) : Long.MAX_VALUE;
        try {
            PkgHeader h = PkgHeader.parse(ch, size);
            System.out.println("   phone reads: " + h.title + " / " + h.kind + " / " + h.version + " / cover " + (h.icon == null ? 0 : h.icon.length));
        } catch (PkgHeader.Invalid e) { System.out.println("   phone says: " + e.getMessage()); }
        BridgeServer.Host host = new BridgeServer.Host() {
            long served;
            public String deviceName() { return "Test phone \u00e7\u011f\u0131"; }
            public void connected() { }
            public BridgeServer.Offer offer() {
                if (finished) return null;
                BridgeServer.Offer o = new BridgeServer.Offer();
                o.id = 0x80000001; o.size = size; o.name = "file.pkg"; o.queued = 1;
                return o;
            }
            public boolean read(int id, long off, byte[] b, int n) throws IOException {
                if (id != 0x80000001 || served > loseAt) return false;
                served += n;
                ByteBuffer bb = ByteBuffer.wrap(b, 0, n);
                while (bb.hasRemaining()) if (ch.read(bb, off + bb.position()) < 0) throw new IOException();
                return true;
            }
            public boolean report(int id, int st, long done, int err) {
                if (st != 1) { finished = true; System.out.println("   phone told: " + new String[] {"", "", "done", "failed", "cancelled"}[st]); }
                return done > cancelAt;
            }
        };
        ServerSocket ss = new ServerSocket(Integer.parseInt(a[0]), 5, InetAddress.getLoopbackAddress());
        while (true) try (Socket s = ss.accept()) { new BridgeServer(s.getInputStream(), s.getOutputStream(), host).run(); } catch (IOException e) { }
    }
}
