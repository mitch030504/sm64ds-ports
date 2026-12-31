/* Android and Quest: run the coordinator once, before creating the normal
   launcher FIFO. Each trial comes back through this same Play executable. */
#include <sys/wait.h>
static void benchmark(const char *platform, const char *play)
{
    const char *kit = getenv("SM64DS_KIT");
    if (!kit || getenv("SM64DS_BENCH") || getenv("SM64DS_LEVEL")) return;
    char path[1024], game[900], dev[900], py[1024], libs[1900];
    snprintf(game, sizeof game, "%s/../game", kit);
    snprintf(path, sizeof path, "%s/benchmark.json", game);
    if (!access(path, F_OK)) return;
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
        if (absolute) execl(py, py, "-B", path, platform, kit, game, absolute, (char *)NULL);
        _exit(1);
    }
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}
