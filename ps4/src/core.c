#include "core.h"
#include "httpd.h"
#include "link.h"
#include "pkg.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static view V;
static unsigned pending;

#define LOCKED(...) do { pthread_mutex_lock(&mtx); __VA_ARGS__; pthread_mutex_unlock(&mtx); } while (0)

void core_input(input in) {
    pthread_mutex_lock(&mtx);
    if (in == IN_MODE) {
        if (V.ph <= PH_READY || V.ph == PH_DONE || V.ph == PH_ERROR) V.copy_mode = !V.copy_mode;
    } else {
        pending |= in;
    }
    pthread_mutex_unlock(&mtx);
}
static unsigned take_input(void) {
    unsigned p;
    LOCKED(p = pending; pending = 0);
    return p;
}
void core_view(view *v, uint8_t **icon_out) {
    pthread_mutex_lock(&mtx);
    *v = V;
    if (icon_out) {
        *icon_out = V.icon_png ? malloc(V.icon_len) : NULL;
        if (*icon_out) memcpy(*icon_out, V.icon_png, V.icon_len);
    }
    pthread_mutex_unlock(&mtx);
}
static void set_phase(phase p) { LOCKED(V.ph = p; pending = 0); }
void core_fatal(const char *msg) {
    LOCKED(V.ph = PH_FATAL; snprintf(V.message, sizeof V.message, "%s", msg));
}

/* Keeps the USB link up. Called from every wait loop, so a cable that is pulled
 * during an install and plugged back in resumes by itself. */
static void service_link(int idle) {
    static uint64_t next;
    static int hello_fails;
    if (link_alive() || plat_ms() < next) return;
    transport t;
    pb_hello h;
    int st = plat_usb_poll(&t);
    phase shown = PH_SEARCH;
    if (st == USB_ATTACHED) {
        int r = link_open(&t, &h);
        if (r == 0) {
            hello_fails = 0;
            plat_log("link: connected to %s (%s)", h.device, plat_usb_speed());
            LOCKED(V.connected = 1; if (idle) V.ph = PH_READY;
                   snprintf(V.phone, sizeof V.phone, "%s", h.device);
                   snprintf(V.speed, sizeof V.speed, "%s", plat_usb_speed()));
            return;
        }
        if (r == -2) {
            core_fatal("The phone app is a different version. Install matching versions of both apps.");
            return;
        }
        shown = PH_OPEN_APP;
        if (++hello_fails % 20 == 0) plat_usb_close(); /* start over in case the pipe is stuck */
    } else if (st == USB_SWITCHING) {
        shown = PH_SWITCHING;
    }
    LOCKED(V.connected = 0; if (idle) V.ph = shown);
    next = plat_ms() + 500;
}

/* ---- package source ---- */
static uint32_t cur_item, last_item;
static int last_result;
static int src_read(uint64_t off, void *buf, uint32_t n) {
    uint8_t *b = buf;
    while (n) {
        uint32_t k = n > PB_MAX_READ ? PB_MAX_READ : n;
        if (link_read(cur_item, off, b, k) < 0) return -1;
        off += k; b += k; n -= k;
    }
    return 0;
}

/* Average speed over the last few seconds. */
static struct { uint64_t t[16], b[16]; int n; } meter;
static void meter_add(uint64_t bytes) {
    uint64_t now = plat_ms();
    if (meter.n && now - meter.t[(meter.n - 1) & 15] < 400) return;
    meter.t[meter.n & 15] = now;
    meter.b[meter.n & 15] = bytes;
    meter.n++;
}
static uint64_t meter_rate(void) {
    if (meter.n < 2) return 0;
    int a = meter.n > 16 ? meter.n & 15 : 0, z = (meter.n - 1) & 15;
    uint64_t dt = meter.t[z] - meter.t[a];
    return dt && meter.b[z] > meter.b[a] ? (meter.b[z] - meter.b[a]) * 1000 / dt : 0;
}
static void show_progress(uint64_t done, uint64_t total) {
    meter_add(done);
    LOCKED(V.done = done; if (total) V.size = total; V.rate = meter_rate());
}

#define ERR_CHECKSUM ((int32_t)0x80990077) /* a block didn't match the package's own list */
static const char *explain(int32_t err, int copy) {
    static char m[200];
    read_health h = httpd_health();
    if (h.damaged) {
        snprintf(m, sizeof m, "The file on the phone is damaged, starting %d%% of the way in. Get a fresh copy of it, then send that one.",
                 V.size ? (int)(h.first_damaged * 100 / V.size) : 0);
        return m;
    }
    if (err == ERR_CHECKSUM)
        return pkg_can_verify() ? "The PS4 rejected part of this package, but it matches the copy on the phone. Restart the PS4 and try again."
                                : "Part of this package is damaged. Get a fresh copy of it, then send that one.";
    return copy ? "The PS4 couldn't install this package."
                : "The PS4 couldn't stream this package. Switch to Copy first and send it again.";
}

static void finish(int report, int32_t err, const char *msg) {
    read_health h = httpd_health();
    plat_log("check: %s, %u repaired, %u damaged", pkg_can_verify() ? "on" : "no list in package", h.repaired, h.damaged);
    plat_log("item %08x: finished %d err %08x %s", cur_item, report, (unsigned)err, msg ? msg : "");
    last_item = cur_item;
    last_result = report;
    uint64_t end = plat_ms() + 8000; /* try to tell the phone even if the cable is loose */
    while (link_report(cur_item, report, report == PB_REP_DONE ? V.size : V.done, err) == LINK_DEAD && plat_ms() < end) {
        service_link(0);
        plat_sleep(100);
    }
    LOCKED(pending = 0;
           if (report == PB_REP_CANCELLED) V.ph = PH_READY;
           else {
               V.ph = report == PB_REP_DONE ? PH_DONE : PH_ERROR;
               snprintf(V.message, sizeof V.message, "%s", msg ? msg : "");
               if (err) snprintf(V.detail, sizeof V.detail, "Error 0x%08X", (unsigned)err);
               else V.detail[0] = 0;
           });
}

/* 0 = copied, 1 = cancelled, -1 = failed (message shown) */
static int copy_to_disk(uint64_t size) {
    const char *path = plat_copy_path();
    uint8_t *buf = malloc(PB_MAX_READ);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666), result = -1;
    const char *msg = "Couldn't create a temporary file on the PS4.";
    int32_t err = errno;
    uint64_t off = 0, last_report = 0, gave_up = 0;
    set_phase(PH_COPYING);
    while (buf && fd >= 0 && off < size) {
        uint32_t n = size - off > PB_MAX_READ ? PB_MAX_READ : (uint32_t)(size - off);
        int r = checked_read(cur_item, off, buf, n);
        if (take_input() & IN_CANCEL) { result = 1; break; }
        if (r == LINK_DEAD) {
            if (!gave_up) gave_up = plat_ms() + 120000;
            if (plat_ms() > gave_up) { msg = "The phone was disconnected."; err = 0; break; }
            service_link(0);
            plat_sleep(100);
            continue;
        }
        gave_up = 0;
        if (r < 0) { msg = "The phone can't read this file any more."; err = r; break; }
        uint32_t w = 0;
        while (w < n) {
            ssize_t k = write(fd, buf + w, n - w);
            if (k <= 0) break;
            w += k;
        }
        if (w < n) { msg = "Not enough free space on the PS4 to copy this package."; err = errno; break; }
        off += n;
        show_progress(off, size);
        if (plat_ms() - last_report > 500) {
            last_report = plat_ms();
            plat_keep_awake();
            if (link_report(cur_item, PB_REP_ACTIVE, off, 0) == PB_CANCEL_REQUESTED) { result = 1; break; }
        }
    }
    if (buf && fd >= 0 && off == size) result = 0;
    if (fd >= 0) close(fd);
    free(buf);
    if (result) unlink(path);
    if (result < 0) finish(PB_REP_FAILED, err, msg);
    return result;
}

static void run_item(const pb_status *offer) {
    static pkg_info info; /* kept: the installer reads its strings */
    char url[128];
    int copy;

    cur_item = offer->item_id;
    meter.n = 0;
    httpd_reset_health();
    plat_log("item %08x: %s (%llu bytes)", cur_item, offer->name, (unsigned long long)offer->size);
    LOCKED(V.ph = PH_READING; V.done = V.rate = 0; V.size = offer->size; V.queued = offer->queued; pending = 0;
           V.content_id[0] = V.version[0] = V.label[0] = V.detail[0] = V.message[0] = 0;
           snprintf(V.title, sizeof V.title, "%.127s", offer->name);
           free(V.icon_png); V.icon_png = NULL; V.icon_gen++; copy = V.copy_mode);

    const char *bad = pkg_inspect(src_read, offer->size, &info);
    plat_log("item: inspected: %s", bad ? bad : info.content_id);
    if (bad) { finish(PB_REP_FAILED, 0, bad); return; }
    LOCKED(snprintf(V.title, sizeof V.title, "%s", info.title);
           snprintf(V.content_id, sizeof V.content_id, "%s", info.content_id);
           snprintf(V.label, sizeof V.label, "%s", info.label);
           snprintf(V.version, sizeof V.version, "%s", info.version);
           V.icon_png = info.icon; V.icon_len = info.icon_len; V.icon_gen++);
    info.icon = NULL;

    plat_log("item: type %s patch %d cover %u bytes, %s", info.type, info.is_patch, info.icon_len, copy ? "copy first" : "stream");
    install_req rq = { info.content_id, info.title, info.type, info.size, info.is_patch };
    if (copy) {
        int r = copy_to_disk(offer->size);
        if (r > 0) finish(PB_REP_CANCELLED, 0, NULL);
        if (r) return;
        meter.n = 0;
        LOCKED(V.done = V.rate = 0);
    } else {
        httpd_serve(cur_item, offer->size, url, sizeof url);
    }

    int task = -1, ret, replaced = 0;
    for (;;) {
        ret = copy ? plat_install_file(&rq, plat_copy_path(), &task) : plat_install_url(&rq, url, &task);
        if (ret != INSTALL_ALREADY) break;
        /* Only a full app may be swapped out. Uninstalling for an update or an
         * add-on would take the app it belongs to with it. */
        if (!info.is_app || replaced) {
            finish(PB_REP_FAILED, 0, "This package is already installed, or already in the PS4's download list.");
            goto cleanup;
        }
        set_phase(PH_REPLACE);
        unsigned in = 0;
        while (!(in & (IN_CONFIRM | IN_CANCEL))) {
            service_link(0);
            plat_sleep(50);
            in = take_input();
            static uint64_t t;
            if (plat_ms() - t > 500) {
                t = plat_ms();
                if (link_report(cur_item, PB_REP_ACTIVE, 0, 0) == PB_CANCEL_REQUESTED) in = IN_CANCEL;
            }
        }
        if (in & IN_CANCEL) { finish(PB_REP_CANCELLED, 0, NULL); goto cleanup; }
        ret = plat_uninstall(info.title_id);
        if (ret) { finish(PB_REP_FAILED, ret, "The PS4 wouldn't remove the installed copy. Delete it from the home screen, then try again."); goto cleanup; }
        replaced = 1;
    }
    if (ret) { finish(PB_REP_FAILED, ret, "The PS4 refused to start this install."); goto cleanup; }

    plat_log("item: install task %d running", task);
    set_phase(PH_INSTALLING);
    uint64_t err_since = 0;
    for (;;) {
        install_progress p = { 0, 0, 0 };
        service_link(0);
        plat_keep_awake();
        ret = plat_install_progress(task, &p);
        if (ret) { finish(PB_REP_FAILED, ret, "The PS4 stopped this install."); break; }
        show_progress(p.done, p.total);
        if (p.total && p.done >= p.total) { finish(PB_REP_DONE, 0, NULL); break; }
        if (!copy && httpd_lost()) {
            plat_install_cancel(task);
            finish(PB_REP_FAILED, 0, "The phone was disconnected or its file was moved.");
            break;
        }
        if (p.error) {
            if (!err_since) err_since = plat_ms();
            if (p.done || plat_ms() - err_since > 10000) {
                plat_install_cancel(task);
                plat_log("install: stopped at %llu of %llu", (unsigned long long)p.done, (unsigned long long)p.total);
                finish(PB_REP_FAILED, p.error, explain(p.error, copy));
                break;
            }
        } else err_since = 0;
        int peer = link_report(cur_item, PB_REP_ACTIVE, p.done, 0);
        if ((take_input() & IN_CANCEL) || peer == PB_CANCEL_REQUESTED) {
            httpd_stop_serving();
            plat_install_cancel(task);
            finish(PB_REP_CANCELLED, 0, NULL);
            break;
        }
        plat_sleep(400);
    }
cleanup:
    httpd_stop_serving();
    if (copy) unlink(plat_copy_path());
}

static void *worker(void *arg) {
    (void)arg;
    link_init();
    if (httpd_start() < 0) { core_fatal("Couldn't start the internal file server."); return NULL; }
    for (;;) {
        int fatal, resting;
        LOCKED(fatal = V.ph == PH_FATAL; resting = V.ph == PH_DONE || V.ph == PH_ERROR);
        if (fatal) return NULL;
        service_link(!resting);
        if (take_input() && resting) LOCKED(V.ph = V.connected ? PH_READY : PH_SEARCH);
        pb_status s;
        if (link_alive()) {
            int r = link_status(&s);
            if (r == LINK_DEAD) LOCKED(V.connected = 0; if (!resting) V.ph = PH_SEARCH);
            else if (r >= 0 && s.offering) {
                /* Offered again: the phone missed our verdict. Repeat it, don't reinstall. */
                if (last_result && s.item_id == last_item) link_report(last_item, last_result, s.size, 0);
                else run_item(&s);
            }
        }
        plat_sleep(300);
    }
}

void core_start(void) {
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024);
    if (pthread_create(&t, &at, worker, NULL)) core_fatal("Couldn't start.");
}
