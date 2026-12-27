/* Request/response client on top of a transport. Safe to call from any thread. */
#pragma once
#include "platform.h"
#include "protocol.h"

void link_init(void);
int link_alive(void);
int link_open(const transport *t, pb_hello *hello); /* handshake; 0 on success */
void link_drop(void);
#define LINK_DEAD (-1000)
/* Each returns the peer's status, or LINK_DEAD. */
int link_status(pb_status *out);
int link_read(uint32_t item, uint64_t off, void *buf, uint32_t len);
int link_report(uint32_t item, int state, uint64_t done, int32_t err);
