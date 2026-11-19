/*
 * stub — one placeholder implementation shared by the built-in apps that are not
 * written yet. It shows the app's title and a Done button that returns to the launcher.
 */
#include "apps/stub/stub.h"

#include <stddef.h>
#include <string.h>

#include "apps/icons.h"
#include "ui/form.h"

enum { ID_TEXT = 1, ID_PHASE, ID_DONE };

static ui_widget_t s_w[] = {
    {ID_TEXT, UI_LABEL, UI_F_CENTER, {0, 90, 240, 16}, "This app is not written yet.", NULL, 0,
     NULL},
    {ID_PHASE, UI_LABEL, UI_F_CENTER, {0, 110, 240, 16}, NULL, NULL, 0, NULL},
    {ID_DONE, UI_BUTTON, 0, {8, 216, 50, 18}, "Done", NULL, 0, NULL},
};

static ui_form_t s_form = {.widgets = s_w, .count = 3};

static const char *phase_for(const char *name)
{
    if (strcmp(name, "ir") == 0) {
        return "IR Remote: Phase 7";
    }
    if (strcmp(name, "mesh") == 0) {
        return "Mesh client: Phase 8";
    }
    return "Core apps: Phase 4";
}

static void stub_start(void)
{
    const os_app_t *app = os_current_app();
    s_form.title = app->title;
    s_w[1].text = phase_for(app->name);
    s_form.focus = 0;
    ui_form_draw(&s_form);
}

static void stub_handle(const evt_t *e)
{
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE && os_home()) {
        os_switch_app(os_home());
    }
}

#define STUB(var, nm, ttl, lbl, icon)                                                           \
    const os_app_t var = {.name = nm,                                                          \
                          .title = ttl,                                                        \
                          .label = lbl,                                                        \
                          .start = stub_start,                                                 \
                          .handle = stub_handle,                                               \
                          .draw_icon = icon}

STUB(datebook_app, "datebook", "Date Book", NULL, icon_datebook);
STUB(address_app, "address", "Address", NULL, icon_address);
STUB(todo_app, "todo", "To Do List", "To Do", icon_todo);
STUB(memo_app, "memo", "Memo Pad", NULL, icon_memo);
STUB(calc_app, "calc", "Calculator", "Calc", icon_calc);
STUB(clock_app, "clock", "Clock", NULL, icon_clock);
STUB(ir_app, "ir", "IR Remote", NULL, icon_ir);
STUB(mesh_app, "mesh", "Mesh", NULL, icon_mesh);
