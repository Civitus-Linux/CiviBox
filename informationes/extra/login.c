#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include "auth/auth.h"
#include "auth/pwdb.h"

#include "common.h"

extern char **environ;

#define MAX_TRIES      3
#define LOGIN_TIMEOUT  60
#define FAIL_DELAY     2

static struct termios saved_tio;
static volatile sig_atomic_t tio_saved;
static void on_timeout(int sig)
{
    static const char msg[] = "\nLogin timed out\n";
    ssize_t w;

    (void)sig;
    if (tio_saved)
        tcsetattr(STDIN_FILENO, TCSANOW, &saved_tio);
    w = write(STDOUT_FILENO, msg, sizeof msg - 1);
    (void)w;
    _exit(1);
}

static int read_line(char *buf, size_t size)
{
    if (!fgets(buf, (int)size, stdin))
        return 0;

    if (!strchr(buf, '\n')) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF)
            ;
    }

    buf[strcspn(buf, "\n")] = '\0';
    return 1;
}

int login_cmd(void)
{
    struct civi_pw pw;
    int tries;
    memset(&pw, 0, sizeof pw);

    if (geteuid() != 0)
    {
        puts("Are you root?");
        return 1;
    }

    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGALRM, on_timeout);

    for (tries = 0; tries < MAX_TRIES; tries++) {
        char username[256], password[256];
        struct termios no_echo;
        int ok, r;

        alarm(LOGIN_TIMEOUT);

        printf("Username: ");
        fflush(stdout);
        if (!read_line(username, sizeof username)) return 1;

        printf("Password: ");
        fflush(stdout);

        if (tcgetattr(STDIN_FILENO, &saved_tio) == -1) {
            perror("tcgetattr");
            return 1;
        }
        tio_saved = 1;

        no_echo = saved_tio;
        no_echo.c_lflag &= (tcflag_t)~ECHO;

        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &no_echo) == -1) {
            perror("tcsetattr");
            tio_saved = 0;
            return 1;
        }

        ok = read_line(password, sizeof password);

        tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_tio);
        tio_saved = 0;
        putchar('\n');

        if (!ok) {
            explicit_bzero(password, sizeof password);
            return 1;
        }

        r = auth_check(username, password);
        explicit_bzero(password, sizeof password);

        if (r == AUTH_OK && civi_getpwnam(username, &pw) == 0) break;

        sleep(FAIL_DELAY);
        xwrite("Login incorrect");
    }

    alarm(0);
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGALRM, SIG_DFL);

    if (tries == MAX_TRIES) {
        xwrite("Too many failed attempts");
        return 1;
    }

    if (civi_initgroups(pw.name, pw.gid) < 0 || setgid(pw.gid) < 0 || setuid(pw.uid) < 0 || chdir(pw.dir[0] ? pw.dir : "/") < 0) {
        perror("login");
        return -1;
    }

    char *term = getenv("TERM");
    if (term) term = strdup(term);
    clearenv();

    if (term) setenv("TERM", term, 1);
    setenv("HOME", pw.dir[0] ? pw.dir : "/", 1);
    setenv("USER", pw.name, 1);
    setenv("LOGNAME", pw.name, 1);

    const char *shell = pw.shell[0] ? shell : "/bin/sh";
    setenv("SHELL", shell, 1);
    setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);

    const char *base = strrchr(shell, '/');
    base = base ? base + 1 : shell;

    size_t len = strlen(base) + 2;
    char *argv0 = malloc(len);
    if (!argv0)
        return -1;
    snprintf(argv0, len, "-%s", base);

    char *argv[] = { argv0, NULL };

    execve(shell, argv, environ);

    perror("execve");
    return 126;
}