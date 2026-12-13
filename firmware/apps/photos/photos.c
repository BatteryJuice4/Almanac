/*
 * photos — Photos: the photos in PDA/photos on the card (the Camera module's JPEGs, pictures
 * of the screen (os/screenpic.h), or any JPEG or PNG copied there), newest first; one at a
 * time, fitted to the screen and dithered to black and white (os/image.h). Prev / Next, or
 * the up and down buttons; Delete from the menu.
 */
#include "apps/photos/photos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/fs.h"
#include "os/image.h"
#include "os/os.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "pda.h"

#define PHOTO_DIR  "/sd/PDA/photos"
#define MAX_PHOTOS 1000
#define ROW_H      16
#define LIST_Y     18
#define LIST_ROWS  12
#define VIEW_Y     16

enum { CMD_DELETE = 1, CMD_DETAILS, CMD_ABOUT };

/* ---- Forms ------------------------------------------------------------------------------ */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_CAMERA, ID_COUNT };

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);
static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

static const ui_widget_t s_list_w0[] = {
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL, UI_SCROLL, 0, {230, LIST_Y, 10, LIST_ROWS * ROW_H}, NULL, NULL, 0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_CAMERA, UI_BUTTON, 0, {4, 221, 54, 17}, "Camera", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_COUNT, UI_LABEL, UI_F_RIGHT, {100, 223, 136, 14}, NULL, NULL, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};
#define LIST_WN 4

enum { ID_VIEW = 1, ID_DONE, ID_PREV, ID_NEXT, ID_POS };

static void view_draw(ui_widget_t *w);
static ui_gadget_t s_view_g = {view_draw, NULL};

static const ui_widget_t s_view_w0[] = {
    {ID_VIEW, UI_GADGET, 0, {0, VIEW_Y, 240, 202}, NULL, NULL, 0, &s_view_g, UI_A_FILL},
    {ID_DONE, UI_BUTTON, 0, {4, 221, 44, 17}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PREV, UI_BUTTON, 0, {56, 221, 30, 17}, "<", &ui_font_bold, 0, NULL, UI_A_BOTTOM},
    {ID_NEXT, UI_BUTTON, 0, {92, 221, 30, 17}, ">", &ui_font_bold, 0, NULL, UI_A_BOTTOM},
    {ID_POS, UI_LABEL, UI_F_RIGHT, {130, 223, 106, 14}, NULL, NULL, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};
#define VIEW_WN 5

static const ui_menu_item_t s_photo_items[] = {{CMD_DELETE, "Delete Photo...", 'D'},
                                               {CMD_DETAILS, "Details...", 0}};
static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Photos", 0}};
static const ui_menu_t s_view_menus[] = {{"Photo", s_photo_items, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_view_menubar = {s_view_menus, 2};
static const ui_menu_t s_list_menus[] = {{"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 1};

static ui_form_t s_list_form = {.title = "Photos", .count = LIST_WN, .menu = &s_list_menubar,
                                .draw = list_draw};
static ui_form_t s_view_form = {.count = VIEW_WN, .menu = &s_view_menubar};
static ui_form_t *s_form;

/* ---- State (app heap) ------------------------------------------------------------------- */

typedef struct {
    char name[HAL_FS_NAME_MAX];
    uint32_t size;
} photo_t;

typedef struct {
    ui_widget_t list_w[LIST_WN], view_w[VIEW_WN];
    photo_t *photos;
    int n;
    int cur; /* the photo shown, -1 on the list */
    char title[32], pos[24], count[24];
    /* the shown photo, dithered to fit the view */
    uint8_t *bits;
    uint8_t *gray;
    int box_w, box_h;
    int pw, ph;  /* its size on screen */
    int iw, ih;  /* its size in pixels */
    int err;     /* JPEG_E* (os/image.h), 0 = shown */
    bool jpeg;   /* it is one: a closer message */
} state_t;

static state_t *s;

static bool is_photo(const char *name)
{
    const char *dot = strrchr(name, '.');
    return name[0] != '.' && dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") || !strcasecmp(dot, ".png"));
}

static int cmp_photo(const void *a, const void *b)
{
    return strcmp(((const photo_t *)b)->name, ((const photo_t *)a)->name); /* newest first */
}

static void scan(void)
{
    s->n = 0;
    int dh = hal_fs_dir_open(PHOTO_DIR);
    if (dh < 0) {
        return;
    }
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && is_photo(e.name) && s->n < MAX_PHOTOS) {
            snprintf(s->photos[s->n].name, sizeof(s->photos[0].name), "%s", e.name);
            s->photos[s->n].size = e.size;
            s->n++;
        }
    }
    hal_fs_dir_close(dh);
    qsort(s->photos, (size_t)s->n, sizeof(photo_t), cmp_photo);
}

/* "2026-12-05_101500.jpg" as "2026-12-05 10:15:00"; other names without ".jpg". */
static void nice_name(const char *name, char *out, int cap)
{
    int y, mo, d, h, mi, se;
    char rest[8] = "";
    if (sscanf(name, "%4d-%2d-%2d_%2d%2d%2d%7s", &y, &mo, &d, &h, &mi, &se, rest) == 7 &&
        (rest[0] == '.' || rest[0] == '-')) {
        snprintf(out, (size_t)cap, "%04d-%02d-%02d  %02d:%02d:%02d", y, mo, d, h, mi, se);
        if (rest[0] == '-') { /* a second photo in the same second: "-2" */
            int k = (int)strlen(out);
            snprintf(out + k, (size_t)(cap - k), " (%d)", atoi(rest + 1));
        }
        return;
    }
    snprintf(out, (size_t)cap, "%s", name);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) {
        *dot = '\0';
    }
}

static void size_text(uint32_t bytes, char *out, int cap)
{
    if (bytes >= 1024 * 1024) {
        snprintf(out, (size_t)cap, "%u.%u MB", (unsigned)(bytes / 1048576),
                 (unsigned)(bytes % 1048576 * 10 / 1048576));
    } else {
        snprintf(out, (size_t)cap, "%u KB", (unsigned)((bytes + 1023) / 1024));
    }
}

/* ---- The list --------------------------------------------------------------------------- */

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row < 0 || row >= s->n) {
        return;
    }
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char name[48], size[16];
    nice_name(s->photos[row].name, name, sizeof(name));
    size_text(s->photos[row].size, size, sizeof(size));
    int sw = ui_text_width(&ui_font_small, size);
    ui_text_draw_trunc(&ui_font_std, r.x + 4, ui_text_center_y(&ui_font_std, r.y, r.h), name,
                       r.w - sw - 14, fg);
    ui_text_draw(&ui_font_small, r.x + r.w - 2 - sw, ui_text_center_y(&ui_font_small, r.y, r.h),
                 size, fg);
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (s->n) {
        return;
    }
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    bool card = hal_fs_mounted("/sd");
    ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 90, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                          card ? "No photos yet." : "No memory card.", fg);
    ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 110, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                          card ? "Take some with the Camera module, or copy" : "Insert the card to see photos.", fg);
    if (card) {
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 122, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                              "pictures to PDA/photos on the card.", fg);
    }
}

static void show_list(void)
{
    s_form = &s_list_form;
    s->cur = -1;
    s_table.rows = (int16_t)s->n;
    s_table.sel = -1;
    int max_top = s_table.rows - LIST_ROWS;
    s_table.top = (int16_t)(s_table.top > max_top ? max_top : s_table.top);
    s_table.top = (int16_t)(s_table.top < 0 ? 0 : s_table.top);
    if (s->n) {
        snprintf(s->count, sizeof(s->count), "%d photo%s", s->n, s->n == 1 ? "" : "s");
    } else {
        s->count[0] = '\0';
    }
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

/* ---- One photo -------------------------------------------------------------------------- */

typedef struct {
    ui_rect_t r;
    int y;
} wrap_t;

static void wrap_line(void *ctx, const char *start, int len)
{
    wrap_t *w = ctx;
    char line[64];
    snprintf(line, sizeof(line), "%.*s", len, start);
    ui_draw_text_centered(&ui_font_std, ui_rect(w->r.x, w->y, w->r.w, 14), line,
                          ui_role(UI_ROLE_TEXT));
    w->y += 14;
}

static void view_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (s->cur < 0) {
        return;
    }
    if (s->err) {
        wrap_t wr = {ui_rect(r.x + 8, 0, r.w - 16, 0), r.y + r.h / 2 - 14};
        ui_text_wrap(&ui_font_std, s->jpeg ? jpeg_error_text(s->err) : image_error_text(s->err), r.w - 16, wrap_line, &wr);
        return;
    }
    int x = r.x + (r.w - s->pw) / 2, y = r.y + (r.h - s->ph) / 2;
    ui_fb_fill_rect(x, y, s->pw, s->ph, UI_WHITE); /* the picture as it is, in either theme */
    ui_fb_bitmap(x, y, s->bits, s->pw, s->ph, (s->pw + 7) / 8, UI_BLACK);
}

static void load_photo(void)
{
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), PHOTO_DIR "/%s", s->photos[s->cur].name);
    s->jpeg = image_kind(path) == IMAGE_JPEG;
    s->err = image_decode_fit(path, s->box_w, s->box_h, s->gray, &s->pw, &s->ph);
    if (s->err == JPEG_OK) {
        jpeg_dither(s->gray, s->pw, s->ph, s->bits);
        if (image_size(path, &s->iw, &s->ih) != JPEG_OK) {
            s->iw = s->ih = 0;
        }
    }
}

static void show_photo(int i)
{
    if (i < 0 || i >= s->n) {
        return;
    }
    s->cur = i;
    s_form = &s_view_form;
    nice_name(s->photos[i].name, s->title, sizeof(s->title));
    char *gap = strstr(s->title, "  ");
    if (gap) { /* the title tab is short: the date is enough */
        memmove(gap + 1, gap + 2, strlen(gap + 2) + 1);
    }
    s_view_form.title = s->title;
    snprintf(s->pos, sizeof(s->pos), "%d of %d", i + 1, s->n);
    load_photo();
    ui_form_draw(&s_view_form);
}

static void delete_photo(void)
{
    char msg[112], name[48];
    nice_name(s->photos[s->cur].name, name, sizeof(name));
    snprintf(msg, sizeof(msg), "Delete the photo %s? It stays in Trash for 30 days.", name);
    if (ui_alert(UI_ALERT_WARNING, "Delete Photo", msg, "Delete|Cancel") != 0) {
        ui_form_draw(&s_view_form);
        return;
    }
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), PHOTO_DIR "/%s", s->photos[s->cur].name);
    bool kept = trash_file(TRASH_PHOTO, path, false);
    if (!kept && !trash_gone_for_good()) {
        ui_form_draw(&s_view_form);
        return;
    }
    if (!kept && hal_fs_remove(path) < 0) {
        ui_alert(UI_ALERT_ERROR, "Photos", "The photo could not be deleted.", "OK");
        ui_form_draw(&s_view_form);
        return;
    }
    int at = s->cur;
    scan();
    if (s->n == 0) {
        show_list();
    } else {
        show_photo(at < s->n ? at : s->n - 1);
    }
}

static void details(void)
{
    char msg[160], name[48], size[16];
    nice_name(s->photos[s->cur].name, name, sizeof(name));
    size_text(s->photos[s->cur].size, size, sizeof(size));
    if (s->iw) {
        snprintf(msg, sizeof(msg), "%s\n%d x %d pixels, %s\nFile: %s", name, s->iw, s->ih, size,
                 s->photos[s->cur].name);
    } else {
        snprintf(msg, sizeof(msg), "%s\n%s\nFile: %s", name, size, s->photos[s->cur].name);
    }
    ui_alert(UI_ALERT_INFO, "Details", msg, "OK");
    ui_form_draw(&s_view_form);
}

/* ---- App -------------------------------------------------------------------------------- */

static char s_open[HAL_FS_NAME_MAX]; /* a photo to show at start (Files) */

static void photos_start(void)
{
    s = os_app_alloc(sizeof(*s));
    if (s) {
        memset(s, 0, sizeof(*s));
        s->photos = os_app_alloc(sizeof(photo_t) * MAX_PHOTOS);
        /* the view's box: the app area under the title, above the buttons */
        s->box_w = ui_app_width();
        s->box_h = ui_app_height() - VIEW_Y - 22;
        s->gray = os_app_alloc((size_t)s->box_w * (size_t)s->box_h);
        s->bits = os_app_alloc((size_t)((s->box_w + 7) / 8) * (size_t)s->box_h);
    }
    if (!s || !s->photos || !s->gray || !s->bits) {
        ui_alert(UI_ALERT_ERROR, "Photos", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memcpy(s->list_w, s_list_w0, sizeof(s_list_w0));
    memcpy(s->view_w, s_view_w0, sizeof(s_view_w0));
    ui_form_set_widgets(&s_list_form, s->list_w);
    ui_form_set_widgets(&s_view_form, s->view_w);
    s->list_w[3].text = s->count;
    s->view_w[4].text = s->pos;
    s_table.top = 0;
    s->cur = -1;
    scan();
    show_list();
    if (s_open[0]) { /* Files asked for this photo */
        for (int i = 0; i < s->n; i++) {
            if (!strcmp(s->photos[i].name, s_open)) {
                show_photo(i);
                break;
            }
        }
        s_open[0] = '\0';
    }
}

static bool photos_open_file(const char *path)
{
    char name[HAL_FS_NAME_MAX];
    if (!fs_in_dir(path, PHOTO_DIR, name, sizeof(name)) || !is_photo(name)) {
        return false;
    }
    snprintf(s_open, sizeof(s_open), "%s", name);
    return true;
}

static void photos_stop(void)
{
    s = NULL;
}

static void photos_handle(const evt_t *e)
{
    if (!s) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Photos",
                     "Shows the photos in PDA/photos on the card (JPEG or PNG), in black and white. "
                     "The Camera module saves its photos there.",
                     "OK");
            ui_form_draw(s_form);
        } else if (s_form == &s_view_form && e->ctl.id == CMD_DELETE) {
            delete_photo();
        } else if (s_form == &s_view_form && e->ctl.id == CMD_DETAILS) {
            details();
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT && e->ctl.value >= 0 && e->ctl.value < s->n) {
            show_photo(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_CAMERA) {
            const os_app_t *cam = apps_find("camera");
            if (cam) {
                os_switch_app(cam);
            }
        }
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        int top = s->cur - LIST_ROWS / 2;
        s_table.top = (int16_t)(top < 0 ? 0 : top);
        show_list();
    } else if ((e->type == EVT_CTL_SELECT && e->ctl.id == ID_PREV) ||
               (e->type == EVT_KEY_DOWN && e->key.code == KEY_UP)) {
        show_photo(s->cur - 1);
    } else if ((e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEXT) ||
               (e->type == EVT_KEY_DOWN && e->key.code == KEY_DOWN)) {
        show_photo(s->cur + 1);
    }
}

const os_app_t photos_app = {
    .name = "photos",
    .title = "Photos",
    .start = photos_start,
    .open_file = photos_open_file,
    .handle = photos_handle,
    .stop = photos_stop,
    .draw_icon = icon_photos,
    .categories = PDA_CAT_UTILITIES,
};
