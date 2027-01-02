/* port/android/native/app.c -- the app below its Java (java/App.java has the same functions). Two activities: Tango's launcher (Main.java), a .NET program beside the app that draws into memory
   (link.h, launcher/Screen.cs), and the game (Game.java) in a process of its own. Both are made on the phone out of Tango's files (tools/), never in the app's package.
   Outside, in Android/data/ID/files: rom.nds, app.log, translate.log, launcher.log, run.log; env.txt = NAME=VALUE lines for tests; kit/ = the game's folder as on a PC, taken over at the first start.
   Inside: kit, dev (the tools), launcher, game, run (between the processes: link.h, play.c). LIBS: where Android put the package's programs, lib*.so. */
#define _GNU_SOURCE
#include <android/asset_manager_jni.h>
#include <android/bitmap.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "link.h"
#include "touch.h"

#define SAY(...) __android_log_print(ANDROID_LOG_INFO, "sm64ds", __VA_ARGS__)
static AAssetManager *g_assets;
static char g_out[512], g_in[512], g_libs[512];
static uint32_t g_screen; static int g_hz;


/* ---------------------------------------------------------------- what Java has to do, in order (App.order) */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_orders[8][2100]; static unsigned g_first, g_last;
static void order(const char *what, const char *more)
{
    pthread_mutex_lock(&g_lock);
    if (g_last - g_first < 8) snprintf(g_orders[g_last++ & 7], sizeof g_orders[0], "%s%s", what, more);
    pthread_mutex_unlock(&g_lock);
}
static struct { char say[600]; int percent, done; } g_work = {.percent = -1};          /* also under g_lock. percent: -1 nobody knows, -2 the ROM is asked for, -3 it failed */
static void tell(const char *say, int percent, int done)
{
    pthread_mutex_lock(&g_lock);
    snprintf(g_work.say, sizeof g_work.say, "%s", say); g_work.percent = percent; g_work.done = done;
    pthread_mutex_unlock(&g_lock);
}

/* ---------------------------------------------------------------- */
/* a program of the package under its own name: Android runs what stands in LIBS, and nothing that the app wrote itself */
static void program(const char *lib, const char *to)
{
    char p[600];
    snprintf(p, sizeof p, "%s/lib%s.so", g_libs, lib);
    unlink(to);
    if (symlink(p, to)) fprintf(stderr, "[app] %s: %s\n", to, strerror(errno));
}

/* the certificates this Android trusts, in one file as curl wants them */
static void trust(const char *to)
{
    static const char *const at[] = {"/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts"};
    DIR *d = NULL;
    size_t k = 0;
    char part[700];
    snprintf(part, sizeof part, "%s.%d", to, getpid());         /* both processes do this */
    for (; k < 2 && !d; ++k) d = opendir(at[k]);
    FILE *o = d ? fopen(part, "w") : NULL;
    for (struct dirent *e; o && (e = readdir(d));) {
        char p[700], b[4096];
        snprintf(p, sizeof p, "%s/%s", at[k - 1], e->d_name);
        FILE *f = *e->d_name == '.' ? NULL : fopen(p, "r");
        for (size_t n; f && (n = fread(b, 1, sizeof b, f)) > 0;) fwrite(b, 1, n, o);
        if (f) { fputc('\n', o); fclose(f); }
    }
    if (o && !fclose(o) && !rename(part, to)) setenv("CURL_CA_BUNDLE", to, 1);
    if (d) closedir(d);
}

/* a file for messages that adb may read too: the app's umask forbids that */
static int messages(const char *log, int flags) { const int o = open(log, O_WRONLY | flags, 0660); if (o >= 0) fchmod(o, 0660); return o; }

static int write_all(int fd, const char *b, size_t n)
{
    while (n) {
        const ssize_t w = write(fd, b, n);
        if (w > 0) { b += w; n -= (size_t)w; }
        else if (w < 0 && errno == EINTR) {}
        else return -1;
    }
    return 0;
}
static pid_t wait_for(pid_t p, int *st, int options)
{
    pid_t r;
    if (p <= 0) return -1;
    do r = waitpid(p, st, options); while (r < 0 && errno == EINTR);
    return r;
}
static void stop(pid_t p, int *st)
{
    if (p <= 0) return;
    kill(p, SIGTERM);
    for (int i = 0; i < 30; ++i) {
        if (wait_for(p, st, WNOHANG) != 0) return;
        usleep(10000);
    }
    kill(p, SIGKILL);
    wait_for(p, st, 0);
}

/* a program, its output into LOG, until it ends; FEED: what it reads */
static int run(char *const *argv, const char *log, AAsset *feed)
{
    int in[2] = {-1, -1}, st = -1;
    if (feed && pipe(in)) return -1;
    const pid_t p = fork();
    if (p < 0) { if (feed) { close(in[0]); close(in[1]); } return -1; }
    if (!p) {
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        const int o = messages(log, O_CREAT | O_APPEND);
        if (feed) { dup2(in[0], 0); close(in[0]); close(in[1]); }
        dup2(o, 1); dup2(o, 2);
        execv(argv[0], argv);
        perror(argv[0]); _exit(127);
    }
    if (feed) {
        static char b[1 << 16];
        close(in[0]);
        for (int n; (n = AAsset_read(feed, b, sizeof b)) > 0;) if (write_all(in[1], b, (size_t)n)) break;
        close(in[1]);
    }
    return wait_for(p, &st, 0) == p && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the tools out of the package (assets/dev.tgz, dev.id says which): the translator, headers, .NET. Its programs stand in LIBS, whose place is new after each update */
static char g_id[40];
static int unpack_dev(void)
{
    char dev[600], had[40] = "", p[700], log[600];
    snprintf(dev, sizeof dev, "%s/dev", g_in); snprintf(log, sizeof log, "%s/translate.log", g_out);
    snprintf(p, sizeof p, "%s/id", dev);
    AAsset *a = AAssetManager_open(g_assets, "dev.id", AASSET_MODE_BUFFER);
    if (!a) { fprintf(stderr, "[app] this package has no tools\n"); return -1; }
    memset(g_id, 0, sizeof g_id); AAsset_read(a, g_id, sizeof g_id - 1); AAsset_close(a);
    FILE *f = fopen(p, "r");
    if (f) { if (!fgets(had, sizeof had, f)) *had = 0; fclose(f); }
    if (strcmp(g_id, had)) {
        run((char *[]){"/system/bin/rm", "-rf", dev, NULL}, log, NULL);
        mkdir(dev, 0700);
        a = AAssetManager_open(g_assets, "dev.tgz", AASSET_MODE_STREAMING);
        if (a) run((char *[]){"/system/bin/tar", "-xzf", "-", "-C", dev, NULL}, log, a);     /* Android 10's cannot set the owner and calls that a failure: "end", its last file, says whether all is there */
        if (a) AAsset_close(a);
        char q[700], end[8] = ""; snprintf(q, sizeof q, "%s/end", dev);
        if ((f = fopen(q, "r"))) { if (!fgets(end, sizeof end, f)) *end = 0; fclose(f); }
        const int bad = strcmp(end, "all\n");
        if (bad || !(f = fopen(p, "w"))) { fprintf(stderr, "[app] the tools do not unpack: see translate.log\n"); return -1; }
        fputs(g_id, f);
        if (fclose(f)) return -1;
    }
    static const char *const it[][2] = {{"x_clang", "usr/bin/clang"}, {"x_lld", "usr/bin/ld.lld"}, {"x_python", "usr/bin/python3"}, {"x_dn", "bin/dn"}, {"x_play", "bin/mod"}};
    char q[700];
    snprintf(q, sizeof q, "%s/bin", dev); mkdir(q, 0700); snprintf(q, sizeof q, "%s/usr/bin", dev); mkdir(q, 0700);
    for (size_t i = 0; i < sizeof it / sizeof *it; ++i) { snprintf(q, sizeof q, "%s/%s", dev, it[i][1]); program(it[i][0], q); }
    return 0;
}
/* one of our Python programs: translate.py makes the game, fetch.py fetches it, fit.py makes the launcher, for what stands in KIT; both know when there is nothing to do */
static int make(const char *name, const char *kit, const char *to)
{
    char dev[600], p[700], log[600], py[700], env[4][1300];
    if (!*g_id && unpack_dev()) return -1;
    snprintf(dev, sizeof dev, "%s/dev", g_in); snprintf(log, sizeof log, "%s/translate.log", g_out);
    snprintf(py, sizeof py, "%s/usr/bin/python3", dev); snprintf(p, sizeof p, "%s/src/port/android/tools/%s", dev, name);
    snprintf(env[0], 1300, "LD_LIBRARY_PATH=%s/usr/lib:%s/ssl", dev, dev); snprintf(env[1], 1300, "PYTHONHOME=%s/usr", dev); snprintf(env[2], 1300, "LIBCAPSTONE_PATH=%s/usr/lib", dev);
    snprintf(env[3], 1300, "SSL_CERT_FILE=%s/trusted.pem", g_in);
    char size[24]; snprintf(size, sizeof size, "%ux%u", g_screen & 0xFFFF, g_screen >> 16);
    char *argv[] = {"/system/bin/env", env[0], env[1], env[2], env[3], py, p, NULL, NULL, NULL, NULL, NULL};
    char **a = argv + 7;
    if (!strcmp(name, "fetch.py")) { *a++ = (char *)kit; *a = (char *)to; }
    else if (to) { *a++ = dev; *a++ = (char *)kit; *a++ = (char *)to; *a = g_id; }
    else { *a++ = (char *)kit; *a = size; }
    return run(argv, log, NULL);
}

/* what both activities need of the surroundings */
static void common(void)
{
    char p[700];
    setenv("HOME", g_in, 1); setenv("TMPDIR", g_in, 1);
    snprintf(p, sizeof p, "%s/trusted.pem", g_in);
    trust(p);
    snprintf(p, sizeof p, "%s/run", g_in);
    mkdir(p, 0700);
    setenv("SM64DS_SCREEN", p, 1);                                /* where the launcher and the game are told things */
    snprintf(p, sizeof p, "%s/dev", g_in);
    setenv("SM64DS_DEV", p, 1);
    snprintf(p, sizeof p, "%s/env.txt", g_out);                   /* tests */
    char line[4096];
    FILE *f = getenv("SM64DS_BENCH") ? NULL : fopen(p, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *v = strchr(line, '=');
        if (v) { *v = 0; setenv(line, v + 1, 1); }
    }
    if (f) fclose(f);
}
static void into(const char *log, int flags) { const int o = messages(log, flags); if (o >= 0) { dup2(o, 1); dup2(o, 2); close(o); } setvbuf(stdout, NULL, _IOLBF, 0); }

/* ---------------------------------------------------------------- the game's activity, in a process of its own: what play.c asked for */
static struct {
    void (*surface)(void *, int, int), (*pad)(int, const HostPad *), (*press)(int, int), (*letter)(uint32_t), (*mouse)(int, int, int, int), (*by)(int, int), (*wheel)(int), (*three)(int), (*away)(int), (*quit)(void);
    int (*state)(void);
    void (*pasted)(const char *);
    void (*second_surface)(void *, int, int), (*second_touch)(float, float, int);
} g_game;
static int g_three = 100;                                          /* g_lock; picture.h, pic_three */
static volatile int g_on;                                          /* the game is loaded */
static ANativeWindow *g_window2; static int g_w2, g_h2;             /* the second one */
static ANativeWindow *g_window; static int g_w, g_h;                /* the screen, if it came before the game; g_lock */
static void ended(void) { order("end", ""); usleep(400000); }       /* Java takes the activity away first, or Android would start it once more */
static void *leave(void *x)                                       /* the launcher ended "the game" (play.c): so does this */
{
    struct pollfd p = {.fd = 1};
    (void)x;
    for (;;) {
        const int r = poll(&p, 1, 500);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 || (p.revents & (POLLERR | POLLHUP))) break;
        usleep(200000);
    }
    ended(); _exit(0);
}
static void start(const char *game, const char *kit, char **more, int n)
{
    char so[700], p[700], *argv[70];
    snprintf(so, sizeof so, "%s/game.so", game);
    setenv("SM64DS_LIBS", g_libs, 1);                             /* driver.c */
    void *l = dlopen(so, RTLD_NOW | RTLD_GLOBAL);
    int (*const run_game)(int, char **) = l ? (int (*)(int, char **))dlsym(l, "main") : NULL;
    void (**const left)(void) = l ? (void (**)(void))dlsym(l, "host_leave") : NULL;
    if (!run_game || !left) { fprintf(stderr, "[app] %s\n", dlerror()); SAY("no game: %s", dlerror()); ended(); _exit(1); }
    *left = ended;
    void (**const ask)(const char *, const char *) = (void (**)(const char *, const char *))dlsym(l, "host_ask"); if (ask) *ask = order;
    static const struct { const char *name; void **to; } want[] = {{"pic_surface", (void **)&g_game.surface}, {"host_pad", (void **)&g_game.pad}, {"host_press", (void **)&g_game.press}, {"host_letter", (void **)&g_game.letter},
        {"screen_mouse", (void **)&g_game.mouse}, {"second_surface", (void **)&g_game.second_surface}, {"second_touch", (void **)&g_game.second_touch}, {"host_mouse_by", (void **)&g_game.by}, {"host_wheel", (void **)&g_game.wheel}, {"pic_three", (void **)&g_game.three}, {"host_away", (void **)&g_game.away}, {"host_quit", (void **)&g_game.quit}, {"host_state", (void **)&g_game.state}, {"host_pasted", (void **)&g_game.pasted}};
    for (size_t i = 0; i < sizeof want / sizeof *want; ++i) if (!(*want[i].to = dlsym(l, want[i].name))) { fprintf(stderr, "[app] the game has no %s\n", want[i].name); ended(); _exit(1); }
    pthread_mutex_lock(&g_lock);
    if (g_window) g_game.surface(g_window, g_w, g_h);
    if (g_window2) g_game.second_surface(g_window2, g_w2, g_h2);
    g_game.three(g_three);
    g_on = 1;
    pthread_mutex_unlock(&g_lock);
    snprintf(p, sizeof p, "%s/dev/bin/mod", g_in); setenv("X86_MOD_SH", p, 1);
    snprintf(p, sizeof p, "Z:%s", kit); setenv("SM64DS_ASSET_ROOT", p, 1);
    setenv("X86_DIR", game, 1);
    snprintf(p, sizeof p, "%d", g_hz); setenv("SM64DS_SCREEN_HZ", p, 1);
    snprintf(p, sizeof p, "Z:%s/screenshots", g_out); setenv("SM64DS_SHOT_DIR", p, 1);        /* App.java, downloads() */
    if (chdir(kit)) {}
    argv[0] = so; argv[1] = (char *)game; argv[2] = (char *)kit;
    for (int i = 0; i < n; ++i) argv[3 + i] = more[i];
    argv[3 + n] = NULL;
    SAY("the game starts");
    exit(run_game(3 + n, argv));
}
static void *game_run(void *x)
{
    (void)x;
    char p[700], game[600], kit[600], *more[64];
    static char env[1 << 16];
    int args = 0;
    snprintf(p, sizeof p, "%s/run/play", g_in);
    const int f = open(p, O_RDONLY);
    const ssize_t n = f >= 0 ? read(f, env, sizeof env - 1) : -1;
    if (n < 0) { order("end", ""); return NULL; }                   /* nobody asked: Android brought it back by itself */
    close(f); unlink(p);
    for (char *e = env; e < env + n; e += strlen(e) + 1) { if (*e == 1 && args < 64) more[args++] = e + 1; else if (strchr(e, '=')) putenv(e); }
    common();
    if (getenv("SM64DS_BENCH_DIR")) order("benchmark ", getenv("SM64DS_BENCH_DIR"));
    snprintf(p, sizeof p, "%s/run/out", g_in);
    signal(SIGPIPE, SIG_IGN);
    into(p, 0);
    pthread_t t;
    if (getenv("SM64DS_LOG") || getenv("SM64DS_BENCH")) { pthread_create(&t, NULL, leave, NULL); pthread_detach(t); }
    snprintf(kit, sizeof kit, "%s/kit", g_in); snprintf(game, sizeof game, "%s/game", g_in);
    start(game, kit, more, args);
    return NULL;
}

/* ---------------------------------------------------------------- the launcher's activity */
static Link *g_link;
static int g_pads = -1;
static volatile int g_drawn;                                       /* the launcher has drawn since it was started */

static int have(const char *dir, const char *name) { char p[700]; snprintf(p, sizeof p, "%s/%s", dir, name); return !access(p, R_OK); }

/* how far the compiler or the download is: the log's last line "at N of M", and perhaps ", N s left" */
static int percent(int *left)
{
    char p[600], b[200] = "";
    int at, of, r = -1;                                    /* nothing to count yet: the bar just moves */
    snprintf(p, sizeof p, "%s/translate.log", g_out);
    const int f = open(p, O_RDONLY);
    if (f < 0) return -1;
    const off_t n = lseek(f, 0, SEEK_END);
    if (pread(f, b, sizeof b - 1, n > 199 ? n - 199 : 0) > 0) for (char *s = b; (s = strstr(s, "at ")); s += 3) if ((*left = -1, sscanf(s, "at %d of %d, %d s left", &at, &of, left)) >= 2 && of > 0) r = 100 * at / of;
    if (r >= 0 && of == 6 && strstr(b, "profile ")) *left = -2;
    close(f);
    return r;
}

/* Drives.java: the drive the player chose for the download and the build, if it is there; else the phone */
static void work_place(void)
{
    char p[700], line[1024] = "";
    snprintf(p, sizeof p, "%s/build.place", g_in);
    FILE *f = fopen(p, "r");
    if (f) { if (!fgets(line, sizeof line, f)) *line = 0; fclose(f); }
    line[strcspn(line, "\n")] = 0;
    unsetenv("SM64DS_WORK");
    if (!*line) return;
    mkdir(line, 0700);
    snprintf(p, sizeof p, "%s/.try", line);
    const int o = open(p, O_WRONLY | O_CREAT, 0600);
    if (o >= 0) { close(o); unlink(p); setenv("SM64DS_WORK", line, 1); }
    fprintf(stderr, o >= 0 ? "[app] building on %s\n" : "[app] %s cannot be written: building on the phone\n", line);
}

/* everything the launcher needs, step by step; what is there already costs nothing. 0: it is all there */
static int prepare(void)
{
    char from[600], kit[600], part[620], p[700], q[700], log[600];
    snprintf(from, sizeof from, "%s/kit", g_out); snprintf(kit, sizeof kit, "%s/kit", g_in); snprintf(part, sizeof part, "%s.part", kit); snprintf(log, sizeof log, "%s/translate.log", g_out);
    unlink(log);
    work_place();
    if (access(kit, F_OK) && errno == ENOENT && have(from, "walk_window.exe")) {
        tell("Copying the game", -1, 0);
        run((char *[]){"/system/bin/rm", "-rf", part, NULL}, log, NULL);
        if (run((char *[]){"/system/bin/cp", "-r", from, part, NULL}, log, NULL) || rename(part, kit)) { tell("The game could not be copied. Is there enough free space?", -3, 0); return -1; }
    }
    tell("Unpacking", -1, 0);
    *g_id = 0;
    if (unpack_dev()) { tell("The app's tools could not be unpacked. Is there enough free space?", -3, 0); return -1; }
    const int new = !have(kit, "walk_window.exe");
    tell(new ? "Fetching the newest release from tangos.dev" : "Looking at the game", new ? 0 : -1, 0);
    for (int r; (r = make("fetch.py", kit, g_out));) {
        if (r != 2 && r != 3) { tell("The game files could not be installed. Check free space and translate.log.", -3, 0); return -1; }
        if (r == 2) { tell("The release could not be fetched. Is there a connection? Trying again soon.", -1, 0); sleep(20); }
        else { tell("The game needs your own copy of Super Mario 64 DS: the dump of a European cartridge, a .nds file.", -2, 0); while (!have(g_out, "rom.nds")) usleep(300000); }
    }
    unlink(log);
    tell("Getting the launcher ready", -1, 0);
    snprintf(p, sizeof p, "%s/launcher", g_in);
    if (make("fit.py", kit, p)) { tell("The launcher could not be made ready for Android.", -3, 0); return -1; }
    work_place();                                                  /* the player may have chosen while the ROM was asked for */
    snprintf(p, sizeof p, "%s/game", g_in);
    tell("Checking the game for this phone. If it needs a rebuild, you can leave the app while it finishes.", 0, 0);
    if (make("translate.py", kit, p)) { tell("The game could not be built.", -3, 0); return -1; }
    snprintf(q, sizeof q, "%s/sm64ds", kit); program("x_play", q);
    snprintf(q, sizeof q, "%s/bin", g_in); mkdir(q, 0700);
    snprintf(q, sizeof q, "%s/bin/xdg-open", g_in); program("x_play", q);
    make("settings.py", kit, NULL);
    tell("", -1, 1);
    return 0;
}

static pid_t launcher_start(void)
{
    char d[600], kit[600], dll[700], env[14][1300];
    snprintf(kit, sizeof kit, "%s/kit", g_in); snprintf(d, sizeof d, "%s/dev", g_in); snprintf(dll, sizeof dll, "%s/launcher/SM64DSLauncher.Ava.dll", g_in);
    const char *path = getenv("PATH");
    snprintf(env[0], 1300, "LD_LIBRARY_PATH=%s/ssl:%s/launcher", d, g_in); snprintf(env[1], 1300, "HOME=%s/home", g_in);
    snprintf(env[2], 1300, "SM64DS_KIT=%s", kit); snprintf(env[3], 1300, "SM64DS_LOG=%s/run.log", g_out);
    snprintf(env[4], 1300, "PATH=%s/bin:%s", g_in, path ? path : "/system/bin"); snprintf(env[5], 1300, "DOTNET_STARTUP_HOOKS=%s/launcher/hook.dll", d);
    snprintf(env[6], 1300, "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1"); snprintf(env[7], 1300, "DOTNET_OPENSSL_VERSION_OVERRIDE=3"); snprintf(env[8], 1300, "SSL_CERT_FILE=%s/trusted.pem", g_in);
    snprintf(env[9], 1300, "%s/bin/dn", d); snprintf(env[10], 1300, "%s/dotnet", d); snprintf(env[11], 1300, "%s/launcher.log", g_out);
    snprintf(env[12], 1300, "SM64DS_REPORTS=%s/reports", g_out);           /* where F6 leaves its reports: StartupHook.cs */
    snprintf(env[13], 1300, "SM64DS_SCREEN_HZ=%d", g_hz);
    mkdir(env[1] + 5, 0700);
    const pid_t p = fork();
    if (p) return p;
    sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);          /* Android blocks SIGUSR1 in an app: that is F6 (win_ui.c, report_key) */
    umask(077);                                                    /* the sign-in it keeps is for this app only: winlibs.c */
    const int o = messages(env[11], O_CREAT | O_TRUNC);
    dup2(o, 1); dup2(o, 2);
    if (chdir(g_out)) _exit(126);
    execv("/system/bin/env", (char *[]){"/system/bin/env", env[0], env[1], env[2], env[3], env[4], env[5], env[6], env[7], env[8], env[12], env[13], env[9], env[10], dll, getenv("SM64DS_LAUNCHER") ? "--launcher" : NULL, NULL});
    _exit(127);
}

static long long changed(void)                                    /* the launcher brings its updates itself */
{
    char p[700];
    struct stat a = {0}, b = {0};
    snprintf(p, sizeof p, "%s/kit/SM64DSLauncher.exe", g_in); stat(p, &a);
    snprintf(p, sizeof p, "%s/kit/walk_window.exe", g_in); stat(p, &b);
    return (long long)a.st_mtime * 31 + a.st_size + (long long)b.st_mtime * 37 + b.st_size;
}

/* a line another program left in DIR/NAME */
static int asked(const char *dir, const char *name, char *line, size_t n)
{
    char p[700];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    const int r = fgets(line, (int)n, f) != NULL;
    fclose(f); unlink(p);
    return r;
}

/* after a failure: until the player says "Try again" */
static int g_retry;                                           /* g_lock */
static pthread_cond_t g_retry_cv = PTHREAD_COND_INITIALIZER;
static void retried(void)
{
    pthread_mutex_lock(&g_lock);
    while (!g_retry) pthread_cond_wait(&g_retry_cv, &g_lock);
    g_retry = 0;
    pthread_mutex_unlock(&g_lock);
}

static void *launcher_run(void *x)
{
    (void)x;
    char p[700], line[2048];
    snprintf(p, sizeof p, "%s/app.log", g_out); into(p, O_CREAT | O_TRUNC);
    common();
    const char *dir = getenv("SM64DS_SCREEN");
    for (const char **n = (const char *[]){"play", "again", "open", "pick", "out", "screen", NULL}; *n; ++n) { snprintf(p, sizeof p, "%s/%s", dir, *n); unlink(p); }
    snprintf(p, sizeof p, "%s/screen", dir);
    int f;
    Link *link;
    for (;;) {
        f = open(p, O_RDWR | O_CREAT, 0600);
        link = f >= 0 && !ftruncate(f, LINK_SIZE) ? mmap(NULL, LINK_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0) : MAP_FAILED;
        if (f >= 0) close(f);
        if (link != MAP_FAILED) break;
        tell("There is not enough free space.", -3, 0); retried();
    }
    link->screen = g_screen;
    snprintf(p, sizeof p, "%s/pad", dir);
    g_pads = open(p, O_RDWR | O_CREAT | O_TRUNC, 0600);            /* the gamepad, for the page where buttons are chosen: winlibs.c */
    g_link = link;
    if (getenv("SM64DS_LEVEL")) {                                  /* tests: a level at once, without the launcher */
        while (prepare()) sleep(5);
        char q[700]; snprintf(q, sizeof q, "%s/run.log", g_out); f = messages(q, O_CREAT | O_TRUNC); if (f >= 0) close(f);
        snprintf(p, sizeof p, "%s/out", dir); unlink(p); if (symlink(q, p)) {}
        snprintf(p, sizeof p, "%s/play", dir);
        FILE *g = fopen(p, "w"); if (g) { fputs("X86_=1", g); fputc(0, g); fclose(g); }
        order("play", "");
        return NULL;
    }
    for (;;) {
        if (prepare()) { retried(); continue; }
        tell("Tango's launcher starts", -1, 1);
        const long long was = changed();
        const uint32_t before = atomic_load(&link->serial);
        atomic_store(&link->out, atomic_load(&link->in));
        const pid_t child = launcher_start();
        int st = 0, begun = 0, playing = 0;
        if (child <= 0) { tell("Tango's launcher could not be started. Try again.", -3, 0); retried(); continue; }
        pid_t r;
        SAY("the launcher starts");
        while ((r = wait_for(child, &st, WNOHANG)) == 0) {
            usleep(playing && !begun ? 100000 : 20000);
            if (!g_drawn && atomic_load(&link->serial) != before) g_drawn = 1;
            if (!playing) {
                if (asked(dir, "open", line, sizeof line)) order("open ", line);
                if (asked(dir, "pick", line, sizeof line)) order("pick ", line);
            }
            /* the game: its activity takes the screen, and here this only waits. A file that stays: the game was started anew for another world, or Android was asked too early */
            snprintf(p, sizeof p, "%s/play", dir);
            const int wanted = !access(p, F_OK);
            if (wanted && !begun && changed() != was) { unlink(p); stop(child, &st); break; }      /* PLAY straight after an update: the new game has to be made first */
            if (wanted && begun++ % 100 == 0) order("play", "");
            if (!wanted) begun = 0;
            if (begun > 1000) { unlink(p); snprintf(p, sizeof p, "%s/out", dir); const int o = open(p, O_WRONLY | O_NONBLOCK); if (o >= 0) close(o); fprintf(stderr, "[app] the game did not start\n"); }
            snprintf(p, sizeof p, "%s/out", dir);
            const int now = !access(p, F_OK);
            if (playing && !now) order("back", "");
            playing = now;
        }
        g_drawn = 0;
        if (r < 0) { stop(child, &st); tell("The launcher's status could not be read. Try again.", -3, 0); retried(); continue; }
        fprintf(stderr, "[app] the launcher ended: %x\n", st);
        if (changed() != was) continue;                             /* an update: all of it again with the new version */
        if (!st) { order("end", ""); return NULL; }
        tell("Tango's launcher stopped by itself.", -3, 0); retried();
    }
}

/* ---------------------------------------------------------------- App.java */
static void text(JNIEnv *e, jstring s, char *to, size_t n) { const char *c = (*e)->GetStringUTFChars(e, s, NULL); snprintf(to, n, "%s", c ? c : ""); if (c) (*e)->ReleaseStringUTFChars(e, s, c); }
static void begin(JNIEnv *e, jclass c, jobject assets, jstring out, jstring in, jstring libs, jint w, jint h, jint hz, jboolean game)
{
    (void)c;
    static int up; if (up++) return;
    g_assets = AAssetManager_fromJava(e, (*e)->NewGlobalRef(e, assets));
    text(e, out, g_out, sizeof g_out); text(e, in, g_in, sizeof g_in); text(e, libs, g_libs, sizeof g_libs);
    g_screen = (uint32_t)(w > h ? w : h) | (uint32_t)(w > h ? h : w) << 16;
    g_hz = hz;
    mkdir(g_in, 0700);
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 64u << 20); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, game ? game_run : launcher_run, NULL)) SAY("no thread");
}
static jstring orders(JNIEnv *e, jclass c)
{
    (void)c;
    static char s[2100]; int any;
    pthread_mutex_lock(&g_lock);
    if ((any = g_first != g_last)) memcpy(s, g_orders[g_first++ & 7], sizeof s);
    pthread_mutex_unlock(&g_lock);
    for (char *p = s; *p; ++p) if (*p & 0x80) *p = '?';              /* JNI wants its own kind of UTF-8; addresses and paths are plain */
    return any ? (*e)->NewStringUTF(e, s) : NULL;
}
static jstring said(JNIEnv *e, jclass c, jintArray to)
{
    (void)c;
    char s[700]; int left = -1;
    pthread_mutex_lock(&g_lock); snprintf(s, sizeof s, "%s", g_work.say); const int p = g_work.percent; pthread_mutex_unlock(&g_lock);
    const int r = p >= 0 ? percent(&left) : p;
    if (p >= 0 && r >= 0 && left >= 0) { const size_t n = strlen(s); snprintf(s + n, sizeof s - n, left < 90 ? "\nAbout a minute left." : "\nAbout %d minutes left.", (left + 30) / 60); }
    if (left == -2) snprintf(s, sizeof s, "Testing compiler settings. About half a minute.");
    (*e)->SetIntArrayRegion(e, to, 0, 1, (const jint[]){r});
    return (*e)->NewStringUTF(e, s);
}
/* the launcher's picture. 0: none yet, 1: as before, 2: a new one is in the bitmap */
static jint picture(JNIEnv *e, jclass c, jobject bitmap)
{
    (void)c;
    Link *const l = g_link;
    void *to; AndroidBitmapInfo i;
    if (l) atomic_fetch_add(&l->looks, 1);
    if (!l || !g_drawn) return 0;
    const uint32_t n = atomic_load(&l->serial);
    if (n == atomic_load(&l->taken)) return 1;
    if (AndroidBitmap_getInfo(e, bitmap, &i) || i.width != LINK_W || i.height != LINK_H || i.stride != LINK_W * 4 || AndroidBitmap_lockPixels(e, bitmap, &to)) return 1;
    memcpy(to, (const uint8_t *)l + LINK_PICTURES + (size_t)(atomic_load(&l->front) & 1) * LINK_W * LINK_H * 4, LINK_W * LINK_H * 4);
    AndroidBitmap_unlockPixels(e, bitmap);
    atomic_store(&l->taken, n);
    return 2;
}
static jboolean home(JNIEnv *e, jclass c) { (void)e; (void)c; return g_link && g_drawn && atomic_load(&g_link->home); }
static jint aim(JNIEnv *e, jclass c, jintArray to)
{
    (void)c;
    if (!g_link || !g_drawn) return 0;
    const uint32_t at = atomic_load(&g_link->aim_at), size = atomic_load(&g_link->aim_size);
    (*e)->SetIntArrayRegion(e, to, 0, 5, (const jint[]){(jint)(at & 0xFFFF), (jint)(at >> 16), (jint)(size & 0xFFFF), (jint)(size >> 16), (jint)atomic_load(&g_link->aim_slides)});
    return (jint)atomic_load(&g_link->aims);
}
static void retry(JNIEnv *e, jclass c)
{
    (void)e; (void)c;
    pthread_mutex_lock(&g_lock); g_retry = 1; pthread_cond_signal(&g_retry_cv); pthread_mutex_unlock(&g_lock);
}
static jint writing(JNIEnv *e, jclass c) { (void)e; (void)c; return g_link && g_drawn ? (jint)atomic_load(&g_link->text) : 0; }
static void event(JNIEnv *e, jclass c, jint m, jint w, jint l)      /* from one thread only */
{
    (void)e; (void)c;
    Link *const k = g_link;
    if (!k || !g_drawn) return;
    const uint32_t i = atomic_load(&k->in);
    if (i - atomic_load(&k->out) >= LINK_EVENTS) return;
    k->event[i % LINK_EVENTS].message = (uint32_t)m; k->event[i % LINK_EVENTS].w = (uint32_t)w; k->event[i % LINK_EVENTS].l = (uint32_t)l;
    atomic_store(&k->in, i + 1);
}
static void pad(JNIEnv *e, jclass c, jint from, jboolean on, jint buttons, jfloat lt, jfloat rt, jfloat lx, jfloat ly, jfloat rx, jfloat ry)
{
    (void)e; (void)c;
#define AXIS(v) ((int16_t)((v) < -1 ? -32767 : (v) > 1 ? 32767 : (v) * 32767))
    const HostPad p = {on, (uint32_t)buttons, (uint8_t)(AXIS(lt) < 0 ? 0 : AXIS(lt) >> 7), (uint8_t)(AXIS(rt) < 0 ? 0 : AXIS(rt) >> 7), AXIS(lx), AXIS(ly), AXIS(rx), AXIS(ry)};
    if (g_on) g_game.pad(from, &p);
    if (g_pads < 0 || !from) return;
    static struct { uint32_t packet; uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } x;                             /* winlibs.c, XState */
    ++x.packet; x.buttons = (uint16_t)p.buttons; x.lt = p.lt; x.rt = p.rt; x.lx = p.lx; x.ly = p.ly; x.rx = p.rx; x.ry = p.ry;
    if (!on ? ftruncate(g_pads, 0) : pwrite(g_pads, &x, sizeof x, 0) < 0) {}
}
static jboolean pad_asked(JNIEnv *e, jclass c)                         /* winlibs.c writes behind the gamepad when it was asked, in ms */
{
    (void)e; (void)c;
    uint32_t then; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return g_pads >= 0 && pread(g_pads, &then, sizeof then, 16) == sizeof then && (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000) - then < 250;
}
static void surface(JNIEnv *e, jclass c, jobject s, jint w, jint h)
{
    (void)c;
    ANativeWindow *const now = s ? ANativeWindow_fromSurface(e, s) : NULL, *was;
    pthread_mutex_lock(&g_lock);
    was = g_window; g_window = now; g_w = w; g_h = h;
    if (g_on) g_game.surface(now, w, h);                            /* comes back when nothing uses the old one */
    pthread_mutex_unlock(&g_lock);
    if (was) ANativeWindow_release(was);
}
static void second_surface(JNIEnv *e, jclass c, jobject s, jint w, jint h)
{
    (void)c;
    ANativeWindow *const now = s ? ANativeWindow_fromSurface(e, s) : NULL, *was;
    pthread_mutex_lock(&g_lock);
    was = g_window2; g_window2 = now; g_w2 = w; g_h2 = h;
    if (g_on) g_game.second_surface(now, w, h);
    pthread_mutex_unlock(&g_lock);
    if (was) ANativeWindow_release(was);
}
static void second(JNIEnv *e, jclass c, jfloat x, jfloat y, jboolean down) { (void)e; (void)c; if (g_on) g_game.second_touch(x, y, down); }
static void press(JNIEnv *e, jclass c, jint vk, jboolean down) { (void)e; (void)c; if (g_on) g_game.press(vk, down); }
static void letter(JNIEnv *e, jclass c, jint l) { (void)e; (void)c; if (g_on) g_game.letter((uint32_t)l); }
static void mouse(JNIEnv *e, jclass c, jint x, jint y, jint button, jboolean down) { (void)e; (void)c; if (g_on) g_game.mouse(x, y, button, down); }
static void mouse_by(JNIEnv *e, jclass c, jint x, jint y) { (void)e; (void)c; if (g_on) g_game.by(x, y); }
static void wheel(JNIEnv *e, jclass c, jint n) { (void)e; (void)c; if (g_on) g_game.wheel(n); }
static void away(JNIEnv *e, jclass c, jboolean on) { (void)e; (void)c; if (g_on) g_game.away(on); }
static void quit(JNIEnv *e, jclass c) { (void)e; (void)c; if (g_on) g_game.quit(); }
static void pasted(JNIEnv *e, jclass c, jstring s) { (void)c; char t[512]; text(e, s, t, sizeof t); if (g_on) g_game.pasted(t); }
static void three(JNIEnv *e, jclass c, jint percent) { (void)e; (void)c; pthread_mutex_lock(&g_lock); g_three = percent; if (g_on) g_game.three(percent); pthread_mutex_unlock(&g_lock); }
static jint state(JNIEnv *e, jclass c) { (void)e; (void)c; return g_on ? g_game.state() : 0; }

__attribute__((visibility("default"))) jint JNI_OnLoad(JavaVM *vm, void *none)
{
    (void)none;
    JNIEnv *e;

    if ((*vm)->GetEnv(vm, (void **)&e, JNI_VERSION_1_6)) return -1;
    static const JNINativeMethod it[] = {
        {"begin", "(Landroid/content/res/AssetManager;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;IIIZ)V", (void *)begin}, {"order", "()Ljava/lang/String;", (void *)orders}, {"said", "([I)Ljava/lang/String;", (void *)said},
        {"picture", "(Landroid/graphics/Bitmap;)I", (void *)picture}, {"writing", "()I", (void *)writing}, {"aim", "([I)I", (void *)aim}, {"retry", "()V", (void *)retry}, {"home", "()Z", (void *)home}, {"event", "(III)V", (void *)event}, {"pad", "(IZIFFFFFF)V", (void *)pad}, {"asked", "()Z", (void *)pad_asked}, {"surface", "(Landroid/view/Surface;II)V", (void *)surface},
        {"secondSurface", "(Landroid/view/Surface;II)V", (void *)second_surface}, {"second", "(FFZ)V", (void *)second},
        {"press", "(IZ)V", (void *)press}, {"letter", "(I)V", (void *)letter}, {"mouse", "(IIIZ)V", (void *)mouse}, {"mouseBy", "(II)V", (void *)mouse_by}, {"wheel", "(I)V", (void *)wheel}, {"three", "(I)V", (void *)three}, {"away", "(Z)V", (void *)away}, {"quit", "()V", (void *)quit}, {"pasted", "(Ljava/lang/String;)V", (void *)pasted}, {"state", "()I", (void *)state}};
    const jclass c = (*e)->FindClass(e, "io/github/mitch030504/sm64ds/App");
    return c && !(*e)->RegisterNatives(e, c, it, sizeof it / sizeof *it) ? JNI_VERSION_1_6 : -1;
}
