/*
 * form.h — forms and widgets in the classic stylus-PDA style.
 *
 * A form is a static array of widgets plus a title and an optional menu bar. Apps keep
 * their forms in static storage (no allocation). The app passes every event to
 * ui_form_handle(); the form tracks the pen on its widgets and posts high-level events
 * (EVT_CTL_SELECT, EVT_LST_SELECT, EVT_POPUP_SELECT, EVT_SCL_CHANGED, EVT_TBL_SELECT,
 * EVT_FLD_CHANGED, EVT_MENU) back into the queue for the app to act on.
 *
 * Every widget draws with theme roles, so mono and color both work without app changes.
 */
#ifndef PDA_UI_FORM_H
#define PDA_UI_FORM_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"

typedef enum {
    UI_LABEL,  /* static text */
    UI_BUTTON, /* rounded frame; tap -> EVT_CTL_SELECT */
    UI_REPEAT, /* like a button, but EVT_CTL_REPEAT fires while held */
    UI_PUSH,   /* square push button; one per `group` is on; tap -> EVT_CTL_SELECT (1) */
    UI_CHECK,  /* check box with label; tap toggles -> EVT_CTL_SELECT (0/1) */
    UI_POPUP,  /* popup trigger (arrow + current choice); opens its list -> EVT_POPUP_SELECT */
    UI_FIELD,  /* editable text, data = ui_field_t */
    UI_SCROLL, /* scroll bar, data = ui_scroll_t; -> EVT_SCL_CHANGED */
    UI_LIST,   /* list, data = ui_list_t; -> EVT_LST_SELECT */
    UI_TABLE,  /* table, data = ui_table_t; -> EVT_TBL_SELECT */
    UI_GADGET, /* app-drawn area, data = ui_gadget_t */
    /* Added 2026-11-26 (pda.h revision 3). */
    UI_SELECTOR, /* text in a dotted frame (a date, a time); tap -> EVT_CTL_SELECT: the app
                    opens its picker and sets the text */
    UI_SLIDER,   /* horizontal slider, data = ui_range_t; drag or tap -> EVT_SCL_CHANGED */
    UI_PROGRESS, /* progress / level bar, data = ui_range_t; display only */
    UI_STEPPER,  /* number with up/down arrows (repeat while held), data = ui_range_t;
                    -> EVT_SCL_CHANGED */
    UI_TABS,     /* row of tabs, data = ui_list_t (items, sel); tap -> EVT_LST_SELECT */
    UI_BITMAP,   /* 1-bit image, data = ui_bitmap_t; display only */
} ui_kind_t;

/* Widget flags. */
#define UI_F_HIDDEN   0x01u
#define UI_F_DISABLED 0x02u /* drawn, ignores the pen (labels are always inert) */
#define UI_F_ON       0x04u /* push button / check box state */
#define UI_F_NOFRAME  0x08u /* button without its rounded frame */
#define UI_F_RIGHT    0x10u /* label: right-aligned in its rect */
#define UI_F_CENTER   0x20u /* label: centered in its rect */

/*
 * Widget anchors (the widget's `anchor`): how a widget follows the app area when it is bigger
 * than the UI_DESIGN_W x UI_DESIGN_H (240 x 240) the form was drawn for. None keeps it
 * where it is (pinned to the top-left). The form applies them before it first draws or
 * handles an event (ui_form_layout()); on a 240 x 240 app area nothing moves.
 */
#define UI_A_RIGHT   0x01u /* moves with the right edge */
#define UI_A_BOTTOM  0x02u /* moves with the bottom edge */
#define UI_A_WIDE    0x04u /* stretches with the width */
#define UI_A_TALL    0x08u /* stretches with the height */
#define UI_A_HCENTER 0x10u /* moves half as far as the right edge (stays centered) */
#define UI_A_VCENTER 0x20u /* moves half as far as the bottom edge */
#define UI_A_FILL    (UI_A_WIDE | UI_A_TALL)

struct ui_widget;

typedef struct {
    char *buf;          /* app-owned, NUL-terminated */
    uint16_t cap;       /* size of buf including the NUL */
    uint16_t len;       /* maintained by the field */
    uint16_t cursor;    /* insertion point (byte offset) */
    uint16_t top;       /* first visible line */
    bool multiline;     /* wraps and accepts '\n'; otherwise one line */
    bool editable;      /* false: display only */
    uint16_t scroll_id; /* linked scroll bar (0 = none), kept in sync */
} ui_field_t;

typedef struct {
    int16_t value, min, max; /* value in [min, max] */
    int16_t page;            /* step for taps in the track */
} ui_scroll_t;

typedef struct {
    const char *const *items;
    int16_t count;
    int16_t sel; /* -1 = none */
    int16_t top; /* first visible row */
    /* Optional custom row drawing (text otherwise). */
    void (*draw_item)(int index, ui_rect_t r, bool selected);
} ui_list_t;

typedef struct {
    int16_t rows, cols;
    int16_t top;          /* first visible row */
    int16_t sel;          /* highlighted row, -1 = none */
    uint8_t row_h;        /* pixels */
    const uint8_t *col_w; /* cols widths (a 0 takes what is left); NULL: equal */
    /* Draws one cell. The table has already painted the row background. */
    void (*draw_cell)(void *ctx, int row, int col, ui_rect_t r, bool selected);
    void *ctx;
    uint16_t scroll_id; /* linked scroll bar (0 = none) */
} ui_table_t;

/* Slider, progress bar, stepper. Value in [min, max], moved in steps of `step` (>= 1). */
typedef struct {
    int16_t value, min, max, step;
} ui_range_t;

/* 1-bit image: rows of `stride` bytes, MSB = leftmost pixel, 1 = ink (the text role). */
typedef struct {
    const uint8_t *bits;
    int16_t w, h;
    uint16_t stride;
} ui_bitmap_t;

typedef struct {
    void (*draw)(struct ui_widget *w);
    /* Returns true if it used the event. Pen events are routed while the pen is inside. */
    bool (*handle)(struct ui_widget *w, const evt_t *e);
} ui_gadget_t;

typedef struct ui_widget {
    uint16_t id;
    uint8_t kind;  /* ui_kind_t */
    uint8_t flags; /* UI_F_* */
    ui_rect_t r;
    const char *text;      /* label, button, check box, and popup trigger text */
    const ui_font_t *font; /* NULL = std */
    uint8_t group;         /* push button group */
    void *data;            /* kind-specific state, see above; UI_POPUP: ui_list_t */
    uint8_t anchor;        /* UI_A_*; 0 (left out of the initializer) = top-left */
} ui_widget_t;

/* Menus: id 0 is a separator. */
typedef struct {
    uint16_t id;
    const char *label;
    char shortcut; /* command-stroke letter, 0 = none */
} ui_menu_item_t;

typedef struct {
    const char *title;
    const ui_menu_item_t *items;
    uint8_t count;
} ui_menu_t;

typedef struct {
    const ui_menu_t *menus;
    uint8_t count;
} ui_menubar_t;

typedef struct ui_form {
    const char *title; /* NULL: no title tab */
    ui_widget_t *widgets;
    int count;
    const ui_menubar_t *menu;
    /* Optional extra drawing after the widgets (custom content). */
    void (*draw)(struct ui_form *f);

    /* State owned by the form. */
    uint16_t focus; /* focused field id, 0 = none */
    int16_t track;  /* widget index the pen is tracking, -1 = none */
    int16_t track_part;
    bool track_inside;
    uint8_t last_menu;      /* menu that opens first next time */
    int16_t laid_w, laid_h; /* app area the widgets were laid out for, 0 = not yet */
} ui_form_t;

/* Gives the form fresh widgets in design positions (copies of a template made when the app
 * starts): the next draw lays them out again for this screen. */
void ui_form_set_widgets(ui_form_t *f, ui_widget_t *widgets);

/* Fits the widgets to the app area by their anchors (once; later calls do nothing unless
 * the app area changed). Draw and handle do it themselves; call it first when the app
 * needs widget positions earlier. */
void ui_form_layout(ui_form_t *f);
/* Applies anchors to a rectangle designed for the 240 x 240 area (for app-drawn parts). */
ui_rect_t ui_anchor_rect(ui_rect_t r, unsigned anchor);
/* The same for a change of dx, dy in the app area's size. */
ui_rect_t ui_anchor_move(ui_rect_t r, unsigned anchor, int dx, int dy);

/* Draws the whole form (background, title, widgets, custom draw). */
void ui_form_draw(ui_form_t *f);

/* Feeds an event to the form. Returns true if the form used it. */
bool ui_form_handle(ui_form_t *f, const evt_t *e);

ui_widget_t *ui_form_get(ui_form_t *f, uint16_t id);
void ui_form_draw_widget(ui_form_t *f, uint16_t id);
void ui_form_show(ui_form_t *f, uint16_t id, bool show);
void ui_form_set_on(ui_form_t *f, uint16_t id, bool on); /* push buttons clear their group */
bool ui_form_is_on(ui_form_t *f, uint16_t id);
void ui_form_set_text(ui_form_t *f, uint16_t id, const char *text);
void ui_form_set_focus(ui_form_t *f, uint16_t id);

/* Fields. */
void ui_field_set_text(ui_form_t *f, uint16_t id, const char *text);
bool ui_field_insert(ui_form_t *f, uint16_t id, unsigned ch); /* also handles '\b' */
int ui_field_line_count(const ui_widget_t *w);

/* Scroll bars. Linked fields/tables (scroll_id) are synced on draw and when they change. */
void ui_form_sync_scrollbars(ui_form_t *f);
void ui_scroll_set(ui_form_t *f, uint16_t id, int value, int min, int max, int page);

/* Sliders, progress bars and steppers: sets the value (clamped to the range, snapped to the
 * step) and redraws. Returns the value set. */
int ui_range_set(ui_form_t *f, uint16_t id, int value);

/* Draws one widget outside the normal form flow (modal UI). f may be NULL. */
void ui_widget_draw(ui_form_t *f, ui_widget_t *w, bool pressed);

/* Lists and tables. */
#define UI_LIST_ARROW_UP   (-2)
#define UI_LIST_ARROW_DOWN (-3)
int ui_list_visible_rows(const ui_widget_t *w);
/* Row under the pen, -1 for none, or UI_LIST_ARROW_UP/DOWN on a scroll arrow. */
int ui_list_row_at(const ui_widget_t *w, int x, int y);
void ui_list_draw_rows(ui_widget_t *w, int hilite);       /* rows only, frame untouched */
void ui_list_scroll(ui_widget_t *w, int dir);             /* by a page, dir = -1 / +1 */
void ui_list_set_sel(ui_form_t *f, uint16_t id, int sel); /* scrolls it into view */
int ui_table_visible_rows(const ui_widget_t *w);

/*
 * Modal UI. Each runs its own event loop and returns when done, restoring the screen.
 * If the app is told to stop meanwhile they return "cancelled" and leave EVT_APP_STOP
 * in the queue for the app.
 */

/* Popup list at `r` (height grows to fit up to `max_rows`). Returns the item or -1. */
int ui_popup_list(ui_list_t *list, ui_rect_t r, int max_rows);

/* Menu bar; opens with menu `first`. Returns the chosen command id or 0. */
uint16_t ui_menu_run(const ui_menubar_t *mb, uint8_t *first);

typedef enum {
    UI_ALERT_INFO,
    UI_ALERT_CONFIRM,
    UI_ALERT_WARNING,
    UI_ALERT_ERROR,
} ui_alert_kind_t;

/* Modal alert. `buttons` is "OK" or "OK|Cancel" etc. Returns the button index; -1 if the
 * app was stopped. */
int ui_alert(ui_alert_kind_t kind, const char *title, const char *message, const char *buttons);

/* Modal one-line text entry: `label` (may be NULL) and a field editing `buf` (cap bytes,
 * shown as it is). Return (Enter) or OK: true; Cancel or the app stopping: false. */
bool ui_prompt(const char *title, const char *label, char *buf, int cap);
/* The same for a password: shows one '*' per character typed. */
bool ui_prompt_secret(const char *title, const char *label, char *buf, int cap);
/* A secret prompt that something else can answer too (a finger on the fingerprint reader):
 * hook sees every event the dialog gets, and an EVT_NIL at least every 250 ms. It returns
 * 1 to accept (the prompt returns true with *by_hook set and buf as typed), 0 to go on;
 * setting *new_hint replaces the hint line (a line of small text under the field, shown
 * only if hint is not NULL). */
typedef int (*ui_prompt_hook_t)(void *ctx, const evt_t *e, const char **new_hint);
bool ui_prompt_secret_hook(const char *title, const char *label, const char *hint, char *buf,
                           int cap, ui_prompt_hook_t hook, void *ctx, bool *by_hook);

/* For modal loops: next event, with system handling. False = close (app stopping). */
bool ui_modal_get(evt_t *e, int32_t timeout_ms);

#endif /* PDA_UI_FORM_H */
