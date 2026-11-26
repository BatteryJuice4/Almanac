/* fs_posix.h — storage HAL backed by host folders (simulator and unit tests). */
#ifndef PDA_SIM_FS_POSIX_H
#define PDA_SIM_FS_POSIX_H

#include <stdbool.h>
#include <stddef.h>

/* Folder that holds flash/ and sd/. Call before hal_fs_init(). */
void fs_posix_set_root(const char *root);
/* The host file behind a /flash or /sd path (not inside a card image): 0, or a
 * negative HAL_FS_* code. */
int fs_posix_host_path(const char *path, char *out, size_t cap);
/* Maps /sd straight to `dir` (a mounted card or any folder holding PDA/) instead of
 * <root>/sd. NULL or "" goes back to <root>/sd. Used by Almanac Desktop. */
void fs_posix_set_sd_dir(const char *dir);
/* Use a FAT disk image for /sd (created and formatted if missing). Call before
 * hal_fs_init(). */
void fs_posix_set_sd_image(const char *path);
/* USB sync: while shared with the PC, /sd is unmounted (HAL_FS_ENOVOL). */
void fs_posix_share_card(bool shared);
bool fs_posix_card_shared(void);
/* Pulls out (sd/ -> sd-removed/) or puts back the simulated card. False on failure. */
bool fs_posix_set_card(bool present);

#endif
