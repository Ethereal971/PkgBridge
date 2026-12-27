/* Drives the whole job: find the phone, wait for a package, install it. */
#pragma once
#include <stdint.h>

typedef enum {
    PH_SEARCH, PH_SWITCHING, PH_OPEN_APP, PH_READY, PH_READING,
    PH_REPLACE, PH_COPYING, PH_INSTALLING, PH_DONE, PH_ERROR, PH_FATAL
} phase;

typedef struct {
    phase ph;
    int copy_mode, connected;
    char phone[64], speed[32];
    char title[128], content_id[37], label[24], version[12];
    uint64_t size, done, rate; /* bytes, bytes/second */
    int queued;
    char message[256], detail[64];
    uint8_t *icon_png; /* owned by the core; valid while icon_gen is unchanged */
    uint32_t icon_len, icon_gen;
} view;

typedef enum { IN_CONFIRM = 1, IN_CANCEL = 2, IN_MODE = 4 } input;

void core_start(void);
void core_fatal(const char *msg);
void core_input(input in);
/* Copies the state out. If icon_out is not NULL the caller also gets its own
 * copy of the icon bytes to free. */
void core_view(view *v, uint8_t **icon_out);
