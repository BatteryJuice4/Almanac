/* fs_posix.h — storage HAL backed by host folders (simulator and unit tests). */
#ifndef PDA_SIM_FS_POSIX_H
#define PDA_SIM_FS_POSIX_H

#include <stdbool.h>

/* Folder that holds flash/ and sd/. Call before hal_fs_init(). */
void fs_posix_set_root(const char *root);
/* Use a FAT disk image for /sd (created and formatted if missing). Call before
 * hal_fs_init(). */
void fs_posix_set_sd_image(const char *path);
/* USB sync: while shared with the PC, /sd is unmounted (HAL_FS_ENOVOL). */
void fs_posix_share_card(bool shared);
bool fs_posix_card_shared(void);
/* Pulls out (sd/ -> sd-removed/) or puts back the simulated card. False on failure. */
bool fs_posix_set_card(bool present);

#endif
