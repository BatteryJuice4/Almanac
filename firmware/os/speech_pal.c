/*
 * speech_pal.c — SVOX Pico's files (picopal.h) on the OS's file system: Pico opens its voice
 * files with these, reads each whole into its memory and closes them. Built with
 * PICOPAL_ALMANAC_FS, which leaves picopal.c's stdio ones out (third_party/svox-pico/README.md).
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/speech.h"
#include "picopal.h"

typedef struct {
    int fd; /* -1: free */
    uint32_t pos, len;
} pal_file_t;

static pal_file_t s_files[2] = {{-1, 0, 0}, {-1, 0, 0}};

static pal_file_t *pf(picopal_File f)
{
    return (pal_file_t *)(void *)f;
}

picopal_File picopal_fopen(picopal_char filename[], picopal_access_mode mode)
{
    if (mode != PICOPAL_BINARY_READ && mode != PICOPAL_TEXT_READ) {
        return NULL; /* Pico only reads */
    }
    for (int i = 0; i < 2; i++) {
        if (s_files[i].fd < 0) {
            hal_fs_entry_t st;
            if (hal_fs_stat((const char *)filename, &st) != 0) {
                return NULL;
            }
            int fd = hal_fs_open((const char *)filename, HAL_FS_READ);
            if (fd < 0) {
                return NULL;
            }
            s_files[i].fd = fd;
            s_files[i].pos = 0;
            s_files[i].len = st.size;
            return (picopal_File)(void *)&s_files[i];
        }
    }
    return NULL;
}

/* speech.c, as a voice closes: any file Pico left open (it keeps a voice's files open until it is
 * done with them, and pico_terminate does not close them) closed, so the next voice has the
 * slots. */
void speech_pal_close_all(void)
{
    for (int i = 0; i < 2; i++) {
        if (s_files[i].fd >= 0) {
            hal_fs_close(s_files[i].fd);
            s_files[i].fd = -1;
        }
    }
}

/* Pico's memory protection hook (picoos.c's allocProtMem, on since speech.c opens Pico with it):
 * the voice's files and its engine's memory, each a block speech.c planned (speech_big_alloc),
 * so they need not lie in one place. They go back with the voice (speech_close). */
void *picopal_mpr_alloc(picopal_objsize_t size)
{
    return speech_big_alloc((size_t)size);
}

void picopal_mpr_free(void **p)
{
    *p = NULL; /* the whole voice's memory goes at once */
}

pico_status_t picopal_mpr_protect(void *addr, picopal_objsize_t len, picopal_int16 prot)
{
    (void)addr;
    (void)len;
    (void)prot;
    return PICO_OK;
}

picopal_File picopal_get_fnil(void)
{
    return NULL;
}

picopal_int8 picopal_is_fnil(picopal_File f)
{
    return f == NULL;
}

pico_status_t picopal_fflush(picopal_File f)
{
    (void)f;
    return PICO_OK;
}

pico_status_t picopal_fclose(picopal_File f)
{
    if (!f || pf(f)->fd < 0) {
        return PICO_EOF;
    }
    hal_fs_close(pf(f)->fd);
    pf(f)->fd = -1;
    return PICO_OK;
}

picopal_uint32 picopal_flength(picopal_File f)
{
    return f ? pf(f)->len : 0;
}

picopal_uint8 picopal_feof(picopal_File f)
{
    return !f || pf(f)->pos >= pf(f)->len;
}

pico_status_t picopal_fseek(picopal_File f, picopal_uint32 offset, picopal_int8 seekmode)
{
    if (!f) {
        return PICO_EOF;
    }
    pal_file_t *p = pf(f);
    uint32_t to = seekmode == PICOPAL_SEEK_CUR   ? p->pos + offset
                  : seekmode == PICOPAL_SEEK_END ? p->len + offset
                                                 : offset;
    if (to > p->len || hal_fs_seek(p->fd, to) != (int32_t)to) {
        return PICO_EOF;
    }
    p->pos = to;
    return PICO_OK;
}

picopal_objsize_t picopal_fread_bytes(picopal_File f, void *ptr, picopal_objsize_t objsize,
                                      picopal_uint32 nobj)
{
    if (!f || !objsize) {
        return 0;
    }
    pal_file_t *p = pf(f);
    uint32_t want = (uint32_t)objsize * nobj, got = 0;
    uint8_t *d = ptr;
    while (got < want) {
        int chunk = want - got > 32768u ? 32768 : (int)(want - got);
        int n = hal_fs_read(p->fd, d + got, chunk);
        if (n <= 0) {
            break;
        }
        got += (uint32_t)n;
    }
    p->pos += got;
    return (picopal_objsize_t)(got / objsize);
}

pico_status_t picopal_fget_char(picopal_File f, picopal_char *ch)
{
    *ch = '\0';
    return picopal_fread_bytes(f, ch, 1, 1) == 1 ? PICO_OK : PICO_EOF;
}

picopal_objsize_t picopal_fwrite_bytes(picopal_File f, void *ptr, picopal_objsize_t objsize,
                                       picopal_uint32 nobj)
{
    (void)f;
    (void)ptr;
    (void)objsize;
    (void)nobj;
    return 0;
}
