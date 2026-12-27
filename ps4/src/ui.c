/* One screen, drawn in the manner of Windows 11: Mica backdrop, layered cards
 * with a light top edge, an accent gradient, progress ring and bar. */
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS /* only one thread decodes; don't depend on the console's TLS setup */
#include "../third_party/stb_image.h"

#define TEXT   0xFFFFFFFFu
#define TEXT2  0xC5FFFFFFu
#define TEXT3  0x8BFFFFFFu
#define ACC_A  0xFF4CC2FFu /* Windows 11 dark-theme accent */
#define ACC_B  0xFFA78BFAu
#define CARD   0x12FFFFFFu
#define EDGE_T 0x30FFFFFFu
#define EDGE_B 0x10FFFFFFu
#define GOOD   0xFF6CCB5Fu
#define BAD    0xFFFF99A4u
#define WARN   0xFFFCE100u

static px *base;             /* backdrop and chrome that never change */
static uint8_t *art;         /* decoded icon0 */
static int art_w, art_h;
static uint32_t art_gen;

static const rect MAIN = { 96, 196, 1728, 690 };

static void card(rect r, float rad) {
    gfx_shadow(r, rad, 40, .34f);
    gfx_round(r, rad, CARD, CARD);
    gfx_stroke(r, rad, 1.5f, EDGE_T, EDGE_B);
}

/* A USB symbol lying on its side, on the accent gradient. Points are measured
 * from its centre in units of its length. */
static void logo(float x, float y, float s) {
    static const float line[][4] = {
        { 0.3874f, 0.0132f, -0.3940f, 0.0132f },
        { 0.0960f, -0.1672f, -0.0497f, -0.1672f }, { -0.0497f, -0.1672f, -0.1589f, 0.0132f },
        { 0.1887f, 0.1755f, 0.0662f, 0.1755f }, { 0.0662f, 0.1755f, -0.0430f, 0.0132f },
    };
    static const float dot[][3] = { { -0.3940f, 0.0132f, 0.1060f }, { 0.0960f, -0.1672f, 0.0629f } };
    static const float tip[6] = { 0.5000f, 0.0116f, 0.3742f, 0.0861f, 0.3742f, -0.0629f };
    float k = s * .74f, cx = x + s / 2, cy = y + s / 2, t[6];
    gfx_round(R(x, y, s, s), s * .24f, 0xFF0078D4, 0xFF8B5CF6);
    for (int i = 0; i < 5; i++)
        gfx_line(cx + line[i][0] * k, cy + line[i][1] * k, cx + line[i][2] * k, cy + line[i][3] * k, k * 0.0464f, TEXT, TEXT);
    for (int i = 0; i < 2; i++) {
        float r = dot[i][2] * k;
        gfx_round(R(cx + dot[i][0] * k - r, cy + dot[i][1] * k - r, 2 * r, 2 * r), r, TEXT, TEXT);
    }
    gfx_round(R(cx + 0.1424f * k, cy + 0.1142f * k, 0.1159f * k, 0.1142f * k), 0, TEXT, TEXT);
    for (int i = 0; i < 6; i++) t[i] = (i & 1 ? cy : cx) + tip[i] * k;
    gfx_triangle(t, TEXT);
}

int ui_init(const uint8_t *regular, const uint8_t *semibold) {
    if (!gfx_font(F_REGULAR, regular) || !gfx_font(F_SEMIBOLD, semibold)) return -1;
    base = malloc(W * H * 4);
    if (!base) return -1;
    gfx_target(base);
    gfx_mica();
    logo(96, 92, 56);
    gfx_text(F_SEMIBOLD, 38, 172, 133, LEFT, TEXT, 0, "PkgBridge");
    card(MAIN, 24);
    return 0;
}

static void human(char *o, int cap, uint64_t b) {
    if (b >= 1000000000ull) snprintf(o, cap, "%.2f GB", b / 1e9);
    else if (b >= 1000000) snprintf(o, cap, "%.0f MB", b / 1e6);
    else snprintf(o, cap, "%.0f KB", b / 1e3);
}

static float chip(float x, float y, const char *s) {
    float w = gfx_text_width(F_REGULAR, 24, s) + 36;
    gfx_round(R(x, y, w, 44), 10, 0x16FFFFFF, 0x16FFFFFF);
    gfx_stroke(R(x, y, w, 44), 10, 1.5f, 0x22FFFFFF, 0x14FFFFFF);
    gfx_text(F_REGULAR, 24, x + 18, y + 31, LEFT, TEXT2, 0, s);
    return x + w + 12;
}

/* The Windows 11 ring: the arc grows and shrinks as it turns. */
static void ring(float cx, float cy, float rad, float w, float t) {
    float p = fmodf(t / 2, 1), s = .5f - .5f * cosf(p * 6.2831853f);
    gfx_arc(cx, cy, rad, w, t * 4.2f - 1.57f, .35f + s * 3.6f, ACC_A, ACC_B);
}

/* Controller button hint, drawn right to left. */
static float hint(float right, char button, const char *label) {
    float w = gfx_text_width(F_REGULAR, 26, label), x = right - w, cx = x - 34, cy = 968;
    gfx_text(F_REGULAR, 26, x, cy + 9, LEFT, TEXT2, 0, label);
    gfx_round(R(cx - 20, cy - 20, 40, 40), 20, 0x1FFFFFFF, 0x1FFFFFFF);
    gfx_stroke(R(cx - 20, cy - 20, 40, 40), 20, 1.5f, 0x40FFFFFF, 0x20FFFFFF);
    float k = 7.5f;
    if (button == 'x') {
        gfx_line(cx - k, cy - k, cx + k, cy + k, 3, TEXT, TEXT);
        gfx_line(cx + k, cy - k, cx - k, cy + k, 3, TEXT, TEXT);
    } else if (button == 'o') {
        gfx_arc(cx, cy, 8.5f, 3, 0, 6.28f, TEXT, TEXT);
    } else {
        gfx_stroke(R(cx - 9, cy - 9, 18, 18), 2, 3, TEXT, TEXT);
    }
    return cx - 20 - 44;
}

static void device_phone(float cx, float cy, int lit) {
    rect r = { cx - 74, cy - 140, 148, 280 };
    gfx_shadow(r, 26, 30, .4f);
    gfx_round(r, 26, 0xFF20232C, 0xFF2A2D38);
    gfx_stroke(r, 26, 3, 0x70FFFFFF, 0x30FFFFFF);
    gfx_round(R(cx - 60, cy - 124, 120, 248), 14, lit ? 0xFF0B5CAD : 0xFF171920, lit ? 0xFF6D4BC4 : 0xFF1D2029);
    gfx_round(R(cx - 18, cy - 112, 36, 9), 5, 0xA0000000, 0xA0000000);
    gfx_round(R(cx - 38, cy - 38, 76, 76), 18, 0x30FFFFFF, 0x30FFFFFF);
    gfx_line(cx, cy - 18, cx, cy + 14, 6, TEXT, TEXT);
    gfx_line(cx - 14, cy + 2, cx, cy + 16, 6, TEXT, TEXT);
    gfx_line(cx + 14, cy + 2, cx, cy + 16, 6, TEXT, TEXT);
}
static void device_console(float cx, float cy, int lit) {
    rect r = { cx - 180, cy - 40, 360, 80 };
    gfx_shadow(r, 14, 30, .4f);
    gfx_round(r, 14, 0xFF2A2D38, 0xFF20232C);
    gfx_stroke(r, 14, 3, 0x70FFFFFF, 0x30FFFFFF);
    gfx_round(R(cx - 178, cy - 3, 356, 5), 2, 0x90000000, 0x90000000);
    gfx_round(R(cx - 160, cy - 22, 120, 6), 3, lit ? ACC_A : 0x30FFFFFF, lit ? ACC_B : 0x30FFFFFF);
    gfx_round(R(cx - 158, cy + 14, 26, 12), 3, 0xFF0A0B0F, 0xFF0A0B0F);
}

static void link_art(const view *v, float t) {
    float px_ = 330, cx = 700, cy = 520;
    int live = v->ph != PH_SEARCH;
    gfx_line(px_ + 74, cy, cx - 180, cy, 8, 0x28FFFFFF, 0x28FFFFFF);
    if (live) gfx_line(px_ + 74, cy, cx - 180, cy, 8, ACC_A, ACC_B);
    else
        for (int i = 0; i < 3; i++) { /* a pulse running along the cable */
            float p = fmodf(t * .45f + i / 3.f, 1), a = sinf(p * 3.1416f);
            gfx_round(R(px_ + 78 + p * (cx - px_ - 270), cy - 6, 12, 12), 6, (px)(a * 255) << 24 | 0x7FD3FF,
                      (px)(a * 255) << 24 | 0x7FD3FF);
        }
    device_phone(px_, cy, live);
    device_console(cx, cy, v->ph == PH_READY);
}

static void step(float y, int n, const char *s, int done, int now) {
    char d[4];
    float cx = 1000, cy = y;
    if (done) {
        gfx_round(R(cx - 22, cy - 22, 44, 44), 22, ACC_A, ACC_B);
        gfx_line(cx - 9, cy + 1, cx - 3, cy + 8, 4, 0xFF10131A, 0xFF10131A);
        gfx_line(cx - 3, cy + 8, cx + 10, cy - 7, 4, 0xFF10131A, 0xFF10131A);
    } else {
        gfx_round(R(cx - 22, cy - 22, 44, 44), 22, 0x16FFFFFF, 0x16FFFFFF);
        gfx_stroke(R(cx - 22, cy - 22, 44, 44), 22, now ? 2.5f : 1.5f, now ? ACC_A : EDGE_T, now ? ACC_B : EDGE_B);
        snprintf(d, sizeof d, "%d", n);
        gfx_text(F_SEMIBOLD, 24, cx, cy + 9, CENTER, now ? TEXT : TEXT3, 0, d);
    }
    gfx_text(now ? F_SEMIBOLD : F_REGULAR, 30, cx + 46, cy + 10, LEFT, now ? TEXT : done ? TEXT2 : TEXT3, 720, s);
}

static void draw_connect(const view *v, float t) {
    static const char *title[] = { "Connect your phone", "Phone found", "Open PkgBridge on your phone", "Ready to install" };
    static const char *sub[] = {
        "Plug it into a USB port on the front of the PS4. Use a cable that carries data.",
        "Asking the phone to open a direct connection.",
        "Accept the prompt on the phone, or open the app yourself.",
        "Pick a package on your phone and it installs straight from there.",
    };
    int at = v->ph;
    link_art(v, t);
    gfx_text(F_SEMIBOLD, 54, 978, 356, LEFT, TEXT, 800, title[at]);
    gfx_text_wrap(F_REGULAR, 30, 978, 412, 760, 42, TEXT2, sub[at]);
    step(556, 1, "Connect the USB cable", at > 0, at == 0);
    step(630, 2, "Allow PkgBridge on the phone", at > 2, at == 1 || at == 2);
    step(704, 3, "Choose a package to send", 0, at == 3);
    if (at == PH_SWITCHING || at == PH_OPEN_APP) ring(1700, 336, 26, 6, t);
    if (at != PH_READY && v->message[0]) gfx_text(F_REGULAR, 24, 978, 800, LEFT, TEXT3, 760, v->message);
}

static void cover(float x, float y, float s, const view *v) {
    rect r = { x, y, s, s };
    gfx_shadow(r, 24, 46, .5f);
    if (art) gfx_image(r, 24, art, art_w, art_h);
    else {
        gfx_round(r, 24, 0xFF0B5CAD, 0xFF6D4BC4);
        char c[2] = { v->title[0] > 0 ? v->title[0] : 'P', 0 };
        gfx_text(F_SEMIBOLD, 170, x + s / 2, y + s / 2 + 60, CENTER, 0xE0FFFFFF, 0, c);
    }
    gfx_stroke(r, 24, 1.5f, 0x50FFFFFF, 0x18FFFFFF);
}

static void stat(float x, const char *label, const char *value) {
    gfx_text(F_REGULAR, 24, x, 780, LEFT, TEXT3, 0, label);
    gfx_text(F_SEMIBOLD, 34, x, 826, LEFT, TEXT, 0, value);
}

static void draw_job(const view *v, float t) {
    char b[64], c[64];
    const float x = 640, w = 1100;
    cover(156, 290, 420, v);
    gfx_text(F_SEMIBOLD, 54, x, 336, LEFT, TEXT, w, v->title);
    if (v->content_id[0]) gfx_text(F_REGULAR, 24, x, 380, LEFT, TEXT3, w, v->content_id);
    float cx = x;
    if (v->label[0]) cx = chip(cx, 408, v->label);
    if (v->version[0]) { snprintf(b, sizeof b, "Version %s", v->version); cx = chip(cx, 408, b); }
    if (v->size) { human(b, sizeof b, v->size); chip(cx, 408, b); }

    switch (v->ph) {
    case PH_READING:
        ring(x + 30, 590, 26, 6, t);
        gfx_text(F_REGULAR, 32, x + 84, 601, LEFT, TEXT2, 0, "Reading the package\xE2\x80\xA6");
        break;
    case PH_REPLACE:
        gfx_text(F_SEMIBOLD, 40, x, 566, LEFT, WARN, w, "Already installed");
        gfx_text_wrap(F_REGULAR, 30, x, 618, w, 42, TEXT2,
                      "Replacing removes the installed copy, including its updates and add-ons, before the new one goes on.");
        break;
    case PH_DONE:
        gfx_round(R(x, 548, 72, 72), 36, 0xFF6CCB5F, 0xFF4CC2FF);
        gfx_line(x + 21, 585, x + 32, 597, 7, 0xFF10131A, 0xFF10131A);
        gfx_line(x + 32, 597, x + 53, 572, 7, 0xFF10131A, 0xFF10131A);
        gfx_text(F_SEMIBOLD, 44, x + 98, 600, LEFT, TEXT, 0, "Installed");
        gfx_text(F_REGULAR, 30, x, 676, LEFT, TEXT2, w, "It's on the PS4 home screen. You can send another package.");
        break;
    case PH_ERROR:
        gfx_text(F_SEMIBOLD, 40, x, 566, LEFT, BAD, w, "Not installed");
        gfx_text_wrap(F_REGULAR, 30, x, 618, w, 42, TEXT2, v->message);
        if (v->detail[0]) gfx_text(F_REGULAR, 24, x, 750, LEFT, TEXT3, w, v->detail);
        break;
    default: { /* copying, installing */
        float f = v->size ? (float)((double)v->done / v->size) : 0;
        if (f > 1) f = 1;
        snprintf(b, sizeof b, "%d", (int)(f * 100));
        gfx_text(F_SEMIBOLD, 132, x - 6, 634, LEFT, TEXT, 0, b);
        gfx_text(F_REGULAR, 54, x + gfx_text_width(F_SEMIBOLD, 132, b) + 6, 634, LEFT, TEXT2, 0, "%");
        gfx_text(F_REGULAR, 30, x + w, 634, RIGHT, v->connected ? TEXT2 : WARN, 0,
                 !v->connected ? "Cable unplugged. Plug it back in to continue."
                 : v->ph == PH_COPYING ? "Step 1 of 2: copying to the PS4" : v->copy_mode ? "Step 2 of 2: installing" : "Installing from phone");
        rect track = { x, 676, w, 14 };
        gfx_round(track, 7, 0x1EFFFFFF, 0x1EFFFFFF);
        if (f > 0) {
            rect fill = { x, 676, fmaxf(w * f, 14), 14 };
            gfx_round(fill, 7, ACC_A, gfx_mix(ACC_A, ACC_B, .25f + f * .75f));
            float g = x + fmodf(t * .45f, 1) * (fill.w + 320) - 320; /* moving sheen */
            gfx_round_clip(R(g, 676, 160, 14), 0, fill, 0x00FFFFFF, 0x66FFFFFF);
            gfx_round_clip(R(g + 160, 676, 160, 14), 0, fill, 0x66FFFFFF, 0x00FFFFFF);
        }
        human(b, sizeof b, v->rate);
        snprintf(c, sizeof c, v->rate ? "%s/s" : "\xE2\x80\x93", b);
        stat(x, "Speed", c);
        human(b, sizeof b, v->done);
        stat(x + 380, "Transferred", b);
        uint64_t left = v->rate && v->size > v->done ? (v->size - v->done) / v->rate : 0;
        if (!left) snprintf(c, sizeof c, "\xE2\x80\x93");
        else if (left >= 3600) snprintf(c, sizeof c, "%d h %d min", (int)(left / 3600), (int)(left / 60 % 60));
        else if (left >= 60) snprintf(c, sizeof c, "%d min", (int)((left + 30) / 60));
        else snprintf(c, sizeof c, "%d s", (int)left);
        stat(x + 760, "Time left", c);
    }
    }
}

void ui_draw(px *canvas, const view *v, const uint8_t *png, float t) {
    if (v->icon_gen != art_gen) {
        int n;
        stbi_image_free(art);
        art = png ? stbi_load_from_memory(png, v->icon_len, &art_w, &art_h, &n, 4) : NULL;
        art_gen = v->icon_gen;
    }
    memcpy(canvas, base, W * H * 4);
    gfx_target(canvas);

    /* status pill */
    char s[160];
    if (v->connected) snprintf(s, sizeof s, "%s  \xC2\xB7  %s", v->phone, v->speed);
    else snprintf(s, sizeof s, "No phone connected");
    float w = fminf(gfx_text_width(F_REGULAR, 26, s), 700) + 78, x = 1824 - w;
    gfx_round(R(x, 94, w, 54), 27, CARD, CARD);
    gfx_stroke(R(x, 94, w, 54), 27, 1.5f, EDGE_T, EDGE_B);
    gfx_round(R(x + 24, 114, 14, 14), 7, v->connected ? GOOD : 0x60FFFFFF, v->connected ? GOOD : 0x60FFFFFF);
    gfx_text(F_REGULAR, 26, x + 52, 130, LEFT, TEXT2, 700, s);

    if (v->ph <= PH_READY) draw_connect(v, t);
    else if (v->ph == PH_FATAL) {
        gfx_text(F_SEMIBOLD, 54, 960, 500, CENTER, BAD, 1500, "PkgBridge can't continue");
        gfx_text(F_REGULAR, 32, 960, 560, CENTER, TEXT2, 1600, v->message);
    } else draw_job(v, t);

    /* footer */
    int idle = v->ph <= PH_READY || v->ph == PH_DONE || v->ph == PH_ERROR;
    gfx_text(F_SEMIBOLD, 26, 96, 962, LEFT, TEXT, 0, v->copy_mode ? "Copy first" : "Stream");
    gfx_text(F_REGULAR, 24, 96, 994, LEFT, TEXT3, 1000,
             v->copy_mode ? "Copies the package to the PS4, then installs it. Needs about twice the space."
                          : "Installs straight from the phone. Keep it plugged in until it's done.");
    float r = 1824;
    if (idle && v->ph != PH_FATAL) r = hint(r, 's', v->copy_mode ? "Switch to Stream" : "Switch to Copy first");
    if (v->ph == PH_DONE || v->ph == PH_ERROR) hint(r, 'x', "OK");
    else if (v->ph == PH_REPLACE) { r = hint(r, 'o', "Cancel"); hint(r, 'x', "Replace"); }
    else if (v->ph == PH_COPYING || v->ph == PH_INSTALLING) hint(r, 'o', "Cancel install");
}
