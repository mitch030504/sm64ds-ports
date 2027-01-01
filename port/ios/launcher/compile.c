/* port/ios/launcher/compile.c -- Mono's compiler (launcher/aot.py made a library of it) at work in this process, for phone/launcher.py: launcher_compile(LIBRARY, where its main() is, the arguments).
   It is meant for a Mac: what an older chip than Apple's M1 does not have is done by hand here, and no memory to run code from is asked for, which iOS gives to no app. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
typedef uint64_t u64; typedef uint32_t u32;

/* ---- what the chip does not have: ARMv8.1's changes of memory in one instruction, SHA3's logic, the dot product */
#define OP(T, ST) { volatile T *const p = (T *)at; T o = __atomic_load_n(p, 5), n, s = (T)rs; do { if (cas) { n = (T)rt; if (o != s) break; } else if (w >> 15 & 1) n = s; else switch (w >> 12 & 7) { \
    case 0: n = o + s; break; case 1: n = o & ~s; break; case 2: n = o ^ s; break; case 3: n = o | s; break; case 4: n = (ST)o > (ST)s ? o : s; break; case 5: n = (ST)o < (ST)s ? o : s; break; case 6: n = o > s ? o : s; break; default: n = o < s ? o : s; } \
    } while (!__atomic_compare_exchange_n(p, &o, n, 0, 5, 5)); old = o; }
static void by_hand(int sig, siginfo_t *info, void *context)
{
    (void)sig; (void)info; _STRUCT_MCONTEXT64 *const m = ((ucontext_t *)context)->uc_mcontext; u64 *const r = m->__ss.__x;      /* x0..x28, fp, lr, sp stand one after the other */
    const u32 w = *(const u32 *)m->__ss.__pc; uint8_t (*const v)[16] = (uint8_t (*)[16])m->__ns.__v;
    const uint8_t *const n = v[w >> 5 & 31], *const k = v[w >> 16 & 31]; uint8_t *const d = v[w & 31];
    const int cas = (w & 0x3FA07C00) == 0x08A07C00, ld = (w & 0x3F200C00) == 0x38200000 && (!(w >> 15 & 1) || (w >> 12 & 7) == 0);
    if ((w & 0xFFC08000) == 0xCE000000) {                        /* eor3, bcax */
        const uint8_t *const a = v[w >> 10 & 31]; uint8_t x[16];
        for (int i = 0; i < 16; ++i) x[i] = w >> 21 & 1 ? n[i] ^ (k[i] & ~a[i]) : n[i] ^ k[i] ^ a[i];
        memcpy(d, x, 16);
    } else if ((w & 0x9F20FC00) == 0x0E009400 && (w >> 22 & 3) == 2) {      /* sdot, udot */
        const int wide = w >> 30 & 1; u32 x[4] = {0}, o[4]; memcpy(o, d, 16);
        for (int i = 0; i < (wide ? 16 : 8); ++i) x[i / 4] += (u32)(w >> 29 & 1 ? n[i] * k[i] : (int8_t)n[i] * (int8_t)k[i]);
        for (int i = 0; i < 4; ++i) o[i] = i < (wide ? 4 : 2) ? o[i] + x[i] : 0;
        memcpy(d, o, 16);
    } else if (cas || ld) {
        const int base = w >> 5 & 31, to = cas ? w >> 16 & 31 : w & 31;
        const u64 at = base == 31 ? m->__ss.__sp : r[base], rs = (w >> 16 & 31) == 31 ? 0 : r[w >> 16 & 31], rt = (w & 31) == 31 ? 0 : r[w & 31]; u64 old;
        switch (w >> 30) { case 0: OP(uint8_t, int8_t) break; case 1: OP(uint16_t, int16_t) break; case 2: OP(u32, int32_t) break; default: OP(u64, int64_t) }
        if (to != 31) r[to] = old;
    } else { fprintf(stderr, "[launcher] the compiler: instruction %08x\n", w); signal(SIGILL, SIG_DFL); return; }
    m->__ss.__pc += 4;
}

/* ---- what it calls, in place of the system's */
static __thread int mine; static int ended;
static int my_sigaction(int s, const struct sigaction *a, struct sigaction *o) { return s == SIGILL && a ? 0 : sigaction(s, a, o); }
static void *my_mmap(void *a, size_t n, int p, int f, int d, off_t o) { return mmap(a, n, f & MAP_JIT || (p & 6) == 6 ? p & ~PROT_EXEC : p, f & ~MAP_JIT, d, o); }
static int my_mprotect(void *a, size_t n, int p) { return mprotect(a, n, p & ~PROT_EXEC); }
static void my_exit(int r) { ended = r ? r : -1; if (mine) pthread_exit(NULL); for (;;) pause(); }       /* it gives up; the app does not */
static void my_abort(void) { my_exit(134); }
static void give(const struct mach_header_64 *h, intptr_t slide)
{
    const struct { void *its, *ours; } swap[] = {{sigaction, my_sigaction}, {mmap, my_mmap}, {mprotect, my_mprotect}, {exit, my_exit}, {_exit, my_exit}, {abort, my_abort}};
    const struct load_command *c = (const void *)(h + 1);
    for (u32 i = 0; i < h->ncmds; ++i, c = (const void *)((const char *)c + c->cmdsize)) {
        const struct segment_command_64 *const g = (const void *)c; if (c->cmd != LC_SEGMENT_64 || strncmp(g->segname, "__DATA", 6)) continue;
        const struct section_64 *s = (const void *)(g + 1);
        for (u32 j = 0; j < g->nsects; ++j, ++s) {
            if ((s->flags & SECTION_TYPE) != S_NON_LAZY_SYMBOL_POINTERS && (s->flags & SECTION_TYPE) != S_LAZY_SYMBOL_POINTERS) continue;
            void **const p = (void **)(s->addr + (u64)slide);
            if (vm_protect(mach_task_self(), (vm_address_t)p, s->size, 0, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY)) continue;
            for (u64 k = 0; k < s->size / 8; ++k) for (u32 q = 0; q < sizeof swap / sizeof *swap; ++q) if (p[k] == swap[q].its) { p[k] = swap[q].ours; break; }
        }
    }
}

struct Job { int (*main)(int, char **, char **); int n; char **a; };
extern char **environ;
static void *work(void *x) { struct Job *const j = x; mine = 1; const int r = j->main(j->n, j->a, environ); ended = r ? r : -1; return NULL; }
/* 0: done. Once its worker starts, it is not made to begin again; earlier failures can be retried. */
__attribute__((visibility("default"), used)) int launcher_compile(const char *library, unsigned long at, int n, char **args)
{
    static int been; static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&one); if (been) { pthread_mutex_unlock(&one); return 1; }
    if (!dlopen(library, RTLD_NOW | RTLD_LOCAL)) { fprintf(stderr, "[launcher] %s\n", dlerror()); pthread_mutex_unlock(&one); return 2; }
    const char *const name = strrchr(library, '/'); const struct mach_header_64 *h = NULL; intptr_t slide = 0;
    for (u32 i = 0; i < _dyld_image_count(); ++i) { const char *const s = _dyld_get_image_name(i), *const e = s ? strrchr(s, '/') : NULL; if (e && !strcmp(e, name)) { h = (const void *)_dyld_get_image_header(i); slide = _dyld_get_image_vmaddr_slide(i); } }
    if (!h) { pthread_mutex_unlock(&one); return 3; }
    give(h, slide);
    struct sigaction was[32]; for (int i = 1; i < 32; ++i) sigaction(i, NULL, &was[i]);
    struct sigaction a = {.sa_sigaction = by_hand, .sa_flags = SA_SIGINFO | SA_RESTART}; sigaction(SIGILL, &a, NULL);
    struct Job j = {(int (*)(int, char **, char **))((const char *)h + at), n, args}; pthread_t t; pthread_attr_t b; pthread_attr_init(&b); pthread_attr_setstacksize(&b, 64 << 20);
    const int no = pthread_create(&t, &b, work, &j); if (!no) { been = 1; pthread_join(t, NULL); }
    for (int i = 1; i < 32; ++i) if (no || i != SIGILL) sigaction(i, &was[i], NULL);          /* SIGILL stays ours only while its threads may remain. */
    pthread_mutex_unlock(&one);
    return no ? 4 : ended == -1 ? 0 : ended;
}
