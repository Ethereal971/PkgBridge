#include "pkg.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

static void sfo_get(const uint8_t *s, uint32_t n, const char *key, char *out, size_t cap) {
    if (n < 20 || le32(s) != 0x46535000u) return;
    uint32_t keys = le32(s + 8), data = le32(s + 12), count = le32(s + 16);
    if (keys >= n || data >= n || count > (n - 20) / 16) return;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = s + 20 + i * 16;
        uint32_t k = keys + le16(e), len = le32(e + 4), off = le32(e + 12);
        if (k >= n || !memchr(s + k, 0, n - k) || strcmp((const char *)s + k, key)) continue;
        if (off > n - data || len > n - data - off) return;
        if (len > cap - 1) len = (uint32_t)cap - 1;
        memcpy(out, s + data + off, len);
        out[len] = 0;
        return;
    }
}

/* ---- block checksums: the first four bytes of each 64 KiB block's SHA-256 ---- */
#define BLOCK 65536u
static pthread_mutex_t sum_mtx = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *sums;
static uint64_t sum_count, sum_first, sum_end; /* block numbers */

static void sums_set(uint8_t *t, uint64_t count, uint64_t first, uint64_t end) {
    pthread_mutex_lock(&sum_mtx);
    free(sums);
    sums = t;
    sum_count = count;
    sum_first = first;
    sum_end = end < count ? end : count;
    pthread_mutex_unlock(&sum_mtx);
}
int pkg_can_verify(void) { return sums != NULL; }

static uint32_t sha256_head(const uint8_t *p, uint32_t n) { /* n is a multiple of 64 */
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,
        0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,
        0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,
        0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,
        0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,
        0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    uint8_t tail[64] = { 0x80 };
    uint64_t bits = (uint64_t)n * 8;
    for (int i = 0; i < 8; i++) tail[63 - i] = (uint8_t)(bits >> 8 * i);
#define ROR(x, k) ((x) >> (k) | (x) << (32 - (k)))
    for (uint32_t at = 0; at <= n; at += 64) {
        const uint8_t *b = at < n ? p + at : tail;
        uint32_t w[64], v[8];
        for (int i = 0; i < 16; i++) w[i] = be32(b + i * 4);
        for (int i = 16; i < 64; i++)
            w[i] = w[i - 16] + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3) +
                   (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10);
        memcpy(v, h, sizeof v);
        /* Rotating which slot plays which role avoids moving all eight each round. */
#define V(k) v[(k - i) & 7]
#define ROUND(k) { int i = k; uint32_t e = V(4), a = V(0); \
            uint32_t t = V(7) + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & V(5)) ^ (~e & V(6))) + K[r + k] + w[r + k]; \
            V(3) += t; \
            V(7) = t + (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & V(1)) ^ (a & V(2)) ^ (V(1) & V(2))); }
        for (int r = 0; r < 64; r += 8) { ROUND(0) ROUND(1) ROUND(2) ROUND(3) ROUND(4) ROUND(5) ROUND(6) ROUND(7) }
        for (int i = 0; i < 8; i++) h[i] += v[i];
    }
    return h[0];
}

int64_t pkg_verify(uint64_t off, const uint8_t *buf, uint32_t n) {
    int64_t bad = -1;
    uint32_t skip = (uint32_t)(-off & (BLOCK - 1));
    pthread_mutex_lock(&sum_mtx);
    for (; sums && bad < 0 && n >= BLOCK && skip <= n - BLOCK; skip += BLOCK) {
        uint64_t b = (off + skip) / BLOCK;
        if (b >= sum_first && b < sum_end && sha256_head(buf + skip, BLOCK) != be32(sums + b * 4)) bad = (int64_t)(off + skip);
    }
    pthread_mutex_unlock(&sum_mtx);
    return bad;
}

const char *pkg_inspect(pkg_read_fn rd, uint64_t file_size, pkg_info *o) {
    static const char *IO = "The phone stopped answering while the package was being read.";
    memset(o, 0, sizeof *o);
    sums_set(NULL, 0, 0, 0);
    uint8_t h[0x1000];
    if (file_size < 0x2000) return "This file is too small to be a PS4 package.";
    if (rd(0, h, sizeof h)) return IO;
    if (be32(h) != 0x7F434E54u) return "This file is not a PS4 package.";

    memcpy(o->content_id, h + 0x40, 36);
    if (strlen(o->content_id) != 36 || o->content_id[6] != '-') return "The package header is damaged.";
    memcpy(o->title_id, o->content_id + 7, 9);
    strcpy(o->title, o->title_id);

    o->size = be64(h + 0x430);
    if (o->size > file_size) return "This package is incomplete. Download it again on the phone.";

    uint32_t flags = be32(h + 0x78);
    o->is_patch = (flags & (0x00100000 | 0x40000000 | 0x41000000 | 0x60000000)) != 0;
    switch (be32(h + 0x74)) {
    case 0x1A: o->type = "PS4GD"; o->label = o->is_patch ? "Update" : "App"; o->is_app = !o->is_patch; break;
    case 0x1B: o->type = "PS4AC"; o->label = "Add-on"; break;
    case 0x1C: o->type = "PS4AL"; o->label = "Add-on licence"; break;
    case 0x1E: o->type = "PS4DP"; o->label = "Update"; o->is_patch = 1; break;
    default: return "This kind of package can't be installed.";
    }

    uint32_t count = be32(h + 0x10), table = be32(h + 0x18);
    if (count == 0 || count > 4096 || table > file_size) return "The package header is damaged.";
    uint8_t *t = malloc(count * 32);
    if (!t) return "Out of memory.";
    if (rd(table, t, count * 32)) { free(t); return IO; }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t id = be32(t + i * 32), off = be32(t + i * 32 + 16), len = be32(t + i * 32 + 20);
        int sfo = id == 0x1000, icon = id == 0x1200 && !o->icon, sha = id == 0x1002;
        if ((!sfo && !icon && !sha) || !len || len > (sfo ? 65536u : sha ? 32u << 20 : 8u << 20) || (uint64_t)off + len > file_size) continue;
        uint8_t *d = malloc(len);
        if (!d) continue;
        if (rd(off, d, len)) { free(d); free(t); free(o->icon); o->icon = NULL; return IO; }
        if (sfo) {
            sfo_get(d, len, "TITLE", o->title, sizeof o->title);
            sfo_get(d, len, o->is_patch ? "APP_VER" : "VERSION", o->version, sizeof o->version);
            free(d);
        } else if (sha) {
            /* Only the file-system image is covered; the header area is filled in later. */
            uint64_t from = be64(h + 0x410), size = be64(h + 0x418);
            sums_set(d, len / 4, from / BLOCK + (from % BLOCK != 0), (from + size) / BLOCK);
        } else {
            o->icon = d;
            o->icon_len = len;
        }
    }
    free(t);
    return NULL;
}
