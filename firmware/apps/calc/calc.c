/*
 * calc — Calculator. A display and a 5x5 keypad; written characters work too
 * (digits, + - * / . = %, backspace, return for =). The memory register is kept in
 * settings ("calc.mem") so it survives switching apps.
 */
#include "apps/calc/calc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/calc/calc_engine.h"
#include "apps/icons.h"
#include "os/cfg.h"
#include "ui/form.h"
#include "pda.h"

#define DISP_X 4
#define DISP_Y 22
#define DISP_W (ui_app_width() - 8) /* 232 */
#define DISP_H 36

/* Keys share out the app area: 47 x 35 steps (44 x 31 keys) in 240 x 240. */
#define KEY_X0 4
#define KEY_Y0 64
#define KEY_DX ((ui_app_width() - 5) / 5)
#define KEY_DY ((ui_app_height() - KEY_Y0) / 5)
#define KEY_W  (KEY_DX - 3)
#define KEY_H  (KEY_DY - 4)

enum { ID_DISPLAY = 1, ID_KEY0 = 10 };

typedef struct {
    const char *label;
    char key;
    uint8_t col, row, span;
} calc_btn_t;

static const calc_btn_t s_btns[] = {
    {"MC", 'c', 0, 0, 1}, {"C", 'C', 1, 0, 1}, {"CE", 'E', 2, 0, 1}, {"+/-", 'n', 3, 0, 1},
    {"/", '/', 4, 0, 1},  {"MR", 'r', 0, 1, 1}, {"7", '7', 1, 1, 1}, {"8", '8', 2, 1, 1},
    {"9", '9', 3, 1, 1},  {"x", '*', 4, 1, 1},  {"M-", 'm', 0, 2, 1}, {"4", '4', 1, 2, 1},
    {"5", '5', 2, 2, 1},  {"6", '6', 3, 2, 1},  {"-", '-', 4, 2, 1},  {"M+", 'p', 0, 3, 1},
    {"1", '1', 1, 3, 1},  {"2", '2', 2, 3, 1},  {"3", '3', 3, 3, 1},  {"+", '+', 4, 3, 1},
    {"%", '%', 0, 4, 1},  {"0", '0', 1, 4, 2},  {".", '.', 3, 4, 1},  {"=", '=', 4, 4, 1},
};
#define NBTN ((int)(sizeof(s_btns) / sizeof(s_btns[0])))

static void display_draw(ui_widget_t *w);
static ui_gadget_t s_display = {display_draw, NULL};

static ui_widget_t s_w[1 + NBTN];
static ui_form_t s_form = {.title = "Calculator", .widgets = s_w, .count = 1 + NBTN};
static calc_t s_calc;

static const char *op_label(char op)
{
    switch (op) {
    case '+':
        return "+";
    case '-':
        return "-";
    case '*':
        return "x";
    case '/':
        return "/";
    default:
        return "";
    }
}

static void display_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_FRAME));
    const char *s = calc_display(&s_calc);
    const ui_font_t *f = &ui_font_large;
    int tw = ui_text_width(f, s);
    ui_text_draw(f, r.x + r.w - 8 - tw, ui_text_center_y(f, r.y, r.h), s, ui_role(UI_ROLE_TEXT));
    const ui_font_t *sm = &ui_font_small;
    if (calc_has_memory(&s_calc)) {
        ui_text_draw(sm, r.x + 6, r.y + 4, "M", ui_role(UI_ROLE_ACCENT));
    }
    ui_text_draw(sm, r.x + 6, r.y + r.h - 4 - sm->line_height + 2, op_label(s_calc.op),
                 ui_role(UI_ROLE_ACCENT));
}

static void build_widgets(void)
{
    s_w[0] = (ui_widget_t){ID_DISPLAY, UI_GADGET, 0, {DISP_X, DISP_Y, DISP_W, DISP_H},
                           NULL, NULL, 0, &s_display};
    for (int i = 0; i < NBTN; i++) {
        const calc_btn_t *b = &s_btns[i];
        bool digit = b->key >= '0' && b->key <= '9';
        s_w[1 + i] = (ui_widget_t){
            (uint16_t)(ID_KEY0 + i),
            UI_BUTTON,
            0,
            {(int16_t)(KEY_X0 + b->col * KEY_DX), (int16_t)(KEY_Y0 + b->row * KEY_DY),
             (int16_t)(KEY_W + (b->span - 1) * KEY_DX), KEY_H},
            b->label,
            digit ? &ui_font_bold : NULL,
            0,
            NULL,
        };
    }
}

static void save_memory(void)
{
    char s[32];
    snprintf(s, sizeof(s), "%.12g", s_calc.mem);
    cfg_set_str("calc.mem", s);
}

static void press(char key)
{
    double mem = s_calc.mem;
    if (calc_key(&s_calc, key)) {
        ui_form_draw_widget(&s_form, ID_DISPLAY);
        if (s_calc.mem != mem) {
            save_memory();
        }
    }
}

static void calc_start(void)
{
    build_widgets();
    s_calc.mem = 0;
    calc_init(&s_calc);
    s_calc.mem = strtod(cfg_get_str("calc.mem", "0"), NULL);
    ui_form_draw(&s_form);
}

static void calc_handle(const evt_t *e)
{
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id >= ID_KEY0 && e->ctl.id < ID_KEY0 + NBTN) {
        press(s_btns[e->ctl.id - ID_KEY0].key);
    } else if (e->type == EVT_CHAR) {
        unsigned ch = e->key.code;
        char k = ch == '\n' ? '=' : ch == '\b' ? 'b' : ch == 'x' || ch == 'X' ? '*'
               : ch == 'c' || ch == 'C' ? 'C' : (char)ch;
        if (strchr("0123456789.+-*/=%bC", k)) {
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
