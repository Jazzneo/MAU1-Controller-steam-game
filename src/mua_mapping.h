/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Ultimate Alliance Controller Patch - mapping core (platform independent).
 *
 * This module contains no Windows API calls at all, which is what lets the
 * whole input translation be unit tested on the build host.
 *
 * It converts a neutral "pad state" (modelled on XInput, the form every
 * modern controller is presented as by Steam Input / Proton) into the
 * DirectInput joystick picture that Marvel.exe actually understands.
 */
#ifndef MUA_MAPPING_H
#define MUA_MAPPING_H

#define MUA_MAX_BUTTONS 32
#define MUA_POV_CENTER  0xFFFFFFFFUL

/* Which source feeds one of the six DIJOYSTATE axis slots.
 *
 * There is deliberately no single-trigger source.  The game's only correct
 * button table reads Z as both triggers on one centred axis, so a lone trigger
 * axis would sit at its minimum at rest and read as the OTHER trigger held
 * down -- a worse fault than the one this patch exists to fix. */
typedef enum {
    AX_NONE = 0,   /* axis always reports its centre value */
    AX_LX,         /* left stick X   */
    AX_LY,         /* left stick Y   */
    AX_RX,         /* right stick X  */
    AX_RY,         /* right stick Y  */
    AX_LT_RT,      /* both triggers on one centred axis (LT +, RT -) */
    AX_RT_LT       /* the same, inverted (RT +, LT -) */
} MuaAxisSource;

/* Logical buttons, named after what the player intends rather than after the
 * plastic: LB_A is always "the southern face button". */
typedef enum {
    LB_A = 0, LB_B, LB_X, LB_Y,
    LB_LB, LB_RB, LB_BACK, LB_START,
    LB_LS, LB_RS,
    LB_DUP, LB_DDOWN, LB_DLEFT, LB_DRIGHT,
    LB_COUNT
} MuaLogicalButton;

#define LB_ID_NONE 0xFF

typedef enum {
    DPAD_POV = 0,  /* D-pad reported as the single POV hat (Windows default) */
    DPAD_BUTTONS,  /* D-pad reported as buttons, placed via ButtonOrder      */
    DPAD_BOTH,     /* both of the above                                      */
    DPAD_NONE
} MuaDpadMode;

typedef struct {
    int left_deadzone;      /* 0..32767, raw stick units */
    int right_deadzone;
    int invert_x, invert_y;
    int invert_rx, invert_ry;
    int swap_ab;            /* Nintendo-style face button swap */
    int swap_xy;
    MuaAxisSource axis[6];  /* order: X, Y, Z, Rx, Ry, Rz */
    unsigned char order[16];/* output button n reports logical id order[n] */
    int dpad;
} MuaMapConfig;

/* Neutral input state.  Y axes follow the XInput convention: positive = up. */
typedef struct {
    short lx, ly, rx, ry;
    unsigned char lt, rt;
    unsigned short buttons;   /* XInput button bitmask */
} MuaPadState;

/* Normalised output.  axis[] is -32767..32767, positive Y = down (DirectInput). */
typedef struct {
    short axis[6];
    unsigned long pov;
    unsigned char buttons[MUA_MAX_BUTTONS];
} MuaMappedState;

/* Translate one pad state.  `out` is fully overwritten. */
void mua_map_apply(const MuaMapConfig *cfg, const MuaPadState *in, MuaMappedState *out);

/* Scale a normalised axis (-32767..32767) into a DIPROP_RANGE window. */
long mua_scale_axis(short normalised, long lo, long hi);

/* Capabilities implied by the mapping, so they can never disagree with it.
 * axes counts up to the last configured axis, buttons up to the last button
 * slot that is actually reachable, povs is 1 only when the hat is used. */
int mua_map_axis_count(const MuaMapConfig *cfg);
int mua_map_button_count(const MuaMapConfig *cfg);
int mua_map_pov_count(const MuaMapConfig *cfg);

/* Build a DirectInput POV value from the four D-pad directions. */
unsigned long mua_pov_value(int up, int down, int left, int right);

/* Name <-> id helpers shared with the config layer.  Return -1 on failure. */
int mua_axis_from_name(const char *name);
int mua_button_from_name(const char *name);
int mua_dpad_from_name(const char *name);
const char *mua_axis_name(int src);
const char *mua_button_name(int id);

#endif /* MUA_MAPPING_H */
