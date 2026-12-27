package app.pkgbridge;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;

/** Reads the title, kind and cover from a PS4 package. */
public final class PkgHeader {
    public static final class Invalid extends Exception {
        Invalid(String m) { super(m); }
    }

    public String title, contentId, kind, version = "";
    public byte[] icon;

    private static ByteBuffer read(FileChannel ch, long at, int n) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(n);
        while (b.hasRemaining()) if (ch.read(b, at + b.position()) < 0) throw new IOException("short file");
        b.flip();
        return b; // big-endian, like the package
    }

    private static String text(byte[] b, int at, int max) {
        int n = 0;
        while (n < max && at + n < b.length && b[at + n] != 0) n++;
        return new String(b, at, n, StandardCharsets.UTF_8);
    }

    public static PkgHeader parse(FileChannel ch, long size) throws IOException, Invalid {
        if (size < 0x2000) throw new Invalid("Not a PS4 package");
        ByteBuffer h = read(ch, 0, 0x1000);
        if (h.getInt(0) != 0x7F434E54) throw new Invalid("Not a PS4 package");
        PkgHeader p = new PkgHeader();
        p.contentId = text(h.array(), 0x40, 36);
        if (p.contentId.length() != 36) throw new Invalid("Damaged package");
        if (h.getLong(0x430) > size) throw new Invalid("Incomplete download");
        p.title = p.contentId.substring(7, 16);
        boolean patch = (h.getInt(0x78) & 0x61100000) != 0;
        switch (h.getInt(0x74)) {
            case 0x1A: p.kind = patch ? "Update" : "App"; break;
            case 0x1B: p.kind = "Add-on"; break;
            case 0x1C: p.kind = "Add-on licence"; break;
            case 0x1E: p.kind = "Update"; break;
            default: throw new Invalid("Unsupported package type");
        }
        int count = h.getInt(0x10);
        long table = h.getInt(0x18) & 0xFFFFFFFFL;
        if (count <= 0 || count > 4096 || table + count * 32L > size) throw new Invalid("Damaged package");
        ByteBuffer t = read(ch, table, count * 32);
        for (int i = 0; i < count; i++) {
            int id = t.getInt(i * 32), len = t.getInt(i * 32 + 20);
            long off = t.getInt(i * 32 + 16) & 0xFFFFFFFFL;
            if (len <= 0 || off + len > size) continue;
            if (id == 0x1000 && len <= 65536) p.readSfo(read(ch, off, len).array(), patch);
            if (id == 0x1200 && len <= 8 << 20) p.icon = read(ch, off, len).array();
        }
        return p;
    }

    private void readSfo(byte[] s, boolean patch) {
        ByteBuffer b = ByteBuffer.wrap(s).order(ByteOrder.LITTLE_ENDIAN);
        try {
            if (b.getInt(0) != 0x46535000) return;
            int keys = b.getInt(8), data = b.getInt(12), n = b.getInt(16);
            for (int i = 0; i < n; i++) {
                int e = 20 + i * 16;
                String key = text(s, keys + b.getShort(e), 64);
                int at = data + b.getInt(e + 12), len = b.getInt(e + 4);
                if (key.equals("TITLE")) title = text(s, at, len);
                if (key.equals(patch ? "APP_VER" : "VERSION")) version = text(s, at, len);
            }
        } catch (IndexOutOfBoundsException ignored) {
            // A malformed list just leaves the title ID showing.
        }
    }
}
