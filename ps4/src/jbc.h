/* The part of libjbc we use (https://github.com/sleirsgoevy/ps4-libjbc), which
 * the build script downloads. Its own headers redefine standard C types. */
#pragma once
#include <stdint.h>
struct jbc_cred {
    uint32_t uid, ruid, svuid, rgid, svgid;
    uintptr_t prison, cdir, rdir, jdir;
    uint64_t sceProcType, sonyCred, sceProcCap;
};
int jbc_get_cred(struct jbc_cred *);
int jbc_jailbreak_cred(struct jbc_cred *);
int jbc_set_cred(const struct jbc_cred *);
