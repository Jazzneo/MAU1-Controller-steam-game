/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Ultimate Alliance Controller Patch - profiles and INI parsing.  No Windows dependencies.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "mua_compat.h"
#include "mua_config.h"

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

static char *trim(char *s)
{
    char *end;
    while (*s && isspace((unsigned char)*s)) s++;
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
    return s;
}

/* Cut a trailing "; comment" / "# comment" that starts at a word boundary. */
static void strip_comment(char *s)
{
    char *p;
    for (p = s; *p; p++) {
        if ((*p == ';' || *p == '#') && (p == s || isspace((unsigned char)p[-1]))) {
            *p = '\0';
            return;
        }
    }
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (cap == 0) return;
    n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Copy a value, dropping surrounding double quotes. */
static void copy_value(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (cap == 0) return;
    if (src[0] == '"') {
        const char *end;
        src++;
        end = strrchr(src, '"');
        n = end ? (size_t)(end - src) : strlen(src);
    } else {
        n = strlen(src);
    }
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int parse_long(const char *s, long *out)
{
    char *end = NULL;
    long v;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s) return -1;
    v = strtol(s, &end, 0);   /* base 0 accepts 0x hex */
    if (end == s) return -1;
    *out = v;
    return 0;
}

static int parse_bool(const char *s, int *out)
{
    long v;
    if (!strcasecmp(s, "true") || !strcasecmp(s, "yes") || !strcasecmp(s, "on")) {
        *out = 1;
        return 0;
    }
    if (!strcasecmp(s, "false") || !strcasecmp(s, "no") || !strcasecmp(s, "off")) {
        *out = 0;
        return 0;
    }
    if (parse_long(s, &v) != 0) return -1;
    *out = v != 0;
    return 0;
}

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ------------------------------------------------------------------ */
/* profiles                                                            */
/* ------------------------------------------------------------------ */

/* Shared "Windows gamepad" shape: triggers share the centred Z axis, five
 * axes, ten buttons, one POV hat.  This is the layout a wired Xbox 360 pad
 * reports and the one the game is known to handle. */
static void profile_windows_gamepad(MuaConfig *cfg)
{
    static const unsigned char kOrder[16] = {
        LB_A, LB_B, LB_X, LB_Y, LB_LB, LB_RB, LB_BACK, LB_START,
        LB_LS, LB_RS, LB_ID_NONE, LB_ID_NONE,
        LB_ID_NONE, LB_ID_NONE, LB_ID_NONE, LB_ID_NONE
    };

    memcpy(cfg->map.order, kOrder, sizeof kOrder);
    cfg->map.axis[0] = AX_LX;
    cfg->map.axis[1] = AX_LY;
    cfg->map.axis[2] = AX_LT_RT;
    cfg->map.axis[3] = AX_RX;
    cfg->map.axis[4] = AX_RY;
    cfg->map.axis[5] = AX_NONE;
    cfg->map.dpad = DPAD_POV;
    cfg->map.swap_ab = 0;
    cfg->map.swap_xy = 0;
}

void mua_config_defaults(MuaConfig *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->log = 1;
    copy_str(cfg->profile, sizeof cfg->profile, "xbox360");
    cfg->slots = 1;
    cfg->always_present = 1;
    cfg->axis_min = 0;
    cfg->axis_max = 65535;

    /* Device identity is fixed, not a per-profile choice.  The patch always
     * reports the wired Xbox 360 pad because that is the single device
     * Marvel.exe has a correct button table for; a profile changes how the
     * player's pad is read, never what the game is told is plugged in.  If a
     * profile could claim another identity it could reintroduce the A/X swap
     * for that controller.  VendorId/ProductId in dinput8.ini still override
     * this for experiments. */
    copy_str(cfg->product_name, sizeof cfg->product_name,
             "Controller (XBOX 360 For Windows)");
    copy_str(cfg->instance_name, sizeof cfg->instance_name,
             "Controller (XBOX 360 For Windows)");
    cfg->vendor_id = 0x045E;
    cfg->product_id = 0x028E;

    cfg->map.left_deadzone  = 2000;
    cfg->map.right_deadzone = 2000;

    /* The shape itself has one owner: the profile.  Leaving a second copy of
     * axis[]/order[] here is what let a split-trigger shape linger. */
    mua_config_apply_profile(cfg, "xbox360");
}

/* One table owns the profile names: validation, the applied shape and the list
 * shown in error messages all come from it, so a name cannot be accepted by one
 * and rejected by another.  Only the face-button labels differ per profile. */
typedef struct {
    const char *name;
    int swap_ab;
    int swap_xy;
} MuaProfile;

static const MuaProfile kProfiles[] = {
    { "xbox360",         0, 0 },
    { "xboxone",         0, 0 },
    { "ps4",             0, 0 },
    { "nintendo",        1, 1 },
    { "steamdeck",       0, 0 },
    { "steamcontroller", 0, 0 },
    { "generic",         0, 0 },
    { NULL,              0, 0 }
};

const char *mua_profile_list(void)
{
    static char list[192];

    if (!list[0]) {
        size_t used = 0;
        int i;
        for (i = 0; kProfiles[i].name; i++) {
            int n = snprintf(list + used, sizeof list - used, "%s%s",
                             i ? ", " : "", kProfiles[i].name);
            if (n < 0) break;
            used += (size_t)n;
            if (used >= sizeof list) break;
        }
    }
    return list;
}

static const MuaProfile *profile_lookup(const char *name)
{
    int i;

    if (!name || !*name) return NULL;
    for (i = 0; kProfiles[i].name; i++)
        if (!strcasecmp(name, kProfiles[i].name)) return &kProfiles[i];
    return NULL;
}

/* DirectInput does not invent product GUIDs: the shell derives them from the
 * hardware id.  Data1 carries (PID << 16) | VID, and the last six bytes of
 * Data4 spell "PIDVID" -- which is why a wired 360 pad is
 * {028E045E-0000-0000-0000-504944564944} and not {028E045E-...-5049-...}. */
void mua_product_guid(unsigned vid, unsigned pid, MuaProductGuid *out)
{
    static const unsigned char kTail[8] = { 0, 0, 'P', 'I', 'D', 'V', 'I', 'D' };

    out->data1 = ((pid & 0xFFFFu) << 16) | (vid & 0xFFFFu);
    out->data2 = 0;
    out->data3 = 0;
    memcpy(out->data4, kTail, sizeof kTail);
}

int mua_config_apply_profile(MuaConfig *cfg, const char *name)
{
    const MuaProfile *p = profile_lookup(name);

    /* Validate before recording the name, otherwise a typo leaves the reported
     * profile disagreeing with the mapping that is actually in effect. */
    if (!p) return -1;
    copy_str(cfg->profile, sizeof cfg->profile, p->name);

    /* Shape and identity are fixed; only the face-button labels differ.  A
     * Switch-style pad puts A on the right and B at the bottom, so swapping
     * keeps what the player presses matching the labels. */
    profile_windows_gamepad(cfg);
    cfg->map.swap_ab = p->swap_ab;
    cfg->map.swap_xy = p->swap_xy;
    return 0;
}

/* ------------------------------------------------------------------ */
/* INI parsing                                                         */
/* ------------------------------------------------------------------ */

static int apply_key(MuaConfig *cfg, const char *key, const char *value)
{
    long n;

    if (!strcasecmp(key, "Log"))             return parse_bool(value, &cfg->log);
    if (!strcasecmp(key, "Profile")) {
        char name[32];
        copy_value(name, sizeof name, value);
        return mua_config_apply_profile(cfg, name);
    }
    if (!strcasecmp(key, "Slots")) {
        if (parse_long(value, &n)) return -1;
        cfg->slots = clamp_int((int)n, 1, MUA_MAX_SLOTS);
        return 0;
    }
    if (!strcasecmp(key, "AlwaysPresent"))   return parse_bool(value, &cfg->always_present);
    if (!strcasecmp(key, "ProductName")) {
        copy_value(cfg->product_name, sizeof cfg->product_name, value);
        return 0;
    }
    if (!strcasecmp(key, "InstanceName")) {
        copy_value(cfg->instance_name, sizeof cfg->instance_name, value);
        return 0;
    }
    if (!strcasecmp(key, "VendorId")) {
        if (parse_long(value, &n)) return -1;
        cfg->vendor_id = (unsigned)n & 0xFFFFu;
        return 0;
    }
    if (!strcasecmp(key, "ProductId")) {
        if (parse_long(value, &n)) return -1;
        cfg->product_id = (unsigned)n & 0xFFFFu;
        return 0;
    }
    if (!strcasecmp(key, "AxisRange")) {
        long lo, hi;
        char buf[64];
        char *sep;
        copy_value(buf, sizeof buf, value);
        sep = strpbrk(buf, ",:");
        if (!sep) return -1;
        *sep = '\0';
        if (parse_long(buf, &lo) || parse_long(sep + 1, &hi)) return -1;
        if (hi <= lo) return -1;
        cfg->axis_min = lo;
        cfg->axis_max = hi;
        return 0;
    }

    if (!strcasecmp(key, "LeftDeadzone")) {
        if (parse_long(value, &n)) return -1;
        cfg->map.left_deadzone = clamp_int((int)n, 0, 32766);
        return 0;
    }
    if (!strcasecmp(key, "RightDeadzone")) {
        if (parse_long(value, &n)) return -1;
        cfg->map.right_deadzone = clamp_int((int)n, 0, 32766);
        return 0;
    }
    if (!strcasecmp(key, "InvertX"))  return parse_bool(value, &cfg->map.invert_x);
    if (!strcasecmp(key, "InvertY"))  return parse_bool(value, &cfg->map.invert_y);
    if (!strcasecmp(key, "InvertRX")) return parse_bool(value, &cfg->map.invert_rx);
    if (!strcasecmp(key, "InvertRY")) return parse_bool(value, &cfg->map.invert_ry);
    if (!strcasecmp(key, "SwapAB"))   return parse_bool(value, &cfg->map.swap_ab);
    if (!strcasecmp(key, "SwapXY"))   return parse_bool(value, &cfg->map.swap_xy);

    if (!strcasecmp(key, "AxisX") || !strcasecmp(key, "AxisY") ||
        !strcasecmp(key, "AxisZ") || !strcasecmp(key, "AxisRX") ||
        !strcasecmp(key, "AxisRY") || !strcasecmp(key, "AxisRZ")) {
        int slot = 0;
        int src;
        if (!strcasecmp(key, "AxisY"))  slot = 1;
        if (!strcasecmp(key, "AxisZ"))  slot = 2;
        if (!strcasecmp(key, "AxisRX")) slot = 3;
        if (!strcasecmp(key, "AxisRY")) slot = 4;
        if (!strcasecmp(key, "AxisRZ")) slot = 5;
        src = mua_axis_from_name(value);
        if (src < 0) return -1;
        cfg->map.axis[slot] = (MuaAxisSource)src;
        return 0;
    }
    if (!strcasecmp(key, "Dpad")) {
        int mode = mua_dpad_from_name(value);
        if (mode < 0) return -1;
        cfg->map.dpad = mode;
        return 0;
    }
    if (!strcasecmp(key, "ButtonOrder")) {
        char buf[256];
        unsigned char order[16];
        char *tok;
        int i;

        copy_value(buf, sizeof buf, value);
        for (i = 0; i < 16; i++) order[i] = LB_ID_NONE;

        /* Parse into a local table: one bad token must not half-apply a remap
         * while the log reports the line as ignored. */
        i = 0;
        tok = strtok(buf, ", \t");
        while (tok && i < 16) {
            int id = mua_button_from_name(tok);
            if (id < 0) return -1;
            order[i++] = (unsigned char)id;
            tok = strtok(NULL, ", \t");
        }
        memcpy(cfg->map.order, order, sizeof order);
        return 0;
    }

    return -1;   /* unknown key */
}

int mua_config_parse(MuaConfig *cfg, const char *text, int *ignored)
{
    int count = 0;
    int bad = 0;
    const char *p = text;

    if (ignored) *ignored = 0;
    if (!text) return 0;

    while (*p) {
        char line[512];
        size_t len = 0;
        char *s;
        char *eq;

        while (*p && *p != '\n' && len < sizeof line - 1) line[len++] = *p++;
        line[len] = '\0';
        while (*p && *p != '\n') p++;      /* drop overlong tails */
        if (*p == '\n') p++;
        if (len && line[len - 1] == '\r') line[len - 1] = '\0';

        s = trim(line);
        if (!*s || *s == ';' || *s == '#' || *s == '[') continue;

        eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';

        {
            char *key = trim(s);
            char *val = trim(eq + 1);
            strip_comment(val);
            val = trim(val);
            strip_comment(key);
            if (!*key) continue;
            if (apply_key(cfg, key, val) == 0) count++;
            else bad++;
        }
    }

    if (ignored) *ignored = bad;
    return count;
}
