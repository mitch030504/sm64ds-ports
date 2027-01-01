/* port/x86/plain.h -- for win.c: what it needs of Linux that iOS hasn't, in ways both have. -DPLAIN builds a Linux version like that, to compare. Test: cc -DPLAIN_TEST -DPLAIN -x c plain.h -lpthread && ./a.out */
#ifndef X86_PLAIN_H
#define X86_PLAIN_H
#if defined __APPLE__ && !defined PLAIN
#define PLAIN 1
#endif
#include <pthread.h>
#include <stdint.h>
#include <time.h>

#ifdef __APPLE__                                 /* for win_file.c and win_net.c. A signal at a closed connection is off for the whole program (win.c), and it starts no others */
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#define st_mtim st_mtimespec
#define st_atim st_atimespec
#define SOCK_CLOEXEC 0
#define pipe2(p, how) pipe(p)
#define accept4(s, a, n, how) accept(s, a, n)
#define getrandom(to, n, how) (arc4random_buf(to, n), 0)
#endif

/* a condition with a time on CLOCK_MONOTONIC */
static inline void cond_make(pthread_cond_t *c)
{
#ifdef __APPLE__
    pthread_cond_init(c, NULL);
#else
    pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(c, &a); pthread_condattr_destroy(&a);
#endif
}
static inline int cond_by(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t)
{
#ifdef __APPLE__
    struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t d = (int64_t)(t->tv_sec - now.tv_sec) * 1000000000 + t->tv_nsec - now.tv_nsec; if (d < 0) d = 0;
    return pthread_cond_timedwait_relative_np(c, m, &(struct timespec){(time_t)(d / 1000000000), (long)(d % 1000000000)});
#else
    return pthread_cond_timedwait(c, m, t);
#endif
}

#ifdef PLAIN
/* a count to wait for, instead of semaphore.h */
typedef struct { pthread_mutex_t m; pthread_cond_t c; unsigned n; } Sem;
static inline int sem_make(Sem *s)
{
    if (pthread_mutex_init(&s->m, NULL)) return -1;
    if (pthread_cond_init(&s->c, NULL)) { pthread_mutex_destroy(&s->m); return -1; }
    s->n = 0; return 0;
}
static inline void sem_free(Sem *s) { pthread_cond_destroy(&s->c); pthread_mutex_destroy(&s->m); }
static inline void sem_give(Sem *s) { pthread_mutex_lock(&s->m); ++s->n; pthread_cond_signal(&s->c); pthread_mutex_unlock(&s->m); }
static inline void sem_take(Sem *s) { pthread_mutex_lock(&s->m); while (!s->n) pthread_cond_wait(&s->c, &s->m); --s->n; pthread_mutex_unlock(&s->m); }

/* PAGES of 16 KB on a program that counts in 4 KB: four of its pages have one protection, the most any of them wants. A page that is watched (its first write
   has to be seen) keeps its three neighbours closed for writing with it, and a write to any of the four counts for all watched ones. */
enum { NOT, READ, WRITE, HOST_PAGE = 16384, IN_ONE = HOST_PAGE / 4096 };
static inline int page_level(const uint8_t want[IN_ONE], const uint8_t watch[IN_ONE])
{
    int l = NOT, w = 0;
    for (int k = 0; k < IN_ONE; ++k) { if (want[k] > l) l = want[k]; w |= watch[k] == 1; }
    return w && l > READ ? READ : l;
}
#else
#include <semaphore.h>
typedef sem_t Sem;
static inline int sem_make(Sem *s) { return sem_init(s, 0, 0); }
static inline void sem_free(Sem *s) { sem_destroy(s); }
static inline void sem_give(Sem *s) { sem_post(s); }
static inline void sem_take(Sem *s) { while (sem_wait(s)) { } }
#endif

#ifdef PLAIN_TEST
#include <assert.h>
#include <stdio.h>
static Sem g_a, g_b;
static void *other(void *x) { for (int i = 0; i < 100000; ++i) { sem_take(&g_a); ++*(int *)x; sem_give(&g_b); } return NULL; }
int main(void)
{
    assert(page_level((uint8_t[]){0, 0, 0, 0}, (uint8_t[]){0, 0, 0, 0}) == NOT && page_level((uint8_t[]){0, 1, 0, 0}, (uint8_t[]){0, 0, 0, 0}) == READ);
    assert(page_level((uint8_t[]){0, 1, 2, 0}, (uint8_t[]){0, 0, 0, 0}) == WRITE && page_level((uint8_t[]){2, 2, 2, 2}, (uint8_t[]){0, 0, 1, 2}) == READ);
    assert(page_level((uint8_t[]){2, 2, 2, 2}, (uint8_t[]){2, 2, 0, 0}) == WRITE);
    int n = 0; pthread_t t; sem_make(&g_a); sem_make(&g_b); pthread_create(&t, NULL, other, &n);
    for (int i = 0; i < 100000; ++i) { sem_give(&g_a); sem_take(&g_b); assert(n == i + 1); }
    pthread_join(t, NULL);
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; pthread_cond_t c; cond_make(&c); struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); b = a; b.tv_nsec += 50000000; if (b.tv_nsec >= 1000000000) { b.tv_nsec -= 1000000000; ++b.tv_sec; }
    pthread_mutex_lock(&m); while (!cond_by(&c, &m, &b)) { } pthread_mutex_unlock(&m); clock_gettime(CLOCK_MONOTONIC, &b);
    const long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000; assert(ms >= 49 && ms < 2000);
    puts("plain: ok"); return 0;
}
#endif
#endif
