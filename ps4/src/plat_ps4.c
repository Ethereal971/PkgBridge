/* The PS4 side of platform.h: USB host, package installer, clock, log. */
#include "platform.h"
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <orbis/Bgft.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/_types/libusb.h>
#include <orbis/libkernel.h>
#include <pthread.h>

/* ---- clock and log ---- */
uint64_t plat_ms(void) { return sceKernelGetProcessTime() / 1000; }
void plat_sleep(int ms) { sceKernelUsleep(ms * 1000); }
void plat_keep_awake(void) { sceSystemServicePowerTick(); }

#define DIR_PATH "/data/pkgbridge"
void plat_log(const char *fmt, ...) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static int fd = -1;
    char b[512];
    int n = snprintf(b, sizeof b, "[%9.3f] ", plat_ms() / 1000.0);
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(b + n, sizeof b - n - 1, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof b - 2) n = sizeof b - 2;
    b[n++] = '\n';
    pthread_mutex_lock(&m);
    if (fd < 0) {
        mkdir(DIR_PATH, 0777);
        rename(DIR_PATH "/log.txt", DIR_PATH "/log-previous.txt"); /* a crash report survives one restart */
        fd = open(DIR_PATH "/log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    }
    if (fd >= 0) { write(fd, b, n); fsync(fd); }
    pthread_mutex_unlock(&m);
}

/* ---- USB: Android Open Accessory host ----
 * https://source.android.com/docs/core/interaction/accessories/aoa */
int32_t sceUsbdInit(void);
int32_t sceUsbdGetDeviceList(libusb_device ***);
int32_t sceUsbdFreeDeviceList(libusb_device **);
int32_t sceUsbdGetDeviceDescriptor(libusb_device *, struct libusb_device_descriptor *);
int32_t sceUsbdGetDeviceSpeed(libusb_device *);
uint8_t sceUsbdGetBusNumber(libusb_device *);
uint8_t sceUsbdGetDeviceAddress(libusb_device *);
int32_t sceUsbdOpen(libusb_device *, libusb_device_handle **);
void sceUsbdClose(libusb_device_handle *);
int32_t sceUsbdGetConfiguration(libusb_device_handle *, int32_t *);
int32_t sceUsbdSetConfiguration(libusb_device_handle *, int32_t);
int32_t sceUsbdClaimInterface(libusb_device_handle *, int32_t);
int32_t sceUsbdReleaseInterface(libusb_device_handle *, int32_t);
int32_t sceUsbdControlTransfer(libusb_device_handle *, uint8_t, uint8_t, uint16_t, uint16_t, unsigned char *, uint16_t, uint32_t);
int32_t sceUsbdBulkTransfer(libusb_device_handle *, unsigned char, unsigned char *, int32_t, int32_t *, uint32_t);

static libusb_device_handle *dev;
static int iface, ep_in, ep_out, speed;

const char *plat_usb_speed(void) {
    return speed >= 4 ? "USB 3 SuperSpeed" : speed == 3 ? "USB 2.0" : speed > 0 ? "USB 1.1" : "USB";
}

#define USBD_TIMEOUT 0x80240007u /* seen in a real console's log */
static int bulk(int ep, uint8_t *b, int n, int timeout) {
    int32_t got = 0;
    if (!dev) return -1;
    int32_t r = sceUsbdBulkTransfer(dev, ep, b, n, &got, timeout);
    if (r >= 0 || got > 0) return got;
    if ((uint32_t)r == USBD_TIMEOUT) return 0;
    plat_log("usb: endpoint %02x failed: %08x", ep, (unsigned)r);
    return -1;
}
static int bulk_in(uint8_t *b, int n, int t) { return bulk(ep_in, b, n, t); }
static int bulk_out(const uint8_t *b, int n, int t) { return bulk(ep_out, (uint8_t *)b, n, t); }

void plat_usb_close(void) {
    if (!dev) return;
    sceUsbdReleaseInterface(dev, iface);
    sceUsbdClose(dev);
    dev = NULL;
}

/* Reads the raw configuration descriptor rather than relying on library structs. */
static int read_config(libusb_device_handle *h, uint8_t *buf, int cap) {
    int n = sceUsbdControlTransfer(h, 0x80, 6, 2 << 8, 0, buf, 9, 1000);
    if (n < 9) return n < 0 ? n : -1;
    int total = buf[2] | buf[3] << 8;
    return sceUsbdControlTransfer(h, 0x80, 6, 2 << 8, 0, buf, total > cap ? cap : total, 1000);
}

static int attach(libusb_device *d, uint16_t pid) {
    uint8_t c[1024];
    libusb_device_handle *h = NULL;
    int32_t r = sceUsbdOpen(d, &h);
    if (r < 0 || !h) { plat_log("usb: open accessory failed: %08x", (unsigned)r); return USB_FAILED; }
    int n = read_config(h, c, sizeof c), cur = -1, cfg = n >= 9 ? c[5] : 1;
    ep_in = ep_out = 0;
    /* The accessory interface is always the first one; adb, if on, comes second. */
    for (int i = 0; i + 1 < n && c[i] >= 2; i += c[i]) {
        if (c[i + 1] == 4 && i + 8 < n) {
            if (ep_in && ep_out) break;
            cur = c[i + 2];
            ep_in = ep_out = 0;
        } else if (c[i + 1] == 5 && i + 3 < n && cur >= 0 && (c[i + 3] & 3) == 2) {
            if (c[i + 2] & 0x80) { if (!ep_in) ep_in = c[i + 2]; }
            else if (!ep_out) ep_out = c[i + 2];
        }
    }
    if (!ep_in || !ep_out) { plat_log("usb: no bulk endpoints (config %d bytes)", n); goto fail; }
    int32_t active = 0;
    if (sceUsbdGetConfiguration(h, &active) < 0 || !active) sceUsbdSetConfiguration(h, cfg);
    r = sceUsbdClaimInterface(h, cur);
    if (r < 0) { plat_log("usb: claim failed: %08x", (unsigned)r); goto fail; }
    dev = h;
    iface = cur;
    speed = sceUsbdGetDeviceSpeed(d);
    plat_log("usb: accessory %04x ready, in %02x out %02x speed %d", pid, ep_in, ep_out, speed);
    return USB_ATTACHED;
fail:
    sceUsbdClose(h);
    return USB_FAILED;
}

/* Asks one device to become an accessory. 1 = switching, 0 = not a phone, -1 = try again. */
static int try_switch(libusb_device *d) {
    static const char *id[] = { "PkgBridge", "PS4", "Install packages over USB", "1.0", "", "0001" };
    uint8_t c[1024], v[2] = { 0, 0 };
    libusb_device_handle *h = NULL;
    int32_t r = sceUsbdOpen(d, &h);
    if (r < 0 || !h) { plat_log("usb: open failed: %08x", (unsigned)r); return -1; }
    int n = read_config(h, c, sizeof c), result = 0;
    for (int i = 0; i + 1 < n && c[i] >= 2; i += c[i])
        if (c[i + 1] == 4 && i + 5 < n && (c[i + 5] == 3 || c[i + 5] == 8)) goto out; /* keyboard, pad, drive */
    r = sceUsbdControlTransfer(h, 0xC0, 51, 0, 0, v, 2, 1000);
    plat_log("usb: accessory protocol reply %d, version %d", r, v[0] | v[1] << 8);
    if (r != 2 || !(v[0] | v[1])) goto out;
    result = -1;
    for (int i = 0; i < 6; i++) {
        r = sceUsbdControlTransfer(h, 0x40, 52, 0, i, (unsigned char *)id[i], strlen(id[i]) + 1, 1000);
        if (r < 0) { plat_log("usb: string %d failed: %08x", i, (unsigned)r); goto out; }
    }
    r = sceUsbdControlTransfer(h, 0x40, 53, 0, 0, NULL, 0, 1000);
    plat_log("usb: start accessory: %08x", (unsigned)r);
    if (r >= 0) result = 1;
out:
    sceUsbdClose(h);
    return result;
}

int plat_usb_poll(transport *out) {
    static int ready, last_count = -1;
    static struct { uint32_t key; int tries; uint64_t next; } seen[16];
    static uint64_t switching_until;

    if (dev) { /* still open from last time; the link just needs a new handshake */
        static int reused;
        libusb_device **l = NULL;
        int n = sceUsbdGetDeviceList(&l), present = 0;
        for (int i = 0; i < n; i++) {
            struct libusb_device_descriptor dd;
            if (!sceUsbdGetDeviceDescriptor(l[i], &dd) && dd.idVendor == 0x18D1 && (dd.idProduct & 0xFFF8) == 0x2D00)
                present = 1;
        }
        if (n >= 0) sceUsbdFreeDeviceList(l);
        if (present && ++reused % 8) { *out = (transport){ bulk_in, bulk_out }; return USB_ATTACHED; }
        plat_usb_close();
    }
    if (!ready) {
        int32_t r = sceUsbdInit();
        plat_log("usb: init %08x", (unsigned)r);
        if (r < 0) return USB_FAILED;
        ready = 1;
    }

    libusb_device **list = NULL;
    int n = sceUsbdGetDeviceList(&list), result = USB_NONE;
    if (n != last_count) { plat_log("usb: %d device(s)", n); last_count = n; }
    if (n < 0) return USB_FAILED;

    for (int pass = 0; pass < 2 && result == USB_NONE; pass++) {
        for (int i = 0; i < n && result == USB_NONE; i++) {
            struct libusb_device_descriptor dd;
            if (sceUsbdGetDeviceDescriptor(list[i], &dd) < 0) continue;
            int accessory = dd.idVendor == 0x18D1 && (dd.idProduct & 0xFFFE) == 0x2D00;
            if (!pass) {
                if (accessory) result = attach(list[i], dd.idProduct);
                continue;
            }
            /* Leave hubs, single-purpose devices and Sony's own hardware alone. */
            if (accessory || dd.bDeviceClass == 9 || dd.bDeviceClass == 3 || dd.bDeviceClass == 8 ||
                dd.bDeviceClass == 0xE0 || dd.idVendor == 0x054C) continue;
            uint32_t key = (uint32_t)dd.idVendor << 16 ^ dd.idProduct ^ sceUsbdGetBusNumber(list[i]) << 24 ^
                           sceUsbdGetDeviceAddress(list[i]) << 8;
            int s = -1, spare = 0;
            for (int k = 0; k < 16; k++) {
                if (seen[k].key == key) s = k;
                if (seen[k].next < seen[spare].next) spare = k;
            }
            if (s < 0) {
                s = spare;
                seen[s].key = key;
                seen[s].tries = 0;
                seen[s].next = 0;
                plat_log("usb: found %04x:%04x class %02x", dd.idVendor, dd.idProduct, dd.bDeviceClass);
            }
            if (plat_ms() < seen[s].next) continue;
            int r = try_switch(list[i]);
            seen[s].tries++;
            /* Not a phone: check again only now and then. Phone: a few quick retries. */
            seen[s].next = plat_ms() + (r == 0 ? 15000 : seen[s].tries < 5 ? 3000 : 10000);
            if (r == 1) { result = USB_SWITCHING; switching_until = plat_ms() + 5000; }
        }
    }
    sceUsbdFreeDeviceList(list);
    if (result == USB_ATTACHED) *out = (transport){ bulk_in, bulk_out };
    if (result == USB_NONE && plat_ms() < switching_until) result = USB_SWITCHING;
    return result;
}

/* ---- installer ----
 * The SDK header declares the sizes below as 32-bit; on the console they are
 * 64-bit, which matters for every package over 4 GB. */
typedef struct {
    int32_t user_id, entitlement;
    const char *id, *url, *ex_url, *name, *icon, *sku;
    int32_t option, pad0;
    const char *scenario, *release_date, *type, *sub_type;
    uint64_t size;
    uint32_t slot, pad1; /* only read by the "by storage" call */
} dl_param;
typedef struct {
    uint32_t bits;
    int32_t error;
    uint64_t length, transferred, length_total, transferred_total;
    uint32_t index, count, rest, rest_total;
    int32_t preparing, local_copy;
    uint8_t spare[64];
} dl_progress;
_Static_assert(offsetof(dl_param, size) == offsetof(OrbisBgftDownloadParam, packageSize), "download params layout");

#define ALREADY_INSTALLED 0x80990088u
#define ALREADY_QUEUED    0x80990015u

/* First called from main() before the sandbox changes, as other installers do. */
int plat_install_init(void) {
    static int ok;
    static OrbisBgftInitParams p;
    if (ok) return 0;
    p.heapSize = 1024 * 1024;
    if (!p.heap && !(p.heap = calloc(1, p.heapSize))) return -1;
    int r = sceBgftServiceIntInit(&p);
    if (r) return r;
    ok = 1;
    return 0;
}

static void fill(dl_param *p, const install_req *q, const char *url) {
    memset(p, 0, sizeof *p);
    sceUserServiceGetForegroundUser(&p->user_id);
    p->entitlement = 5;
    p->id = q->content_id;
    p->url = url;
    p->name = q->title;
    p->icon = "";
    p->scenario = "0";
}
static int start(const char *how, int r, int *task) {
    plat_log("install: register %s: %08x task %d", how, (unsigned)r, *task);
    if ((uint32_t)r == ALREADY_INSTALLED || (uint32_t)r == ALREADY_QUEUED) return INSTALL_ALREADY;
    if (r) return r;
    r = sceBgftServiceDownloadStartTask(*task);
    plat_log("install: start: %08x", (unsigned)r);
    if (r) {
        sceBgftServiceIntDownloadUnregisterTask(*task);
    }
    return r;
}

int plat_install_url(const install_req *q, const char *url, int *task) {
    dl_param p;
    int r = plat_install_init();
    plat_log("install: service %08x", (unsigned)r);
    if (r) return r;
    fill(&p, q, url);
    p.option = ORBIS_BGFT_TASK_OPT_DISABLE_CDN_QUERY_PARAM;
    p.type = q->type;
    p.sub_type = "";
    p.size = q->size;
    *task = -1;
    plat_log("install: registering %s", q->content_id);
    r = q->is_patch ? sceBgftServiceIntDebugDownloadRegisterPkg((OrbisBgftDownloadParam *)&p, task)
                    : sceBgftServiceIntDownloadRegisterTask((OrbisBgftDownloadParam *)&p, task);
    return start(q->is_patch ? "update" : "stream", r, task);
}

int plat_install_file(const install_req *q, const char *path, int *task) {
    dl_param p;
    char full[256];
    int r = plat_install_init();
    plat_log("install: service %08x", (unsigned)r);
    if (r) return r;
    /* The installer runs outside our view of the disk, where /data is /user/data. */
    snprintf(full, sizeof full, "/user%s", path);
    fill(&p, q, full);
    p.user_id = 0;
    p.option = ORBIS_BGFT_TASK_OPT_FORCE_UPDATE;
    *task = -1;
    plat_log("install: registering file %s", full);
    r = sceBgftServiceIntDownloadRegisterTaskByStorageEx((OrbisBgftDownloadParamEx *)&p, task);
    return start("file", r, task);
}

int plat_install_progress(int task, install_progress *o) {
    dl_progress p;
    static int last_error;
    memset(&p, 0, sizeof p);
    int r = sceBgftServiceDownloadGetProgress(task, (OrbisBgftTaskProgress *)&p);
    if (r) { plat_log("install: progress: %08x", (unsigned)r); return r; }
    if (p.error != last_error) { plat_log("install: task error %08x", (unsigned)p.error); last_error = p.error; }
    o->done = p.transferred;
    o->total = p.length;
    o->error = p.error;
    return 0;
}

void plat_install_cancel(int task) {
    int a = sceBgftServiceDownloadStopTask(task);
    int b = sceBgftServiceIntDownloadUnregisterTask(task);
    plat_log("install: cancel %08x %08x", (unsigned)a, (unsigned)b);
}
/* Removing an app needs a system library that some consoles refuse to load, and
 * calling into it then ends the app. So it is loaded only when wanted, looked up
 * by name, and allowed to be missing. */
#define NO_APPINST ((int)0x80020002) /* "not found" */
int plat_uninstall(const char *title_id) {
    static int (*init)(void), (*uninstall)(const char *);
    if (!uninstall) {
        int h = sceKernelLoadStartModule("/system/common/lib/libSceAppInstUtil.sprx", 0, NULL, 0, NULL, NULL);
        int a = h < 0 ? h : sceKernelDlsym(h, "sceAppInstUtilInitialize", (void **)&init);
        int b = h < 0 ? h : sceKernelDlsym(h, "sceAppInstUtilAppUnInstall", (void **)&uninstall);
        plat_log("install: AppInstUtil load %08x, symbols %08x %08x", (unsigned)h, (unsigned)a, (unsigned)b);
        if (h < 0 || a || b || !init || !uninstall) { uninstall = NULL; return h < 0 ? h : NO_APPINST; }
        plat_log("install: AppInstUtil init %08x", (unsigned)init());
    }
    int r = uninstall(title_id);
    plat_log("install: uninstall %s: %08x", title_id, (unsigned)r);
    return r;
}
const char *plat_copy_path(void) { return DIR_PATH "/transfer.pkg"; }
