package app.pkgbridge;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.view.View;

/** Windows 11 look: Mica backdrop, layered cards with a light top edge, accent gradient. Matches ps4/src/ui.c. */
final class Fluent {
    static final int TEXT = 0xFFFFFFFF, TEXT2 = 0xC5FFFFFF, TEXT3 = 0x8BFFFFFF;
    static final int ACC_A = 0xFF4CC2FF, ACC_B = 0xFFA78BFA, GOOD = 0xFF6CCB5F, BAD = 0xFFFF99A4, INK = 0xFF10131A;

    private static Typeface regular, semibold;
    static Typeface font(Context c, boolean bold) {
        if (regular == null) {
            regular = Typeface.createFromAsset(c.getAssets(), "regular.otf");
            semibold = Typeface.createFromAsset(c.getAssets(), "semibold.otf");
        }
        return bold ? semibold : regular;
    }

    abstract static class Painted extends Drawable {
        final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.DITHER_FLAG);
        @Override public void setAlpha(int a) { }
        @Override public void setColorFilter(ColorFilter f) { }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    static final class Mica extends Painted {
        private static final float[][] BLOOMS = {{.05f, .0f, .75f}, {1f, .06f, .62f}, {.95f, 1f, .7f}, {.0f, 1.04f, .55f}};
        private static final int[] COLORS = {0x9E005FC8, 0x80763CCD, 0x6B0082A0, 0x4DAA2882};
        private final Shader[] shaders = new Shader[4];

        @Override protected void onBoundsChange(Rect b) {
            float d = Math.max(b.width(), b.height()) * .8f;
            for (int i = 0; i < 4 && d > 0; i++) {
                int c = COLORS[i], a = Color.alpha(c), rgb = c & 0xFFFFFF;
                shaders[i] = new RadialGradient(b.width() * BLOOMS[i][0], b.height() * BLOOMS[i][1], d * BLOOMS[i][2],
                        new int[] {c, a * 3 / 4 << 24 | rgb, a / 4 << 24 | rgb, rgb},
                        new float[] {0, .3f, .68f, 1}, Shader.TileMode.CLAMP);
            }
        }
        @Override public void draw(Canvas c) {
            c.drawColor(0xFF14151C);
            for (Shader s : shaders) {
                if (s == null) continue;
                paint.setShader(s);
                c.drawRect(getBounds(), paint);
            }
        }
    }

    /** Rounded fill with an optional gradient and a stroke that is brighter along the top. */
    static final class Round extends Painted {
        private final float radius, line;
        private final int a, b, top, bottom;
        private final RectF r = new RectF();
        private Shader fill, edge;

        Round(float radius, float line, int a, int b, int top, int bottom) {
            this.radius = radius;
            this.line = line;
            this.a = a;
            this.b = b;
            this.top = top;
            this.bottom = bottom;
        }
        @Override protected void onBoundsChange(Rect o) {
            fill = new LinearGradient(o.left, 0, Math.max(o.right, o.left + 1), 0, a, b, Shader.TileMode.CLAMP);
            edge = new LinearGradient(0, o.top, 0, Math.max(o.bottom, o.top + 1), top, bottom, Shader.TileMode.CLAMP);
        }
        @Override public void draw(Canvas c) {
            r.set(getBounds());
            float rad = Math.min(radius, Math.min(r.width(), r.height()) / 2);
            paint.setStyle(Paint.Style.FILL);
            paint.setShader(fill);
            c.drawRoundRect(r, rad, rad, paint);
            if (line <= 0) return;
            r.inset(line / 2, line / 2);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(line);
            paint.setShader(edge);
            c.drawRoundRect(r, rad - line / 2, rad - line / 2, paint);
        }
    }

    /** Gradient progress bar with a slow sheen. */
    static final class Bar extends View {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF r = new RectF();
        private float shown, target;

        Bar(Context c) { super(c); }
        void set(float f) {
            target = Math.max(0, Math.min(1, f));
            if (target < shown) shown = target;
            invalidate();
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight();
            shown += (target - shown) * .12f;
            p.setShader(null);
            p.setColor(0x1EFFFFFF);
            r.set(0, 0, w, h);
            c.drawRoundRect(r, h / 2, h / 2, p);
            float f = Math.max(h, w * shown);
            p.setColor(0xFFFFFFFF);
            p.setShader(new LinearGradient(0, 0, w, 0, ACC_A, ACC_B, Shader.TileMode.CLAMP));
            r.set(0, 0, f, h);
            c.drawRoundRect(r, h / 2, h / 2, p);
            float g = w * .4f, x = (SystemClock.uptimeMillis() % 2200) / 2200f * (f + g) - g;
            p.setShader(new LinearGradient(x, 0, x + g, 0, new int[] {0x00FFFFFF, 0x66FFFFFF, 0x00FFFFFF}, null,
                    Shader.TileMode.CLAMP));
            c.drawRoundRect(r, h / 2, h / 2, p);
            postInvalidateOnAnimation();
        }
    }

    /** Phone, cable and console. A pulse runs along the cable until the PS4 answers. */
    static final class LinkArt extends View {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF r = new RectF();
        private final float d = getResources().getDisplayMetrics().density;
        private boolean live;

        LinkArt(Context c) { super(c); }
        void setLive(boolean on) {
            live = on;
            invalidate();
        }
        private void box(Canvas c, float x, float y, float w, float h, float rad, int a, int b, boolean outline) {
            r.set(x, y, x + w, y + h);
            p.setStyle(Paint.Style.FILL);
            p.setColor(0xFFFFFFFF);
            p.setShader(new LinearGradient(x, 0, x + w, 0, a, b, Shader.TileMode.CLAMP));
            c.drawRoundRect(r, rad, rad, p);
            if (!outline) return;
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(1.5f * d);
            p.setShader(new LinearGradient(0, y, 0, y + h, 0x70FFFFFF, 0x30FFFFFF, Shader.TileMode.CLAMP));
            c.drawRoundRect(r, rad, rad, p);
        }
        @Override protected void onDraw(Canvas c) {
            float cy = getHeight() / 2f, total = Math.min(getWidth(), 300 * d), x = (getWidth() - total) / 2;
            float pw = 44 * d, ph = 84 * d, cw = 124 * d, ch = 30 * d, x0 = x + pw, x1 = x + total - cw;
            box(c, x0, cy - 1.5f * d, x1 - x0, 3 * d, 1.5f * d, live ? ACC_A : 0x28FFFFFF, live ? ACC_B : 0x28FFFFFF, false);
            if (!live) {
                float t = SystemClock.uptimeMillis() % 6600 / 2200f;
                p.setStyle(Paint.Style.FILL);
                p.setShader(null);
                for (int i = 0; i < 3; i++) {
                    float f = (t + i / 3f) % 1;
                    p.setColor((int) (255 * Math.sin(f * Math.PI)) << 24 | 0x7FD3FF);
                    c.drawCircle(x0 + f * (x1 - x0), cy, 3 * d, p);
                }
                postInvalidateOnAnimation();
            }
            box(c, x, cy - ph / 2, pw, ph, 10 * d, 0xFF20232C, 0xFF2A2D38, true);
            box(c, x + 5 * d, cy - ph / 2 + 5 * d, pw - 10 * d, ph - 10 * d, 6 * d, live ? 0xFF0B5CAD : 0xFF171920,
                    live ? 0xFF6D4BC4 : 0xFF1D2029, false);
            box(c, x1, cy - ch / 2, cw, ch, 6 * d, 0xFF2A2D38, 0xFF20232C, true);
            box(c, x1 + d, cy - d, cw - 2 * d, 2 * d, d, 0x90000000, 0x90000000, false);
            box(c, x1 + 8 * d, cy - 9 * d, 42 * d, 2.5f * d, 1.2f * d, live ? ACC_A : 0x30FFFFFF, live ? ACC_B : 0x30FFFFFF, false);
        }
    }

    /** The app mark: a USB symbol lying on its side, on the accent gradient. */
    static final class Logo extends View {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Logo(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) {
            float s = getWidth();
            p.setStyle(Paint.Style.FILL);
            p.setShader(new LinearGradient(0, 0, s, s, 0xFF0078D4, 0xFF8B5CF6, Shader.TileMode.CLAMP));
            c.drawRoundRect(0, 0, s, s, s * .24f, s * .24f, p);
            Drawable usb = getContext().getDrawable(R.drawable.ic_stat);
            int in = Math.round(s * .1f), e = Math.round(s * .9f);
            usb.setBounds(in, in, e, e);
            usb.draw(c);
        }
    }

    private Fluent() { }
}
