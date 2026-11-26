/* Tally in C: the tutorial's app (sdk/examples/tally.pda) as a native app. It draws the
 * same screens as the Lua version (tests/ui/tallyc.txt checks them against the same
 * pictures), so the two can be read side by side. sdk/docs/src/native.md quotes the parts
 * between the ANCHOR lines: keep them when editing. */
#include "pda_native.h"

enum { ID_PLUS = 1, ID_MINUS = 2, ID_WHAT = 3 };
enum { MENU_RESET = 10, MENU_ABOUT = 11 };
static const char *const THINGS[] = {"People", "Laps", "Birds", "Cups of tea"};

static int count;

/* The number as text (no C library needed). */
static void itoa10(int n, char *out)
{
    char tmp[12];
    int i = 0;
    unsigned u = n < 0 ? 0u - (unsigned)n : (unsigned)n;
    do {
        tmp[i++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (n < 0) {
        *out++ = '-';
    }
    while (i) {
        *out++ = tmp[--i];
    }
    *out = '\0';
}

/* Reads the saved count and choice ("12 3": the count, then the item, from 1). */
static int load(void)
{
    char buf[32];
    int n = pda_file_read("tally.txt", buf, sizeof(buf) - 1);
    if (n <= 0) {
        return 0;
    }
    buf[n] = '\0';
    int v = 0, what = 0, i = 0, neg = buf[0] == '-';
    for (i = neg; buf[i] >= '0' && buf[i] <= '9'; i++) {
        v = v * 10 + (buf[i] - '0');
    }
    count = neg ? -v : v;
    for (i++; buf[i] >= '0' && buf[i] <= '9'; i++) {
        what = what * 10 + (buf[i] - '0');
    }
    return what >= 1 && what <= 4 ? what - 1 : 0;
}

/* The count, big and centred, with what is counted under it. */
static void draw(void)
{
    pda_screen_t s;
    pda_screen(&s);
    char num[12];
    itoa10(count, num);
    pda_fill_rect(0, 40, s.width, 110, PDA_ROLE_BG);
    pda_text(PDA_FONT_LARGE, (s.width - pda_text_width(PDA_FONT_LARGE, num)) / 2, 80, num,
             PDA_ROLE_TEXT);
    const char *label = THINGS[pda_ctl_get_value(ID_WHAT)];
    pda_text(PDA_FONT_BOLD, (s.width - pda_text_width(PDA_FONT_BOLD, label)) / 2, 120, label,
             PDA_ROLE_TEXT);
}

/* ANCHOR: start */
static void start(void)
{
    int what = load();
    pda_title("Tally");
    pda_ctl_add(ID_WHAT, PDA_CTL_POPUP, 150, 0, 90, pda_font_height(PDA_FONT_STD) + 4, "", 0);
    pda_ctl_set_items(ID_WHAT, THINGS, 4);
    pda_ctl_set_value(ID_WHAT, what);
    pda_ctl_add(ID_MINUS, PDA_CTL_BUTTON, 20, 170, 90, 40, "-", 0);
    pda_ctl_set_font(ID_MINUS, PDA_FONT_LARGE);
    pda_ctl_add(ID_PLUS, PDA_CTL_BUTTON, 130, 170, 90, 40, "+", 0);
    pda_ctl_set_font(ID_PLUS, PDA_FONT_LARGE);
    pda_menu_add("Options", MENU_RESET, "Reset", 'R');
    pda_menu_add("Options", MENU_ABOUT, "About Tally", 0);
}
/* ANCHOR_END: start */

static void control(int id)
{
    if (id == ID_PLUS) {
        count++;
    } else if (id == ID_MINUS && count > 0) {
        count--;
    }
    draw();
}

/* ANCHOR: event */
static void event(const pda_event_t *e)
{
    switch (e->type) {
    case PDA_EVT_REDRAW: /* the system has drawn the form */
        draw();
        break;
    case PDA_EVT_CONTROL:
        control(e->id);
        break;
    case PDA_EVT_KEY_DOWN: /* the hardware up and down buttons count too */
        if (e->key == PDA_KEY_UP) {
            control(ID_PLUS);
        } else if (e->key == PDA_KEY_DOWN) {
            control(ID_MINUS);
        }
        break;
    /* ANCHOR_END: event */
    case PDA_EVT_MENU:
        if (e->id == MENU_RESET) {
            if (pda_alert(PDA_ALERT_CONFIRM, "Reset", "Set the count back to 0?", "Reset|Cancel") ==
                0) {
                count = 0;
                draw();
            }
        } else if (e->id == MENU_ABOUT) {
            pda_alert(PDA_ALERT_INFO, "About Tally",
                      "Counts things. An example app for the Almanac SDK.", "OK");
        }
        break;
    default:
        break;
    }
}

static void stop(void)
{
    char buf[32];
    itoa10(count, buf);
    int n = 0;
    while (buf[n]) {
        n++;
    }
    buf[n++] = ' ';
    itoa10(pda_ctl_get_value(ID_WHAT) + 1, buf + n);
    while (buf[n]) {
        n++;
    }
    pda_file_write("tally.txt", buf, n);
}

/* ANCHOR: app */
PDA_APP(start, event, stop);
/* ANCHOR_END: app */
