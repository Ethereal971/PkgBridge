package app.pkgbridge;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.provider.OpenableColumns;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** The list of packages and the connection state, shared by the screen, the service and the USB thread. */
final class Transfers implements BridgeServer.Host {
    enum State { WAITING, ACTIVE, DONE, FAILED, CANCELLED }

    static final class Item {
        final int id;
        final String name;
        ParcelFileDescriptor fd;
        FileChannel channel;
        long size, done, rate;
        PkgHeader header;
        Bitmap cover;
        State state = State.WAITING;
        String problem;
        boolean cancel;
        private long lastTime, lastDone;

        Item(int id, String name) {
            this.id = id;
            this.name = name;
        }

        String title() { return header != null ? header.title : name; }
        void close() {
            try {
                if (channel != null) channel.close();
                if (fd != null) fd.close();
            } catch (IOException ignored) {
            }
            channel = null;
            fd = null;
        }
    }

    private static Transfers instance;
    static synchronized Transfers get(Context c) {
        if (instance == null) instance = new Transfers(c.getApplicationContext());
        return instance;
    }

    private final Context app;
    private final List<Item> items = new ArrayList<>();
    private final List<Runnable> listeners = new ArrayList<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService files = Executors.newSingleThreadExecutor();
    private final Random random = new Random();
    private boolean connected;

    private Transfers(Context app) { this.app = app; }

    void listen(Runnable r) { listeners.add(r); }
    void unlisten(Runnable r) { listeners.remove(r); }
    private void changed() {
        main.post(() -> { for (Runnable r : new ArrayList<>(listeners)) r.run(); });
    }

    synchronized List<Item> snapshot() { return new ArrayList<>(items); }
    synchronized boolean isConnected() { return connected; }
    void setConnected(boolean on) {
        synchronized (this) { connected = on; }
        changed();
    }
    synchronized Item active() {
        for (Item i : items) if (i.state == State.ACTIVE) return i;
        return null;
    }
    synchronized boolean hasWork() {
        for (Item i : items) if (i.state == State.ACTIVE || i.state == State.WAITING) return true;
        return false;
    }

    // ---- actions from the screen ----

    void add(Uri uri) { files.execute(() -> open(uri)); }

    private void open(Uri uri) {
        ContentResolver cr = app.getContentResolver();
        String name = uri.getLastPathSegment();
        try (Cursor c = cr.query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) name = c.getString(0);
        } catch (RuntimeException ignored) {
            // Some providers don't answer; the path's last part will do.
        }
        Item it = new Item(random.nextInt() | 1, name == null ? "Package" : name);
        try {
            // Held open until the item is removed, so the grant can't lapse halfway through.
            it.fd = cr.openFileDescriptor(uri, "r");
            if (it.fd == null) throw new IOException("no descriptor");
            it.channel = new FileInputStream(it.fd.getFileDescriptor()).getChannel();
            it.size = it.fd.getStatSize();
            if (it.size <= 0) throw new PkgHeader.Invalid("Download this file to the phone first");
            it.header = PkgHeader.parse(it.channel, it.size);
            if (it.header.icon != null) {
                BitmapFactory.Options o = new BitmapFactory.Options();
                o.inSampleSize = 2;
                it.cover = BitmapFactory.decodeByteArray(it.header.icon, 0, it.header.icon.length, o);
                it.header.icon = null;
            }
        } catch (PkgHeader.Invalid e) {
            it.state = State.FAILED;
            it.problem = e.getMessage();
        } catch (IOException | RuntimeException e) {
            it.state = State.FAILED;
            it.problem = "This file can't be opened";
        }
        if (it.state == State.FAILED) it.close();
        synchronized (this) { items.add(it); }
        changed();
    }

    void cancel(Item it) {
        synchronized (this) {
            if (it.state == State.ACTIVE) it.cancel = true; // the PS4 hears this with its next report
        }
        changed();
    }
    void remove(Item it) {
        synchronized (this) {
            if (it.state == State.ACTIVE) return;
            items.remove(it);
            it.close();
        }
        changed();
    }
    void retry(Item it) {
        synchronized (this) {
            int at = items.indexOf(it);
            if (at < 0 || it.channel == null) return;
            // A new id tells the PS4 this is a fresh request.
            Item n = new Item(random.nextInt() | 1, it.name);
            n.fd = it.fd;
            n.channel = it.channel;
            n.size = it.size;
            n.header = it.header;
            n.cover = it.cover;
            items.set(at, n);
        }
        changed();
    }

    // ---- answers for the PS4, on the USB thread ----

    @Override public String deviceName() { return Build.MODEL; }
    @Override public void connected() { setConnected(true); }

    @Override public synchronized BridgeServer.Offer offer() {
        Item pick = active();
        int waiting = 0;
        for (Item i : items) {
            if (i.state != State.WAITING) continue;
            waiting++;
            if (pick == null) pick = i;
        }
        if (pick == null) return null;
        BridgeServer.Offer o = new BridgeServer.Offer();
        o.id = pick.id;
        o.size = pick.size;
        o.name = pick.name;
        o.queued = waiting;
        return o;
    }

    private synchronized Item find(int id) {
        for (Item i : items) if (i.id == id) return i;
        return null;
    }

    @Override public boolean read(int id, long offset, byte[] buf, int length) throws IOException {
        Item it = find(id);
        FileChannel ch = it == null ? null : it.channel;
        if (ch == null) return false;
        if (it.state == State.WAITING) {
            synchronized (this) { it.state = State.ACTIVE; }
            changed();
        }
        ByteBuffer b = ByteBuffer.wrap(buf, 0, length);
        while (b.hasRemaining()) {
            int n = ch.read(b, offset + b.position());
            if (n < 0) throw new IOException("read past the end");
        }
        return true;
    }

    @Override public boolean report(int id, int state, long done, int error) {
        boolean cancel;
        synchronized (this) {
            Item it = find(id);
            if (it == null) return true;
            cancel = it.cancel;
            switch (state) {
                case BridgeServer.DONE:
                    it.state = State.DONE;
                    it.done = it.size;
                    break;
                case BridgeServer.FAILED:
                    it.state = State.FAILED;
                    it.problem = error == 0 ? "Not installed. See the PS4 for details."
                            : String.format("Not installed (0x%08X)", error);
                    break;
                case BridgeServer.CANCELLED:
                    it.state = State.CANCELLED;
                    break;
                default:
                    it.state = State.ACTIVE;
                    long now = SystemClock.elapsedRealtime();
                    if (it.lastTime == 0 || done < it.lastDone) {
                        it.lastTime = now;
                        it.lastDone = done;
                        it.rate = 0;
                    } else if (now - it.lastTime >= 1500) {
                        long r = (done - it.lastDone) * 1000 / (now - it.lastTime);
                        it.rate = it.rate == 0 ? r : (it.rate + r) / 2;
                        it.lastTime = now;
                        it.lastDone = done;
                    }
                    it.done = done;
            }
            if (state != BridgeServer.ACTIVE) it.cancel = false;
        }
        changed();
        return cancel;
    }
}
