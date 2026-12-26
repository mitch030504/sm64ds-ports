/* port/android/native/clip.c -- x86/clip.h on Android: the clipboard is only reachable through Java, and only for the app that is looked at. */
#include <pthread.h>
#include <stdio.h>
#include <time.h>

#include "clip.h"
#include "touch.h"

void (*host_ask)(const char *what, const char *text);
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_come = PTHREAD_COND_INITIALIZER;
static char g_text[512];
static int g_waits;

void clip_put(const char *s) { if (host_ask) host_ask("copy ", s); }
void host_pasted(const char *s)
{
    pthread_mutex_lock(&g_mu);
    snprintf(g_text, sizeof g_text, "%s", s); g_waits = 0;
    pthread_cond_signal(&g_come);
    pthread_mutex_unlock(&g_mu);
}
int clip_get(char *to, int room)
{
    struct timespec t;
    if (!host_ask) return 0;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += 500000000; if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; ++t.tv_sec; }
    pthread_mutex_lock(&g_mu);
    g_waits = 1; *g_text = 0;
    host_ask("paste", "");
    while (g_waits && !pthread_cond_timedwait(&g_come, &g_mu, &t)) { }
    snprintf(to, (size_t)room, "%s", g_text);
    pthread_mutex_unlock(&g_mu);
    return *to != 0;
}
