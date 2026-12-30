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
    /* Added 2026-12-08 (pda.h revision 9). */
    UI_CHART,  /* line, bar, sparkline or dots, data = ui_chart_t; display only */
    UI_ICON,   /* a system icon (UI_ICON_*), data = ui_range_t (value); display only */
    UI_MONTH,  /* a month of days, data = ui_month_t; a day -> EVT_CTL_SELECT (day),
                  the < > arrows -> EVT_CTL_SELECT (0) after changing the month */
    UI_KEYPAD, /* keys that type: each tap posts EVT_CHAR ('\b' for the delete key) */
    UI_SKETCH, /* an ink pad (data ui_bitmap_t, its bits writable): the pen draws into it;
                  each stroke posts EVT_CTL_SELECT(1) */
    UI_PANE,   /* a scrolling area (data ui_pane_t): widgets whose `pane` is its id are
                  drawn clipped inside it and move as it scrolls; a scroll bar on its
                  right */
    UI_RICH,   /* styled text (data ui_rich_t, rich.h): wrapped light Markdown that
                  scrolls; a tap on a link posts EVT_CTL_SELECT (the link's number) */
    UI_QR,     /* a QR code (data ui_qr_t): black on white, centred, as big as fits;
                  display only */
    UI_IMAGE,  /* a picture (data ui_image_t): fitted, or zoomed and dragged; its zoom
                  buttons post EVT_CTL_SELECT (the new zoom) */
    UI_SPLIT,  /* revision 27: two sides, a list and its details (data ui_split_t), side by
                  side when wide enough, else one at a time with a Back bar over the
                  details (a tap: EVT_CTL_SELECT 0). Draws only that bar or the divider */
} ui_kind_t;

/* Widget flags. */
#define UI_F_HIDDEN   0x01u
#define UI_F_DISABLED 0x02u /* drawn, ignores the pen (labels are always inert) */
#define UI_F_ON       0x04u /* push button / check box state */
#define UI_F_NOFRAME  0x08u /* button without its rounded frame */
#define UI_F_RIGHT    0x10u /* label: right-aligned in its rect */
#define UI_F_CENTER   0x20u /* label: centered in its rect */
#define UI_F_HOLD     0x40u /* list or table: holding the pen still on a row posts
                               EVT_ROW_HOLD (and the release selects nothing); a gadget
                               (2026-12-09): EVT_ROW_HOLD with value 0, the place from
                               ui_form_hold_point(), and no pen up follows */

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

/*
 * Widget styles (the widget's `style`, added 2026-12-08 for pda.h revision 8): how a widget
 * looks, by kind. 0 is the classic look. Some kinds take one style, others combine bits
 * (marked). The values are pda.h's PDA_STYLE_* (pda_abi.c checks).
 */
#define UI_S_BUTTON_DEFAULT   1 /* thick frame: Return presses it */
#define UI_S_BUTTON_SQUARE    2
#define UI_S_BUTTON_SMALL     3 /* small font, tight */
#define UI_S_BUTTON_ICON      4 /* data = ui_bitmap_t: the icon, the text under or beside it */
#define UI_S_PUSH_SEGMENT     1 /* joined bar; the outer ends of a group are rounded */
#define UI_S_CHECK_RADIO      1 /* round; with a group, one of them is on */
#define UI_S_CHECK_SWITCH     2 /* an on/off slide switch */
#define UI_S_REPEAT_UP        1 /* a bare arrow (no frame) pointing up */
#define UI_S_REPEAT_DOWN      2
#define UI_S_REPEAT_LEFT      3
#define UI_S_REPEAT_RIGHT     4
#define UI_S_FIELD_BOXED      1    /* framed, no dotted lines */
#define UI_S_LIST_COLUMNS     0x01 /* bits: "left\tright" items, the right part right-aligned */
#define UI_S_LIST_CHECKS      0x02 /* bits: a check box per row (ui_list_t.checks) */
#define UI_S_LABEL_WRAP       0x01 /* bits: word-wrapped over several lines */
#define UI_S_LABEL_HEADING    0x02 /* bits: bold, a rule under it */
#define UI_S_LABEL_REVERSED   0x04 /* bits: light text on a dark bar */
#define UI_S_SLIDER_VERTICAL  0x01 /* bits: up and down, the minimum at the bottom */
#define UI_S_SLIDER_TICKS     0x02 /* bits: a mark at each step (up to 20) or each tenth */
#define UI_S_SLIDER_VALUE     0x04 /* bits: the value beside it */
#define UI_S_PROGRESS_SEGMENT 1    /* blocks, like a battery gauge */
#define UI_S_PROGRESS_CHOMP   2    /* [---C o o o]: a mouth eats the dots as it fills */
/* Revision 9. A label's shape (bits 3-5, one of them; the bits above still apply where
 * they make sense: alignment always). */
#define UI_S_LABEL_SHAPE       0x38
#define UI_S_LABEL_BADGE       0x08 /* the text in a dark rounded box; no text: a dot */
#define UI_S_LABEL_RULE        0x10 /* a line across, the text in a gap in it */
#define UI_S_LABEL_RULE_DOTTED 0x18 /* the same, dotted */
#define UI_S_LABEL_GROUP       0x20 /* a frame round the rect, the text as its caption */
#define UI_S_LABEL_DIGITS      0x28 /* seven-segment digits (0-9 - : . and space) */
#define UI_S_FIELD_SEARCH      2    /* a magnifier, a frame and a clear button */
#define UI_S_LIST_DETAILS      0x04 /* bits: "label\tvalue" rows, the labels bold in a column */
#define UI_S_CHART_LINE        0
#define UI_S_CHART_BAR         1
#define UI_S_CHART_SPARK       2 /* a line, no axes */
#define UI_S_CHART_DOTS        3
#define UI_S_KEYPAD_DIGITS     0 /* 7 8 9 / 4 5 6 / 1 2 3 / . 0 delete */
#define UI_S_KEYPAD_PHONE      1 /* 1 2 3 / 4 5 6 / 7 8 9 / * 0 # */
#define UI_S_KEYPAD_HEX        2 /* 0-F and delete */
/* pda.h revision 9 above; revision 10 (Tier 3) below. */
#define UI_S_BUTTON_HOLD    5    /* hold it down a second to fire; it fills as you hold */
#define UI_S_PROGRESS_GAUGE 3    /* a dial with a needle */
#define UI_S_PROGRESS_DOTS  4    /* page dots: one per value from min to max, value filled */
#define UI_S_SLIDER_STARS   0x08 /* bits: stars from min + 1 to max, tap one to rate */
#define UI_S_LIST_GRID      0x08 /* bits: "icon\tLabel" items as a grid of icons */
#define UI_S_LIST_OUTLINE   0x10 /* bits: two leading spaces a level; parents fold */
#define UI_S_FIELD_COMBO    3    /* a field with a list of choices (an arrow at its end) */
#define UI_S_TABS_TOOLBAR   1    /* items are icon names: a row of icon buttons */
#define UI_S_TABS_SWATCH    2    /* eight colours (patterns in mono) to choose from */
#define UI_S_SKETCH_SIGN    1    /* an ink pad with a signature line */
#define UI_S_PANE_FRAME     1    /* a pane with a frame */
/* Revision 13. */
#define UI_S_LABEL_MIDDLE    0x40 /* bits: a long text cut in the middle ("Start...end") */
#define UI_S_LIST_ICONS      0x20 /* bits: "icon\tText" items, a system icon before each */
/* Revision 16. */
#define UI_S_LIST_MULTI      0x80 /* bits, revision 25: several rows chosen at once, marks in
                                       ui_list_t.checks; a tap marks or unmarks a row */
#define UI_S_LIST_REORDER    0x40 /* bits: a grip at each row's right; dragging it moves the
                                     row: EVT_ROW_MOVED (not with grid or outline) */
#define UI_S_POPUP_BUTTON    1    /* the trigger as a rounded button, its arrow at the right */
#define UI_S_FIELD_SUGGEST   4    /* boxed; typing offers the rest of a matching choice */
#define UI_S_FIELD_VIEW      5    /* boxed, read-only, wrapped, its own scroll bar */
#define UI_S_STEPPER_INLINE  1    /* [-] value [+] */
#define UI_S_STEPPER_WHEEL   2    /* the value, the ones before and after it above and below */
#define UI_S_STEPPER_PAGES   3    /* < 2 of 5 > */
#define UI_S_PROGRESS_METER  5    /* a vertical bar filling upwards */
#define UI_S_PROGRESS_BUSY   6    /* stripes that move a step with each value */
#define UI_S_SLIDER_HEARTS   0x10 /* bits, with UI_S_SLIDER_STARS: hearts */
#define UI_S_SLIDER_ROUND    0x20 /* bits, with UI_S_SLIDER_STARS: dots */
#define UI_S_TABS_SEGMENT    3    /* a joined bar, the chosen one dark */
#define UI_S_TABS_BOTTOM     4    /* folder tabs hanging below the page */
#define UI_S_SPLIT_ONE       1    /* revision 27: a split always one side at a time */
#define UI_S_SPLIT_BOTH      2    /* ... always side by side */
#define UI_S_MONTH_WEEK      1    /* revision 26: one week as a strip, < > a week at a time;
                                     marks are by place in the week (bit 0 Sunday) */
#define UI_S_TABS_PATH       5    /* revision 25: a path bar, "Card > PDA > photos": a tap
                                     posts EVT_CTL_SELECT with the segment's index; the first
                                     segments fold into "..." when it is too narrow */
#define UI_S_SCROLL_ARROWS   1    /* only the two arrows, stacked */
#define UI_S_KEYPAD_SIGNED   3    /* (the OS's own) 7 8 9 / 4 5 6 / 1 2 3 / - 0 delete */
/* Revision 22. */
#define UI_S_RICH_FRAME      1    /* a styled text view with a frame */
#define UI_S_IMAGE_PLAIN     1    /* an image view without zoom buttons or dragging */
#define UI_S_IMAGE_FRAME     2    /* ... with a frame (combines with PLAIN) */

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
    bool secret;        /* one line shown as '*'s (a password) */
    bool numeric;       /* takes digits, a leading '-' and one '.' only */
    const char *const *choices; /* UI_S_FIELD_SUGGEST: what it suggests (app-owned) */
    int16_t nchoices;
    uint16_t sel_start, sel_end; /* the selection (none if equal); the cursor is at an end */
    const char *hint; /* pda.h revision 25: shown small while the field is empty (or NULL) */
    bool no_words;    /* no word suggestions or spelling correction (docs/words.md) */
    bool marks; /* check boxes "- [ ]" drawn as boxes, ticked by a tap; [[links]] underlined, a
                   tap posting EVT_FLD_LINK (ui/fieldmarks.h; Memo Pad) */
    bool tel;   /* a phone number or the like: a phone's keys start with digits (# for letters) */
    bool rich;  /* 2026-12-18: Markdown drawn as it reads; a Format menu (ui/fieldrich.h) */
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
    /* UI_S_LIST_CHECKS: bit i (checks[i / 8], LSB first) is row i's mark; NULL: none. A
     * tap toggles it. */
    uint8_t *checks;
    bool (*skip)(int index); /* rows the arrows pass by (a group's heading), or NULL */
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
    /* 2026-12-09 (pda.h revision 25): column titles in a header row above the rows (NULL:
     * none). A tap on a title sorts by it (again: the other way) and posts EVT_TBL_SORT;
     * the column sorted by shows an arrow. The app sorts its rows. */
    const char *const *heads;
    int8_t sort_col; /* -1: none */
    bool sort_desc;
    int8_t key_col; /* the column Return taps (a check box may come first) */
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
    /* For a phone's keys (docs/phone.md), which have no pen: the i-th place in it worth a tap;
     * false when there are no more. The arrows move a frame between them and OK taps the one
     * framed. NULL: the keys pass it by. */
    bool (*spot)(struct ui_widget *w, int i, ui_rect_t *r);
    /* Or the gadget keeps one place for the keys itself: spot 0, which this moves for an arrow
     * (KEY_UP..KEY_RIGHT; false: no further that way) and works for KEY_OK. NULL: as above. */
    bool (*key)(struct ui_widget *w, int key);
    int16_t at; /* the spot the keys are on; an app may set it before drawing */
} ui_gadget_t;

/* A chart's numbers (UI_CHART). min >= max: the range is worked out from the values. */
typedef struct {
    const int16_t *v;
    int16_t n;
    int16_t min, max;
} ui_chart_t;

/* A month calendar (UI_MONTH): the month shown, the day chosen (1..), the marked days
 * (bit d - 1 of marks). */
typedef struct {
    int16_t year;
    int8_t month, day;
    uint32_t marks;
} ui_month_t;

/* A QR code (UI_QR): its modules (os/qrenc.h's layout), size 0: none; -1: the text was
 * too long for a code. */
typedef struct {
    const uint8_t *bits;
    int16_t size;
} ui_qr_t;

/* A picture (UI_IMAGE): shades of grey shown dithered black on white. zoom is a percent
 * of the picture's own pixels, 0 = fitted into the view (never enlarged) and centred. */
#define UI_IMAGE_ZOOM_MAX 800
typedef struct {
    const uint8_t *gray; /* the picture as decoded: gw x gh (may be smaller than iw x ih) */
    int16_t gw, gh;
    int16_t iw, ih;      /* the picture's own size */
    uint16_t zoom;
    int16_t px, py;      /* the view's top left in the zoomed picture */
    uint8_t *work;       /* work_w * work_h grey, then the same in bits: the owner's */
    int16_t work_w, work_h;
    const char *message; /* shown instead of a picture (why there is none), or NULL */
    uint8_t press;       /* a zoom button held: 1 out, 2 in */
} ui_image_t;
/* Bytes of work an image view of w x h needs. */
#define UI_IMAGE_WORK(w, h) ((size_t)(w) * (size_t)(h) + (size_t)(((w) + 7) / 8) * (size_t)(h))

/* A styled text view (UI_RICH): the markup and where it is scrolled. */
typedef struct {
    const char *text; /* the markup, owned by whoever set it; len bytes */
    uint16_t len;
    int16_t top;      /* pixels scrolled */
    int16_t height;   /* content height at laid_w pixels wide; -1: measure again */
    int16_t laid_w;
    int8_t bar;       /* the scroll bar shows (content taller than the view); -1: not known */
    int16_t bar_w;    /* the width `bar` was worked out for */
    uint16_t hl_start, hl_end; /* found text (offsets in text), none if equal */
    uint16_t press;   /* the link held down (1..), 0 = none */
    uint16_t at;      /* the link a phone's keys are on (1..) */
    bool keyed;       /* ... and it shows */
} ui_rich_t;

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
    uint8_t style;         /* UI_S_* for its kind; 0 = the classic look */
    uint16_t pane;         /* the UI_PANE it scrolls in (its id), 0 = none; its rect is
                              still on the screen (moved as the pane scrolls) */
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
    bool laid_left;         /* laid out left-handed: scroll bars at the left (ui/theme.h) */
    uint16_t kfocus; /* 2026-12-09: the control a keyboard's Tab reached (any kind) */
    bool kauto;      /* a phone's: chosen by ui_form_draw, so chosen again at the next one */
    uint8_t kgen;    /* a phone's: the app start kfocus was chosen in (UI_KEYS_STAY: any) */
    bool kring;      /* ... and its focus ring shows (a key was used since the pen) */
    /* 2026-12-18: called after a field is drawn (its owner marks problems: ui/fieldcheck.h) */
    void (*field_after)(struct ui_form *f, ui_widget_t *w);
} ui_form_t;

/* Gives the form fresh widgets in design positions (copies of a template made when the app
 * starts): the next draw lays them out again for this screen. */
void ui_form_set_widgets(ui_form_t *f, ui_widget_t *widgets);

/* ---- Keys instead of a pen (a phone: hal_keypad(), os/keypad.h, docs/phone.md) ----
 * On a phone a form always shows its focus ring. The arrows work the control it is on (a list's
 * rows, a slider, the cursor in a field) and go on to the nearest control that way when it has no
 * more use for them; Return works it; KEY_OK (OK held) is the pen held on its row. KEY_SOFT1 opens
 * the menus, or presses the default button of a form without any; KEY_BACK presses the form's way
 * out: its Cancel, Back, Done or Close button, whichever comes first in that order. */
typedef enum {
    UI_TEXT_NONE = 0,  /* nothing takes text */
    UI_TEXT_WORDS,     /* a one-line field */
    UI_TEXT_SENTENCES, /* several lines: sentences begin with a capital */
    UI_TEXT_TEL,       /* digits first: a phone number, a password */
    UI_TEXT_NUMBER
} ui_text_focus_t;
ui_text_focus_t ui_form_text_focus(void); /* of the form in front */
void ui_form_text_redraw(void);           /* that field again (keypad_tapping() changed) */
bool ui_form_takes_words(void);           /* ... and it is for words (ui/wordkeys.h) */
/* Puts s in place of the n bytes before the cursor of f's field w; false if it doesn't fit. */
bool ui_field_type_over(ui_form_t *f, ui_widget_t *w, int n, const char *s);
/* Where byte `at` (on the cursor's line) of a field is drawn: its x, and the y under it. */
void ui_field_place(ui_widget_t *w, int at, int *x, int *y);
bool ui_form_at_sentence(void);           /* the cursor is where a sentence begins */
bool ui_form_can_rub_out(void);           /* there is a letter before it, or a selection */
/* For a phone's keys typing kana: kana before the cursor that Space would make kanji; phrases being
 * chosen; a kana before the cursor that ゛゜小 (UI_KANA_MARK) changes. */
bool ui_form_can_convert(void);
bool ui_form_converting(void);
bool ui_form_can_mark(void);
/* The form's way out, NULL if it has none, and the names for the soft keys and OK ("": none). */
ui_widget_t *ui_form_back_button(ui_form_t *f);
/* Back on an app's place that keeps every arrow (a map): on to the controls. False: not on one, or
 * there are no controls. */
bool ui_form_leave_spot(ui_form_t *f);
void ui_form_soft_names(ui_form_t *f, const char **left, const char **mid, const char **right);
/* A table's cell chosen, as if tapped (EVT_TBL_SELECT). */
void ui_post_table(uint16_t id, int row, int col);
/* A dialog that is not a form names them while it is open (NULL: not any more). */
typedef struct {
    const char *left, *mid, *right;
} ui_soft_t;
void ui_soft_set(const ui_soft_t *names);
const ui_soft_t *ui_soft(void);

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
/* A UI_S_FIELD_SUGGEST field's suggestion for what is typed (the whole choice), or NULL. */
const char *ui_field_suggestion(const ui_widget_t *w);

/* Fields. */
void ui_field_set_text(ui_form_t *f, uint16_t id, const char *text);
/* Bytes [a, b) of a field shown selected and scrolled into view, the cursor after them (the
 * word read aloud: os/readtext.h); a == b takes the mark away. */
void ui_field_show_span(ui_form_t *f, uint16_t id, int a, int b);
/* Where the field's first line shown starts, in bytes. */
int ui_field_top_at(const ui_form_t *f, uint16_t id);
bool ui_field_insert(ui_form_t *f, uint16_t id, unsigned ch); /* also handles '\b' */
/* Puts text at the cursor (in place of the selection) as one step to undo, as an app's own
 * insertion: no word corrections. False if it doesn't fit. */
bool ui_field_put(ui_form_t *f, uint16_t id, const char *text);
int ui_field_line_count(const ui_widget_t *w);

/* Scroll bars. Linked fields/tables (scroll_id) are synced on draw and when they change. */
void ui_form_sync_scrollbars(ui_form_t *f);
void ui_scroll_set(ui_form_t *f, uint16_t id, int value, int min, int max, int page);

/* Panes. The content's height is measured from the visible widgets in it; the pane's
 * value (sb.value) is how far it is scrolled, in pixels. */
#define UI_PANE_BAR_W 9 /* its scroll bar, along the right edge */
typedef struct {
    ui_scroll_t sb; /* value: pixels scrolled; max: content - view, 0 = all shown */
} ui_pane_t;
ui_rect_t ui_pane_view(const ui_widget_t *pane); /* where its content shows */
/* Scrolls (clamped) and redraws it; returns the value it scrolled to. */
int ui_pane_scroll(ui_form_t *f, uint16_t id, int value);
void ui_pane_reveal(ui_form_t *f, ui_widget_t *w); /* scroll so that w is in view */
/* Styled text views: scrolls (clamped, in pixels) and redraws; returns where it went. */
int ui_rich_scroll(ui_form_t *f, uint16_t id, int top);
/* Finds text (case ignored) in a styled text view or a field, highlights it (a field:
 * selects it) and scrolls it into view. dir 0: the match shown, if it still matches, else
 * the next; 1: the next (round to the first); -1: the one before. Returns its number (1..)
 * and the count in *count; 0 if none; -1 if id is not a view or a field. */
int ui_form_find(ui_form_t *f, uint16_t id, const char *needle, int dir, int *count);
/* A styled text view's nth match (1..), highlighted, into view and drawn: nth, 0 if there are
 * fewer, -1 if id is not a text view. */
int ui_form_find_nth(ui_form_t *f, uint16_t id, const char *needle, int nth);
/* The find bar (modal.c): a strip across the bottom of the app area for finding text in
 * view or field id, open until Done or a tap outside it. Returns the match shown last. */
int ui_find_bar(ui_form_t *f, uint16_t id);
/* Erase a widget being hidden: its rect, kept inside its pane. */
void ui_form_erase(ui_form_t *f, ui_widget_t *w);

/* Sliders, progress bars and steppers: sets the value (clamped to the range, snapped to the
 * step) and redraws. Returns the value set. */
int ui_range_set(ui_form_t *f, uint16_t id, int value);

/* Draws one widget outside the normal form flow (modal UI). f may be NULL. */
void ui_widget_draw(ui_form_t *f, ui_widget_t *w, bool pressed);

/* Lists and tables. */
#define UI_LIST_ARROW_UP   (-2)
#define UI_LIST_ARROW_DOWN (-3)
int ui_list_visible_rows(const ui_widget_t *w);
#define UI_TABLE_HEAD (-4) /* table_cell_at: the header row */
#define UI_LIST_BAR (-6) /* ui_list_row_at: the scroll bar's track or thumb */
/* Row under the pen, -1 for none, UI_LIST_ARROW_UP/DOWN on a scroll arrow, or UI_LIST_BAR. */
int ui_list_row_at(const ui_widget_t *w, int x, int y);
/* A pen down at y on a list's scroll bar: on the thumb, the pen's offset into it (>= 0) to drag
 * it with ui_list_bar_drag; above or below it, the list moves a page and -1 is returned. */
int ui_list_bar_press(ui_widget_t *w, int y);
/* The scroll bar under x, y: UI_LIST_ARROW_UP/DOWN or UI_LIST_BAR, 0 off it (or without one). */
int ui_list_bar_hit(const ui_widget_t *w, int x, int y);
void ui_list_bar_draw(const ui_widget_t *w); /* in the list's right column, when it scrolls */
/* The thumb dragged to y (grab: ui_list_bar_press's offset); true if the list moved (the caller
 * draws its rows). */
bool ui_list_bar_drag(ui_widget_t *w, int y, int grab);
void ui_list_draw_rows(ui_widget_t *w, int hilite);       /* rows only, frame untouched */
void ui_list_scroll(ui_widget_t *w, int dir);             /* by a page, dir = -1 / +1 */
void ui_list_set_sel(ui_form_t *f, uint16_t id, int sel); /* scrolls it into view */
int ui_table_visible_rows(const ui_widget_t *w);
/* Where cell (row, col) of table w is on the screen; w = 0 when it is scrolled out of sight. */
ui_rect_t ui_table_cell_rect(const ui_widget_t *w, int row, int col);
/* Scrolls table w so that row shows (true if it moved; draw it again then). */
bool ui_table_show_row(ui_widget_t *w, int row);

/*
 * Modal UI. Each runs its own event loop and returns when done, restoring the screen.
 * If the app is told to stop meanwhile they return "cancelled" and leave EVT_APP_STOP
 * in the queue for the app.
 */

/* Popup list at `r` (height grows to fit up to `max_rows`). Returns the item or -1. */
int ui_popup_list(ui_list_t *list, ui_rect_t r, int max_rows);

/* Menu bar; opens with menu `first`. Returns the chosen command id or 0. */
uint16_t ui_menu_run(const ui_menubar_t *mb, uint8_t *first);

/* ---- Editing: selection, clipboard, undo (ui/edit.c) ----------------------------------- */

/* The standard Edit commands. The OS adds an Edit menu with them to a form's menus when
 * the form has an editable field and its menus have no "Edit" menu, and performs them on
 * the focused field itself (the app never sees these ids). */
enum {
    UI_CMD_UNDO = 0xFF01,
    UI_CMD_CUT,
    UI_CMD_COPY,
    UI_CMD_PASTE,
    UI_CMD_SELECT_ALL,
    UI_CMD_KEYBOARD,
    UI_CMD_HELP,
    UI_CMD_SYMBOLS, /* 2026-12-09: the symbol picker, typing into the field */
    UI_CMD_REDO,    /* 2026-12-09: multi-step undo's other half */
    UI_CMD_APP_HELP, /* 2026-12-14: the app's Help page (ui_set_help_hooks) */
    UI_CMD_CLIP_HISTORY, /* 2026-12-17: one of the last copies, pasted */
    UI_CMD_BOLD,         /* 2026-12-18: the Format menu of a rich field (ui/fieldrich.h) */
    UI_CMD_ITALIC,
    UI_CMD_STRIKE,
    UI_CMD_CODE,
    UI_CMD_HEADING,
    UI_CMD_LIST,
    UI_CMD_QUOTE,
};
extern const ui_menu_t ui_edit_menu;

/* The menus to show for form f (its own, plus the Edit menu as above). */
const ui_menubar_t *ui_form_menus(ui_form_t *f);
/* The OS's Help (apps/help): while have() says the app on screen has a page, its screens'
 * last menu ends with a Help item (a screen without menus gets a menu for it), which calls
 * show(). Dialogs get none. */
typedef struct {
    bool (*have)(void);
    void (*show)(void);
} ui_help_hooks_t;
void ui_set_help_hooks(const ui_help_hooks_t *h);
/* Opens f's menus (the Menu button, a tap on the title). Posts EVT_MENU for an app
 * command; performs an Edit command at once. */
void ui_form_menu(ui_form_t *f);
/* A command letter (a command stroke then a letter, or Ctrl+letter on a keyboard): the
 * menu item with that shortcut, as if chosen. True if there was one. */
bool ui_form_command(ui_form_t *f, unsigned letter);

/* ---- Row menus (holding the pen on a row of a UI_F_HOLD list or table) ---------------- */

#define UI_HOLD_MS 500 /* how long the pen stays still on a row */
/* Where the pen was held for the last EVT_ROW_HOLD. */
void ui_form_hold_point(int *x, int *y);
void ui_form_set_hold_point(int x, int y); /* held with a key instead (a phone) */
/* A menu of `count` items beside the held point (after EVT_ROW_HOLD). Returns the item
 * chosen, or -1 (a tap outside it). */
int ui_row_menu(const char *const *items, int count);
/* The same for a table's row: the row shows dark while the menu is open. */
int ui_table_row_menu(ui_form_t *f, uint16_t id, int row, const char *const *items, int count);
/* Performs an Edit command on f's focused field. True if it was one. */
bool ui_edit_command(ui_form_t *f, uint16_t cmd);

/* The clipboard: text, shared by every app (at most UI_CLIP_MAX bytes). */
#define UI_CLIP_MAX (16 * 1024 - 1)
/* The clipboard history (Edit > Clipboard History...): the last UI_CLIP_COPIES texts copied
 * or cut in fields, newest first, in PSRAM only and cleared when the device turns off. What an
 * app puts on the clipboard itself (ui_clip_set, pda_clipboard_set: a password, say) stays out. */
#define UI_CLIP_COPIES 10
void ui_clip_copy(const char *t, int len); /* the clipboard and the history */
int ui_clip_copies(void);
const char *ui_clip_copy_at(int i); /* 0 = newest; NULL past the end */
void ui_clip_copies_clear(void);
/* The pen held still in a field (2026-12-17): Select Word, Select All, Cut, Copy, Paste and
 * Clipboard History... as they apply, in any field, read-only ones too (never a password's). */
void ui_field_hold_menu(ui_form_t *f, uint16_t id);
/* A code in a text (a sign-in code from a message): the first run of 4-8 digits, perhaps in two
 * groups ("482 913"), that isn't part of a word, a time, a date or an amount; the digits only. */
bool ui_find_code(const char *s, char *out, int cap);
/* Text shown in a window to select from: holding the pen in it copies (ui_field_hold_menu). For
 * text an app draws itself (a message, a mail). Done or Home closes it. */
void ui_text_select(const char *title, const char *text);
/* Text an app draws itself, held: Copy Text, Copy Code (if ui_find_code finds one) and Select
 * Text... (ui_text_select). Under the pen (ui_form_hold_point). */
void ui_text_hold_menu(const char *text);
/* The same with the app's own items after them: returns which of those was chosen, or -1. */
int ui_text_hold_menu_more(const char *text, const char *const *more, int n_more);
void ui_clip_set(const char *s, int len);
const char *ui_clip_text(void); /* "" when empty */

/* Undo and Redo, several steps (2026-12-09; one step before, undoing again redid).
 * ui_undo_note() before a change to fd's text and ui_undo_done() after it make one step
 * (`typing` joins a run of typed characters into one, until the cursor moves or a new
 * line starts). The steps are kept as changes (where, the text taken out, the text put
 * in), newest last, UI_UNDO_AREA bytes of them in PSRAM; each field has its own, and
 * undoing in one field leaves the others' alone. A step is checked against the text
 * before it is undone or redone: if the app changed the text meanwhile, that field's
 * steps are dropped instead. A new change drops the field's redo steps; starting an app
 * drops all (ui_undo_clear). */
void ui_undo_note(const ui_field_t *fd, bool typing);
void ui_undo_done(const ui_field_t *fd);
void ui_undo_break(void); /* a typing run ends (the cursor moved) */
bool ui_undo(ui_field_t *fd);
bool ui_redo(ui_field_t *fd);
bool ui_undo_can(const ui_field_t *fd, bool redo); /* a step to undo / redo? */
void ui_undo_clear(void);

/* The selection: [*a, *b) if fd has one. */
bool ui_field_selection(const ui_field_t *fd, int *a, int *b);
/* Deletes the selection (noting it for undo). False if there was none. */
bool ui_field_delete_selection(ui_field_t *fd);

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
/* The same for a phone number: a phone's keys start with digits. */
bool ui_prompt_tel(const char *title, const char *label, char *buf, int cap);
/* The same for a password: shows one '*' per character typed. */
bool ui_prompt_secret(const char *title, const char *label, char *buf, int cap);
/* For a word letter by letter (no words on number keys). */
bool ui_prompt_spelled(const char *title, const char *label, char *buf, int cap);
/* A secret made somewhere else (mail, a website): on a phone the keys start with letters; the
 * device's own password and PINs start with digits. */
bool ui_prompt_password(const char *title, const char *label, char *buf, int cap);
/* A secret prompt that something else can answer too (a finger on the fingerprint reader):
 * hook sees every event the dialog gets, and an EVT_NIL at least every 250 ms. It returns
 * 1 to accept (the prompt returns true with *by_hook set and buf as typed), 0 to go on;
 * setting *new_hint replaces the hint line (a line of small text under the field, shown
 * only if hint is not NULL). */
typedef int (*ui_prompt_hook_t)(void *ctx, const evt_t *e, const char **new_hint);
bool ui_prompt_secret_hook(const char *title, const char *label, const char *hint, char *buf,
                           int cap, ui_prompt_hook_t hook, void *ctx, bool *by_hook);

/* The same for a number: the field takes digits, a leading '-' and one '.'. */
bool ui_prompt_number(const char *title, const char *label, char *buf, int cap);

/* A whole number from min to max, typed or tapped on a keypad (its '-' changes the sign).
 * *value is shown first and set on OK; a number out of range is not taken (the line under
 * it says the range). Returns true for OK. */
bool ui_prompt_range(const char *title, const char *label, int32_t *value, int32_t min,
                     int32_t max);

/* Modal list of `count` items (up to 8 rows show, the rest scroll) with OK and Cancel;
 * `sel` is chosen at first (-1: none). Returns the item chosen, or -1 (Cancel, nothing
 * chosen, the app stopping). */
int ui_choose(const char *title, const char *const *items, int count, int sel);
/* The same, calling marked(ctx, row) each time another row is marked (a sound chooser plays
 * it). */
int ui_choose_marked(const char *title, const char *const *items, int count, int sel,
                     void (*marked)(void *ctx, int row), void *ctx);
/* A long list with a search line above it: as the user types, `fill` puts the rows that match
 * `text` ("" = all) into items (at most max) and sets *more when there are others; it returns
 * how many it put. A tap on a row chooses it; Enter chooses the row marked, or the only one.
 * `other`: a button beside Cancel for something not in the list (NULL: none). `typed` (cap
 * bytes) is the search line's text, filled in on return. Returns the row, UI_FIND_OTHER, or
 * -1 (Cancel, the app stopping). */
#define UI_FIND_OTHER (-2)
typedef int (*ui_find_fill_t)(void *ctx, const char *text, const char **items, int max, bool *more);
int ui_choose_find(const char *title, const char *hint, const char **items, int max,
                   ui_find_fill_t fill, void *ctx, const char *other, char *typed, int cap);
/* All words of `text` are somewhere in s (case and accents ignored): for such a fill. */
bool ui_find_words(const char *s, const char *text);
/* An image view's zoom (percent of the picture's pixels, 0 = fitted), kept about the
 * view's middle; redraws. Returns the zoom set. */
int ui_image_zoom(ui_form_t *f, uint16_t id, int zoom);

/* The symbol picker (pda.h revision 23): a grid of the characters that are hard to write
 * (ASCII's punctuation and symbols). Returns the one tapped, or 0 for Cancel. */
int ui_pick_symbol(void);

/* A progress dialog for work the app does itself (not modal: the app keeps running). open
 * draws it; set moves its bar (0..100) and, if message is not NULL, changes its line; both
 * look at the waiting events without blocking and return false once Cancel was tapped (or
 * the app is told to stop). close puts the screen back. */
bool ui_progress_open(const char *title, const char *message);
bool ui_progress_set(int percent, const char *message);
void ui_progress_close(void);
/* While the box is open, a pen event anywhere is its (a tap on Cancel cancels); true if
 * it took the event. For apps that do the work a step at a time between events. */
bool ui_progress_event(const evt_t *e);
/* For apps whose work comes in events (downloads: EVT_NET): draw moves the bar and line
 * without looking at the events (ui_progress_set takes them all); give the box the pen
 * with ui_progress_event and ask ui_progress_cancelled whether Cancel was tapped. */
void ui_progress_draw(int percent, const char *message);
bool ui_progress_cancelled(void);

/* Where a phone's keys are the next time the form is drawn. They begin again at the form's main
 * control when an app starts (ui_keys_fresh). */
#define UI_KEYS_STAY 0xff
void ui_form_keys_at(ui_form_t *f, uint16_t id);
void ui_keys_fresh(void);

/* ---- Keyboard focus (2026-12-09) ----
 * Tab / Shift+Tab (EVT_CH_TAB, EVT_CH_BACKTAB) move a keyboard focus through the controls
 * that take one, in the form's order; it shows as a dotted ring until the pen is used.
 * Enter or Space works the control as a tap; arrows move in lists, tables, tab rows,
 * sliders, steppers and month calendars. A field reached keeps the typing focus too. */
/* Can the keyboard focus reach this control? */
bool ui_form_focusable(const ui_widget_t *w);
/* Moves the keyboard focus to `id` (0: none) and shows its ring. */
void ui_form_key_focus(ui_form_t *f, uint16_t id);

/* For modal loops: next event, with system handling. False = close (app stopping). */
bool ui_modal_get(evt_t *e, int32_t timeout_ms);
/* A modal loop ended by a pen down meant for what is under it: waits for that tap's pen up and
 * posts both, in order, so the pen up never arrives first (2026-12-18). */
void ui_modal_pass_tap(const evt_t *down);
/* The waiting half: the tap's pen up into *up (posting nothing). */
void ui_modal_wait_up(const evt_t *down, evt_t *up);
/* Whether a dialog took the last event. The app loop calls ui_modal_over() with each of its own. */
bool ui_modal_open(void);
void ui_modal_over(void);
/* Posts again the news (EVT_NOTIFY, EVT_WIFI, EVT_BT, EVT_POWER, EVT_FEATURE) that a dialog's loop
 * took while it was open; the OS's app loop calls it. */
void ui_modal_post_missed(void);

/* ---- Two sides (UI_SPLIT, revision 27) ---- */

typedef struct {
    int8_t shown; /* the side shown when one at a time: 0 the list, 1 the details */
} ui_split_t;

/* Side by side? (UI_S_SPLIT_BOTH, or 320 pixels wide or more unless UI_S_SPLIT_ONE.) */
bool ui_split_both(const ui_widget_t *w);
/* A side's rectangle (0 the list, 1 the details), below the Back bar when one at a time. */
ui_rect_t ui_split_side(const ui_widget_t *w, int side);

/* ---- For Macros (os/macro.c, 2026-12-09) ------------------------------------------------
 * What the screen shows and what a tap there would do, so steps can be kept by meaning;
 * and hooks the recorder sets to hear of menu choices and popup lists. */
ui_form_t *ui_form_active(void); /* the form drawn or handled last: the one showing */
/* The word before the cursor in the showing form's focused field, if it is one that word
 * suggestions work in (docs/words.md), into out; its length, or 0. */
int ui_field_word_before(char *out, int cap);
/* A form on the stack (a dialog's) is gone: the one under it is showing again. Every
 * dialog with a form of its own on the stack calls it before returning. */
void ui_form_closed(ui_form_t *f);
void ui_form_forget_all(void); /* a new app: none of the old forms are showing */
int ui_form_widget_at(ui_form_t *f, int x, int y); /* index of the widget there, or -1 */
/* The row (and *col, tables) of list or table widget `index` at x, y; -1 if none. */
int ui_form_row_at(ui_form_t *f, int index, int x, int y, int *col);
/* Where to tap control `id` (row >= 0: that row of a list or table, scrolled into sight;
 * col: a table's column). False if it is not there or not in sight. */
bool ui_form_tap_point(ui_form_t *f, uint16_t id, int row, int col, int *x, int *y);
/* A menu item of the form's menus (the Edit menu too) by menu title and label. */
bool ui_form_menu_find(ui_form_t *f, const char *menu, const char *item, uint16_t *cmd);
void ui_form_menu_do(ui_form_t *f, uint16_t cmd); /* as if chosen */
/* While a popup list is open: where to tap its row (scrolled into sight). */
bool ui_popup_point(int row, int *x, int *y);
enum { UI_REC_MENU, UI_REC_POPUP, UI_REC_ALERT };
typedef struct {
    void (*menu)(ui_form_t *f, const char *menu, const char *item); /* an item chosen */
    void (*modal)(int kind, bool open); /* UI_REC_MENU / _POPUP / _ALERT opens or closes */
    void (*popup)(int result);          /* a popup list closed: the row chosen, or -1 */
} ui_rec_hooks_t;
void ui_set_rec_hooks(const ui_rec_hooks_t *h); /* NULL: none */
const ui_rec_hooks_t *ui_rec_hooks(void);

#endif /* PDA_UI_FORM_H */
