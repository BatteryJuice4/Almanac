/* fs_posix.h — storage HAL backed by host folders (simulator and unit tests). */
#ifndef PDA_SIM_FS_POSIX_H
#define PDA_SIM_FS_POSIX_H

/* Folder that holds flash/ and sd/. Call before hal_fs_init(). */
void fs_posix_set_root(const char *root);
/* Use a FAT disk image for /sd (created and formatted if missing). Call before
 * hal_fs_init(). */
void fs_posix_set_sd_image(const char *path);

#endif
