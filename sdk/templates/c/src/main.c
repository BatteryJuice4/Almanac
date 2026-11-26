/* %NAME%: an Almanac app in C. Tap the button to count.
 * The guide's "Native apps" chapter (sdk/docs) explains the parts; pda.h is the API. */
#include "pda_native.h"

enum { ID_TAP = 1 };

static int taps;

/* The number as text (native apps have no printf). */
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

static void draw(void)
{
    pda_screen_t s;
    pda_screen(&s);
    char line[32] = "Tapped ";
    char *p = line + 7;
    itoa10(taps, p);
    while (*p) {
        p++;
    }
    const char *tail = " times";
    while (*tail) {
        *p++ = *tail++;
    }
    *p = '\0';
    pda_fill_rect(0, 60, s.width, 60, PDA_ROLE_BG);
    pda_text(PDA_FONT_BOLD, (s.width - pda_text_width(PDA_FONT_BOLD, line)) / 2, 80, line,
             PDA_ROLE_TEXT);
}

static void start(void)
{
    pda_title("%NAME%");
    pda_ctl_add(ID_TAP, PDA_CTL_BUTTON, 70, 170, 100, 30, "Tap me", 0);
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_REDRAW) { /* the system has drawn the form: draw the rest */
        draw();
    } else if (e->type == PDA_EVT_CONTROL && e->id == ID_TAP) {
        taps++;
        draw();
    }
}

static void stop(void)
{
}

PDA_APP(start, event, stop);
