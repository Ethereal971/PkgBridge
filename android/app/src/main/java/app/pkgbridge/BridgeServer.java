package app.pkgbridge;

import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/**
 * The phone's half of the wire protocol in ps4/src/protocol.h. The PS4 asks, this answers.
 * Plain Java with no Android types, so the PC test can run the very same class.
 */
public final class BridgeServer {
    static final int VERSION = 1, REQ = 0x51524250, RES = 0x53524250;
    static final int HELLO = 1, STATUS = 2, READ = 3, REPORT = 4;
    public static final int ACTIVE = 1, DONE = 2, FAILED = 3, CANCELLED = 4;
    static final int NO_ITEM = -2, BAD_REQUEST = -3, IO = -5;
    static final int MAX_READ = 1 << 20;
    /** The accessory driver drops whatever part of a packet doesn't fit the read, so always offer this much. */
    static final int PACKET = 16384;
    static final int WRITE = 128 * 1024;

    public static final class Offer {
        public int id, queued;
        public long size;
        public String name;
    }

    public interface Host {
        String deviceName();
        /** The package to install next, or null. */
        Offer offer();
        /** Fills buf from the file. Returns false if the package is gone. */
        boolean read(int id, long offset, byte[] buf, int length) throws IOException;
        /** Progress from the PS4. Returns true if the user asked to cancel this package. */
        boolean report(int id, int state, long done, int error);
        void connected();
    }

    private final InputStream in;
    private final OutputStream out;
    private final Host host;
    private final byte[] inBuf = new byte[PACKET], data = new byte[MAX_READ];
    private int pos, end;

    public BridgeServer(InputStream in, OutputStream out, Host host) {
        this.in = in;
        this.out = out;
        this.host = host;
    }

    private int next() throws IOException {
        while (pos == end) {
            int n = in.read(inBuf, 0, PACKET);
            if (n < 0) throw new EOFException();
            pos = 0;
            end = n;
        }
        return inBuf[pos++] & 255;
    }

    private void respond(ByteBuffer rq, int status, byte[] payload, int length) throws IOException {
        ByteBuffer h = ByteBuffer.allocate(32).order(ByteOrder.LITTLE_ENDIAN);
        h.putInt(RES).putInt(rq.getInt(4)).putInt(rq.getInt(8)).putInt(status).putLong(length).putLong(0);
        out.write(h.array(), 0, 32);
        for (int o = 0; o < length; o += WRITE) out.write(payload, o, Math.min(WRITE, length - o));
        out.flush();
    }

    private static void putString(ByteBuffer b, int at, int cap, String s) {
        byte[] u = s.getBytes(StandardCharsets.UTF_8);
        int n = Math.min(u.length, cap - 1);
        while (n > 0 && n < u.length && (u[n] & 0xC0) == 0x80) n--; // don't split a character
        b.position(at);
        b.put(u, 0, n);
    }

    /** Runs until the connection ends, which always arrives as an IOException. */
    public void run() throws IOException {
        ByteBuffer rq = ByteBuffer.allocate(32).order(ByteOrder.LITTLE_ENDIAN);
        while (true) {
            byte[] r = rq.array();
            for (int i = 0; i < 32; i++) r[i] = (byte) next();
            while (rq.getInt(0) != REQ) { // out of step: slide along until a request starts
                System.arraycopy(r, 1, r, 0, 31);
                r[31] = (byte) next();
            }
            int cmd = rq.getInt(4), length = rq.getInt(12), item = rq.getInt(24);
            long offset = rq.getLong(16);
            switch (cmd) {
                case HELLO: {
                    ByteBuffer p = ByteBuffer.allocate(72).order(ByteOrder.LITTLE_ENDIAN);
                    p.putInt(0, VERSION);
                    putString(p, 8, 64, host.deviceName());
                    respond(rq, 0, p.array(), 72);
                    host.connected();
                    break;
                }
                case STATUS: {
                    ByteBuffer p = ByteBuffer.allocate(280).order(ByteOrder.LITTLE_ENDIAN);
                    Offer o = host.offer();
                    if (o != null) {
                        p.putInt(0, 1).putInt(4, o.id).putLong(8, o.size).putInt(16, o.queued);
                        putString(p, 24, 256, o.name);
                    }
                    respond(rq, 0, p.array(), 280);
                    break;
                }
                case READ: {
                    int status = 0;
                    if (length <= 0 || length > MAX_READ || offset < 0) status = BAD_REQUEST;
                    else {
                        try {
                            if (!host.read(item, offset, data, length)) status = NO_ITEM;
                        } catch (IOException e) {
                            status = IO;
                        }
                    }
                    respond(rq, status, data, status == 0 ? length : 0);
                    break;
                }
                case REPORT:
                    respond(rq, host.report(item, length, offset, rq.getInt(28)) ? 1 : 0, data, 0);
                    break;
                default:
                    respond(rq, BAD_REQUEST, data, 0);
            }
        }
    }
}
