/*
 * is_const.c — hal_is_const() on a PC (hal_sim.c): whether an address is in the program's own read-only
 * data, where the compiler puts the texts in the code.
 */
#include "sim.h"

#if defined(_WIN32)
#include <windows.h>

extern IMAGE_DOS_HEADER __ImageBase;

bool sim_is_const(const void *p)
{
    const char *base = (const char *)&__ImageBase;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + __ImageBase.e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        const char *at = base + s->VirtualAddress;
        if ((const char *)p >= at && (const char *)p < at + s->Misc.VirtualSize) {
            return !(s->Characteristics & IMAGE_SCN_MEM_WRITE);
        }
    }
    return false;
}
#elif defined(__APPLE__)
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>

bool sim_is_const(const void *p)
{
    unsigned long n = 0;
    const char *at = (const char *)getsegmentdata(&_mh_execute_header, "__TEXT", &n);
    return at && (const char *)p >= at && (const char *)p < at + n;
}
#else
extern const char __executable_start[], __data_start[]; /* the linker's: code and constants */

bool sim_is_const(const void *p)
{
    return (const char *)p >= __executable_start && (const char *)p < __data_start;
}
#endif
