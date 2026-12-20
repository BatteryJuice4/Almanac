/*
 * parts — Settings > Parts: what this device can do and where each thing comes from
 * (os/part.h, docs/porting.md): "built in", the module that is in, or "not here". Tapping a
 * row that a built-in part and a module can both do asks which one to use; others say more.
 */
#include "apps/parts/parts.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/part.h"
#include "ui/form.h"

enum { ID_LIST = 1, ID_NOTE, ID_DONE };

static char s_rows[PDA_FEAT_COUNT][64];
static const char *s_items[PDA_FEAT_COUNT];
static int8_t s_feat[PDA_FEAT_COUNT];
static ui_list_t s_list;

static ui_widget_t s_w[] = {
    {ID_LIST, UI_LIST, 0, {6, 22, 228, 170}, NULL, &ui_font_std, 0, &s_list, UI_A_WIDE | UI_A_TALL,
     UI_S_LIST_COLUMNS},
    {ID_NOTE, UI_LABEL, 0, {6, 196, 228, 12}, "Tap one for more.", &ui_font_small, 0, NULL,
     UI_A_BOTTOM},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_form = {.title = "Parts", .widgets = s_w, .count = 3};

static void fill(void)
{
    int n = 0;
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        int src = part_src(f);
        snprintf(s_rows[n], sizeof(s_rows[n]), "%s\t%s", part_title(f),
                 src == PDA_HERE_BUILTIN  ? "built in"
                 : src == PDA_HERE_MODULE ? "module"
                 : part_module_hint(f) && part_src(PDA_FEAT_MODULES) ? "needs a module"
                                                                     : "not here");
        s_items[n] = s_rows[n];
        s_feat[n++] = (int8_t)f;
    }
    s_list.items = s_items;
    s_list.count = (int16_t)n;
    s_list.sel = -1;
}

/* Built in and a module could bring it: which one? */
static void choose(int f)
{
    static const char *const items[] = {"The module, when one is in", "Always the built-in one"};
    int k = ui_choose(part_title(f), items, 2, part_prefers_builtin(f) ? 1 : 0);
    if (k >= 0) {
        part_set_builtin(f, k == 1);
    }
}

static void tell(int f)
{
    char msg[160];
    const char *hint = part_module_hint(f);
    if (part_src(f) == PDA_HERE_MODULE) {
        snprintf(msg, sizeof(msg), "From the %s.", part_provider(f));
    } else if (part_src(f) == PDA_HERE_BUILTIN) {
        snprintf(msg, sizeof(msg), "Built into this device.");
    } else if (hint && part_src(PDA_FEAT_MODULES)) {
        snprintf(msg, sizeof(msg), "Not built into this device. Plug in %s to use it.", hint);
    } else {
        snprintf(msg, sizeof(msg), "This device does not have it.");
    }
    ui_alert(UI_ALERT_INFO, part_title(f), msg, "OK");
}

static void redraw(void)
{
    fill();
    ui_form_draw(&s_form);
}

static void parts_start(void)
{
    s_form.track = -1;
    s_list.top = 0;
    redraw();
}

static void parts_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_FEATURE) {
        redraw();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < s_list.count) {
        int f = s_feat[e->ctl.value];
        bool own = part_src(f) == PDA_HERE_BUILTIN || part_has_both(f);
        if (own && part_module_hint(f) && part_src(PDA_FEAT_MODULES)) {
            choose(f);
        } else {
            tell(f);
        }
        redraw();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        os_switch_app(&settings_app);
    }
}

const os_app_t parts_app = {
    .name = "parts",
    .title = "Parts",
    .start = parts_start,
    .handle = parts_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
