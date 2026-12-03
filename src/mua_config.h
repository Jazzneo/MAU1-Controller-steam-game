/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Ultimate Alliance Controller Patch - configuration model.
 *
 * Everything here is platform independent so the profiles and the INI parser
 * can be unit tested on the build host.
 */
#ifndef MUA_CONFIG_H
#define MUA_CONFIG_H

#include "mua_mapping.h"

#define MUA_MAX_SLOTS 4

typedef struct {
    /* [General] */
    int  log;
    char profile[32];
    int  slots;               /* how many virtual pads to report (1..4) */
    int  always_present;      /* report pads even when none is connected */
    char product_name[128];
    char instance_name[128];
    unsigned vendor_id;
    unsigned product_id;
    long axis_min, axis_max;

    /* [Mapping] */
    MuaMapConfig map;
} MuaConfig;

void mua_config_defaults(MuaConfig *cfg);

/* Apply a named profile's defaults on top of the current config.
 * Returns 0 on success, -1 if the profile name is unknown. */
int  mua_config_apply_profile(MuaConfig *cfg, const char *name);

/* Apply INI text over the current config.  Entries that cannot be understood
 * are counted and reported through `ignored` (may be NULL).  Returns the
 * number of keys applied. */
int  mua_config_parse(MuaConfig *cfg, const char *text, int *ignored);

/* Comma separated list of valid profile names, for error messages. */
const char *mua_profile_list(void);

/* DirectInput product GUID contents, packed the way the shell packs them for a
 * HID device: Data1 = (PID << 16) | VID, Data4 ends with "PIDVID".  Device
 * identity is configuration state, so it is built and tested here. */
typedef struct {
    unsigned int   data1;
    unsigned short data2;
    unsigned short data3;
    unsigned char  data4[8];
} MuaProductGuid;

void mua_product_guid(unsigned vid, unsigned pid, MuaProductGuid *out);

#endif /* MUA_CONFIG_H */
