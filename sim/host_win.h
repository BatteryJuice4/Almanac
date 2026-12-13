/*
 * host_win.h — what the simulator uses from POSIX that MinGW doesn't have, for Almanac
 * Studio's Windows build. Include it instead of those headers.
 */
#ifndef PDA_SIM_HOST_WIN_H
#define PDA_SIM_HOST_WIN_H
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <stdio.h>
#include <time.h>
#include <windows.h>
#undef near
#undef far

#define mkdir(path, mode) _mkdir(path)
#define timegm(tm)        _mkgmtime(tm)

/* Libraries (<dlfcn.h>) */
#define RTLD_NOW   0
#define RTLD_LOCAL 0

static inline void *dlopen(const char *path, int flags)
{
    (void)flags;
    return (void *)LoadLibraryA(path);
}

static inline void *dlsym(void *lib, const char *name)
{
    return (void *)(uintptr_t)GetProcAddress((HMODULE)lib, name);
}

static inline void dlclose(void *lib)
{
    FreeLibrary((HMODULE)lib);
}

static inline const char *dlerror(void)
{
    static char s[64];
    snprintf(s, sizeof(s), "Windows can't load it (error %lu)", (unsigned long)GetLastError());
    return s;
}

#endif
#endif
