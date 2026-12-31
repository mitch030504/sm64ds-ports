/* port/android/native/play.c -- the programs that are started beside the app, one file under several names, because Android lets an app run only what came in its package:
   sm64ds    "the game", for Tango's launcher: asks the app (app.c) for the game's own activity, passes on what the game says, and ends when the game does; when the launcher ends this, the game ends too
   xdg-open  an address or a folder, for the launcher: the app does it
   mod       x86/mod.sh for the game (mods.c): tools/mod.py */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../x86/bench_play.h"
extern char **environ;

/* a file that is there whole or not at all */
static FILE *ask(const char *dir, const char *name, char part[700]) { snprintf(part, 700, "%s/%s.part", dir, name); return fopen(part, "w"); }
static int asked(FILE *f, const char *part) { char to[700]; snprintf(to, sizeof to, "%.*s", (int)strlen(part) - 5, part); return fclose(f) || rename(part, to); }

static int mod(char **argv, int n)
{
    const char *d = getenv("SM64DS_DEV");
    char py[700], p[700], *a[16] = {py, p};
    if (!d || n > 12) return 2;
    snprintf(py, sizeof py, "%s/usr/bin/python3", d); snprintf(p, sizeof p, "%s/src/port/android/tools/mod.py", d);
    char v[1500];
    snprintf(v, sizeof v, "%s/usr/lib:%s/ssl", d, d); setenv("LD_LIBRARY_PATH", v, 1);
    snprintf(v, sizeof v, "%s/usr", d); setenv("PYTHONHOME", v, 1);
    snprintf(v, sizeof v, "%s/usr/lib", d); setenv("LIBCAPSTONE_PATH", v, 1);
    setenv("PYTHONDONTWRITEBYTECODE", "1", 1);
    for (int i = 1; i < n; ++i) a[i + 1] = argv[i];
    execv(py, a);
    perror(py);
    return 127;
}

int main(int argc, char **argv)
{
    const char *dir = getenv("SM64DS_SCREEN"), *me = strrchr(argv[0], '/');
    char p[700], again[700], part[700], b[1 << 14];
    me = me ? me + 1 : argv[0];
    if (!strcmp(me, "mod")) return mod(argv, argc);
    if (!dir) { fprintf(stderr, "%s: only from the app\n", argv[0]); return 2; }
    if (!strcmp(me, "xdg-open")) {
        if (argc < 2 || (strncmp(argv[1], "https://", 8) && strncmp(argv[1], "http://", 7) && argv[1][0] != '/')) return 2;
        FILE *f = ask(dir, "open", part);
        return !f || fputs(argv[1], f) < 0 || asked(f, part);
    }
    if (argc == 1) benchmark("android", argv[0]);
    snprintf(p, sizeof p, "%s/out", dir); unlink(p);
    snprintf(again, sizeof again, "%s/again", dir); unlink(again);
    if (mkfifo(p, 0600)) { perror(p); return 1; }
    FILE *f = ask(dir, "play", part);
    if (!f) { perror(part); return 1; }
    for (char **e = environ; *e; ++e) if (!strncmp(*e, "SM64", 4) || !strncmp(*e, "X86_", 4) || !strncmp(*e, "PORT_", 5)) { fputs(*e, f); fputc(0, f); }
    for (int i = 1; i < argc; ++i) { fputc(1, f); fputs(argv[i], f); fputc(0, f); }
    if (asked(f, part)) { perror(part); return 1; }
    const char *l = getenv("SM64DS_LOG");
    const int log = l ? open(l, O_WRONLY | O_CREAT | O_TRUNC, 0660) : -1; if (log >= 0) fchmod(log, 0660);
    snprintf(part, sizeof part, "%s/play", dir);
    do {
        const int in = open(p, O_RDONLY);                   /* waits for the game */
        for (ssize_t n; (n = read(in, b, sizeof b)) > 0 || (n < 0 && errno == EINTR);) {
            if (n > 0 && log >= 0 && write(log, b, (size_t)n) < 0) {}
            if (n > 0 && write(1, b, (size_t)n) < 0) {}
        }
        close(in);
    } while (!rename(again, part));                         /* the game wants to be started anew, for an online world: x86/win_file.c, win_next */
    unlink(p);
    return 0;
}
