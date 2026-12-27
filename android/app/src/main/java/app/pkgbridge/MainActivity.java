package app.pkgbridge;

import android.Manifest;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Outline;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.RippleDrawable;
import android.hardware.usb.UsbAccessory;
import android.hardware.usb.UsbManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Parcelable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

public final class MainActivity extends Activity {
    private static final String PERMISSION = "app.pkgbridge.USB_PERMISSION";
    private static final int PICK = 1;

    private Transfers transfers;
    private float d;
    private Fluent.LinkArt art;
    private TextView headline, subline;
    private LinearLayout list;
    private View empty;
    private final Map<Integer, Row> rows = new HashMap<>();
    private final Runnable onChange = this::refresh;

    private final BroadcastReceiver granted = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) { connect(false); }
    };

    // ---- small view helpers ----

    private int dp(float v) { return Math.round(v * d); }

    private TextView text(String s, float sp, boolean bold, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setTypeface(Fluent.font(this, bold));
        return t;
    }

    private Drawable pressable(Drawable face, float radius) {
        Drawable mask = new Fluent.Round(radius, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0);
        return new RippleDrawable(ColorStateList.valueOf(0x33FFFFFF), face, mask);
    }

    private TextView button(String label, boolean accent, View.OnClickListener go) {
        TextView b = text(label, accent ? 16 : 14, true, accent ? Fluent.INK : Fluent.TEXT);
        float rad = dp(accent ? 10 : 7);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(accent ? 54 : 48));
        b.setPadding(dp(18), 0, dp(18), 0);
        b.setBackground(pressable(accent
                ? new Fluent.Round(rad, dp(1), Fluent.ACC_A, Fluent.ACC_B, 0x66FFFFFF, 0x1A000000)
                : new Fluent.Round(rad, dp(1), 0x18FFFFFF, 0x18FFFFFF, 0x30FFFFFF, 0x14FFFFFF), rad));
        b.setOnClickListener(go);
        return b;
    }

    private LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    private Drawable card() {
        return new Fluent.Round(dp(14), dp(1), 0x14FFFFFF, 0x14FFFFFF, 0x30FFFFFF, 0x10FFFFFF);
    }

    private static LinearLayout.LayoutParams lp(int w, int h, float weight, int left, int top, int right, int bottom) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(w, h, weight);
        p.setMargins(left, top, right, bottom);
        return p;
    }

    private static final int MATCH = ViewGroup.LayoutParams.MATCH_PARENT, WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;

    // ---- screen ----

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        d = getResources().getDisplayMetrics().density;
        transfers = Transfers.get(this);

        Window w = getWindow();
        w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);

        LinearLayout root = column();
        root.setBackground(new Fluent.Mica());
        root.setOnApplyWindowInsetsListener((v, in) -> {
            v.setPadding(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(), in.getSystemWindowInsetRight(),
                    in.getSystemWindowInsetBottom());
            return in;
        });

        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.addView(new Fluent.Logo(this), lp(dp(32), dp(32), 0, 0, 0, dp(12), 0));
        bar.addView(text("PkgBridge", 20, true, Fluent.TEXT));
        root.addView(bar, lp(MATCH, WRAP, 0, dp(20), dp(18), dp(20), dp(16)));

        LinearLayout body = column();
        body.setPadding(dp(16), 0, dp(16), dp(16));

        LinearLayout link = column();
        link.setBackground(card());
        link.setPadding(dp(20), dp(18), dp(20), dp(20));
        art = new Fluent.LinkArt(this);
        link.addView(art, lp(MATCH, dp(108), 0, 0, 0, 0, dp(14)));
        headline = text("", 22, true, Fluent.TEXT);
        subline = text("", 15, false, Fluent.TEXT2);
        subline.setLineSpacing(0, 1.15f);
        link.addView(headline);
        link.addView(subline, lp(MATCH, WRAP, 0, 0, dp(4), 0, 0));
        body.addView(link, lp(MATCH, WRAP, 0, 0, 0, 0, dp(22)));

        body.addView(text("Packages", 16, true, Fluent.TEXT), lp(WRAP, WRAP, 0, dp(4), 0, 0, dp(10)));
        list = column();
        body.addView(list, lp(MATCH, WRAP, 0, 0, 0, 0, 0));
        TextView e = text("Nothing here yet. Add the .pkg files you've downloaded to this phone, or share one to "
                + "PkgBridge from your file manager.", 15, false, Fluent.TEXT3);
        e.setLineSpacing(0, 1.15f);
        empty = e;
        body.addView(e, lp(MATCH, WRAP, 0, dp(4), 0, dp(4), 0));

        ScrollView scroll = new ScrollView(this);
        scroll.setClipToPadding(false);
        scroll.addView(body, new FrameLayout.LayoutParams(MATCH, WRAP));
        root.addView(scroll, lp(MATCH, 0, 1, 0, 0, 0, 0));
        root.addView(button("Add packages", true, v -> pick()), lp(MATCH, WRAP, 0, dp(16), dp(10), dp(16), dp(16)));
        setContentView(root);

        IntentFilter f = new IntentFilter(PERMISSION);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(granted, f, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(granted, f);
        if (state == null) handle(getIntent());
    }

    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        handle(i);
    }
    @Override protected void onStart() {
        super.onStart();
        transfers.listen(onChange);
        refresh();
    }
    @Override protected void onResume() {
        super.onResume();
        connect(true);
    }
    @Override protected void onStop() {
        transfers.unlisten(onChange);
        super.onStop();
    }
    @Override protected void onDestroy() {
        unregisterReceiver(granted);
        super.onDestroy();
    }

    private boolean asked;
    private void connect(boolean mayAsk) {
        UsbAccessory a = BridgeService.accessory(this);
        if (a == null) {
            asked = false;
            return;
        }
        UsbManager um = getSystemService(UsbManager.class);
        if (um.hasPermission(a)) {
            startForegroundService(new Intent(this, BridgeService.class));
        } else if (mayAsk && !asked) {
            asked = true;
            int flags = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
            um.requestPermission(a, PendingIntent.getBroadcast(this, 0,
                    new Intent(PERMISSION).setPackage(getPackageName()), flags));
        }
    }

    // ---- choosing files ----

    private void pick() {
        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
                && !getPreferences(MODE_PRIVATE).getBoolean("asked_notifications", false)) {
            getPreferences(MODE_PRIVATE).edit().putBoolean("asked_notifications", true).apply();
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 2);
            return; // the picker opens once they've answered
        }
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        try {
            startActivityForResult(i, PICK);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "This phone has no file picker", Toast.LENGTH_LONG).show();
        }
    }
    @Override public void onRequestPermissionsResult(int code, String[] p, int[] r) {
        if (code == 2) pick();
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        if (code == PICK && result == RESULT_OK && data != null) addAll(data);
    }

    private void addAll(Intent i) {
        Set<Uri> uris = new java.util.LinkedHashSet<>();
        ClipData clip = i.getClipData();
        if (clip != null)
            for (int k = 0; k < clip.getItemCount(); k++) if (clip.getItemAt(k).getUri() != null) uris.add(clip.getItemAt(k).getUri());
        if (i.getData() != null) uris.add(i.getData());
        if (uris.isEmpty()) {
            Parcelable one = Intent.ACTION_SEND.equals(i.getAction()) ? i.getParcelableExtra(Intent.EXTRA_STREAM) : null;
            if (one instanceof Uri) uris.add((Uri) one);
        }
        for (Uri u : uris) {
            // Only files another app hands over; never a path into our own storage.
            if ("content".equals(u.getScheme())) transfers.add(u);
        }
    }

    private void handle(Intent i) {
        String a = i == null ? null : i.getAction();
        if (Intent.ACTION_SEND.equals(a) || Intent.ACTION_SEND_MULTIPLE.equals(a)) addAll(i);
    }

    // ---- list ----

    private static String bytes(long b) {
        if (b >= 1_000_000_000L) return String.format(Locale.getDefault(), "%.2f GB", b / 1e9);
        if (b >= 1_000_000L) return String.format(Locale.getDefault(), "%.0f MB", b / 1e6);
        return String.format(Locale.getDefault(), "%.0f KB", b / 1e3);
    }

    private void refresh() {
        boolean on = transfers.isConnected(), work = transfers.hasWork();
        art.setLive(on);
        headline.setText(on ? "Connected to PS4" : "Connect to your PS4");
        subline.setText(!on ? "Open PkgBridge on the PS4, then plug this phone into one of its USB ports with a data cable."
                : work ? "Keep the cable in until everything is installed." : "Add a package and it installs right away.");

        List<Transfers.Item> now = transfers.snapshot();
        empty.setVisibility(now.isEmpty() ? View.VISIBLE : View.GONE);
        Set<Integer> keep = new HashSet<>();
        for (Transfers.Item it : now) keep.add(it.id);
        for (Integer id : new ArrayList<>(rows.keySet()))
            if (!keep.contains(id)) list.removeView(rows.remove(id).view);
        for (int k = 0; k < now.size(); k++) {
            Transfers.Item it = now.get(k);
            Row r = rows.get(it.id);
            if (r == null) {
                r = new Row(it);
                rows.put(it.id, r);
                list.addView(r.view, Math.min(k, list.getChildCount()), lp(MATCH, WRAP, 0, 0, 0, 0, dp(10)));
            }
            r.update(on);
        }
    }

    private final class Row {
        final Transfers.Item it;
        final LinearLayout view = column();
        final TextView status, percent, main, second;
        final LinearLayout progress;
        final Fluent.Bar bar = new Fluent.Bar(MainActivity.this);

        Row(Transfers.Item it) {
            this.it = it;
            view.setBackground(card());
            view.setPadding(dp(14), dp(14), dp(14), dp(14));

            LinearLayout top = new LinearLayout(MainActivity.this);
            top.setGravity(Gravity.CENTER_VERTICAL);
            View cover;
            if (it.cover != null) {
                ImageView im = new ImageView(MainActivity.this);
                im.setImageBitmap(it.cover);
                im.setScaleType(ImageView.ScaleType.CENTER_CROP);
                im.setClipToOutline(true);
                im.setOutlineProvider(new ViewOutlineProvider() {
                    @Override public void getOutline(View v, Outline o) {
                        o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), dp(8));
                    }
                });
                cover = im;
            } else {
                TextView letter = text(it.title().isEmpty() ? "P" : it.title().substring(0, 1).toUpperCase(Locale.ROOT), 24, true, 0xE0FFFFFF);
                letter.setGravity(Gravity.CENTER);
                letter.setBackground(new Fluent.Round(dp(8), 0, 0xFF0B5CAD, 0xFF6D4BC4, 0, 0));
                cover = letter;
            }
            top.addView(cover, lp(dp(56), dp(56), 0, 0, 0, dp(14), 0));

            LinearLayout words = column();
            TextView title = text(it.title(), 16, true, Fluent.TEXT);
            title.setMaxLines(2);
            title.setEllipsize(TextUtils.TruncateAt.END);
            words.addView(title);
            String meta = it.header == null ? "" : it.header.kind
                    + (it.header.version.isEmpty() ? "" : " \u00B7 " + it.header.version) + " \u00B7 " + bytes(it.size);
            if (!meta.isEmpty()) words.addView(text(meta, 13, false, Fluent.TEXT3), lp(WRAP, WRAP, 0, 0, dp(3), 0, 0));
            top.addView(words, lp(0, WRAP, 1, 0, 0, dp(8), 0));
            percent = text("", 22, true, Fluent.TEXT);
            top.addView(percent);
            view.addView(top);

            progress = column();
            progress.addView(bar, lp(MATCH, dp(6), 0, 0, dp(14), 0, 0));
            view.addView(progress);

            LinearLayout foot = new LinearLayout(MainActivity.this);
            foot.setGravity(Gravity.CENTER_VERTICAL);
            status = text("", 14, false, Fluent.TEXT2);
            foot.addView(status, lp(0, WRAP, 1, 0, 0, dp(8), 0));
            second = button("Remove", false, v -> transfers.remove(it));
            main = button("", false, v -> {
                if (it.state == Transfers.State.ACTIVE) transfers.cancel(it);
                else transfers.retry(it);
            });
            foot.addView(second, lp(WRAP, WRAP, 0, 0, 0, 0, 0));
            foot.addView(main, lp(WRAP, WRAP, 0, dp(8), 0, 0, 0));
            view.addView(foot, lp(MATCH, WRAP, 0, 0, dp(10), 0, 0));
        }

        void update(boolean on) {
            boolean active = it.state == Transfers.State.ACTIVE;
            progress.setVisibility(active ? View.VISIBLE : View.GONE);
            percent.setVisibility(active ? View.VISIBLE : View.GONE);
            second.setVisibility(active ? View.GONE : View.VISIBLE);
            boolean again = it.channel != null && (it.state == Transfers.State.FAILED || it.state == Transfers.State.CANCELLED);
            main.setVisibility(active || again ? View.VISIBLE : View.GONE);
            main.setText(active ? "Cancel" : "Try again");
            main.setEnabled(!it.cancel);
            main.setAlpha(it.cancel ? .5f : 1);
            status.setTextColor(it.state == Transfers.State.FAILED ? Fluent.BAD
                    : it.state == Transfers.State.DONE ? Fluent.GOOD : Fluent.TEXT2);
            switch (it.state) {
                case WAITING: status.setText(on ? "Up next" : "Waiting for the PS4"); break;
                case DONE: status.setText("Installed"); break;
                case CANCELLED: status.setText("Cancelled"); break;
                case FAILED: status.setText(it.problem); break;
                default:
                    float f = it.size > 0 ? (float) ((double) it.done / it.size) : 0;
                    bar.set(f);
                    percent.setText((int) (f * 100) + "%");
                    status.setText(it.cancel ? "Cancelling\u2026" : !on ? "Unplugged. Reconnect to continue."
                            : it.done == 0 ? "Starting on the PS4\u2026"
                            : bytes(it.done) + " sent" + (it.rate > 0 ? " \u00B7 " + bytes(it.rate) + "/s" : ""));
            }
        }
    }
}
