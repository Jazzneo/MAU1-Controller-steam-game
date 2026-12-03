/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Host-side unit tests for the parts of the patch that can run off-Windows:
 * profile defaults, the INI parser and the whole input translation.
 *
 * Build and run with:  ./src/build.sh --test-only
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../src/mua_config.h"
#include "../src/mua_mapping.h"

static int g_fail;
static int g_pass;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (cond) {                                                          \
            g_pass++;                                                        \
        } else {                                                             \
            g_fail++;                                                        \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                    \
    } while (0)

#define CHECK_EQ(actual, expected)                                           \
    do {                                                                     \
        long a_ = (long)(actual), e_ = (long)(expected);                     \
        if (a_ == e_) {                                                      \
            g_pass++;                                                        \
        } else {                                                             \
            g_fail++;                                                        \
            printf("FAIL %s:%d  %s == %s (got %ld, want %ld)\n",             \
                   __FILE__, __LINE__, #actual, #expected, a_, e_);          \
        }                                                                    \
    } while (0)

static MuaPadState rest_state(void)
{
    MuaPadState s;
    memset(&s, 0, sizeof s);
    return s;
}

/* ------------------------------------------------------------------ */

static void test_defaults(void)
{
    MuaConfig cfg;
    mua_config_defaults(&cfg);

    CHECK(strcmp(cfg.profile, "xbox360") == 0);
    CHECK_EQ(cfg.slots, 1);
    CHECK_EQ(cfg.always_present, 1);
    CHECK_EQ(cfg.axis_min, 0);
    CHECK_EQ(cfg.axis_max, 65535);
    CHECK_EQ(cfg.vendor_id, 0x045E);
    CHECK_EQ(cfg.product_id, 0x028E);
    CHECK(strcmp(cfg.product_name, "Controller (XBOX 360 For Windows)") == 0);

    CHECK_EQ(cfg.map.axis[0], AX_LX);
    CHECK_EQ(cfg.map.axis[1], AX_LY);
    CHECK_EQ(cfg.map.axis[2], AX_LT_RT);
    CHECK_EQ(cfg.map.axis[3], AX_RX);
    CHECK_EQ(cfg.map.axis[4], AX_RY);
    CHECK_EQ(cfg.map.axis[5], AX_NONE);
    CHECK_EQ(cfg.map.dpad, DPAD_POV);
    CHECK_EQ(cfg.map.order[0], LB_A);
    CHECK_EQ(cfg.map.order[9], LB_RS);
    CHECK_EQ(cfg.map.order[10], LB_ID_NONE);
}

static void test_capability_counts(void)
{
    MuaConfig cfg;

    /* A wired 360 pad: 5 axes, 10 buttons, 1 POV. */
    mua_config_defaults(&cfg);
    CHECK_EQ(mua_map_axis_count(&cfg.map), 5);
    CHECK_EQ(mua_map_button_count(&cfg.map), 10);
    CHECK_EQ(mua_map_pov_count(&cfg.map), 1);

    /* Every profile reports the same 360 shape.  An extra axis or extra
     * buttons would be invisible to the game at best, and a lone trigger axis
     * would read as the other trigger held down. */
    CHECK_EQ(mua_config_apply_profile(&cfg, "ps4"), 0);
    CHECK_EQ(mua_map_axis_count(&cfg.map), 5);
    CHECK_EQ(mua_map_button_count(&cfg.map), 10);
    CHECK_EQ(mua_map_pov_count(&cfg.map), 1);

    /* The documented D-pad workaround must raise the button count to 16,
     * otherwise the extra buttons would never be advertised. */
    mua_config_defaults(&cfg);
    cfg.map.dpad = DPAD_BUTTONS;
    cfg.map.order[12] = LB_DUP;
    cfg.map.order[13] = LB_DDOWN;
    cfg.map.order[14] = LB_DLEFT;
    cfg.map.order[15] = LB_DRIGHT;
    CHECK_EQ(mua_map_button_count(&cfg.map), 16);
    CHECK_EQ(mua_map_pov_count(&cfg.map), 0);

    /* Both: the hat is still advertised and the buttons still exist. */
    cfg.map.dpad = DPAD_BOTH;
    CHECK_EQ(mua_map_button_count(&cfg.map), 16);
    CHECK_EQ(mua_map_pov_count(&cfg.map), 1);

    /* D-pad entries in the table are ignored while Dpad=POV. */
    cfg.map.dpad = DPAD_POV;
    CHECK_EQ(mua_map_button_count(&cfg.map), 10);
}

static void test_rest_state(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;
    int i;

    mua_config_defaults(&cfg);
    mua_map_apply(&cfg.map, &in, &out);

    for (i = 0; i < 6; i++) CHECK_EQ(out.axis[i], 0);
    CHECK_EQ(out.pov, MUA_POV_CENTER);
    for (i = 0; i < MUA_MAX_BUTTONS; i++) CHECK_EQ(out.buttons[i], 0);
}

static void test_face_buttons_xbox(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    mua_config_defaults(&cfg);

    in.buttons = 0x1000; /* A */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[0], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x2000; /* B */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[1], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x4000; /* X */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[2], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x8000; /* Y */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[3], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x0100; /* LB */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[4], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x0200; /* RB */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[5], 0x80);

    memset(&in, 0, sizeof in);
    in.buttons = 0x0010; /* START */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[7], 0x80);
}

static void test_nintendo_swap(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    CHECK_EQ(mua_config_apply_profile(&cfg, "nintendo"), 0);

    /* Pressing the physical button in the "A" position must light the button
     * the player reads as A on a Nintendo pad, i.e. output slot 1. */
    in.buttons = 0x1000;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[0], 0x00);
    CHECK_EQ(out.buttons[1], 0x80);

    in.buttons = 0x2000;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[0], 0x80);
    CHECK_EQ(out.buttons[1], 0x00);

    in.buttons = 0x4000; /* X becomes Y */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[3], 0x80);
}

static void test_combined_triggers(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    mua_config_defaults(&cfg);

    in.lt = 255;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[2], 255 * 128);

    in.lt = 0;
    in.rt = 255;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[2], -(255 * 128));

    in.lt = 255;
    in.rt = 255;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[2], 0);

    /* This profile has no Rz at all. */
    CHECK_EQ(out.axis[5], 0);
}

/* Every shipped profile must produce the exact shape the game's working table
 * describes, and must rest with Z centred: a trigger axis resting at its
 * minimum reads as the opposite trigger held down, which is a worse fault than
 * the button swap this patch exists to fix. */
static void test_profile_shape_invariant(void)
{
    static const char *const kAll[] = {
        "xbox360", "xboxone", "ps4", "nintendo",
        "steamdeck", "steamcontroller", "generic", NULL
    };
    int i;

    for (i = 0; kAll[i]; i++) {
        MuaConfig cfg;
        MuaPadState in = rest_state();
        MuaMappedState out;

        mua_config_defaults(&cfg);
        CHECK_EQ(mua_config_apply_profile(&cfg, kAll[i]), 0);
        CHECK_EQ(mua_map_axis_count(&cfg.map), 5);
        CHECK_EQ(mua_map_button_count(&cfg.map), 10);
        CHECK_EQ(mua_map_pov_count(&cfg.map), 1);
        CHECK_EQ(cfg.map.axis[2], AX_LT_RT);
        CHECK_EQ(cfg.map.axis[5], AX_NONE);

        mua_map_apply(&cfg.map, &in, &out);
        CHECK_EQ(out.axis[2], 0);      /* centred Z = neither trigger */
        CHECK_EQ(out.buttons[10], 0x00);

        /* And a full left pull must move Z one way, a right pull the other. */
        in.lt = 255;
        mua_map_apply(&cfg.map, &in, &out);
        CHECK_EQ(out.axis[2], 255 * 128);
        in.lt = 0;
        in.rt = 255;
        mua_map_apply(&cfg.map, &in, &out);
        CHECK_EQ(out.axis[2], -(255 * 128));
    }
}

static void test_dpad_pov(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    mua_config_defaults(&cfg);

    in.buttons = 0x0001; /* up */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.pov, 0);

    in.buttons = 0x0001 | 0x0008; /* up + right */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.pov, 4500);

    in.buttons = 0x0002; /* down */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.pov, 18000);

    in.buttons = 0x0004; /* left */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.pov, 27000);

    /* No D-pad button may leak into the button list while Dpad=POV. */
    CHECK_EQ(out.buttons[12], 0x00);
}

static void test_dpad_buttons(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    mua_config_defaults(&cfg);
    cfg.map.dpad = DPAD_BUTTONS;
    cfg.map.order[12] = LB_DUP;
    cfg.map.order[13] = LB_DDOWN;
    cfg.map.order[14] = LB_DLEFT;
    cfg.map.order[15] = LB_DRIGHT;

    in.buttons = 0x0001;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[12], 0x80);
    CHECK_EQ(out.pov, MUA_POV_CENTER); /* POV stays centred in Buttons mode */

    in.buttons = 0x0004;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.buttons[14], 0x80);
}

static void test_deadzone_and_range(void)
{
    MuaConfig cfg;
    MuaPadState in = rest_state();
    MuaMappedState out;

    mua_config_defaults(&cfg);
    cfg.map.left_deadzone = 2000;

    in.lx = 1500;          /* inside the deadzone */
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[0], 0);

    in.lx = 32767;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[0], 32767);

    /* Y is inverted for DirectInput: stick up (positive XInput Y) reads negative. */
    in.lx = 0;
    in.ly = 32767;
    mua_map_apply(&cfg.map, &in, &out);
    CHECK_EQ(out.axis[1], -32767);
}

static void test_axis_scaling(void)
{
    CHECK_EQ(mua_scale_axis(-32767, 0, 65535), 0);
    CHECK_EQ(mua_scale_axis(32767, 0, 65535), 65535);
    CHECK_EQ(mua_scale_axis(0, 0, 65535), 32767);
    CHECK_EQ(mua_scale_axis(0, -32767, 32767), 0);
    CHECK_EQ(mua_scale_axis(-32767, -32767, 32767), -32767);
}

static void test_pov_encode(void)
{
    CHECK_EQ(mua_pov_value(0, 0, 0, 0), MUA_POV_CENTER);
    CHECK_EQ(mua_pov_value(1, 0, 0, 0), 0);
    CHECK_EQ(mua_pov_value(0, 0, 1, 0), 27000);
    CHECK_EQ(mua_pov_value(0, 1, 0, 0), 18000);
    CHECK_EQ(mua_pov_value(1, 0, 0, 1), 4500);
    CHECK_EQ(mua_pov_value(1, 0, 1, 0), 31500);
    CHECK_EQ(mua_pov_value(0, 0, 1, 1), MUA_POV_CENTER);
    CHECK_EQ(mua_pov_value(0, 1, 0, 1), 13500);
}

static void test_profiles(void)
{
    static const char *const kAll[] = {
        "xbox360", "xboxone", "ps4", "nintendo",
        "steamdeck", "steamcontroller", "generic", NULL
    };
    MuaConfig cfg;
    MuaConfig steam;
    int i;

    mua_config_defaults(&cfg);

    CHECK_EQ(mua_config_apply_profile(&cfg, "xboxone"), 0);
    CHECK_EQ(mua_config_apply_profile(&cfg, "ps4"), 0);
    CHECK_EQ(mua_map_axis_count(&cfg.map), 5);

    CHECK_EQ(mua_config_apply_profile(&cfg, "nintendo"), 0);
    CHECK_EQ(cfg.map.swap_ab, 1);
    CHECK_EQ(cfg.map.swap_xy, 1);

    /* Steam Deck and Steam Controller map onto the Xbox 360 shape. */
    mua_config_defaults(&steam);
    CHECK_EQ(mua_config_apply_profile(&cfg, "steamdeck"), 0);
    CHECK_EQ(cfg.map.axis[2], steam.map.axis[2]);
    CHECK_EQ(cfg.map.order[0], steam.map.order[0]);

    CHECK_EQ(mua_config_apply_profile(&cfg, "steamcontroller"), 0);
    CHECK_EQ(cfg.map.axis[2], steam.map.axis[2]);

    /* Switching profiles must reset the face button swap. */
    CHECK_EQ(mua_config_apply_profile(&cfg, "ps4"), 0);
    CHECK_EQ(cfg.map.swap_ab, 0);
    CHECK_EQ(cfg.map.swap_xy, 0);

    /* No profile may change the reported device.  Marvel.exe picks its button
     * table by matching the product GUID, and an identity it does not know is
     * exactly what made the game swap A and X, so this is a hard rule rather
     * than a default. */
    for (i = 0; kAll[i]; i++) {
        MuaProductGuid g;
        CHECK_EQ(mua_config_apply_profile(&cfg, kAll[i]), 0);
        CHECK_EQ(cfg.vendor_id, 0x045E);
        CHECK_EQ(cfg.product_id, 0x028E);
        CHECK(strcmp(cfg.product_name, "Controller (XBOX 360 For Windows)") == 0);
        CHECK(strcmp(cfg.instance_name, "Controller (XBOX 360 For Windows)") == 0);
        mua_product_guid(cfg.vendor_id, cfg.product_id, &g);
        CHECK_EQ(g.data1, 0x028E045Eu);
    }

    /* A rejected profile must not leave a misleading name behind: the log
     * would otherwise claim a mapping that is not in effect. */
    mua_config_defaults(&cfg);
    CHECK_EQ(mua_config_apply_profile(&cfg, "nintendoo"), -1);
    CHECK(strcmp(cfg.profile, "xbox360") == 0);
    CHECK_EQ(cfg.map.axis[2], AX_LT_RT);

    CHECK_EQ(mua_config_apply_profile(&cfg, "does-not-exist"), -1);
    CHECK(mua_profile_list() != NULL);
}

/* The product GUID is what the game matches on to choose a layout table, so its
 * exact bytes are part of the contract, not an implementation detail. */
static void test_product_guid(void)
{
    MuaProductGuid p;

    mua_product_guid(0x045E, 0x028E, &p);
    CHECK_EQ(p.data1, 0x028E045Eu);
    CHECK_EQ(p.data2, 0);
    CHECK_EQ(p.data3, 0);
    CHECK_EQ(sizeof p.data4, 8);
    /* The literal string Marvel.exe carries is
     * {028E045E-0000-0000-0000-504944564944}, which means the marker occupies
     * the last six bytes of Data4 and the first two are zero. */
    CHECK_EQ(p.data4[0], 0);
    CHECK_EQ(p.data4[1], 0);
    CHECK(memcmp(p.data4 + 2, "PIDVID", 6) == 0);

    /* The other ids Marvel.exe keeps in its own table. */
    mua_product_guid(0x045E, 0x02A1, &p);
    CHECK_EQ(p.data1, 0x02A1045Eu);
    mua_product_guid(0x045E, 0x02D1, &p);
    CHECK_EQ(p.data1, 0x02D1045Eu);
    mua_product_guid(0x045E, 0x02FF, &p);
    CHECK_EQ(p.data1, 0x02FF045Eu);
    mua_product_guid(0x054C, 0x05C4, &p);
    CHECK_EQ(p.data1, 0x05C4054Cu);
    mua_product_guid(0x28DE, 0x11FF, &p);
    CHECK_EQ(p.data1, 0x11FF28DEu);
}

static void test_ini_parsing(void)
{
    static const char kIni[] =
        "; comment line\n"
        "[General]\n"
        "Profile = nintendo\n"
        "Slots = 2\n"
        "VendorId = 0x057E\n"
        "AxisRange = -32767, 32767\n"
        "\n"
        "# mapping section\n"
        "[Mapping]\n"
        "LeftDeadzone = 500   ; inline comment\n"
        "SwapAB = true\n"
        "AxisZ = LT_RT\n"
        "Dpad = Buttons\n"
        "ButtonOrder = A,B,X,Y,LB,RB,BACK,START,LS,RS,NONE,NONE,DPAD_UP,DPAD_DOWN,DPAD_LEFT,DPAD_RIGHT\n"
        "TotallyBogusKey = 42\n";

    MuaConfig cfg;
    int ignored = 0;

    mua_config_defaults(&cfg);
    mua_config_parse(&cfg, kIni, &ignored);

    CHECK_EQ(ignored, 1);            /* the bogus key is counted, not fatal */
    CHECK(strcmp(cfg.profile, "nintendo") == 0);
    CHECK_EQ(cfg.slots, 2);
    CHECK_EQ(cfg.vendor_id, 0x057E);
    CHECK_EQ(cfg.axis_min, -32767);
    CHECK_EQ(cfg.axis_max, 32767);
    CHECK_EQ(cfg.map.left_deadzone, 500);
    CHECK_EQ(cfg.map.swap_ab, 1);
    CHECK_EQ(cfg.map.axis[2], AX_LT_RT);
    CHECK_EQ(cfg.map.dpad, DPAD_BUTTONS);
    CHECK_EQ(cfg.map.order[10], LB_ID_NONE);
    CHECK_EQ(cfg.map.order[15], LB_DRIGHT);
}

static void test_ini_order_matters(void)
{
    /* A profile line after an explicit override must not silently undo it,
     * and an override after a profile line must win. */
    MuaConfig cfg;
    mua_config_defaults(&cfg);
    /* nintendo is used here because it is the only profile that still differs
     * from the default: every profile now reports the same shape. */
    mua_config_parse(&cfg, "LeftDeadzone = 900\nProfile = nintendo\n", NULL);
    CHECK_EQ(cfg.map.left_deadzone, 900);
    CHECK_EQ(cfg.map.swap_ab, 1);

    mua_config_parse(&cfg, "Profile = nintendo\nLeftDeadzone = 900\n", NULL);
    CHECK_EQ(cfg.map.left_deadzone, 900);
    CHECK_EQ(cfg.map.swap_ab, 1);
}

static void test_name_helpers(void)
{
    CHECK_EQ(mua_axis_from_name("LX"), AX_LX);
    CHECK_EQ(mua_axis_from_name("lt_rt"), AX_LT_RT);
    CHECK_EQ(mua_axis_from_name("nope"), -1);
    CHECK_EQ(mua_button_from_name("DPAD_LEFT"), LB_DLEFT);
    CHECK_EQ(mua_button_from_name("NONE"), LB_ID_NONE);
    CHECK_EQ(mua_dpad_from_name("Buttons"), DPAD_BUTTONS);
    CHECK(strcmp(mua_axis_name(AX_RT_LT), "RT_LT") == 0);
    CHECK_EQ(mua_axis_from_name("LT"), -1);   /* single triggers are not offered */
    CHECK_EQ(mua_button_from_name("RT"), -1);
    CHECK(strcmp(mua_button_name(LB_RB), "RB") == 0);
}

/* A 1.2.0 file must not be able to reintroduce the faults 1.2.1 removed: the
 * split-trigger keys are rejected and the shape stays the combined-Z one. */
static void test_legacy_ini(void)
{
    static const char kOld[] =
        "[General]\n"
        "Profile = xbox360\n"
        "[Mapping]\n"
        "TriggerThreshold = 30\n"
        "AxisZ = LT\n"
        "AxisRz = RT\n"
        "ButtonOrder = A,B,X,Y,LB,RB,BACK,START,LS,RS,LT,RT,NONE,NONE,NONE,NONE\n";
    MuaConfig cfg;
    int ignored = 0;

    mua_config_defaults(&cfg);
    mua_config_parse(&cfg, kOld, &ignored);

    CHECK_EQ(ignored, 4);                  /* threshold, two axes, two buttons */
    CHECK_EQ(cfg.map.axis[2], AX_LT_RT);
    CHECK_EQ(cfg.map.axis[5], AX_NONE);
    CHECK_EQ(mua_map_axis_count(&cfg.map), 5);
    CHECK_EQ(mua_map_button_count(&cfg.map), 10);
}

/* A remap line is all-or-nothing: one bad token must not leave half a remap
 * applied while the log calls the line ignored. */
static void test_button_order_transactional(void)
{
    MuaConfig cfg;
    int ignored = 0;

    mua_config_defaults(&cfg);
    CHECK_EQ(mua_config_parse(&cfg, "ButtonOrder = B,A,X,Y,LB,RB,BACK,START,LS,RS\n",
                              &ignored), 1);
    CHECK_EQ(ignored, 0);
    CHECK_EQ(cfg.map.order[0], LB_B);
    CHECK_EQ(cfg.map.order[1], LB_A);

    ignored = 0;
    CHECK_EQ(mua_config_parse(&cfg, "ButtonOrder = X,Y,NOPE\n", &ignored), 0);
    CHECK_EQ(ignored, 1);
    CHECK_EQ(cfg.map.order[0], LB_B);   /* unchanged, not half-applied */
    CHECK_EQ(cfg.map.order[1], LB_A);
    CHECK_EQ(cfg.map.order[2], LB_X);
}

/* Validate the dinput8.ini that ships with the patch: every key must be
 * understood, and the file must resolve to the intended defaults. */
static void test_shipped_ini(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *text;
    long size;
    MuaConfig cfg;
    int ignored = 0;

    CHECK(f != NULL);
    if (!f) return;

    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = (char *)malloc((size_t)size + 1);
    CHECK(text != NULL);
    if (!text) { fclose(f); return; }
    CHECK_EQ(fread(text, 1, (size_t)size, f), size);
    text[size] = '\0';
    fclose(f);

    mua_config_defaults(&cfg);
    mua_config_parse(&cfg, text, &ignored);
    free(text);

    CHECK_EQ(ignored, 0);                 /* no typos in the shipped file */
    CHECK(strcmp(cfg.profile, "xbox360") == 0);
    CHECK_EQ(cfg.slots, 1);
    CHECK_EQ(cfg.always_present, 1);
    CHECK_EQ(cfg.axis_min, 0);
    CHECK_EQ(cfg.axis_max, 65535);
    CHECK_EQ(cfg.vendor_id, 0x045E);
    CHECK_EQ(cfg.product_id, 0x028E);
    CHECK(strcmp(cfg.product_name, "Controller (XBOX 360 For Windows)") == 0);
    CHECK_EQ(cfg.map.axis[0], AX_LX);
    CHECK_EQ(cfg.map.axis[2], AX_LT_RT);
    CHECK_EQ(cfg.map.axis[5], AX_NONE);
    CHECK_EQ(cfg.map.order[0], LB_A);
    CHECK_EQ(cfg.map.order[9], LB_RS);
    CHECK_EQ(cfg.map.order[10], LB_ID_NONE);
    CHECK_EQ(cfg.map.dpad, DPAD_POV);
    CHECK_EQ(cfg.map.left_deadzone, 2000);
    CHECK_EQ(mua_map_axis_count(&cfg.map), 5);
    CHECK_EQ(mua_map_button_count(&cfg.map), 10);
    CHECK_EQ(mua_map_pov_count(&cfg.map), 1);
}

int main(int argc, char **argv)
{
    test_defaults();
    test_capability_counts();
    test_rest_state();
    test_face_buttons_xbox();
    test_nintendo_swap();
    test_combined_triggers();
    test_profile_shape_invariant();
    test_dpad_pov();
    test_dpad_buttons();
    test_deadzone_and_range();
    test_axis_scaling();
    test_pov_encode();
    test_profiles();
    test_ini_parsing();
    test_ini_order_matters();
    test_name_helpers();
    test_product_guid();
    test_legacy_ini();
    test_button_order_transactional();

    if (argc > 1) test_shipped_ini(argv[1]);

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
