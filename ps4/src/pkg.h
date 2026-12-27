#pragma once
#include <stdint.h>

typedef struct {
    char content_id[37], title_id[10], title[128], version[12];
    const char *type;  /* PS4GD / PS4AC / PS4AL / PS4DP */
    const char *label; /* what a person would call it */
    uint64_t size;
    int is_patch, is_app;
    uint8_t *icon; /* icon0.png as stored, malloc'd, or NULL */
    uint32_t icon_len;
} pkg_info;

typedef int (*pkg_read_fn)(uint64_t off, void *buf, uint32_t len); /* 0 = ok */
/* Returns NULL on success or a message for the user. */
/* Also keeps the package's own list of block checksums for pkg_verify. */
const char *pkg_inspect(pkg_read_fn rd, uint64_t file_size, pkg_info *out);
/* Compares the whole 64 KiB blocks inside buf with that list. Returns the file
 * offset of the first one that differs, or -1. Safe from any thread. */
int64_t pkg_verify(uint64_t off, const uint8_t *buf, uint32_t n);
int pkg_can_verify(void);
