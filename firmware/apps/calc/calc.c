/*
 * calc — Calculator: Basic (a display and a 5x5 keypad), Sci (expressions with
 * functions), RPN (a four-level stack) and Prog (whole numbers in four bases), switched
 * by a bar in the title row; the engines are calc_engine.c and calc_modes.c. Written
 * characters work too (digits, operators, backspace, return for = or Enter). The memory
 * register is kept in settings ("calc.mem") so it survives switching apps; the mode and
 * each mode's state last while the device is on.
 */
#include "apps/calc/calc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/calc/calc_engine.h"
#include "apps/calc/calc_modes.h"
#include "apps/icons.h"
#include "os/cfg.h"
#include "ui/form.h"
#include "pda.h"

#define DISP_X 4
#define DISP_Y 22
#define DISP_W (ui_app_width() - 8) /* 232 */

enum { MODE_BASIC, MODE_SCI, MODE_RPN, MODE_PROG, MODES };
enum { ID_DISPLAY = 1, ID_KEY0 = 10, ID_BAR = 90 };

typedef struct {
    const char *label;
    const char *key;
    uint8_t col, row, span;
} calc_btn_t;

/* Basic: the keys are single characters for calc_engine.c. */
static const calc_btn_t s_basic[] = {
    {"MC", "c", 0, 0, 1}, {"C", "C", 1, 0, 1}, {"CE", "E", 2, 0, 1}, {"+/-", "n", 3, 0, 1},
    {"/", "/", 4, 0, 1},  {"MR", "r", 0, 1, 1}, {"7", "7", 1, 1, 1}, {"8", "8", 2, 1, 1},
    {"9", "9", 3, 1, 1},  {"x", "*", 4, 1, 1},  {"M-", "m", 0, 2, 1}, {"4", "4", 1, 2, 1},
    {"5", "5", 2, 2, 1},  {"6", "6", 3, 2, 1},  {"-", "-", 4, 2, 1},  {"M+", "p", 0, 3, 1},
    {"1", "1", 1, 3, 1},  {"2", "2", 2, 3, 1},  {"3", "3", 3, 3, 1},  {"+", "+", 4, 3, 1},
    {"%", "%", 0, 4, 1},  {"0", "0", 1, 4, 2},  {".", ".", 3, 4, 1},  {"=", "=", 4, 4, 1},
};

static char s_deg_label[4] = "Deg";

static const calc_btn_t s_sci[] = {
    {s_deg_label, "deg", 0, 0, 1}, {"(", "(", 1, 0, 1}, {")", ")", 2, 0, 1},
    {"Ans", "ans", 3, 0, 1}, {"<-", "b", 4, 0, 1}, {"C", "C", 5, 0, 1},
    {"sin", "sin", 0, 1, 1}, {"cos", "cos", 1, 1, 1}, {"tan", "tan", 2, 1, 1},
    {"ln", "ln", 3, 1, 1}, {"log", "log", 4, 1, 1}, {"1/x", "inv", 5, 1, 1},
    {"asin", "asin", 0, 2, 1}, {"acos", "acos", 1, 2, 1}, {"atan", "atan", 2, 2, 1},
    {"e^x", "exp", 3, 2, 1}, {"10^x", "pow10", 4, 2, 1}, {"n!", "!", 5, 2, 1},
    {"x^2", "sq", 0, 3, 1}, {"7", "7", 1, 3, 1}, {"8", "8", 2, 3, 1}, {"9", "9", 3, 3, 1},
    {"/", "/", 4, 3, 1}, {"x^y", "^", 5, 3, 1},
    {"sqrt", "sqrt", 0, 4, 1}, {"4", "4", 1, 4, 1}, {"5", "5", 2, 4, 1}, {"6", "6", 3, 4, 1},
    {"x", "*", 4, 4, 1}, {"pi", "pi", 5, 4, 1},
    {"e", "e", 0, 5, 1}, {"1", "1", 1, 5, 1}, {"2", "2", 2, 5, 1}, {"3", "3", 3, 5, 1},
    {"-", "-", 4, 5, 1}, {"EE", "E", 5, 5, 1},
    {"%", "%", 0, 6, 1}, {"0", "0", 1, 6, 2}, {".", ".", 3, 6, 1}, {"+", "+", 4, 6, 1},
    {"=", "=", 5, 6, 1},
};

static const calc_btn_t s_rpn[] = {
    {"x<>y", "swap", 0, 0, 1}, {"R dn", "roll", 1, 0, 1}, {"CLx", "clx", 2, 0, 1},
    {"<-", "b", 3, 0, 1}, {"C", "C", 4, 0, 1},
    {"1/x", "inv", 0, 1, 1}, {"7", "7", 1, 1, 1}, {"8", "8", 2, 1, 1}, {"9", "9", 3, 1, 1},
    {"/", "/", 4, 1, 1},
    {"sqrt", "sqrt", 0, 2, 1}, {"4", "4", 1, 2, 1}, {"5", "5", 2, 2, 1}, {"6", "6", 3, 2, 1},
    {"x", "*", 4, 2, 1},
    {"x^2", "sq", 0, 3, 1}, {"1", "1", 1, 3, 1}, {"2", "2", 2, 3, 1}, {"3", "3", 3, 3, 1},
    {"-", "-", 4, 3, 1},
    {"y^x", "pow", 0, 4, 1}, {"0", "0", 1, 4, 1}, {".", ".", 2, 4, 1}, {"+/-", "chs", 3, 4, 1},
    {"+", "+", 4, 4, 1},
    {"LastX", "lastx", 0, 5, 1}, {"Enter", "enter", 1, 5, 3}, {"%", "pct", 4, 5, 1},
};

static char s_bits_label[8] = "32 bit";

static const calc_btn_t s_prog[] = {
    {"HEX", "hex", 0, 0, 1}, {"DEC", "dec", 1, 0, 1}, {"OCT", "oct", 2, 0, 1},
    {"BIN", "bin", 3, 0, 1}, {s_bits_label, "bits", 4, 0, 1}, {"AC", "AC", 5, 0, 1},
    {"AND", "and", 0, 1, 1}, {"OR", "or", 1, 1, 1}, {"XOR", "xor", 2, 1, 1},
    {"NOT", "not", 3, 1, 1}, {"<<", "shl", 4, 1, 1}, {">>", "shr", 5, 1, 1},
    {"A", "A", 0, 2, 1}, {"B", "B", 1, 2, 1}, {"C", "C", 2, 2, 1}, {"D", "D", 3, 2, 1},
    {"E", "E", 4, 2, 1}, {"F", "F", 5, 2, 1},
    {"7", "7", 0, 3, 1}, {"8", "8", 1, 3, 1}, {"9", "9", 2, 3, 1}, {"MOD", "mod", 3, 3, 1},
    {"<-", "b", 4, 3, 1}, {"/", "/", 5, 3, 1},
    {"4", "4", 0, 4, 1}, {"5", "5", 1, 4, 1}, {"6", "6", 2, 4, 1}, {"+/-", "neg", 3, 4, 1},
    {"CE", "CE", 4, 4, 1}, {"x", "*", 5, 4, 1},
    {"1", "1", 0, 5, 1}, {"2", "2", 1, 5, 1}, {"3", "3", 2, 5, 1}, {"RoL", "rol", 3, 5, 1},
    {"RoR", "ror", 4, 5, 1}, {"-", "-", 5, 5, 1},
    {"0", "0", 0, 6, 3}, {"=", "=", 3, 6, 2}, {"+", "+", 5, 6, 1},
};

typedef struct {
    const char *name;
    const calc_btn_t *btns;
    int n, cols, rows, disp_h;
} calc_mode_t;

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))
static const calc_mode_t s_modes[MODES] = {
    {"Basic", s_basic, N(s_basic), 5, 5, 36},
    {"Sci", s_sci, N(s_sci), 6, 7, 38},
    {"RPN", s_rpn, N(s_rpn), 5, 6, 68},
    {"Prog", s_prog, N(s_prog), 6, 7, 60},
};
#define MAX_BTNS 48

static void display_draw(ui_widget_t *w);
static ui_gadget_t s_display = {display_draw, NULL};

static ui_widget_t s_w[1 + MAX_BTNS + MODES];
static ui_form_t s_form = {.title = "Calculator", .widgets = s_w};
static int s_mode;
static calc_t s_calc;
static sci_t s_sci_st;
static rpn_t s_rpn_st;
static prog_t s_prog_st;

static const char *op_label(char op)
{
    switch (op) {
    case '+': return "+";
    case '-': return "-";
    case '*': return "x";
    case '/': return "/";
    case '%': return "mod";
    case '&': return "and";
    case '|': return "or";
    case '^': return "xor";
    case '<': return "<<";
    case '>': return ">>";
    default: return "";
    }
}

/* Text right-aligned in a line, its start cut off if too wide. */
static void draw_right(const ui_font_t *f, int right, int y, int max_w, const char *s, ui_color_t c)
{
    while (*s && ui_text_width(f, s) > max_w) {
        s++;
    }
    ui_text_draw(f, right - ui_text_width(f, s), y, s, c);
}

static void display_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT), acc = ui_role(UI_ROLE_ACCENT);
    const ui_font_t *f = &ui_font_large, *sm = &ui_font_small, *st = &ui_font_std;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_FRAME));
    int right = r.x + r.w - 8;
    if (s_mode == MODE_BASIC) {
        const char *s = calc_display(&s_calc);
        int tw = ui_text_width(f, s);
        ui_text_draw(f, r.x + r.w - 8 - tw, ui_text_center_y(f, r.y, r.h), s, fg);
        if (calc_has_memory(&s_calc)) {
            ui_text_draw(sm, r.x + 6, r.y + 4, "M", acc);
        }
        ui_text_draw(sm, r.x + 6, r.y + r.h - 4 - sm->line_height + 2, op_label(s_calc.op), acc);
    } else if (s_mode == MODE_SCI) {
        char e[SCI_EXPR_MAX + 1];
        sci_show_expr(&s_sci_st, e, sizeof(e));
        ui_text_draw(sm, r.x + 6, r.y + 3, s_sci_st.deg ? "DEG" : "RAD", acc);
        draw_right(st, right, r.y + 3, r.w - 40, e, fg);
        /* the result after "=", else a preview of what the expression comes to */
        char res[32] = "";
        double v;
        if (s_sci_st.done) {
            snprintf(res, sizeof(res), "%s", s_sci_st.result);
        } else if (!s_sci_st.expr[0]) {
            snprintf(res, sizeof(res), "%s", s_sci_st.result[0] ? s_sci_st.result : "0");
        } else if (sci_eval(s_sci_st.expr, s_sci_st.deg, s_sci_st.ans, &v)) {
            snprintf(res, sizeof(res), "%.10g", v);
        }
        if (res[0]) {
            const ui_font_t *rf = s_sci_st.done || !s_sci_st.expr[0] ? f : st;
            draw_right(rf, right, r.y + r.h - rf->line_height - 1, r.w - 16, res, fg);
        }
    } else if (s_mode == MODE_RPN) {
        static const char *const names[] = {"X", "Y", "Z", "T"};
        char s[32];
        int y = r.y + 3;
        for (int lv = 3; lv >= 1; lv--) {
            rpn_show(&s_rpn_st, lv, s, sizeof(s));
            ui_text_draw(sm, r.x + 6, y + 1, names[lv], acc);
            draw_right(st, right, y, r.w - 30, s, fg);
            y += 13;
        }
        rpn_show(&s_rpn_st, 0, s, sizeof(s));
        ui_text_draw(sm, r.x + 6, r.y + r.h - 14, "X", acc);
        draw_right(f, right, r.y + r.h - f->line_height - 1, r.w - 30, s, fg);
    } else {
        prog_t *p = &s_prog_st;
        char s[96];
        prog_show(p, p->base, s, sizeof(s));
        const ui_font_t *mf = ui_text_width(f, s) <= r.w - 40 ? f : st;
        draw_right(mf, right, r.y + 2, r.w - 40, s, fg);
        char tag[16];
        snprintf(tag, sizeof(tag), "%s", p->base == 16 ? "HEX" : p->base == 10 ? "DEC" : p->base == 8 ? "OCT" : "BIN");
        ui_text_draw(sm, r.x + 6, r.y + 3, tag, acc);
        ui_text_draw(sm, r.x + 6, r.y + 13, op_label(p->op), acc);
        /* the other bases, small */
        int y = r.y + 27;
        char line[110];
        char h[24], d[24], o[28];
        prog_show(p, 16, h, sizeof(h));
        prog_show(p, 10, d, sizeof(d));
        prog_show(p, 8, o, sizeof(o));
        snprintf(line, sizeof(line), "HEX %s   DEC %s", h, d);
        ui_text_draw(sm, r.x + 6, y, line, fg);
        snprintf(line, sizeof(line), "OCT %s", o);
        ui_text_draw(sm, r.x + 6, y + 10, line, fg);
        prog_show(p, 2, s, sizeof(s));
        /* binary: as many groups of four as fit on a line, then the rest */
        int len = (int)strlen(s), room = r.w - 12;
        int start = 0, row = 0;
        while (start < len && row < 2) {
            int take = len - start;
            while (take > 0 && ui_text_width_n(sm, s + start, take) > room) {
                take -= 5; /* a group and its space */
            }
            if (take <= 0) {
                break;
            }
            ui_text_draw_n(sm, r.x + 6, y + 20 + row * 10 - (len > 40 ? 0 : 0), s + start, take, fg);
            start += take;
            while (s[start] == ' ') {
                start++;
            }
            row++;
        }
        (void)d;
    }
}

static void setup_widgets(void)
{
    const calc_mode_t *m = &s_modes[s_mode];
    int disp_h = m->disp_h;
    int y0 = DISP_Y + disp_h + 6;
    int dx = (ui_app_width() - 5) / m->cols, dy = (ui_app_height() - y0) / m->rows;
    int n = 0;
    s_w[n++] = (ui_widget_t){ID_DISPLAY, UI_GADGET, 0, {DISP_X, DISP_Y, DISP_W, (int16_t)disp_h},
                             NULL, NULL, 0, &s_display};
    for (int i = 0; i < m->n; i++) {
        const calc_btn_t *b = &m->btns[i];
        bool digit = strlen(b->key) == 1 && ((b->key[0] >= '0' && b->key[0] <= '9') ||
                                             (s_mode == MODE_PROG && b->key[0] >= 'A' &&
                                              b->key[0] <= 'F' && b->label[1] == '\0'));
        uint8_t flags = 0;
        if (s_mode == MODE_PROG && digit && !prog_digit_ok(&s_prog_st, b->key)) {
            flags = UI_F_DISABLED;
        }
        bool small = s_mode != MODE_BASIC && ui_text_width(&ui_font_std, b->label) > dx - 8;
        s_w[n++] = (ui_widget_t){
            (uint16_t)(ID_KEY0 + i),
            UI_BUTTON,
            flags,
            {(int16_t)(4 + b->col * dx), (int16_t)(y0 + b->row * dy),
             (int16_t)(dx - 3 + (b->span - 1) * dx), (int16_t)(dy - 4)},
            b->label,
            digit ? &ui_font_bold : NULL,
            0,
            NULL,
            0,
            small ? UI_S_BUTTON_SMALL : 0,
        };
    }
    /* the bar, right-aligned in the title row */
    int x = ui_app_width() - 2;
    for (int i = MODES - 1; i >= 0; i--) {
        int bw = ui_text_width(&ui_font_std, s_modes[i].name) + 8;
        x -= bw;
        s_w[n + i] = (ui_widget_t){(uint16_t)(ID_BAR + i), UI_PUSH, (uint8_t)(i == s_mode ? UI_F_ON : 0),
                                   {(int16_t)x, 1, (int16_t)(bw + 1), 14}, s_modes[i].name, NULL, 9,
                                   NULL, 0, UI_S_PUSH_SEGMENT};
    }
    s_form.count = n + MODES;
    s_form.laid_w = 0; /* laid out again for this mode */
}

static void show(void)
{
    snprintf(s_deg_label, sizeof(s_deg_label), "%s", s_sci_st.deg ? "Deg" : "Rad");
    snprintf(s_bits_label, sizeof(s_bits_label), "%d bit", s_prog_st.bits);
    setup_widgets();
    ui_form_draw(&s_form);
}

static void save_memory(void)
{
    char s[32];
    snprintf(s, sizeof(s), "%.12g", s_calc.mem);
    cfg_set_str("calc.mem", s);
}

static void press(const char *key)
{
    bool ok;
    if (s_mode == MODE_BASIC) {
        double mem = s_calc.mem;
        ok = calc_key(&s_calc, key[0]);
        if (ok && s_calc.mem != mem) {
            save_memory();
        }
    } else if (s_mode == MODE_SCI) {
        ok = sci_key(&s_sci_st, key);
        if (ok && !strcmp(key, "deg")) {
            show(); /* the key's own label changes */
            return;
        }
    } else if (s_mode == MODE_RPN) {
        ok = rpn_key(&s_rpn_st, key);
    } else {
        uint8_t base = s_prog_st.base, bits = s_prog_st.bits;
        ok = prog_key(&s_prog_st, key);
        if (ok && (s_prog_st.base != base || s_prog_st.bits != bits)) {
            show(); /* the digits usable, or the bits key's label */
            return;
        }
    }
    if (ok) {
        ui_form_draw_widget(&s_form, ID_DISPLAY);
    }
}

/* A written character as a key of the mode on screen, or NULL. */
static const char *char_key(unsigned ch, char *buf)
{
    buf[0] = (char)ch;
    buf[1] = '\0';
    switch (s_mode) {
    case MODE_BASIC: {
        char k = ch == '\n' ? '=' : ch == '\b' ? 'b' : ch == 'x' || ch == 'X' ? '*'
               : ch == 'c' || ch == 'C' ? 'C' : (char)ch;
        buf[0] = k;
        return strchr("0123456789.+-*/=%bC", k) ? buf : NULL;
    }
    case MODE_SCI:
        if (ch == '\n') {
            return "=";
        }
        if (ch == '\b') {
            return "b";
        }
        if (ch == 'x' || ch == 'X') {
            return "*";
        }
        return strchr("0123456789.+-*/^()!%", (int)ch) ? buf : NULL;
    case MODE_RPN:
        if (ch == '\n' || ch == ' ') {
            return "enter";
        }
        if (ch == '\b') {
            return "b";
        }
        if (ch == 'x' || ch == 'X') {
            return "*";
        }
        return strchr("0123456789.+-*/", (int)ch) ? buf : NULL;
    default:
        if (ch == '\n') {
            return "=";
        }
        if (ch == '\b') {
            return "b";
        }
        if (ch >= 'a' && ch <= 'f') {
            buf[0] = (char)(ch - 'a' + 'A');
        }
        if (strchr("0123456789ABCDEF+-*/=", buf[0])) {
            return buf;
        }
        return ch == '&' ? "and" : ch == '|' ? "or" : ch == '^' ? "xor" : ch == '~' ? "not"
             : ch == '<' ? "shl" : ch == '>' ? "shr" : ch == '%' ? "mod" : NULL;
    }
}

static void calc_start(void)
{
    s_calc.mem = 0;
    calc_init(&s_calc);
    s_calc.mem = strtod(cfg_get_str("calc.mem", "0"), NULL);
    if (!s_prog_st.base) { /* the first start since the device came on */
        prog_init(&s_prog_st);
        s_sci_st.deg = true;
    }
    show();
}

static void calc_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    const calc_mode_t *m = &s_modes[s_mode];
    if (e->type == EVT_CTL_SELECT && e->ctl.id >= ID_BAR && e->ctl.id < ID_BAR + MODES) {
        s_mode = e->ctl.id - ID_BAR;
        show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id >= ID_KEY0 && e->ctl.id < ID_KEY0 + m->n) {
        press(m->btns[e->ctl.id - ID_KEY0].key);
    } else if (e->type == EVT_CHAR) {
        char buf[4];
        const char *k = char_key(e->key.code, buf);
        if (k) {
            press(k);
        }
    }
}

const os_app_t calc_app = {
    .name = "calc",
    .title = "Calculator",
    .label = "Calc",
    .start = calc_start,
    .handle = calc_handle,
    .draw_icon = icon_calc,
    .categories = PDA_CAT_UTILITIES,
};
