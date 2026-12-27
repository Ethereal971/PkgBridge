/* Everything the portable core needs from the machine it runs on.
 * plat_ps4.c is the console; test/plat_host.c is the PC simulator. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* A bulk pipe pair. read/write return bytes moved, 0 on timeout (or an empty
 * packet), negative once the device is gone. */
typedef struct {
    int (*read)(uint8_t *buf, int len, int timeout_ms);
    int (*write)(const uint8_t *buf, int len, int timeout_ms);
} transport;

enum { USB_NONE, USB_SWITCHING, USB_ATTACHED, USB_FAILED };
int plat_usb_poll(transport *out);
void plat_usb_close(void);
const char *plat_usb_speed(void);

uint64_t plat_ms(void);
void plat_sleep(int ms);
void plat_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

typedef struct {
    const char *content_id, *title, *type; /* type: PS4GD, PS4AC, ... */
    uint64_t size;
    int is_patch;
} install_req;
typedef struct { uint64_t done, total; int32_t error; } install_progress;

#define INSTALL_ALREADY 1
int plat_install_url(const install_req *r, const char *url, int *task);
int plat_install_file(const install_req *r, const char *path, int *task);
int plat_install_progress(int task, install_progress *p);
void plat_install_cancel(int task);
int plat_uninstall(const char *title_id);
const char *plat_copy_path(void); /* where copy mode keeps its temporary file */
void plat_keep_awake(void);
