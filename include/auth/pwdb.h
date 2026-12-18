#ifndef CIVI_PWDB_H
#define CIVI_PWDB_H

#include <sys/types.h>

// Only for all libc support

struct civi_pw {
    char *name;
    char *passwd;
    char *dir;
    char *shell;
    uid_t uid;
    gid_t gid;
};

int  civi_getpwnam(const char *name, struct civi_pw *out);
void civi_pw_free(struct civi_pw *pw);

int  civi_initgroups(const char *user, gid_t base);

#endif