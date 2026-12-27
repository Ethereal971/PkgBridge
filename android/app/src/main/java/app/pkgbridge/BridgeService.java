package app.pkgbridge;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.hardware.usb.UsbAccessory;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

/** Holds the USB connection, and keeps it going while the app is in the background or the screen is off. */
public final class BridgeService extends Service {
    private static final String TAG = "PkgBridge", CHANNEL = "transfers";
    private static final int NOTE = 1;

    private Transfers transfers;
    private NotificationManager notes;
    private PowerManager.WakeLock wake;
    private Thread worker;
    private volatile ParcelFileDescriptor usb;
    private long lastNote;
    private final Runnable onChange = this::refresh;

    private final BroadcastReceiver detached = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            closeUsb();
            stopSelf();
        }
    };

    static UsbAccessory accessory(Context c) {
        UsbAccessory[] all = ((UsbManager) c.getSystemService(USB_SERVICE)).getAccessoryList();
        if (all != null)
            for (UsbAccessory a : all) if ("PkgBridge".equals(a.getManufacturer())) return a;
        return null;
    }

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public void onCreate() {
        transfers = Transfers.get(this);
        notes = getSystemService(NotificationManager.class);
        notes.createNotificationChannel(new NotificationChannel(CHANNEL, "Transfers", NotificationManager.IMPORTANCE_LOW));
        wake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "PkgBridge:transfer");
        wake.setReferenceCounted(false);
        IntentFilter f = new IntentFilter(UsbManager.ACTION_USB_ACCESSORY_DETACHED);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(detached, f, Context.RECEIVER_EXPORTED);
        else registerReceiver(detached, f);
        transfers.listen(onChange);
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (Build.VERSION.SDK_INT >= 29)
            startForeground(NOTE, note(), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        else startForeground(NOTE, note());
        if (worker == null || !worker.isAlive()) {
            worker = new Thread(this::serve, "usb");
            worker.start();
        }
        return START_NOT_STICKY;
    }

    private void serve() {
        UsbManager um = getSystemService(UsbManager.class);
        // Android can take a moment to let go of the previous connection.
        for (int tries = 0; tries < 10; tries++) {
            UsbAccessory a = accessory(this);
            if (a == null || !um.hasPermission(a)) break;
            ParcelFileDescriptor fd = null;
            try {
                fd = um.openAccessory(a);
            } catch (RuntimeException e) {
                Log.w(TAG, "openAccessory", e);
            }
            if (fd == null) {
                SystemClock.sleep(300);
                continue;
            }
            tries = 0;
            usb = fd;
            try (FileInputStream in = new FileInputStream(fd.getFileDescriptor());
                 FileOutputStream out = new FileOutputStream(fd.getFileDescriptor())) {
                new BridgeServer(in, out, transfers).run();
            } catch (IOException e) {
                Log.i(TAG, "USB link ended: " + e.getMessage());
            }
            closeUsb();
            transfers.setConnected(false);
            SystemClock.sleep(300);
        }
        transfers.setConnected(false);
        stopSelf();
    }

    private void closeUsb() {
        ParcelFileDescriptor fd = usb;
        usb = null;
        if (fd == null) return;
        try {
            fd.close();
        } catch (IOException ignored) {
        }
    }

    private Notification note() {
        Transfers.Item it = transfers.active();
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.ic_stat)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setColor(0xFF4CC2FF)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                        PendingIntent.FLAG_IMMUTABLE));
        if (it == null) return b.setContentTitle("Connected to PS4").setContentText("Ready to send packages").build();
        int permille = it.size > 0 ? (int) (it.done * 1000 / it.size) : 0;
        return b.setContentTitle(it.title()).setContentText("Installing on PS4 \u00B7 " + permille / 10 + "%")
                .setProgress(1000, permille, permille == 0).build();
    }

    private void refresh() {
        long now = SystemClock.elapsedRealtime();
        boolean busy = transfers.active() != null;
        if (busy && !wake.isHeld()) wake.acquire(6 * 60 * 60 * 1000L);
        if (!busy && wake.isHeld()) wake.release();
        if (busy && now - lastNote < 1000) return;
        lastNote = now;
        notes.notify(NOTE, note());
    }

    @Override public void onDestroy() {
        transfers.unlisten(onChange);
        unregisterReceiver(detached);
        closeUsb();
        if (wake.isHeld()) wake.release();
        notes.cancel(NOTE);
        transfers.setConnected(false);
    }
}
