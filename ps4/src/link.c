#include "link.h"
#include <pthread.h>
#include <string.h>

/* Bulk reads must ask for whole packets, or a full packet from the phone would
 * overflow the buffer. 16 KiB is a multiple of every USB packet size. */
#define UNIT 16384
#define DIRECT_MAX (128 * 1024)

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static transport tr;
static volatile int alive;
static uint32_t seq;
static uint8_t stage[UNIT];
static int spos, slen;

void link_init(void) { seq = (uint32_t)plat_ms() * 2654435761u; }
int link_alive(void) { return alive; }

static void drop_locked(void) {
    if (alive) plat_log("link: dropped");
    alive = 0;
    spos = slen = 0;
}
void link_drop(void) {
    pthread_mutex_lock(&mtx);
    drop_locked();
    pthread_mutex_unlock(&mtx);
}

static int write_all(const void *p, int n, int timeout) {
    const uint8_t *b = p;
    uint64_t end = plat_ms() + timeout;
    while (n > 0) {
        int r = tr.write(b, n, timeout);
        if (r < 0) return -1;
        b += r;
        n -= r;
        if (n > 0 && plat_ms() >= end) return -1;
    }
    return 0;
}

/* The timeout restarts whenever data arrives. */
static int read_all(void *p, uint32_t n, int timeout) {
    uint8_t *b = p;
    uint64_t end = plat_ms() + timeout;
    while (n > 0) {
        if (spos < slen) {
            uint32_t k = slen - spos < (int)n ? (uint32_t)(slen - spos) : n;
            memcpy(b, stage + spos, k);
            spos += k; b += k; n -= k;
            continue;
        }
        int r;
        if (n >= UNIT) {
            uint32_t want = n > DIRECT_MAX ? DIRECT_MAX : n / UNIT * UNIT;
            r = tr.read(b, want, 1000);
            if (r > 0) { b += r; n -= r; }
        } else {
            r = tr.read(stage, UNIT, 1000);
            if (r > 0) { spos = 0; slen = r; }
        }
        if (r < 0) return -1;
        if (r > 0) end = plat_ms() + timeout;
        else if (plat_ms() >= end) return -1;
    }
    return 0;
}

static int transact(uint32_t cmd, uint32_t length, uint64_t off, uint64_t arg, void *out, uint32_t cap) {
    pb_res res;
    pb_req req = { PB_REQ_MAGIC, cmd, ++seq, length, off, arg };
    if (write_all(&req, sizeof req, 3000)) return LINK_DEAD;
    if (read_all(&res, sizeof res, 10000)) return LINK_DEAD;
    if (res.magic != PB_RES_MAGIC || res.seq != req.seq || res.cmd != cmd || res.length > cap) {
        plat_log("link: bad response (magic %08x cmd %u len %llu)", res.magic, res.cmd,
                 (unsigned long long)res.length);
        return LINK_DEAD;
    }
    /* A successful answer must fill the caller's buffer exactly. */
    if (res.status >= 0 && res.length != cap) return LINK_DEAD;
    if (res.length && read_all(out, (uint32_t)res.length, 10000)) return LINK_DEAD;
    return res.status;
}

static int call(uint32_t cmd, uint32_t length, uint64_t off, uint64_t arg, void *out, uint32_t cap) {
    pthread_mutex_lock(&mtx);
    int r = LINK_DEAD;
    if (alive) {
        r = transact(cmd, length, off, arg, out, cap);
        if (r == LINK_DEAD) drop_locked();
    }
    pthread_mutex_unlock(&mtx);
    return r;
}

/* The phone may still be flushing the answer to a request from before a hiccup,
 * so skip bytes until our own hello comes back. */
static int hello_locked(pb_hello *h) {
    pb_req req = { PB_REQ_MAGIC, PB_HELLO, ++seq, 0, 0, PB_VERSION };
    pb_res res;
    spos = slen = 0;
    if (write_all(&req, sizeof req, 1000)) return -1;
    if (read_all(&res, sizeof res, 1500)) return -1;
    for (uint32_t skipped = 0; skipped < 8u * 1024 * 1024; skipped++) {
        if (res.magic == PB_RES_MAGIC && res.cmd == PB_HELLO && res.seq == req.seq) {
            if (res.length != sizeof *h || read_all(h, sizeof *h, 1500)) return -1;
            h->device[sizeof h->device - 1] = 0;
            return h->version == PB_VERSION ? 0 : -2;
        }
        memmove(&res, (uint8_t *)&res + 1, sizeof res - 1);
        if (read_all((uint8_t *)&res + sizeof res - 1, 1, 1500)) return -1;
    }
    return -1;
}

int link_open(const transport *t, pb_hello *h) {
    pthread_mutex_lock(&mtx);
    tr = *t;
    int r = hello_locked(h);
    alive = r == 0;
    pthread_mutex_unlock(&mtx);
    return r;
}

int link_status(pb_status *o) {
    int r = call(PB_STATUS, 0, 0, 0, o, sizeof *o);
    o->name[sizeof o->name - 1] = 0;
    return r;
}
int link_read(uint32_t item, uint64_t off, void *buf, uint32_t len) {
    return call(PB_READ, len, off, item, buf, len);
}
int link_report(uint32_t item, int state, uint64_t done, int32_t err) {
    return call(PB_REPORT, state, done, item | (uint64_t)(uint32_t)err << 32, NULL, 0);
}
