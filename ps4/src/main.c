#include "platform.h"
#include "ui.h"
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <orbis/Net.h>
#include <orbis/Pad.h>
#include <orbis/Sysmodule.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include "jbc.h"

int plat_install_init(void); /* plat_ps4.c */

static uint8_t *load(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    off_t n = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    uint8_t *b = malloc(n);
    off_t got = 0;
    while (b && got < n) {
        ssize_t r = read(fd, b + got, n - got);
        if (r <= 0) break;
        got += r;
    }
    close(fd);
    return b;
}

static int video, cur;
static void *fb[2];
static OrbisKernelEqueue flipq;

static int video_init(void) {
    const size_t one = (W * H * 4 + 0x1FFFFF) & ~(size_t)0x1FFFFF;
    off_t phys = 0;
    void *mem = NULL;
    OrbisVideoOutBufferAttribute attr;
    video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, NULL);
    if (video < 0) return -1;
    if (sceKernelCreateEqueue(&flipq, "flip") < 0) return -1;
    sceVideoOutAddFlipEvent(flipq, video, NULL);
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), one * 2, 0x200000, 3, &phys) < 0) return -1;
    if (sceKernelMapDirectMemory(&mem, one * 2, 0x33, 0, phys, 0x200000) < 0) return -1;
    fb[0] = mem;
    fb[1] = (char *)mem + one;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, W, H, W);
    if (sceVideoOutRegisterBuffers(video, 0, fb, 2, &attr) < 0) return -1;
    sceVideoOutSetFlipRate(video, 1); /* 30 fps is plenty here and leaves the CPU for the transfer */
    return 0;
}
static void present(const px *canvas) {
    static int64_t frame;
    memcpy(fb[cur], canvas, W * H * 4);
    sceVideoOutSubmitFlip(video, cur, ORBIS_VIDEO_OUT_FLIP_VSYNC, ++frame);
    for (;;) {
        OrbisVideoOutFlipStatus st;
        OrbisKernelEvent ev;
        int n;
        OrbisKernelUseconds wait = 100000;
        sceVideoOutGetFlipStatus(video, &st);
        if (st.flipArg >= frame || sceKernelWaitEqueue(flipq, &ev, 1, &n, &wait)) break;
    }
    cur ^= 1;
}

/* libjbc needs GoldHEN (or another current HEN) running. */
static int escape_sandbox(void) {
    struct jbc_cred c;
    if (jbc_get_cred(&c) || jbc_jailbreak_cred(&c) || jbc_set_cred(&c)) return -1;
    int fd = open("/user/.pkgbridge", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return -1;
    close(fd);
    unlink("/user/.pkgbridge");
    return 0;
}

int main(void) {
    struct sigaction ign;
    memset(&ign, 0, sizeof ign); /* signal() would add a flag with the Linux value */
    ign.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &ign, NULL);
    sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE);
    sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_USER_SERVICE);
    sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_PAD);
    sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
    uint32_t inst = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_BGFT);
    int32_t usb = sceSysmoduleLoadModule(ORBIS_SYSMODULE_USBD);
    sceNetInit();
    int bgft = plat_install_init();

    /* Fonts come from the package, so read them before the sandbox changes. */
    uint8_t *f0 = load("/app0/assets/regular.otf"), *f1 = load("/app0/assets/semibold.otf");
    px *canvas = malloc(W * H * 4);
    if (!canvas || !f0 || !f1 || video_init() || ui_init(f0, f1)) return 1;
    sceSystemServiceHideSplashScreen();

    int32_t user = 0;
    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&user);
    scePadInit();
    int pad = scePadOpen(user, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);

    if (escape_sandbox())
        core_fatal("Turn on GoldHEN, then open PkgBridge again.");
    else {
        plat_log("PkgBridge 1.1: bgft %08x/%08x usbd %08x", inst, (unsigned)bgft, (unsigned)usb);
        if (usb < 0) core_fatal("This PS4 didn't load its USB library.");
        else core_start();
    }

    uint32_t held = ~0u, gen = 0;
    uint8_t *icon = NULL;
    int fresh = 0;
    for (;;) {
        OrbisPadData d;
        memset(&d, 0, sizeof d);
        if (!scePadReadState(pad, &d)) {
            uint32_t hit = d.buttons & ~held;
            held = d.buttons;
            if (hit & ORBIS_PAD_BUTTON_CROSS) core_input(IN_CONFIRM);
            if (hit & ORBIS_PAD_BUTTON_CIRCLE) core_input(IN_CANCEL);
            if (hit & ORBIS_PAD_BUTTON_SQUARE) core_input(IN_MODE);
        }
        view v;
        core_view(&v, NULL);
        if (v.icon_gen != gen) { /* new cover art: fetch it together with a matching view */
            free(icon);
            core_view(&v, &icon);
            gen = v.icon_gen;
            fresh = icon != NULL;
            if (fresh) plat_log("ui: cover art, %u bytes", v.icon_len);
        }
        ui_draw(canvas, &v, icon, plat_ms() / 1000.f);
        if (fresh) plat_log("ui: cover art drawn");
        fresh = 0;
        present(canvas);
    }
}
