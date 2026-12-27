#include "gfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

static px *C;
void gfx_target(px *canvas) { C = canvas; }

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
#define CH(p, s) (((p) >> (s)) & 255)

static inline void blend(px *d, px c, float cov) {
    int a = (int)(CH(c, 24) * cov + .5f);
    if (a <= 0) return;
    int ia = 255 - a;
    px o = *d;
    int r = (CH(c, 16) * a + CH(o, 16) * ia + 127) / 255, g = (CH(c, 8) * a + CH(o, 8) * ia + 127) / 255,
        b = (CH(c, 0) * a + CH(o, 0) * ia + 127) / 255;
    *d = 0xFF000000u | r << 16 | g << 8 | b;
}
px gfx_mix(px a, px b, float t) {
    t = clampf(t, 0, 1);
    px o = 0;
    for (int s = 0; s < 32; s += 8) o |= (px)(CH(a, s) + ((int)CH(b, s) - (int)CH(a, s)) * t + .5f) << s;
    return o;
}

/* Dark "Mica": a near-black base with soft colour blooms. Worked out at 1/8
 * size, scaled up and dithered so a TV doesn't show bands. */
void gfx_mica(void) {
    enum { S = 8, LW = W / S + 2, LH = H / S + 2 };
    static float lo[LH][LW][3];
    static const struct { float x, y, r, c[3], k; } bloom[] = {
        { .10f, .02f, .62f, { 0, 95, 200 }, .62f },
        { .92f, .08f, .52f, { 118, 60, 205 }, .50f },
        { .78f, 1.02f, .60f, { 0, 130, 160 }, .42f },
        { .18f, 1.06f, .48f, { 170, 40, 130 }, .30f },
    };
    for (int y = 0; y < LH; y++)
        for (int x = 0; x < LW; x++) {
            float c[3] = { 20, 21, 28 }, u = (float)x * S / W, v = (float)y * S / H;
            for (unsigned i = 0; i < sizeof bloom / sizeof *bloom; i++) {
                float dx = (u - bloom[i].x) * 16 / 9.f * .75f, dy = v - bloom[i].y;
                float t = 1 - sqrtf(dx * dx + dy * dy) / bloom[i].r / 1.3f;
                if (t <= 0) continue;
                t = t * t * (3 - 2 * t) * bloom[i].k;
                for (int k = 0; k < 3; k++) c[k] += (bloom[i].c[k] - c[k]) * t;
            }
            memcpy(lo[y][x], c, sizeof c);
        }
    uint32_t rnd = 1;
    for (int y = 0; y < H; y++) {
        int ly = y / S;
        float fy = (float)(y % S) / S;
        for (int x = 0; x < W; x++) {
            int lx = x / S;
            float fx = (float)(x % S) / S;
            rnd = rnd * 1664525u + 1013904223u;
            float n = (rnd >> 16) / 65536.f;
            px o = 0xFF;
            for (int k = 0; k < 3; k++) {
                float a = lo[ly][lx][k] + (lo[ly][lx + 1][k] - lo[ly][lx][k]) * fx;
                float b = lo[ly + 1][lx][k] + (lo[ly + 1][lx + 1][k] - lo[ly + 1][lx][k]) * fx;
                o = o << 8 | (px)(a + (b - a) * fy + n);
            }
            C[y * W + x] = o;
        }
    }
}

static inline float sd_round(float px_, float py, rect r, float rad) {
    float qx = fabsf(px_ - r.x - r.w / 2) - r.w / 2 + rad, qy = fabsf(py - r.y - r.h / 2) - r.h / 2 + rad;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - rad;
}
#define BOUNDS(r, m) \
    int x0 = (int)clampf(floorf((r).x - (m)), 0, W), x1 = (int)clampf(ceilf((r).x + (r).w + (m)), 0, W); \
    int y0 = (int)clampf(floorf((r).y - (m)), 0, H), y1 = (int)clampf(ceilf((r).y + (r).h + (m)), 0, H)

void gfx_round_clip(rect r, float rad, rect clip, px a, px b) {
    BOUNDS(r, 1);
    float crad = fminf(clip.w, clip.h) / 2;
    int clipped = memcmp(&clip, &r, sizeof r) != 0;
    rad = fminf(rad, fminf(r.w, r.h) / 2);
    for (int x = x0; x < x1; x++) {
        px c = a == b ? a : gfx_mix(a, b, (x + .5f - r.x) / r.w);
        for (int y = y0; y < y1; y++) {
            float cov = clampf(.5f - sd_round(x + .5f, y + .5f, r, rad), 0, 1);
            if (clipped) cov *= clampf(.5f - sd_round(x + .5f, y + .5f, clip, crad), 0, 1);
            if (cov > 0) blend(&C[y * W + x], c, cov);
        }
    }
}
void gfx_round(rect r, float rad, px a, px b) { gfx_round_clip(r, rad, r, a, b); }

void gfx_stroke(rect r, float rad, float w, px top, px bottom) {
    BOUNDS(r, 1);
    for (int y = y0; y < y1; y++) {
        px c = gfx_mix(top, bottom, (y - r.y) / r.h);
        for (int x = x0; x < x1; x++) {
            float d = sd_round(x + .5f, y + .5f, r, rad);
            if (d < -w - 1) { /* skip the hollow middle */
                float skip = -d - w - 1;
                if (skip > 1) x += (int)skip - 1;
                continue;
            }
            float cov = clampf(.5f - d, 0, 1) - clampf(.5f - d - w, 0, 1);
            if (cov > 0) blend(&C[y * W + x], c, cov);
        }
    }
}

void gfx_shadow(rect r, float rad, float blur, float alpha) {
    rect s = { r.x, r.y + blur * .35f, r.w, r.h };
    BOUNDS(s, blur);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float t = clampf(1 - (sd_round(x + .5f, y + .5f, s, rad) + blur * .3f) / (blur * 1.3f), 0, 1);
            blend(&C[y * W + x], 0xFF000000, t * t * alpha);
        }
}

void gfx_arc(float cx, float cy, float rad, float w, float start, float sweep, px a, px b) {
    rect r = { cx - rad - w, cy - rad - w, 2 * (rad + w), 2 * (rad + w) };
    BOUNDS(r, 1);
    const float TAU = 6.2831853f;
    float ex[2] = { cx + rad * cosf(start), cx + rad * cosf(start + sweep) };
    float ey[2] = { cy + rad * sinf(start), cy + rad * sinf(start + sweep) };
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float dx = x + .5f - cx, dy = y + .5f - cy, len = sqrtf(dx * dx + dy * dy);
            if (fabsf(len - rad) > w / 2 + 1) continue;
            float t = fmodf(atan2f(dy, dx) - start + 3 * TAU, TAU), d = fabsf(len - rad);
            if (t > sweep) { /* round caps */
                float d0 = hypotf(x + .5f - ex[0], y + .5f - ey[0]), d1 = hypotf(x + .5f - ex[1], y + .5f - ey[1]);
                d = fminf(d0, d1);
                t = d0 < d1 ? 0 : sweep;
            }
            float cov = clampf(w / 2 + .5f - d, 0, 1);
            if (cov > 0) blend(&C[y * W + x], gfx_mix(a, b, t / sweep), cov);
        }
}

void gfx_line(float ax, float ay, float bx, float by, float w, px a, px b) {
    rect r = { fminf(ax, bx), fminf(ay, by), fabsf(bx - ax), fabsf(by - ay) };
    BOUNDS(r, w);
    float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float qx = x + .5f - ax, qy = y + .5f - ay, t = l2 ? clampf((qx * vx + qy * vy) / l2, 0, 1) : 0;
            float cov = clampf(w / 2 + .5f - hypotf(qx - vx * t, qy - vy * t), 0, 1);
            if (cov > 0) blend(&C[y * W + x], gfx_mix(a, b, t), cov);
        }
}

void gfx_triangle(const float p[6], px c) {
    float lx = fminf(p[0], fminf(p[2], p[4])), ty = fminf(p[1], fminf(p[3], p[5]));
    rect r = { lx, ty, fmaxf(p[0], fmaxf(p[2], p[4])) - lx, fmaxf(p[1], fmaxf(p[3], p[5])) - ty };
    float turn = (p[2] - p[0]) * (p[5] - p[1]) - (p[3] - p[1]) * (p[4] - p[0]) < 0 ? -1 : 1;
    BOUNDS(r, 1);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float in = 1e9f; /* distance inside the nearest edge */
            for (int i = 0; i < 3; i++) {
                float ax = p[i * 2], ay = p[i * 2 + 1], ex = p[(i * 2 + 2) % 6] - ax, ey = p[(i * 2 + 3) % 6] - ay;
                in = fminf(in, turn * (ex * (y + .5f - ay) - ey * (x + .5f - ax)) / hypotf(ex, ey));
            }
            float cov = clampf(in + .5f, 0, 1);
            if (cov > 0) blend(&C[y * W + x], c, cov);
        }
}

void gfx_image(rect r, float rad, const uint8_t *im, int iw, int ih) {
    BOUNDS(r, 1);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float cov = clampf(.5f - sd_round(x + .5f, y + .5f, r, rad), 0, 1);
            if (cov <= 0) continue;
            float u = clampf((x + .5f - r.x) / r.w * iw - .5f, 0, iw - 1.001f);
            float v = clampf((y + .5f - r.y) / r.h * ih - .5f, 0, ih - 1.001f);
            int ix = (int)u, iy = (int)v, nx = ix + 1 < iw ? 4 : 0, ny = iy + 1 < ih ? iw * 4 : 0;
            const uint8_t *p = im + (iy * iw + ix) * 4;
            px c = 0;
            static const int sh[4] = { 16, 8, 0, 24 };
            u -= ix;
            v -= iy;
            for (int k = 0; k < 4; k++) {
                float t = p[k] + (p[k + nx] - p[k]) * u, b = p[k + ny] + (p[k + ny + nx] - p[k + ny]) * u;
                c |= (px)(t + (b - t) * v + .5f) << sh[k];
            }
            blend(&C[y * W + x], c, cov);
        }
}

/* ---- text ---- */
static stbtt_fontinfo font[F_COUNT];
int gfx_font(int f, const uint8_t *d) { return stbtt_InitFont(&font[f], d, stbtt_GetFontOffsetForIndex(d, 0)); }

typedef struct { uint32_t key; int16_t x, y, w, h; float adv; uint8_t *bits; } glyph;
static glyph cache[2048];

static const glyph *get_glyph(int f, float size, uint32_t cp) {
    uint32_t key = (cp << 11 | (uint32_t)(size * 2) << 1 | f) + 1, i = key * 2654435761u >> 21;
    glyph *g = &cache[i];
    if (g->key == key) return g;
    free(g->bits); /* direct-mapped: a clash just gets drawn again */
    float s = stbtt_ScaleForMappingEmToPixels(&font[f], size);
    int gi = stbtt_FindGlyphIndex(&font[f], cp), adv, lsb, w = 0, h = 0, x = 0, y = 0;
    stbtt_GetGlyphHMetrics(&font[f], gi, &adv, &lsb);
    g->bits = stbtt_GetGlyphBitmap(&font[f], s, s, gi, &w, &h, &x, &y);
    g->x = x; g->y = y; g->w = w; g->h = h;
    g->adv = adv * s;
    g->key = key;
    return g;
}
static uint32_t next_cp(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    int n = *p < 0x80 ? 0 : *p < 0xE0 ? 1 : *p < 0xF0 ? 2 : 3;
    uint32_t c = n ? *p & (0x3F >> n) : *p;
    p++;
    while (n-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
    *s = (const char *)p;
    return c;
}
float gfx_text_width(int f, float size, const char *s) {
    float w = 0;
    while (*s) w += get_glyph(f, size, next_cp(&s))->adv;
    return w;
}
static float put(int f, float size, float x, float y, px c, uint32_t cp) {
    const glyph *g = get_glyph(f, size, cp);
    int ox = (int)floorf(x + .5f) + g->x, oy = (int)floorf(y + .5f) + g->y;
    for (int j = 0; j < g->h; j++)
        for (int i = 0; i < g->w; i++) {
            int X = ox + i, Y = oy + j;
            if (g->bits[j * g->w + i] && X >= 0 && X < W && Y >= 0 && Y < H)
                blend(&C[Y * W + X], c, g->bits[j * g->w + i] / 255.f);
        }
    return g->adv;
}
void gfx_text(int f, float size, float x, float y, int align, px c, float max_w, const char *s) {
    float w = gfx_text_width(f, size, s);
    int cut = max_w > 0 && w > max_w;
    if (cut) w = max_w;
    if (align == CENTER) x -= w / 2;
    if (align == RIGHT) x -= w;
    float limit = cut ? x + max_w - get_glyph(f, size, 0x2026)->adv : 1e9f;
    while (*s) {
        uint32_t cp = next_cp(&s);
        if (x + get_glyph(f, size, cp)->adv > limit) { put(f, size, x, y, c, 0x2026); return; }
        x += put(f, size, x, y, c, cp);
    }
}
int gfx_text_wrap(int f, float size, float x, float y, float w, float line, px c, const char *s) {
    char buf[256];
    int n = 0;
    while (*s) {
        int len = 0, fit = 0;
        while (s[len] && len < 255) {
            int e = len + 1;
            while (s[e] && s[e] != ' ' && e < 255) e++;
            memcpy(buf, s, e);
            buf[e] = 0;
            if (fit && gfx_text_width(f, size, buf) > w) break;
            fit = len = e;
        }
        memcpy(buf, s, fit);
        buf[fit] = 0;
        gfx_text(f, size, x, y + n++ * line, LEFT, c, w, buf);
        s += fit;
        while (*s == ' ') s++;
    }
    return n;
}
