/* Draws every screen to a PPM so the design can be checked on a PC. */
#include "../src/ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint8_t *slurp(const char *p, uint32_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    uint8_t *b = malloc(*n); if (fread(b, 1, *n, f) != *n) return NULL; fclose(f); return b;
}
int main(int c, char **a) {
    uint32_t n; uint8_t *r = slurp(a[1], &n), *s = slurp(a[2], &n), *ic = c > 4 ? slurp(a[4], &n) : NULL;
    px *cv = malloc(W * H * 4);
    if (!r || !s || ui_init(r, s)) return 1;
    static const char *nm[] = { "search", "switching", "openapp", "ready", "reading", "replace", "copying", "installing", "done", "error", "fatal" };
    for (int p = 0; p <= PH_FATAL; p++) {
        view v; memset(&v, 0, sizeof v);
        v.ph = p; v.connected = p >= PH_READY && p != PH_FATAL; v.copy_mode = p == PH_COPYING;
        strcpy(v.phone, "Pixel 9"); strcpy(v.speed, "USB 3 SuperSpeed");
        if (p >= PH_READING) {
            strcpy(v.title, "Orbital Drift: Homebrew Edition"); strcpy(v.content_id, "IV0000-ORBD00001_00-ORBITALDRIFT0000");
            strcpy(v.label, "App"); strcpy(v.version, "01.00"); v.size = 23870000000ull; v.done = 14900000000ull; v.rate = 92000000;
        }
        if (p == PH_ERROR) { strcpy(v.message, "The PS4 couldn't stream this package. Switch to Copy first and send it again."); strcpy(v.detail, "Error 0x80990004"); }
        if (p == PH_FATAL) strcpy(v.message, "Turn on GoldHEN, then open PkgBridge again.");
        if (ic && p >= PH_READING) { v.icon_gen = 1; v.icon_len = n; }
        clock_t t0 = clock();
        for (int k = 0; k < 10; k++) ui_draw(cv, &v, ic, 1.3f);
        fprintf(stderr, "%-10s %.1f ms\n", nm[p], (clock() - t0) * 100. / CLOCKS_PER_SEC);
        char o[256]; snprintf(o, sizeof o, "%s/%02d-%s.ppm", a[3], p, nm[p]);
        FILE *f = fopen(o, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (int i = 0; i < W * H; i++) { uint8_t q[3] = { cv[i] >> 16, cv[i] >> 8, cv[i] }; fwrite(q, 1, 3, f); }
        fclose(f);
    }
}
