#include "os/priv.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/sha256.h"
#include "ui/fb.h"
#include "ui/theme.h"

#define TAG    "priv"
#define ROUNDS 2000 /* slows guessing a little; the device is not a vault */

int priv_mode(void)
{
    int m = (int)cfg_get_int("sec.private", PRIV_SHOW);
    return (m == PRIV_MASK || m == PRIV_HIDE) ? m : PRIV_SHOW;
}

bool priv_has_password(void)
{
    return cfg_get_str("sec.hash", "")[0] != '\0';
}

void priv_hash(const char *salt_hex, const char *pw, char out[33])
{
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, salt_hex, strlen(salt_hex));
    sha256_update(&s, pw, strlen(pw));
    sha256_final(&s, h);
    for (int i = 0; i < ROUNDS; i++) {
        sha256_init(&s);
        sha256_update(&s, h, sizeof(h));
        sha256_update(&s, salt_hex, strlen(salt_hex));
        sha256_final(&s, h);
    }
    for (int i = 0; i < 16; i++) {
        snprintf(out + 2 * i, 3, "%02x", h[i]);
    }
}

bool priv_password_ok(const char *pw)
{
    if (!priv_has_password()) {
        return true;
    }
    char h[33];
    priv_hash(cfg_get_str("sec.salt", ""), pw, h);
    return strcmp(h, cfg_get_str("sec.hash", "")) == 0;
}

void priv_set_password(const char *pw)
{
    if (!pw || !*pw) {
        cfg_set_str("sec.hash", "");
        cfg_set_str("sec.salt", "");
        cfg_set_int("sec.private", PRIV_SHOW); /* nothing could open them again */
        LOG_I(TAG, "password removed");
    } else {
        char salt[17], h[33];
        snprintf(salt, sizeof(salt), "%08lx%08lx", (unsigned long)hal_random(),
                 (unsigned long)hal_random());
        priv_hash(salt, pw, h);
        cfg_set_str("sec.salt", salt);
        cfg_set_str("sec.hash", h);
        LOG_I(TAG, "password set");
    }
    cfg_save();
}

bool priv_unlock(void)
{
    if (!priv_has_password()) {
        return true;
    }
    char pw[PRIV_PASSWORD_MAX] = "";
    if (!ui_prompt_secret("Password", "Password:", pw, sizeof(pw))) {
        return false;
    }
    bool ok = priv_password_ok(pw);
    memset(pw, 0, sizeof(pw));
    if (!ok) {
        ui_alert(UI_ALERT_ERROR, "Password", "That is not the password.", "OK");
    }
    return ok;
}

bool priv_change_mode(int mode)
{
    if (mode < PRIV_SHOW || mode > PRIV_HIDE) {
        return false;
    }
    if (mode < priv_mode() && !priv_unlock()) {
        return false; /* shows more than before */
    }
    cfg_set_int("sec.private", mode);
    cfg_save();
    return true;
}

bool priv_listed(bool p)
{
    return !p || priv_mode() != PRIV_HIDE;
}

bool priv_masked(bool p)
{
    return p && priv_mode() == PRIV_MASK;
}

bool priv_findable(bool p)
{
    return !p || priv_mode() == PRIV_SHOW;
}

void priv_draw_mask(ui_rect_t r)
{
    /* A 50% dot pattern bar, like a grey bar on a 1-bit screen. */
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    int y0 = r.y + 3, y1 = r.y + r.h - 3;
    for (int y = y0; y < y1; y++) {
        for (int x = r.x + 2 + ((y ^ r.x) & 1); x < r.x + r.w - 2; x += 2) {
            ui_fb_set_pixel(x, y, c);
        }
    }
}

int priv_list_map(int16_t *map, int n, bool (*is_private)(int i))
{
    bool hide = priv_mode() == PRIV_HIDE;
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (!hide || !is_private(i)) {
            map[k++] = (int16_t)i;
        }
    }
    return k;
}

int priv_map_row(const int16_t *map, int map_n, int rec)
{
    for (int r = 0; rec >= 0 && r < map_n; r++) {
        if (map[r] == rec) {
            return r;
        }
    }
    return -1;
}
