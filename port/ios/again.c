/* port/ios/again.c -- the game as often as one likes in one process, which iOS makes of the launcher and the game. A library stays loaded with whatever the last
   game left in its variables: again_keep, right after dlopen, copies them, and again_put puts them back once a game has ended (win_stays, x86/win.c).
   Test on a PC: again_test.c */
#ifndef __APPLE__
#define _GNU_SOURCE 1
#endif
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <mach-o/loader.h>
#else
#include <link.h>
#endif

static struct { void *at, *was; size_t n; } g_part[8];
static int g_parts;
static int part(void *at, size_t n)
{
    if (!n) return 0;
    if (g_parts == 8) return -1;
    void *const was = malloc(n); if (!was) return -1;
    g_part[g_parts].at = at; g_part[g_parts].was = memcpy(was, at, n); g_part[g_parts++].n = n;
    return 0;
}
#ifndef __APPLE__
static int look(struct dl_phdr_info *i, size_t s, void *base)
{
    (void)s; if ((void *)i->dlpi_addr != base) return 0;
    uintptr_t from = 0; for (int k = 0; k < i->dlpi_phnum; ++k) if (i->dlpi_phdr[k].p_type == PT_GNU_RELRO) from = i->dlpi_addr + ((i->dlpi_phdr[k].p_vaddr + i->dlpi_phdr[k].p_memsz) & ~4095ul);
    for (int k = 0; k < i->dlpi_phnum; ++k) {
        const ElfW(Phdr) *p = &i->dlpi_phdr[k]; uintptr_t a = i->dlpi_addr + p->p_vaddr; const uintptr_t e = a + p->p_memsz;
        if (p->p_type != PT_LOAD || !(p->p_flags & PF_W)) continue;
        if (from > a) a = from < e ? from : e;
        if (part((void *)a, e - a)) return -1;
    }
    return 1;
}
#endif
/* of the library that has this address; 0: done */
int again_keep(const void *in)
{
    Dl_info d; if (!dladdr(in, &d)) return -1;
#ifdef __APPLE__
    const struct mach_header_64 *const h = d.dli_fbase; const struct load_command *c = (const void *)(h + 1);
    uint64_t text = 0;
    for (uint32_t k = 0; k < h->ncmds; ++k, c = (const void *)((const char *)c + c->cmdsize)) {
        const struct segment_command_64 *const s = (const void *)c;
        if (c->cmd != LC_SEGMENT_64) continue;
        if (!strcmp(s->segname, "__TEXT")) text = s->vmaddr;
        if ((s->initprot & 2) && !(s->flags & SG_READ_ONLY) && part((char *)d.dli_fbase + (s->vmaddr - text), s->vmsize)) return -1;
    }
    return g_parts ? 0 : -1;
#else
    return dl_iterate_phdr(look, d.dli_fbase) == 1 && g_parts ? 0 : -1;
#endif
}
void again_put(void) { for (int k = 0; k < g_parts; ++k) memcpy(g_part[k].at, g_part[k].was, g_part[k].n); }
