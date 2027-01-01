/* Android and Quest: run the coordinator once, before creating the normal
   launcher FIFO. Each trial comes back through this same Play executable. */
#include <sys/wait.h>
static void benchmark_failed(const char *path)
{
    if (!access(path, F_OK)) return;                 /* the coordinator left a more detailed result */
    FILE *f = fopen(path, "w");
    if (!f) { perror("benchmark marker"); return; }
    fputs("{\"version\":1,\"status\":\"failed\",\"reason\":\"Coordinator failed; delete benchmark.json to retry manually.\"}\n", f);
    if (fclose(f)) perror("benchmark marker");
}
static void benchmark(const char *platform, const char *play)
{
    const char *kit = getenv("SM64DS_KIT");
    if (!kit || getenv("SM64DS_BENCH") || getenv("SM64DS_LEVEL")) return;
    char path[1024], marker[1024], game[900], dev[900], py[1024], libs[1900];
    snprintf(game, sizeof game, "%s/../game", kit);
    snprintf(marker, sizeof marker, "%s/benchmark.json", game);
    if (!access(marker, F_OK)) return;               /* deleting this file is the manual retry */
    snprintf(dev, sizeof dev, "%s/../dev", kit);
    snprintf(path, sizeof path, "%s/src/port/x86/benchmark.py", dev);
    snprintf(py, sizeof py, "%s/usr/bin/python3", dev);
    snprintf(libs, sizeof libs, "%s/usr/lib:%s/ssl", dev, dev);
    pid_t pid = fork();
    if (!pid) {
        setenv("LD_LIBRARY_PATH", libs, 1);
        snprintf(libs, sizeof libs, "%s/usr", dev);
        setenv("PYTHONHOME", libs, 1);
        char *absolute = realpath(play, NULL);
        if (absolute) {
            execl(py, py, "-B", path, platform, kit, game, absolute, (char *)NULL);
            perror(py);
        } else perror(play);
        _exit(127);
    }
    if (pid < 0) { perror("benchmark fork"); benchmark_failed(marker); return; }
    int st = 0;
    pid_t waited;
    do waited = waitpid(pid, &st, 0); while (waited < 0 && errno == EINTR);
    if (waited < 0) { perror("benchmark waitpid"); benchmark_failed(marker); return; }
    if (WIFEXITED(st) && !WEXITSTATUS(st) && !access(marker, F_OK)) return;
    if (WIFEXITED(st) && WEXITSTATUS(st))
        fprintf(stderr, "[benchmark] coordinator exited %d; delete benchmark.json to retry manually\n", WEXITSTATUS(st));
    else if (WIFSIGNALED(st))
        fprintf(stderr, "[benchmark] coordinator died from signal %d; delete benchmark.json to retry manually\n", WTERMSIG(st));
    else if (WIFEXITED(st))
        fprintf(stderr, "[benchmark] coordinator left no result; delete benchmark.json to retry manually\n");
    else fprintf(stderr, "[benchmark] coordinator wait status %x; delete benchmark.json to retry manually\n", st);
    benchmark_failed(marker);
}
