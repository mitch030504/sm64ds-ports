/* port/android/native/driver.c -- another Vulkan driver than the phone's, if the player chose one (java/Driver.java, which has the same files), through libadrenotools (third_party/adrenotools).
   In the app's inner folder: driver/, the package; driver.on, there while it is chosen: its library's name, and in the second line its own; driver.trying, there until it has shown pictures.
   A start that finds driver.trying knows that the last one never came that far, and switches the driver off. Without driver.on nothing here does anything, and the library is not even loaded. */
#define DRIVER_C
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "driver.h"
#include "host.h"
#include "touch.h"
#ifdef __ANDROID__
#define OWN "the phone's own"
#else
#define OWN "the system's own"
#endif
#pragma weak host_ask                               /* not there in the test build for a PC */

#define X(f) PFN_##f p_##f = f;
VK_ALL(X)
#undef X

enum { ENOUGH = 300 };                              /* pictures after which a driver counts as working */
static char g_lib[128], g_name[200], g_tell[500];
static int g_chosen, g_left;

static char *at(char p[700], const char *more) { const char *h = getenv("HOME"); snprintf(p, 700, "%s/driver%s", h ? h : ".", more); return p; }

static void off(const char *why)
{
    char p[700];
    g_chosen = g_left = 0;
    if (unlink(at(p, ".on"))) host_log("[gx] %s: %s\n", p, strerror(errno));          /* driver.trying stays then, so that the next start does not try it either */
    else unlink(at(p, ".trying"));
    snprintf(g_tell, sizeof g_tell, "The graphics driver \"%s\" %s. The game uses the phone's own again. The file is kept: you can switch it on once more under \"Graphics driver\" in the menu beside the launcher.", g_name, why);
    host_log("[gx] %s\n", g_tell);
}

/* a driver can take the whole phone down with it: the mark has to be on the disk before */
static int mark(void)
{
    char p[700];
    const int f = open(at(p, ".trying"), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (f < 0) return errno;
    int e = fsync(f) ? errno : 0;
    close(f);
    const char *h = getenv("HOME");
    const int d = open(h ? h : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (!e && (d < 0 || fsync(d))) e = errno;
    if (d >= 0) close(d);
    if (e) unlink(p);
    return e;
}

void driver_open(void)
{
    const char *libs = getenv("SM64DS_LIBS");
    char p[700];
    FILE *f = libs ? fopen(at(p, ".on"), "r") : NULL;
    if (!f) return;
    const int whole = fgets(g_lib, sizeof g_lib, f) && fgets(g_name, sizeof g_name, f);
    fclose(f);
    g_lib[strcspn(g_lib, "\n")] = g_name[strcspn(g_name, "\n")] = 0;
    if (!whole || !*g_lib || strchr(g_lib, '/')) { off("could not be read"); return; }
    const int e = mark();
    if (e == EEXIST) { off("did not get the game going the last time"); return; }
    if (e) { host_log("[gx] %s: %s: the phone's own driver\n", at(p, ".trying"), strerror(e)); return; }
    snprintf(p, sizeof p, "%s/libadrenotools.so", libs);
    void *l = dlopen(p, RTLD_NOW | RTLD_LOCAL), *vk = NULL;
    void *(*const get)(int, int, const char *, const char *, const char *, const char *, const char *, void **) = l ? (void *(*)(int, int, const char *, const char *, const char *, const char *, const char *, void **))dlsym(l, "adrenotools_open_libvulkan") : NULL;
    if (get) vk = get(RTLD_NOW, 1, NULL, libs, at(p, "/"), g_lib, NULL, NULL);        /* 1: ADRENOTOOLS_DRIVER_CUSTOM */
    int all = vk != NULL;
#define X(f) void *const n_##f = all ? dlsym(vk, #f) : NULL; all = n_##f != NULL;
    VK_ALL(X)
#undef X
    if (!all) { const char *s = dlerror(); host_log("[gx] %s\n", s ? s : "libadrenotools does not work here"); off("could not be loaded"); return; }
#define X(f) p_##f = (PFN_##f)n_##f;
    VK_ALL(X)
#undef X
    g_chosen = 1; g_left = ENOUGH;
}

const char *driver_is(void)
{
    static char s[400];
    if (!g_chosen) return OWN;
    /* what libadrenotools can't load it quietly replaces by the phone's own */
    char want[140], line[1024]; int in = 0;
    snprintf(want, sizeof want, "/driver/%s", g_lib);
    FILE *f = fopen("/proc/self/maps", "r");
    while (f && !in && fgets(line, sizeof line, f)) in = strstr(line, want) != NULL;
    if (f) fclose(f);
    if (!in) { off("could not be loaded"); return OWN; }
    snprintf(s, sizeof s, "custom: %s, %s", g_name, g_lib);
    return s;
}

void driver_shown(void)
{
    char p[700];
    if (g_left && !--g_left) { unlink(at(p, ".trying")); host_log("[gx] the custom driver works\n"); }
}

void driver_clean(void)                                      /* only an orderly shutdown calls this */
{
    char p[700];
    if (g_chosen && g_left) { g_left = 0; unlink(at(p, ".trying")); host_log("[gx] the custom driver works\n"); }
}

void driver_tell(void) { if (*g_tell && &host_ask && host_ask) { host_ask("tell ", g_tell); *g_tell = 0; } }
