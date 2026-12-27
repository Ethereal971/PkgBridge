/* Loopback web server: hands the console's own installer the bytes that live on
 * the phone. Only one package is served at a time, under an unguessable path. */
#pragma once
#include <stdint.h>
int httpd_start(void); /* returns the port, or -1 */
void httpd_serve(uint32_t item, uint64_t size, char *url, int cap);
void httpd_stop_serving(void);
/* link_read plus a check against the package's checksums. A block that doesn't
 * match is read once more; one that is wrong twice is wrong on the phone. */
int checked_read(uint32_t item, uint64_t off, void *buf, uint32_t n);
typedef struct { uint32_t repaired, damaged; uint64_t first_damaged; } read_health;
read_health httpd_health(void);
void httpd_reset_health(void);
int httpd_lost(void); /* the phone no longer has the file */
