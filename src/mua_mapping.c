/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Ultimate Alliance Controller Patch - mapping core.  No Windows dependencies.
 */
#include <string.h>
#include "mua_compat.h"
#include "mua_mapping.h"

/* XInput button bits, kept local so this file stays portable. */
#define XP_UP     0x0001
#define XP_DOWN   0x0002
#define XP_LEFT   0x0004
#define XP_RIGHT  0x0008
#define XP_START  0x0010
#define XP_BACK   0x0020
#define XP_LS     0x0040
#define XP_RS     0x0080
#define XP_LB     0x0100
#define XP_RB     0x0200
#define XP_A      0x1000
#define XP_B      0x2000
#define XP_X      0x4000
#define XP_Y      0x8000

static const char *const AXIS_NAMES[] = {
    "NONE", "LX", "LY", "RX", "RY", "LT_RT", "RT_LT", NULL
};

static const char *const BUTTON_NAMES[] = {
    "A", "B", "X", "Y",
    "LB", "RB", "BACK", "START",
    "LS", "RS",
    "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT", NULL
};

static int clamp_short(int v)
{
    if (v < -32767) return -32767;
    if (v > 32767)  return 32767;
    return v;
}

int mua_axis_from_name(const char *name)
{
    int i;
    if (!name) return -1;
    for (i = 0; AXIS_NAMES[i]; i++)
        if (strcasecmp(name, AXIS_NAMES[i]) == 0) return i;
    return -1;
}

const char *mua_axis_name(int src)
{
    if (src < 0 || src > AX_RT_LT) return "NONE";
    return AXIS_NAMES[src];
}

int mua_button_from_name(const char *name)
{
    int i;
    if (!name) return -1;
    if (strcasecmp(name, "NONE") == 0) return LB_ID_NONE;
    for (i = 0; BUTTON_NAMES[i]; i++)
        if (strcasecmp(name, BUTTON_NAMES[i]) == 0) return i;
    return -1;
}

const char *mua_button_name(int id)
{
    if (id < 0 || id >= LB_COUNT) return "NONE";
    return BUTTON_NAMES[id];
}

int mua_dpad_from_name(const char *name)
{
    if (!name) return -1;
    if (!strcasecmp(name, "POV"))     return DPAD_POV;
    if (!strcasecmp(name, "BUTTONS")) return DPAD_BUTTONS;
    if (!strcasecmp(name, "BOTH"))    return DPAD_BOTH;
    if (!strcasecmp(name, "NONE"))    return DPAD_NONE;
    return -1;
}

/* Radial deadzone: values inside the deadzone snap to centre, and the rest is
 * rescaled so the stick still reaches its extremes. */
static short apply_deadzone(short v, int dz)
{
    int mag = v < 0 ? -(int)v : (int)v;
    int span;
    int scaled;

    if (mag == 0) return 0;
    if (dz < 0) dz = 0;
    if (dz > 32766) dz = 32766;
    if (mag <= dz) return 0;

    span = 32767 - dz;
    if (span <= 0) return v;
    scaled = (int)(((long)(mag - dz) * 32767L) / span);
    return (short)clamp_short(v < 0 ? -scaled : scaled);
}

/* Physical (pre-swap) pressed test for a logical button. */
static int physical_pressed(const MuaPadState *in, int id)
{
    switch (id) {
    case LB_A:      return (in->buttons & XP_A) != 0;
    case LB_B:      return (in->buttons & XP_B) != 0;
    case LB_X:      return (in->buttons & XP_X) != 0;
    case LB_Y:      return (in->buttons & XP_Y) != 0;
    case LB_LB:     return (in->buttons & XP_LB) != 0;
    case LB_RB:     return (in->buttons & XP_RB) != 0;
    case LB_BACK:   return (in->buttons & XP_BACK) != 0;
    case LB_START:  return (in->buttons & XP_START) != 0;
    case LB_LS:     return (in->buttons & XP_LS) != 0;
    case LB_RS:     return (in->buttons & XP_RS) != 0;
    case LB_DUP:    return (in->buttons & XP_UP) != 0;
    case LB_DDOWN:  return (in->buttons & XP_DOWN) != 0;
    case LB_DLEFT:  return (in->buttons & XP_LEFT) != 0;
    case LB_DRIGHT: return (in->buttons & XP_RIGHT) != 0;
    default:        return 0;
    }
}

/* Apply the Nintendo-style face button swap. */
static int resolve_pressed(const MuaMapConfig *cfg, const MuaPadState *in, int id)
{
    if (cfg->swap_ab) {
        if (id == LB_A) id = LB_B;
        else if (id == LB_B) id = LB_A;
    }
    if (cfg->swap_xy) {
        if (id == LB_X) id = LB_Y;
        else if (id == LB_Y) id = LB_X;
    }
    return physical_pressed(in, id);
}

static short axis_value(const MuaMapConfig *cfg, const MuaPadState *in, MuaAxisSource src)
{
    short lx = apply_deadzone(in->lx, cfg->left_deadzone);
    short ly = apply_deadzone(in->ly, cfg->left_deadzone);
    short rx = apply_deadzone(in->rx, cfg->right_deadzone);
    short ry = apply_deadzone(in->ry, cfg->right_deadzone);

    /* XInput is positive-up, DirectInput is positive-down, so Y is negated
     * here; the Invert* options then flip whatever the profile produced. */
    ly = (short)-ly;
    ry = (short)-ry;

    if (cfg->invert_x)  lx = (short)-lx;
    if (cfg->invert_y)  ly = (short)-ly;
    if (cfg->invert_rx) rx = (short)-rx;
    if (cfg->invert_ry) ry = (short)-ry;

    switch (src) {
    case AX_LX:    return lx;
    case AX_LY:    return ly;
    case AX_RX:    return rx;
    case AX_RY:    return ry;
    case AX_LT_RT: return (short)clamp_short(((int)in->lt - (int)in->rt) * 128);
    case AX_RT_LT: return (short)clamp_short(((int)in->rt - (int)in->lt) * 128);
    case AX_NONE:
    default:       return 0;
    }
}

unsigned long mua_pov_value(int up, int down, int left, int right)
{
    int h = (right ? 1 : 0) - (left ? 1 : 0);
    int v = (down ? 1 : 0) - (up ? 1 : 0);   /* down is +90 degrees */

    if (h == 0 && v == 0) return MUA_POV_CENTER;
    if (v < 0) return (h > 0) ? 4500UL : (h < 0) ? 31500UL : 0UL;
    if (v > 0) return (h > 0) ? 13500UL : (h < 0) ? 22500UL : 18000UL;
    return (h > 0) ? 9000UL : 27000UL;
}

void mua_map_apply(const MuaMapConfig *cfg, const MuaPadState *in, MuaMappedState *out)
{
    int i;

    memset(out, 0, sizeof *out);

    for (i = 0; i < 6; i++)
        out->axis[i] = axis_value(cfg, in, cfg->axis[i]);

    if (cfg->dpad == DPAD_POV || cfg->dpad == DPAD_BOTH)
        out->pov = mua_pov_value((in->buttons & XP_UP) != 0,
                                 (in->buttons & XP_DOWN) != 0,
                                 (in->buttons & XP_LEFT) != 0,
                                 (in->buttons & XP_RIGHT) != 0);
    else
        out->pov = MUA_POV_CENTER;

    for (i = 0; i < 16 && i < MUA_MAX_BUTTONS; i++) {
        int id = cfg->order[i];
        int pressed;

        if (id == LB_ID_NONE || id >= LB_COUNT) continue;

        /* The D-pad may also appear as buttons, but only when asked for. */
        if (id >= LB_DUP && cfg->dpad != DPAD_BUTTONS && cfg->dpad != DPAD_BOTH)
            continue;

        pressed = resolve_pressed(cfg, in, id);

        if (pressed) out->buttons[i] = 0x80;
    }
}

int mua_map_axis_count(const MuaMapConfig *cfg)
{
    int n = 0, i;
    for (i = 0; i < 6; i++)
        if (cfg->axis[i] != AX_NONE) n = i + 1;
    return n;
}

int mua_map_button_count(const MuaMapConfig *cfg)
{
    int n = 0, i;

    for (i = 0; i < 16; i++) {
        int id = cfg->order[i];
        if (id == LB_ID_NONE || id >= LB_COUNT) continue;
        /* A D-pad entry only becomes a button when the D-pad is reported that
         * way, so the count must follow the mode rather than the table. */
        if (id >= LB_DUP && cfg->dpad != DPAD_BUTTONS && cfg->dpad != DPAD_BOTH)
            continue;
        n = i + 1;
    }
    return n;
}

int mua_map_pov_count(const MuaMapConfig *cfg)
{
    return (cfg->dpad == DPAD_POV || cfg->dpad == DPAD_BOTH) ? 1 : 0;
}

long mua_scale_axis(short normalised, long lo, long hi)
{
    long span;
    int v = normalised;

    if (v < -32767) v = -32767;
    if (v > 32767)  v = 32767;
    if (hi <= lo) return lo;
    span = hi - lo;
    return lo + ((long)(v + 32767) * span) / 65534L;
}


