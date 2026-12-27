#include "httpd.h"
#include "link.h"
#include "pkg.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

/* The installer hangs up whenever it has what it wants. Writing to a closed
 * connection must come back as an error, not as a signal that ends the app.
 * (The PS4 SDK's own MSG_NOSIGNAL has the Linux value, hence the numbers.) */
#ifdef __FreeBSD__
#define NOSIGNAL 0x20000
#else
#define NOSIGNAL MSG_NOSIGNAL
#endif

#define CHUNK (512 * 1024)
#define RECONNECT_MS 120000 /* how long a pulled cable may stay out */

static int port = -1, lsock = -1;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t item;
static uint64_t size, token;
static volatile int lost;
static volatile uint32_t generation;

int httpd_lost(void) { return lost; }

static read_health health;
read_health httpd_health(void) { return health; }
void httpd_reset_health(void) { memset(&health, 0, sizeof health); }

int checked_read(uint32_t id, uint64_t off, void *buf, uint32_t n) {
    int r = link_read(id, off, buf, n);
    int64_t bad = r < 0 ? -1 : pkg_verify(off, buf, n), still;
    if (bad < 0) return r;
    plat_log("check: block at %lld differs, reading again", (long long)bad);
    r = link_read(id, off, buf, n);
    if (r < 0) return r;
    still = pkg_verify(off, buf, n);
    pthread_mutex_lock(&mtx);
    if (still < 0) health.repaired++;
    else if (!health.damaged++ || (uint64_t)still < health.first_damaged) health.first_damaged = still;
    pthread_mutex_unlock(&mtx);
    plat_log("check: %s", still < 0 ? "second read is good" : "same again, so the file on the phone is damaged");
    return r;
}

void httpd_serve(uint32_t id, uint64_t sz, char *url, int cap) {
    pthread_mutex_lock(&mtx);
    generation++;
    item = id;
    size = sz;
    lost = 0;
    token = (plat_ms() * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)id << 17) ^ (uintptr_t)url;
    snprintf(url, cap, "http://127.0.0.1:%d/%016llx.pkg", port, (unsigned long long)token);
    pthread_mutex_unlock(&mtx);
}
void httpd_stop_serving(void) {
    pthread_mutex_lock(&mtx);
    generation++;
    size = 0;
    pthread_mutex_unlock(&mtx);
}

static int send_all(int s, const void *p, size_t n) {
    const char *b = p;
    while (n) {
        ssize_t r = send(s, b, n, NOSIGNAL);
        if (r <= 0) return -1;
        b += r;
        n -= r;
    }
    return 0;
}

/* Reads from the phone, riding out a disconnect if the cable comes back. */
static int fetch(uint32_t gen, uint32_t id, uint64_t off, uint8_t *buf, uint32_t n) {
    uint64_t give_up = plat_ms() + RECONNECT_MS;
    while (gen == generation) {
        int r = checked_read(id, off, buf, n);
        if (r >= 0) return 0;
        if (r != LINK_DEAD) {
            plat_log("http: phone refused read at %llu (%d)", (unsigned long long)off, r);
            lost = 1;
            return -1;
        }
        if (plat_ms() > give_up) { lost = 1; return -1; }
        plat_sleep(250);
    }
    return -1;
}

static int handle(int s, char *req, uint8_t *buf) {
    char method[8] = "", path[128] = "", want[64], hdr[512];
    sscanf(req, "%7s %127s", method, path);
    pthread_mutex_lock(&mtx);
    uint32_t id = item, gen = generation;
    uint64_t total = size;
    snprintf(want, sizeof want, "/%016llx.pkg", (unsigned long long)token);
    pthread_mutex_unlock(&mtx);

    int head = !strcmp(method, "HEAD");
    if (!total || strncmp(path, want, strlen(want)) || (!head && strcmp(method, "GET"))) {
        static const char nf[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(s, nf, sizeof nf - 1);
        return -1;
    }

    uint64_t from = 0, to = total - 1;
    int partial = 0, bad = 0;
    for (char *l = strstr(req, "\r\n"); l; l = strstr(l + 2, "\r\n")) {
        if (strncasecmp(l + 2, "Range:", 6)) continue;
        char *p = l + 8;
        while (*p == ' ') p++;
        if (strncasecmp(p, "bytes=", 6)) break;
        p += 6;
        partial = 1;
        if (*p == '-') { /* last N bytes */
            uint64_t n = strtoull(p + 1, NULL, 10);
            from = n >= total ? 0 : total - n;
            bad = n == 0;
        } else {
            char *e;
            from = strtoull(p, &e, 10);
            if (*e == '-' && e[1] >= '0' && e[1] <= '9') to = strtoull(e + 1, NULL, 10);
            if (to >= total) to = total - 1;
            bad = from > to;
        }
        break;
    }
    plat_log("http: %s %llu-%llu%s", method, (unsigned long long)from, (unsigned long long)to, partial ? "" : " (whole file)");
    if (bad) {
        int n = snprintf(hdr, sizeof hdr, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%llu\r\n"
                         "Content-Length: 0\r\n\r\n", (unsigned long long)total);
        return send_all(s, hdr, n);
    }

    int n = snprintf(hdr, sizeof hdr, "HTTP/1.1 %s\r\nContent-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\n"
                     "Content-Length: %llu\r\n", partial ? "206 Partial Content" : "200 OK",
                     (unsigned long long)(to - from + 1));
    if (partial)
        n += snprintf(hdr + n, sizeof hdr - n, "Content-Range: bytes %llu-%llu/%llu\r\n", (unsigned long long)from,
                      (unsigned long long)to, (unsigned long long)total);
    n += snprintf(hdr + n, sizeof hdr - n, "Connection: keep-alive\r\n\r\n");
    if (send_all(s, hdr, n)) return -1;
    if (head) return 0;

    while (from <= to) {
        uint32_t k = CHUNK - (uint32_t)(from % CHUNK); /* stay aligned so whole blocks can be checked */
        if (k > to - from + 1) k = (uint32_t)(to - from + 1);
        if (fetch(gen, id, from, buf, k) || send_all(s, buf, k)) return -1;
        from += k;
    }
    return 0;
}

static void *client(void *arg) {
    int s = (int)(intptr_t)arg, n = 0;
#ifdef __FreeBSD__
    int on = 1;
    setsockopt(s, SOL_SOCKET, 0x0800 /* SO_NOSIGPIPE */, &on, sizeof on);
#endif
    char *req = malloc(8193);
    uint8_t *buf = malloc(CHUNK);
    while (req && buf) {
        char *end;
        req[n] = 0;
        while (!(end = strstr(req, "\r\n\r\n"))) {
            ssize_t r = n < 8192 ? recv(s, req + n, 8192 - n, 0) : 0;
            if (r <= 0) goto out;
            n += r;
            req[n] = 0;
        }
        end[2] = 0; /* keep the last header's CRLF, end the string there */
        if (handle(s, req, buf)) break;
        int used = (int)(end - req) + 4;
        memmove(req, req + used, n - used);
        n -= used;
    }
out:
    free(req);
    free(buf);
    close(s);
    return NULL;
}

static void *acceptor(void *arg) {
    (void)arg;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 256 * 1024);
    for (;;) {
        int s = accept(lsock, NULL, NULL);
        if (s < 0) { plat_sleep(100); continue; }
        pthread_t t;
        if (pthread_create(&t, &at, client, (void *)(intptr_t)s)) close(s);
    }
    return NULL;
}

int httpd_start(void) {
    for (int p = 9045; p < 9065; p++) {
        struct sockaddr_in a;
        int one = 1;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(p);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        lsock = socket(AF_INET, SOCK_STREAM, 0);
        if (lsock < 0) return -1;
        setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (!bind(lsock, (struct sockaddr *)&a, sizeof a) && !listen(lsock, 8)) {
            pthread_t t;
            port = p;
            return pthread_create(&t, NULL, acceptor, NULL) ? -1 : port;
        }
        close(lsock);
    }
    return -1;
}
