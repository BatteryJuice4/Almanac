#include "apps/apps.h"

#include <string.h>

#include "apps/gallery/gallery.h"
#include "apps/testpattern/testpattern.h"

const os_app_t *const apps_builtin[] = {
    &gallery_app,
    &testpattern_app,
};

const int apps_builtin_count = (int)(sizeof(apps_builtin) / sizeof(apps_builtin[0]));

const os_app_t *apps_find(const char *name)
{
    for (int i = 0; i < apps_builtin_count; i++) {
        if (strcmp(apps_builtin[i]->name, name) == 0) {
            return apps_builtin[i];
        }
    }
    return NULL;
}
