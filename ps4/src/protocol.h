/* PkgBridge wire protocol, version 1.
 *
 * The PS4 is the USB host and always speaks first. Every message is a 32-byte
 * little-endian header; a response may be followed by `length` payload bytes.
 * The Android side is BridgeServer.java; keep the two in step. */
#pragma once
#include <stdint.h>

#define PB_VERSION   1
#define PB_REQ_MAGIC 0x51524250u /* "PBRQ" */
#define PB_RES_MAGIC 0x53524250u /* "PBRS" */
#define PB_MAX_READ  (1024 * 1024)

enum {
    PB_HELLO = 1,  /* -> pb_hello                                            */
    PB_STATUS = 2, /* -> pb_status: which package the phone is offering       */
    PB_READ = 3,   /* length+offset+arg(item id) -> file bytes                */
    PB_REPORT = 4, /* length=pb_report, offset=bytes done, arg=item|error<<32 */
};
enum { PB_REP_ACTIVE = 1, PB_REP_DONE = 2, PB_REP_FAILED = 3, PB_REP_CANCELLED = 4 };
enum { PB_OK = 0, PB_CANCEL_REQUESTED = 1, PB_ERR_NO_ITEM = -2, PB_ERR_IO = -5 };

typedef struct { uint32_t magic, cmd, seq, length; uint64_t offset, arg; } pb_req;
typedef struct { uint32_t magic, cmd, seq; int32_t status; uint64_t length, reserved; } pb_res;
typedef struct { uint32_t version, reserved; char device[64]; } pb_hello;
typedef struct {
    uint32_t offering, item_id;
    uint64_t size;
    uint32_t queued, reserved;
    char name[256];
} pb_status;

_Static_assert(sizeof(pb_req) == 32, "request header");
_Static_assert(sizeof(pb_res) == 32, "response header");
_Static_assert(sizeof(pb_hello) == 72, "hello payload");
_Static_assert(sizeof(pb_status) == 280, "status payload");
