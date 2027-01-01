/* port/ios/again_test.c -- LIBRARY TIMES (x86's arguments): the game that often in one process, each time as if new. After x86/build-lib.sh with PLAIN=1 P=phone:
   cc -shared -o game.so obj/x*.o obj/table.o (and the other objects of walk_window); cc again_test.c again.c -o again */
#include <dlfcn.h>
#include <malloc.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int again_keep(const void *in); void again_put(void);
static int count(const char *d) { int n = 0; DIR *f = opendir(d); while (f && readdir(f)) ++n; if (f) closedir(f); return n; }
static long rss(void) { long a = 0, b = 0; FILE *f = fopen("/proc/self/statm", "r"); if (f) { if (fscanf(f, "%ld %ld", &a, &b) != 2) b = 0; fclose(f); } return b / 256; }
int main(int argc, char **argv)
{
    if (argc < 5) return 2;
    void *const l = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL); if (!l) { puts(dlerror()); return 1; }
    int (*const run)(int, char **) = (int (*)(int, char **))dlsym(l, "main"); int *const stays = dlsym(l, "win_stays");
    if (!run || !stays) { puts("no main"); return 1; }
    *stays = 1; if (again_keep((void *)run)) { puts("no copy"); return 1; }
    char back[4096]; if (!realpath(".", back)) return 1;
    for (int k = 0; k < atoi(argv[2]); ++k) {
        if (k) { again_put(); if (chdir(back)) return 1; }
        char *a[70]; int n = 0; for (int i = 2; i < argc && n < 69; ++i) a[n++] = argv[i]; a[n] = NULL;
        const int r = run(n, a);
        if (*stays < 0 || r) return 1;
        fprintf(stderr, "[again] game %d ended with %d; %ld MB (%zu KB malloc), %d threads, %d files\n", k + 1, r, rss(), (mallinfo2().uordblks + mallinfo2().hblkhd) / 1024, count("/proc/self/task") - 2, count("/proc/self/fd") - 2);
    }
    return 0;
}
