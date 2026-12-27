/* PC stand-in for the console. The USB pipe is a TCP socket to PhoneSim.java,
 * made deliberately awkward: short reads, empty packets, sudden disconnects.
 * The "installer" downloads over HTTP the way a console might, with several
 * ranged connections, and compares every byte with the original file. */
#include "../src/core.h"
#include "../src/platform.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int env(const char *k) { const char *v = getenv(k); return v ? atoi(v) : 0; }
uint64_t plat_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
void plat_sleep(int ms) { usleep(ms * 1000); }
void plat_keep_awake(void) {}
void plat_log(const char *f, ...) { if (!env("VERBOSE")) return; va_list a; va_start(a, f); fprintf(stderr, "   | "); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }

static int s = -1, drops, installed, uninstalls;
static uint64_t moved, drop_at;
static int dial(int port) {
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int k = socket(AF_INET, SOCK_STREAM, 0);
    if (connect(k, (void *)&a, sizeof a)) { close(k); return -1; }
    return k;
}
static int rd(uint8_t *b, int n, int t) {
    if (n % 16384) { printf("BUG: read of %d bytes isn't whole packets\n", n); exit(2); }
    if (s < 0) return -1;
    if (rand() % 50 == 0) return 0;
    struct pollfd p = { s, POLLIN, 0 };
    if (!poll(&p, 1, t)) return 0;
    if (rand() % 4 == 0) n = 1 + rand() % n;
    int r = recv(s, b, n, 0);
    if (r <= 0) return -1;
    moved += r;
    static int flips; /* a glitch on the wire: wrong once, right when read again */
    if (flips < env("FLIPS") && moved > 40000000ull * (flips + 1) && r > 5000) { b[r / 2] ^= 1; flips++; }
    if (drops && moved > drop_at) {
        drops--;
        drop_at = moved + 40000000 + rand() % 40000000;
        printf("   cable pulled at %llu MB\n", (unsigned long long)moved / 1000000);
        close(s);
        s = -1;
        return -1;
    }
    return r;
}
static int wr(const uint8_t *b, int n, int t) { (void)t; int r = s < 0 ? -1 : (int)send(s, b, n, 0); return r <= 0 ? -1 : r; }
void plat_usb_close(void) { if (s >= 0) close(s); s = -1; }
const char *plat_usb_speed(void) { return "simulated"; }
int plat_usb_poll(transport *o) {
    static uint64_t gone;
    if (s < 0) {
        if (moved && !gone) gone = plat_ms();
        if (gone && plat_ms() - gone < 1500) return USB_NONE; /* time to plug it back in */
        gone = 0;
        if ((s = dial(env("PHONE"))) < 0) return USB_NONE;
    }
    *o = (transport){ rd, wr };
    return USB_ATTACHED;
}

/* ---- fake installer ---- */
static struct { char url[256]; uint64_t size; volatile uint64_t done; volatile int err, stop, live; } T;
static int orig;
static int get(int k, const char *path, uint64_t a, uint64_t z, uint8_t *buf, uint8_t *ref) {
    char h[1024];
    int n = snprintf(h, sizeof h, "GET %s HTTP/1.1\r\nHost: 127.0.0.1\r\nRange: bytes=%llu-%llu\r\n\r\n", path, (unsigned long long)a, (unsigned long long)z);
    if (send(k, h, n, 0) != n) return -1;
    n = 0;
    do { if (n > 1000 || recv(k, h + n, 1, 0) != 1) return -1; h[++n] = 0; } while (!strstr(h, "\r\n\r\n"));
    if (strncmp(h, "HTTP/1.1 206", 12)) { printf("BUG: %s", h); return -1; }
    while (a <= z) {
        int w = z - a + 1 > 1 << 20 ? 1 << 20 : (int)(z - a + 1);
        int r = recv(k, buf, w, 0);
        if (r <= 0) return -1;
        if (pread(orig, ref, r, a) != r || memcmp(buf, ref, r)) { printf("BUG: wrong bytes near %llu\n", (unsigned long long)a); exit(2); }
        a += r;
        __sync_fetch_and_add(&T.done, r);
        if (T.stop) return -1;
    }
    return 0;
}
static volatile uint64_t cursor;
static void *dl(void *x) {
    (void)x;
    int port;
    char path[200];
    sscanf(T.url, "http://127.0.0.1:%d%199s", &port, path);
    uint8_t *b = malloc(1 << 20), *r = malloc(1 << 20);
    int k = dial(port);
    for (;;) {
        uint64_t a = __sync_fetch_and_add(&cursor, 16000003);
        if (a >= T.size || T.stop) break;
        uint64_t z = a + 16000002;
        if (z >= T.size) z = T.size - 1;
        if (get(k, path, a, z, b, r)) { if (!T.stop) T.err = 0x80991234; break; }
    }
    close(k); free(b); free(r);
    __sync_fetch_and_sub(&T.live, 1);
    return NULL;
}
int plat_install_url(const install_req *q, const char *url, int *task) {
    if (installed) return INSTALL_ALREADY;
    snprintf(T.url, sizeof T.url, "%s", url);
    T.size = q->size; T.done = 0; T.err = T.stop = 0; cursor = 0; T.live = 3; *task = 7;
    for (int i = 0; i < 3; i++) { pthread_t t; pthread_create(&t, NULL, dl, NULL); pthread_detach(t); }
    return 0;
}
int plat_install_file(const install_req *q, const char *path, int *task) {
    if (installed) return INSTALL_ALREADY;
    static uint8_t a[1 << 20], b[1 << 20];
    int f = open(path, O_RDONLY), n;
    uint64_t at = 0;
    while ((n = read(f, a, sizeof a)) > 0) {
        if (pread(orig, b, n, at) != n || memcmp(a, b, n)) { printf("BUG: copy differs\n"); exit(2); }
        at += n;
    }
    close(f);
    if (at != q->size) { printf("BUG: copy is %llu bytes\n", (unsigned long long)at); exit(2); }
    T.size = T.done = at; T.err = 0; *task = 8;
    return 0;
}
int plat_install_progress(int t, install_progress *p) { (void)t; p->done = T.done; p->total = T.size; p->error = T.err;
    if (env("REJECT") && T.done > T.size * 6 / 10) p->error = 0x80990077;
    return 0; }
void plat_install_cancel(int t) { (void)t; T.stop = 1; for (int i = 0; i < 100 && T.live; i++) usleep(20000); }
int plat_uninstall(const char *id) { printf("   uninstall %s\n", id); installed = 0; uninstalls++; return 0; }
const char *plat_copy_path(void) { return "/tmp/pkgbridge-copy.pkg"; }

int main(int c, char **a) { /* file expected-phase */
    static const char *nm[] = { "SEARCH", "SWITCHING", "OPEN_APP", "READY", "READING", "REPLACE", "COPYING", "INSTALLING", "DONE", "ERROR", "FATAL" };
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (c < 3 || (orig = open(a[1], O_RDONLY)) < 0) return 2;
    srand(env("SEED") + 1);
    drops = env("DROPS"); drop_at = 30000000; installed = env("INSTALLED");
    if (env("COPY")) core_input(IN_MODE);
    core_start();
    uint64_t t0 = plat_ms();
    int last = -1, worked = 0;
    view v;
    while (plat_ms() - t0 < 100000) {
        core_view(&v, NULL);
        if ((int)v.ph != last) {
            printf("   %5.1fs %s %s%s%s\n", (plat_ms() - t0) / 1000., nm[v.ph], v.ph > PH_READY ? v.title : "",
                   v.ph == PH_ERROR ? ": " : "", v.ph == PH_ERROR ? v.message : "");
            last = v.ph;
        }
        if (v.ph > PH_READY) worked = 1;
        if (v.ph == PH_REPLACE) core_input(env("SAY_NO") ? IN_CANCEL : IN_CONFIRM);
        if (worked && (v.ph == PH_DONE || v.ph == PH_ERROR || v.ph == PH_READY)) break;
        usleep(20000);
    }
    usleep(500000); /* let the last report reach the phone */
    int ok = !strcmp(nm[v.ph], a[2]) && uninstalls == env("UNINSTALLS") && drops == 0 && access(plat_copy_path(), F_OK);
    printf("%s (%s, %llu MB moved, %.1fs)\n", ok ? "PASS" : "FAIL", nm[v.ph], (unsigned long long)moved / 1000000, (plat_ms() - t0) / 1000.);
    return !ok;
}
