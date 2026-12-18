#define _DEFAULT_SOURCE   /* strsep, getline, setgroups, explicit_bzero */

#include <ctype.h>
#include <errno.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include "auth/pwdb.h"

#define PASSWD_FILE "/etc/passwd"
#define GROUP_FILE  "/etc/group"

static int parse_id(const char *s, unsigned long *out)
{
    char *end;
    unsigned long v;

    if (!s || !isdigit((unsigned char)*s)) return -1;

    errno = 0;
    v = strtoul(s, &end, 10);

    if (errno || *end || v >= (unsigned long)(uid_t)-1) return -1;

    *out = v;
    return 0;
}

void civi_pw_free(struct civi_pw *pw)
{
    if (!pw) return;

    if (pw->passwd) explicit_bzero(pw->passwd, strlen(pw->passwd));

    free(pw->name);
    free(pw->passwd);
    free(pw->dir);
    free(pw->shell);
    memset(pw, 0, sizeof *pw);
}

int civi_getpwnam(const char *name, struct civi_pw *out)
{
    FILE *fp;
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int ret = -1;

    memset(out, 0, sizeof *out);

    if (!name || !*name) return -1;

    fp = fopen(PASSWD_FILE, "r");
    if (!fp) return -1;

    while ((len = getline(&line, &cap, fp)) != -1) {
        char *f[7], *p = line;
        unsigned long uid, gid;
        int i;

        if (len && line[len - 1] == '\n') line[len - 1] = '\0';

        for (i = 0; i < 7; i++) {
            f[i] = strsep(&p, ":");
            if (!f[i]) break;
        }

        if (i != 7 || strcmp(f[0], name) != 0)
            continue;

        if (parse_id(f[2], &uid) < 0 || parse_id(f[3], &gid) < 0)
            break;

        out->name   = strdup(f[0]);
        out->passwd = strdup(f[1]);
        out->dir    = strdup(f[5]);
        out->shell  = strdup(f[6]);
        out->uid    = (uid_t)uid;
        out->gid    = (gid_t)gid;

        if (!out->name || !out->passwd || !out->dir || !out->shell) {
            civi_pw_free(out);
            break;
        }

        ret = 0;
        break;
    }

    explicit_bzero(line, cap);
    free(line);
    fclose(fp);

    return ret;
}

int civi_initgroups(const char *user, gid_t base)
{
    FILE *fp;
    char *line = NULL;
    size_t cap = 0, n = 1, max = 16;
    ssize_t len;
    gid_t *list;
    int ret;

    if (!user || !*user) return -1;

    list = malloc(max * sizeof *list);
    if (!list) return -1;

    list[0] = base;

    fp = fopen(GROUP_FILE, "r");
    if (fp) {
        while ((len = getline(&line, &cap, fp)) != -1) {
            char *f[4], *p = line, *m, *tok;
            unsigned long gid;
            int i, member = 0;
            size_t j;

            if (len && line[len - 1] == '\n') line[len - 1] = '\0';

            for (i = 0; i < 4; i++) {
                f[i] = strsep(&p, ":");
                if (!f[i]) break;
            }

            if (i != 4 || parse_id(f[2], &gid) < 0) continue;

            m = f[3];
            while ((tok = strsep(&m, ",")) != NULL) {
                if (strcmp(tok, user) == 0) {
                    member = 1;
                    break;
                }
            }

            if (!member)
                continue;

            for (j = 0; j < n; j++) if (list[j] == (gid_t)gid) break;

            if (j < n)  continue;

            if (n == max) {
                gid_t *tmp = realloc(list, max * 2 * sizeof *list);
                if (!tmp) {
                    free(line);
                    fclose(fp);
                    free(list);
                    return -1;
                }
                list = tmp;
                max *= 2;
            }

            list[n++] = (gid_t)gid;
        }

        free(line);
        fclose(fp);
    }

    ret = setgroups(n, list);
    free(list);

    return ret;
}