/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Ultimate Alliance Controller Patch - dinput8.dll proxy.
 *
 * Marvel.exe imports exactly one symbol from DINPUT8.dll: DirectInput8Create.
 * That makes a drop-in proxy safe: we answer that one call and hand the game a
 * DirectInput object that sees every modern controller as a genuine wired
 * "Controller (XBOX 360 For Windows)".
 *
 * Why that matters: the retail build only behaves with a wired Xbox 360 pad.
 * Anything else falls through to a DirectInput layout the game reads wrongly
 * (triggers dead, buttons shuffled). Steam Input, Proton, DualSense, Switch Pro
 * and the Steam Controller all end up here as XInput devices, so translating
 * XInput into the exact shape of a wired 360 pad fixes all of them at once.
 *
 * The game is an ANSI build, so both the A and W interface variants are served
 * properly; each string-bearing struct is dispatched on the caller's dwSize.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <initguid.h>
#include <windows.h>
#include <dinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stddef.h>

#include "mua_compat.h"
#include "mua_config.h"
#include "mua_mapping.h"

#define MUA_PATCH_VERSION "1.3.4"

/* ------------------------------------------------------------------ */
/* XInput, loaded dynamically so the DLL has no import-time dependency  */
/* ------------------------------------------------------------------ */

typedef struct {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} MuaXInputGamepad;

typedef struct {
    DWORD            dwPacketNumber;
    MuaXInputGamepad Gamepad;
} MuaXInputState;

typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD, MuaXInputState *);

/* ------------------------------------------------------------------ */
/* globals                                                             */
/* ------------------------------------------------------------------ */

static MuaConfig g_cfg;
static int       g_cfg_ok;
static char      g_dir[MAX_PATH];
static char      g_ini_path[MAX_PATH];
static FILE     *g_log;
static PFN_XInputGetState g_xinput_get_state;
static int       g_logged_device_data;
static int       g_runtime_ready;

/* Fixed base GUID for the virtual pads; the last byte carries the slot. */
static const GUID kPadGuidBase =
    { 0x4D554131, 0x4A43, 0x4D50, { 0x9B, 0x41, 0x44, 0x44, 0x50, 0x41, 0x44, 0x00 } };

/* GUID_DEVCLASS_HIDCLASS, spelled out so no devguid.lib is needed. */
static const GUID kHidClassGuid =
    { 0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

static void log_msg(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

static void widen(const char *src, WCHAR *dst, size_t cap)
{
    size_t i;
    if (cap == 0) return;
    for (i = 0; i + 1 < cap && src[i]; i++)
        dst[i] = (WCHAR)(unsigned char)src[i];
    dst[i] = 0;
}

static void narrow(const WCHAR *src, char *dst, size_t cap)
{
    size_t i;
    if (cap == 0) return;
    for (i = 0; i + 1 < cap && src[i]; i++)
        dst[i] = (char)(src[i] & 0xFF);
    dst[i] = 0;
}

static void pad_guid(int slot, GUID *g)
{
    *g = kPadGuidBase;
    g->Data4[7] = (unsigned char)(slot & 0xFF);
}

static int guid_is_pad(REFGUID g, int *slot_out)
{
    int i;
    GUID tmp;
    for (i = 0; i < MUA_MAX_SLOTS; i++) {
        pad_guid(i, &tmp);
        if (IsEqualGUID(g, &tmp)) {
            if (slot_out) *slot_out = i;
            return 1;
        }
    }
    return 0;
}

/* Marvel.exe picks its button layout by matching this value against its own
 * table of product GUIDs; anything it does not recognise gets a generic layout
 * in which A and X are swapped.  It has to be packed, not invented. */
static GUID product_guid(unsigned vid, unsigned pid)
{
    MuaProductGuid p;
    GUID g;

    mua_product_guid(vid, pid, &p);
    g.Data1 = p.data1;
    g.Data2 = p.data2;
    g.Data3 = p.data3;
    memcpy(g.Data4, p.data4, sizeof g.Data4);
    return g;
}

/* ------------------------------------------------------------------ */
/* start-up                                                            */
/* ------------------------------------------------------------------ */

static char *read_whole_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    long size;
    char *buf;

    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    size = ftell(f);
    if (size < 0 || size > (1 << 20)) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }

    buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[size] = '\0';
    fclose(f);
    return buf;
}

static void resolve_paths(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    DWORD i;

    if (n == 0 || n >= MAX_PATH) {
        g_dir[0] = '\0';
        return;
    }
    for (i = n; i > 0; i--) {
        if (exe[i - 1] == '\\' || exe[i - 1] == '/') break;
    }
    if (i == 0) i = n;
    if (i >= MAX_PATH) i = MAX_PATH - 1;
    memcpy(g_dir, exe, i);
    g_dir[i] = '\0';

    snprintf(g_ini_path, sizeof g_ini_path, "%sdinput8.ini", g_dir);
}

static void load_xinput(void)
{
    static const char *const kNames[] = {
        "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll", NULL
    };
    int i;

    for (i = 0; kNames[i]; i++) {
        HMODULE m = LoadLibraryA(kNames[i]);
        if (!m) continue;
        *(FARPROC *)&g_xinput_get_state = GetProcAddress(m, "XInputGetState");
        if (g_xinput_get_state) {
            log_msg("xinput: using %s", kNames[i]);
            return;
        }
        FreeLibrary(m);
    }
    g_xinput_get_state = NULL;
    log_msg("xinput: not available - no pad state can be produced");
}

static void patch_init(void)
{
    char *text;

    resolve_paths();

    if (g_dir[0]) {
        char log_path[MAX_PATH];
        snprintf(log_path, sizeof log_path, "%sdinput8.log", g_dir);
        g_log = fopen(log_path, "w");
    }

    mua_config_defaults(&g_cfg);
    g_cfg_ok = 1;

    text = read_whole_file(g_ini_path);
    if (text) {
        int ignored = 0;
        int applied = mua_config_parse(&g_cfg, text, &ignored);
        free(text);
        log_msg("config: applied %d keys, %d ignored", applied, ignored);
        if (ignored)
            log_msg("config: ignored entries above, check spelling of keys and values");
    } else {
        log_msg("config: %s not found, using built-in defaults", g_ini_path);
    }

    log_msg("Ultimate Alliance Controller Patch %s", MUA_PATCH_VERSION);
    log_msg("dir: %s", g_dir);
    log_msg("pad: profile=%s product=\"%s\" vid=%04X pid=%04X",
            g_cfg.profile, g_cfg.product_name, g_cfg.vendor_id, g_cfg.product_id);
    {
        /* The game picks its button layout by matching this exact value, so a
         * problem report can be settled from the log alone. */
        MuaProductGuid pg;
        mua_product_guid(g_cfg.vendor_id, g_cfg.product_id, &pg);
        log_msg("pad: product-guid {%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
                (unsigned long)pg.data1, pg.data2, pg.data3,
                pg.data4[0], pg.data4[1], pg.data4[2], pg.data4[3],
                pg.data4[4], pg.data4[5], pg.data4[6], pg.data4[7]);
    }
    log_msg("pad: slots=%d always=%d buttons=%d axes=%d povs=%d",
            g_cfg.slots, g_cfg.always_present,
            mua_map_button_count(&g_cfg.map),
            mua_map_axis_count(&g_cfg.map),
            mua_map_pov_count(&g_cfg.map));
    log_msg("map: X=%s Y=%s Z=%s Rx=%s Ry=%s Rz=%s dpad=%d swapAB=%d swapXY=%d",
            mua_axis_name(g_cfg.map.axis[0]), mua_axis_name(g_cfg.map.axis[1]),
            mua_axis_name(g_cfg.map.axis[2]), mua_axis_name(g_cfg.map.axis[3]),
            mua_axis_name(g_cfg.map.axis[4]), mua_axis_name(g_cfg.map.axis[5]),
            g_cfg.map.dpad, g_cfg.map.swap_ab, g_cfg.map.swap_xy);
    log_msg("map: range=%ld..%ld deadzone=%d/%d",
            g_cfg.axis_min, g_cfg.axis_max,
            g_cfg.map.left_deadzone, g_cfg.map.right_deadzone);

    /* Deliberately NOT loading xinput here: this runs inside DllMain, and
     * LoadLibrary under the loader lock can deadlock.  ensure_runtime() does
     * it on the first DirectInput8Create call instead. */
}

static void ensure_runtime(void)
{
    if (g_runtime_ready) return;
    g_runtime_ready = 1;
    load_xinput();
}

static int read_pad_state(int slot, MuaPadState *out)
{
    memset(out, 0, sizeof *out);
    if (!g_xinput_get_state) return 0;
    {
        MuaXInputState st;
        if (g_xinput_get_state((DWORD)slot, &st) != 0) return 0;
        out->lx = st.Gamepad.sThumbLX;
        out->ly = st.Gamepad.sThumbLY;
        out->rx = st.Gamepad.sThumbRX;
        out->ry = st.Gamepad.sThumbRY;
        out->lt = st.Gamepad.bLeftTrigger;
        out->rt = st.Gamepad.bRightTrigger;
        out->buttons = st.Gamepad.wButtons;
        return 1;
    }
}

/* Callbacks are typed for the wide structs by the vtable; the ANSI variants are
 * invoked through a plain pointer cast, which is what every shim of this kind
 * does.  The struct passed always matches the caller's own dwSize. */
typedef BOOL (CALLBACK *MuaEnumCbA)(LPCDIDEVICEINSTANCEA, LPVOID);
typedef BOOL (CALLBACK *MuaEnumObjCbA)(LPCDIDEVICEOBJECTINSTANCEA, LPVOID);

/* The ANSI/Unicode choice is made from the caller's dwSize, so these two
 * structs must be unmistakably different sizes or the dispatch is ambiguous. */
_Static_assert(sizeof(DIDEVICEINSTANCEA) < sizeof(DIDEVICEINSTANCEW),
               "DIDEVICEINSTANCE A/W sizes must differ");
_Static_assert(sizeof(DIDEVICEOBJECTINSTANCEA) < sizeof(DIDEVICEOBJECTINSTANCEW),
               "DIDEVICEOBJECTINSTANCE A/W sizes must differ");

/* ------------------------------------------------------------------ */
/* device object                                                       */
/* ------------------------------------------------------------------ */

typedef struct MuaDevice {
    IDirectInputDevice8W iface;      /* must stay first */
    LONG                 ref;
    int                  slot;       /* XInput slot 0..3 */
    /* Interface variant of the caller.  A client that holds an 8A and an 8W
     * pointer at the same time would have this follow the last QueryInterface;
     * the dwSize-dispatched methods (GetDeviceInfo/GetObjectInfo) are immune,
     * and Marvel.exe only ever uses one variant. */
    int                  wide;
    GUID                 guid;
    long                 range_min[6];
    long                 range_max[6];
} MuaDevice;

static const GUID kIID_DeviceAny[] = {
    { 0x54D41081, 0xDC15, 0x4833, { 0xA4, 0x1B, 0x74, 0x8F, 0x73, 0xA3, 0x81, 0x79 } }, /* 8W */
    { 0x54D41080, 0xDC15, 0x4833, { 0xA4, 0x1B, 0x74, 0x8F, 0x73, 0xA3, 0x81, 0x79 } }, /* 8A */
    { 0x57D7C6BD, 0x2356, 0x11D3, { 0x8E, 0x9D, 0x00, 0xC0, 0x4F, 0x68, 0x44, 0xAE } }, /* 7W */
    { 0x57D7C6BC, 0x2356, 0x11D3, { 0x8E, 0x9D, 0x00, 0xC0, 0x4F, 0x68, 0x44, 0xAE } }, /* 7A */
    { 0x5944E683, 0xC92E, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 2W */
    { 0x5944E682, 0xC92E, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 2A */
    { 0x5944E681, 0xC92E, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 1W */
    { 0x5944E680, 0xC92E, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }  /* 1A */
};

/* Parallel to kIID_DeviceAny: 1 = wide interface, 0 = ANSI interface. */
static const int kIID_DeviceWide[] = { 1, 0, 1, 0, 1, 0, 1, 0 };

#define DEV_FROM_THIS(p) ((MuaDevice *)(p))

/* Byte offsets of the leading fields, identical in DIJOYSTATE and DIJOYSTATE2. */
#define OFF_X      0
#define OFF_Y      4
#define OFF_Z      8
#define OFF_RX     12
#define OFF_RY     16
#define OFF_RZ     20
#define OFF_POV    32
#define OFF_BUTTON 48

/* The enumeration path hands these offsets to the game, so let the compiler
 * hold them to the real struct layout instead of a hand-written constant. */
_Static_assert(OFF_X == offsetof(DIJOYSTATE, lX), "DIJOYSTATE lX offset");
_Static_assert(OFF_Y == offsetof(DIJOYSTATE, lY), "DIJOYSTATE lY offset");
_Static_assert(OFF_Z == offsetof(DIJOYSTATE, lZ), "DIJOYSTATE lZ offset");
_Static_assert(OFF_RX == offsetof(DIJOYSTATE, lRx), "DIJOYSTATE lRx offset");
_Static_assert(OFF_RY == offsetof(DIJOYSTATE, lRy), "DIJOYSTATE lRy offset");
_Static_assert(OFF_RZ == offsetof(DIJOYSTATE, lRz), "DIJOYSTATE lRz offset");
_Static_assert(OFF_POV == offsetof(DIJOYSTATE, rgdwPOV), "DIJOYSTATE POV offset");
_Static_assert(OFF_BUTTON == offsetof(DIJOYSTATE, rgbButtons), "DIJOYSTATE button offset");

_Static_assert(OFF_X == offsetof(DIJOYSTATE2, lX), "DIJOYSTATE2 lX offset");
_Static_assert(OFF_Y == offsetof(DIJOYSTATE2, lY), "DIJOYSTATE2 lY offset");
_Static_assert(OFF_Z == offsetof(DIJOYSTATE2, lZ), "DIJOYSTATE2 lZ offset");
_Static_assert(OFF_RX == offsetof(DIJOYSTATE2, lRx), "DIJOYSTATE2 lRx offset");
_Static_assert(OFF_RY == offsetof(DIJOYSTATE2, lRy), "DIJOYSTATE2 lRy offset");
_Static_assert(OFF_RZ == offsetof(DIJOYSTATE2, lRz), "DIJOYSTATE2 lRz offset");
_Static_assert(OFF_POV == offsetof(DIJOYSTATE2, rgdwPOV), "DIJOYSTATE2 POV offset");
_Static_assert(OFF_BUTTON == offsetof(DIJOYSTATE2, rgbButtons), "DIJOYSTATE2 button offset");

static int slot_from_offset(DWORD off)
{
    switch (off) {
    case OFF_X:  return 0;
    case OFF_Y:  return 1;
    case OFF_Z:  return 2;
    case OFF_RX: return 3;
    case OFF_RY: return 4;
    case OFF_RZ: return 5;
    default:     return -1;
    }
}

/* Resolve a (dwObj, dwHow) pair to an axis slot, or -1 for whole-device /
 * non-axis.  Shared by both property paths so a per-axis range set by ID
 * cannot silently become a whole-device range. */
static int slot_from_obj(DWORD dwObj, DWORD dwHow)
{
    if (dwHow == DIPH_BYOFFSET) return slot_from_offset(dwObj);
    if (dwHow == DIPH_BYID) {
        DWORD type = DIDFT_GETTYPE(dwObj);
        DWORD inst = DIDFT_GETINSTANCE(dwObj);
        if (type == DIDFT_ABSAXIS && inst <= 5) return (int)inst;
    }
    return -1;
}

static void dev_reset_range(MuaDevice *d)
{
    int i;
    for (i = 0; i < 6; i++) {
        d->range_min[i] = g_cfg.axis_min;
        d->range_max[i] = g_cfg.axis_max;
    }
}

/* --- IUnknown ---------------------------------------------------- */

static HRESULT STDMETHODCALLTYPE dev_QueryInterface(IDirectInputDevice8W *this,
                                                   REFIID riid, void **ppv)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    int i;

    if (!ppv) return E_POINTER;
    *ppv = NULL;

    if (IsEqualIID(riid, &IID_IUnknown)) {
        *ppv = this;
        d->ref++;
        return S_OK;
    }
    for (i = 0; i < (int)(sizeof kIID_DeviceAny / sizeof kIID_DeviceAny[0]); i++) {
        if (IsEqualIID(riid, &kIID_DeviceAny[i])) {
            d->wide = kIID_DeviceWide[i];
            *ppv = this;
            d->ref++;
            return S_OK;
        }
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dev_AddRef(IDirectInputDevice8W *this)
{
    return (ULONG)InterlockedIncrement(&DEV_FROM_THIS(this)->ref);
}

static ULONG STDMETHODCALLTYPE dev_Release(IDirectInputDevice8W *this)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    LONG n = InterlockedDecrement(&d->ref);
    if (n == 0) free(d);
    return (ULONG)n;
}

/* --- capabilities and enumeration -------------------------------- */

static HRESULT STDMETHODCALLTYPE dev_GetCapabilities(IDirectInputDevice8W *this,
                                                     LPDIDEVCAPS caps)
{
    (void)this;
    if (!caps) return E_POINTER;
    if (caps->dwSize < sizeof(DIDEVCAPS)) return DIERR_INVALIDPARAM;

    caps->dwFlags = DIDC_ATTACHED;
    caps->dwDevType = (DWORD)(DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8));
    caps->dwAxes = (DWORD)mua_map_axis_count(&g_cfg.map);
    caps->dwButtons = (DWORD)mua_map_button_count(&g_cfg.map);
    caps->dwPOVs = (DWORD)mua_map_pov_count(&g_cfg.map);
    caps->dwFFSamplePeriod = 0;
    caps->dwFFMinTimeResolution = 0;
    caps->dwFirmwareRevision = 0;
    caps->dwHardwareRevision = 0;
    caps->dwFFDriverVersion = 0;
    return DI_OK;
}

static void fill_object_instance_a(LPDIDEVICEOBJECTINSTANCEA oi,
                                   LPCDIDEVICEOBJECTINSTANCEW src)
{
    memset(oi, 0, sizeof *oi);
    oi->dwSize = sizeof *oi;
    oi->guidType = src->guidType;
    oi->dwOfs = src->dwOfs;
    oi->dwType = src->dwType;
    oi->dwFlags = src->dwFlags;
    narrow(src->tszName, oi->tszName, MAX_PATH);
}

static HRESULT STDMETHODCALLTYPE dev_EnumObjects(IDirectInputDevice8W *this,
                                                 LPDIENUMDEVICEOBJECTSCALLBACKW cb,
                                                 LPVOID ref, DWORD flags)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    int i;
    int buttons = mua_map_button_count(&g_cfg.map);
    int axes = mua_map_axis_count(&g_cfg.map);
    int povs = mua_map_pov_count(&g_cfg.map);

    (void)flags;
    if (!cb) return DIERR_INVALIDPARAM;

#define MUA_EMIT_OBJECT()                                                     \
    do {                                                                      \
        BOOL cont;                                                            \
        if (d->wide) {                                                        \
            cont = cb(&oiw, ref);                                             \
        } else {                                                              \
            DIDEVICEOBJECTINSTANCEA oia;                                      \
            fill_object_instance_a(&oia, &oiw);                               \
            cont = ((MuaEnumObjCbA)(void *)cb)(&oia, ref);                    \
        }                                                                     \
        if (cont == DIENUM_STOP) return DI_OK;                                \
    } while (0)

    for (i = 0; i < axes && i < 6; i++) {
        DIDEVICEOBJECTINSTANCEW oiw;
        memset(&oiw, 0, sizeof oiw);
        oiw.dwSize = sizeof oiw;
        switch (i) {
        case 0: oiw.guidType = GUID_XAxis;  oiw.dwOfs = OFF_X;  break;
        case 1: oiw.guidType = GUID_YAxis;  oiw.dwOfs = OFF_Y;  break;
        case 2: oiw.guidType = GUID_ZAxis;  oiw.dwOfs = OFF_Z;  break;
        case 3: oiw.guidType = GUID_RxAxis; oiw.dwOfs = OFF_RX; break;
        case 4: oiw.guidType = GUID_RyAxis; oiw.dwOfs = OFF_RY; break;
        default: oiw.guidType = GUID_RzAxis; oiw.dwOfs = OFF_RZ; break;
        }
        oiw.dwType = DIDFT_ABSAXIS | DIDFT_MAKEINSTANCE(i);
        oiw.dwFlags = DIDOI_ASPECTPOSITION;
        widen(mua_axis_name(g_cfg.map.axis[i]), oiw.tszName, MAX_PATH);
        MUA_EMIT_OBJECT();
    }

    if (povs > 0) {
        DIDEVICEOBJECTINSTANCEW oiw;
        memset(&oiw, 0, sizeof oiw);
        oiw.dwSize = sizeof oiw;
        oiw.guidType = GUID_POV;
        oiw.dwOfs = OFF_POV;
        oiw.dwType = DIDFT_POV | DIDFT_MAKEINSTANCE(0);
        widen("D-pad", oiw.tszName, MAX_PATH);
        MUA_EMIT_OBJECT();
    }

    for (i = 0; i < buttons && i < MUA_MAX_BUTTONS; i++) {
        DIDEVICEOBJECTINSTANCEW oiw;
        memset(&oiw, 0, sizeof oiw);
        oiw.dwSize = sizeof oiw;
        oiw.guidType = GUID_Button;
        oiw.dwOfs = (DWORD)(OFF_BUTTON + i);
        oiw.dwType = DIDFT_PSHBUTTON | DIDFT_MAKEINSTANCE(i);
        widen(mua_button_name(g_cfg.map.order[i]), oiw.tszName, MAX_PATH);
        MUA_EMIT_OBJECT();
    }

#undef MUA_EMIT_OBJECT
    return DI_OK;
}

/* --- properties --------------------------------------------------- */

static HRESULT STDMETHODCALLTYPE dev_GetProperty(IDirectInputDevice8W *this,
                                                 REFGUID prop, LPDIPROPHEADER ph)
{
    MuaDevice *d = DEV_FROM_THIS(this);

    if (!ph) return DIERR_INVALIDPARAM;

    if (prop == DIPROP_RANGE) {
        LPDIPROPRANGE pr = (LPDIPROPRANGE)ph;
        int slot = slot_from_obj(ph->dwObj, ph->dwHow);
        if (slot < 0) {
            pr->lMin = d->range_min[0];
            pr->lMax = d->range_max[0];
        } else {
            pr->lMin = d->range_min[slot];
            pr->lMax = d->range_max[slot];
        }
        return DI_OK;
    }
    if (prop == DIPROP_DEADZONE) {
        ((LPDIPROPDWORD)ph)->dwData = 0;
        return DI_OK;
    }
    if (prop == DIPROP_SATURATION) {
        ((LPDIPROPDWORD)ph)->dwData = 10000;
        return DI_OK;
    }
    if (prop == DIPROP_VIDPID) {
        ((LPDIPROPDWORD)ph)->dwData =
            MAKELONG((WORD)g_cfg.vendor_id, (WORD)g_cfg.product_id);
        return DI_OK;
    }
    if (prop == DIPROP_JOYSTICKID) {
        /* 0-based, like the joystick ids the game would see from real hardware;
         * a co-op engine that sorts players by this id would otherwise shift
         * every slot down by one. */
        ((LPDIPROPDWORD)ph)->dwData = (DWORD)d->slot;
        return DI_OK;
    }
    if (prop == DIPROP_PRODUCTNAME) {
        widen(g_cfg.product_name, ((LPDIPROPSTRING)ph)->wsz, MAX_PATH);
        return DI_OK;
    }
    if (prop == DIPROP_INSTANCENAME) {
        widen(g_cfg.instance_name, ((LPDIPROPSTRING)ph)->wsz, MAX_PATH);
        return DI_OK;
    }
    if (prop == DIPROP_GUIDANDPATH) {
        /* Not a DIPROPSTRING: guidClass sits between the header and the path. */
        LPDIPROPGUIDANDPATH pg = (LPDIPROPGUIDANDPATH)ph;
        char path[MAX_PATH];

        /* A DIPROPSTRING-sized buffer is 16 bytes shorter than this struct, so
         * a caller using the wrong one must be refused rather than overrun. */
        if (ph->dwSize < sizeof(DIPROPGUIDANDPATH)) return DIERR_INVALIDPARAM;
        snprintf(path, sizeof path,
                 "\\\\?\\HID#VID_%04X&PID_%04X&IG_00#%d&2&0000"
                 "#{4D1E55B2-F16F-11CF-88CB-001111000030}",
                 g_cfg.vendor_id, g_cfg.product_id, d->slot + 1);
        pg->guidClass = kHidClassGuid;
        widen(path, pg->wszPath, MAX_PATH);
        return DI_OK;
    }
    if (prop == DIPROP_BUFFERSIZE || prop == DIPROP_CALIBRATIONMODE) {
        ((LPDIPROPDWORD)ph)->dwData = 0;
        return DI_OK;
    }
    if (prop == DIPROP_AXISMODE) {
        ((LPDIPROPDWORD)ph)->dwData = DIPROPAXISMODE_ABS;
        return DI_OK;
    }
    if (prop == DIPROP_GRANULARITY) {
        ((LPDIPROPDWORD)ph)->dwData = 1;
        return DI_OK;
    }

    /* Anything else: say so, rather than handing back an uninitialised buffer
     * that the caller would then trust. */
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_SetProperty(IDirectInputDevice8W *this,
                                                 REFGUID prop, LPCDIPROPHEADER ph)
{
    MuaDevice *d = DEV_FROM_THIS(this);

    if (!ph) return DIERR_INVALIDPARAM;

    if (prop == DIPROP_RANGE) {
        const DIPROPRANGE *pr = (const DIPROPRANGE *)ph;
        int slot = slot_from_obj(ph->dwObj, ph->dwHow);
        int i;
        if (pr->lMax <= pr->lMin) return DIERR_INVALIDPARAM;
        if (slot < 0) {
            for (i = 0; i < 6; i++) { d->range_min[i] = pr->lMin; d->range_max[i] = pr->lMax; }
        } else {
            d->range_min[slot] = pr->lMin;
            d->range_max[slot] = pr->lMax;
        }
        return DI_OK;
    }
    /* Deadzone/saturation/buffer size are ours to own; accepting and ignoring
     * them is exactly what a device that cannot honour them should do. */
    return DI_OK;
}

/* --- acquisition and state --------------------------------------- */

/* Acquisition is a formality for a device backed by one XInputGetState call:
 * state is always live, so there is nothing to acquire or release. */
static HRESULT STDMETHODCALLTYPE dev_Acquire(IDirectInputDevice8W *this)
{
    (void)this;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_Unacquire(IDirectInputDevice8W *this)
{
    (void)this;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetDeviceState(IDirectInputDevice8W *this,
                                                    DWORD cb, LPVOID data)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    MuaPadState pad;
    MuaMappedState mapped;
    DIJOYSTATE out;
    int i;
    DWORD copy;

    if (!data) return DIERR_INVALIDPARAM;
    /* Live state is reported whether or not the caller ever called Acquire:
     * refusing here would turn an engine quirk into a silent no-op that looks
     * exactly like "the patch did nothing". */

    memset(&out, 0, sizeof out);

    if (!read_pad_state(d->slot, &pad)) {
        /* Pad unplugged or slot empty: report rest, never an error. */
        memset(&pad, 0, sizeof pad);
    }

    mua_map_apply(&g_cfg.map, &pad, &mapped);

    for (i = 0; i < 6; i++) {
        long v;
        /* An axis the device does not have must read as 0, exactly as the
         * DirectInput contract says -- reporting a centred value instead would
         * look like a permanently half-pressed trigger. */
        v = (g_cfg.map.axis[i] == AX_NONE)
              ? 0
              : mua_scale_axis(mapped.axis[i], d->range_min[i], d->range_max[i]);
        switch (i) {
        case 0: out.lX = v; break;
        case 1: out.lY = v; break;
        case 2: out.lZ = v; break;
        case 3: out.lRx = v; break;
        case 4: out.lRy = v; break;
        default: out.lRz = v; break;
        }
    }
    out.rgdwPOV[0] = mapped.pov;

    for (i = 0; i < MUA_MAX_BUTTONS; i++)
        out.rgbButtons[i] = mapped.buttons[i];

    copy = cb < sizeof out ? cb : (DWORD)sizeof out;
    memcpy(data, &out, copy);
    if (cb > sizeof out) memset((char *)data + sizeof out, 0, cb - sizeof out);
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetDeviceData(IDirectInputDevice8W *this,
                                                   DWORD cbObjectData,
                                                   LPDIDEVICEOBJECTDATA data,
                                                   LPDWORD inout, DWORD flags)
{
    (void)this; (void)cbObjectData; (void)data; (void)flags;
    if (!g_logged_device_data) {
        g_logged_device_data = 1;
        log_msg("note: game used GetDeviceData (buffered); returning no events");
    }
    if (inout) *inout = 0;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_SetDataFormat(IDirectInputDevice8W *this,
                                                   LPCDIDATAFORMAT fmt)
{
    (void)this;
    if (!fmt) return DIERR_INVALIDPARAM;
    /* Both c_dfDIJoystick and c_dfDIJoystick2 start with the same DIJOYSTATE
     * prefix, which is all this device reports, so no conversion is needed. */
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_SetEventNotification(IDirectInputDevice8W *this,
                                                          HANDLE ev)
{
    (void)this; (void)ev;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_SetCooperativeLevel(IDirectInputDevice8W *this,
                                                         HWND hwnd, DWORD flags)
{
    (void)this; (void)hwnd; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetObjectInfo(IDirectInputDevice8W *this,
                                                   LPDIDEVICEOBJECTINSTANCEW oi,
                                                   DWORD obj, DWORD how)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    DWORD off;

    if (!oi) return DIERR_INVALIDPARAM;
    if (how == DIPH_DEVICE) return DIERR_INVALIDPARAM;

    if (how == DIPH_BYID) {
        /* obj is a packed DIDFT_* id: type in the low byte, instance in the
         * next one (DIDFT_MAKEINSTANCE shifts it up by 8).  Decode it into a
         * byte offset rather than treating the whole id as an offset. */
        DWORD type = DIDFT_GETTYPE(obj);
        DWORD inst = DIDFT_GETINSTANCE(obj);

        if (type == DIDFT_ABSAXIS) {
            if (inst > 5) return DIERR_OBJECTNOTFOUND;
            off = inst * 4;
        } else if (type == DIDFT_POV) {
            off = OFF_POV;
        } else if (type == DIDFT_PSHBUTTON) {
            if (inst >= (DWORD)mua_map_button_count(&g_cfg.map)) return DIERR_OBJECTNOTFOUND;
            off = (DWORD)OFF_BUTTON + inst;
        } else {
            return DIERR_OBJECTNOTFOUND;
        }
    } else {
        off = obj;
    }

    {
        DIDEVICEOBJECTINSTANCEW tmp;
        DWORD size = oi->dwSize;

        memset(&tmp, 0, sizeof tmp);
        tmp.dwSize = sizeof tmp;

        switch (off) {
        case OFF_X:  tmp.guidType = GUID_XAxis;  tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_Y:  tmp.guidType = GUID_YAxis;  tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_Z:  tmp.guidType = GUID_ZAxis;  tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_RX: tmp.guidType = GUID_RxAxis; tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_RY: tmp.guidType = GUID_RyAxis; tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_RZ: tmp.guidType = GUID_RzAxis; tmp.dwType = DIDFT_ABSAXIS; break;
        case OFF_POV: tmp.guidType = GUID_POV;   tmp.dwType = DIDFT_POV;   break;
        default:
            if (off >= (DWORD)OFF_BUTTON &&
                off < (DWORD)(OFF_BUTTON + mua_map_button_count(&g_cfg.map))) {
                tmp.guidType = GUID_Button;
                tmp.dwType = DIDFT_PSHBUTTON;
            } else {
                return DIERR_OBJECTNOTFOUND;
            }
            break;
        }
        tmp.dwOfs = off;

        /* Name the object: a client that displays or matches on the name would
         * otherwise get an empty string. */
        if (off <= (DWORD)OFF_RZ)
            widen(mua_axis_name(g_cfg.map.axis[off / 4]), tmp.tszName, MAX_PATH);
        else if (off == (DWORD)OFF_POV)
            widen("D-pad", tmp.tszName, MAX_PATH);
        else if (off >= (DWORD)OFF_BUTTON && off < (DWORD)(OFF_BUTTON + 16))
            widen(mua_button_name(g_cfg.map.order[off - OFF_BUTTON]), tmp.tszName, MAX_PATH);

        if (!d->wide && size < sizeof(DIDEVICEOBJECTINSTANCEW)) {
            DIDEVICEOBJECTINSTANCEA a;
            fill_object_instance_a(&a, &tmp);
            memcpy(oi, &a, size < sizeof a ? size : sizeof a);
        } else {
            memcpy(oi, &tmp, size < sizeof tmp ? size : sizeof tmp);
        }
    }
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetDeviceInfo(IDirectInputDevice8W *this,
                                                   LPDIDEVICEINSTANCEW di)
{
    MuaDevice *d = DEV_FROM_THIS(this);
    DIDEVICEINSTANCEW tmp;
    DWORD size;

    if (!di) return E_POINTER;
    size = di->dwSize;

    memset(&tmp, 0, sizeof tmp);
    tmp.dwSize = sizeof tmp;
    tmp.guidInstance = d->guid;
    tmp.guidProduct = product_guid(g_cfg.vendor_id, g_cfg.product_id);
    tmp.dwDevType = (DWORD)(DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8));
    widen(g_cfg.instance_name, tmp.tszInstanceName, MAX_PATH);
    widen(g_cfg.product_name, tmp.tszProductName, MAX_PATH);

    if (!d->wide && size < sizeof(DIDEVICEINSTANCEW)) {
        DIDEVICEINSTANCEA a;
        if (size < sizeof a) return DIERR_INVALIDPARAM;
        memset(&a, 0, sizeof a);
        a.dwSize = sizeof a;
        a.guidInstance = tmp.guidInstance;
        a.guidProduct = tmp.guidProduct;
        a.dwDevType = tmp.dwDevType;
        narrow(tmp.tszInstanceName, a.tszInstanceName, MAX_PATH);
        narrow(tmp.tszProductName, a.tszProductName, MAX_PATH);
        memcpy(di, &a, size < sizeof a ? size : sizeof a);
    } else {
        if (size < sizeof tmp) return DIERR_INVALIDPARAM;
        memcpy(di, &tmp, size < sizeof tmp ? size : sizeof tmp);
    }
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_RunControlPanel(IDirectInputDevice8W *this,
                                                     HWND hwnd, DWORD flags)
{
    (void)this; (void)hwnd; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_Initialize(IDirectInputDevice8W *this,
                                                HINSTANCE hinst, DWORD ver,
                                                REFGUID rguid)
{
    (void)this; (void)hinst; (void)ver; (void)rguid;
    return DIERR_UNSUPPORTED;
}

/* Force feedback is not implemented.  The retail game does not drive rumble
 * through DirectInput either, so a clean "unsupported" is the right answer. */
static HRESULT STDMETHODCALLTYPE dev_CreateEffect(IDirectInputDevice8W *this,
                                                  REFGUID g, const DIEFFECT *e,
                                                  IDirectInputEffect **o, LPUNKNOWN u)
{
    (void)this; (void)g; (void)e; (void)u;
    if (o) *o = NULL;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_EnumEffects(IDirectInputDevice8W *this,
                                                 LPDIENUMEFFECTSCALLBACKW cb,
                                                 LPVOID ref, DWORD flags)
{
    (void)this; (void)cb; (void)ref; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetEffectInfo(IDirectInputDevice8W *this,
                                                   LPDIEFFECTINFOW info, REFGUID g)
{
    (void)this; (void)info; (void)g;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_GetForceFeedbackState(IDirectInputDevice8W *this,
                                                           LPDWORD out)
{
    (void)this;
    if (out) *out = 0;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_SendForceFeedbackCommand(IDirectInputDevice8W *this,
                                                              DWORD cmd)
{
    (void)this; (void)cmd;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_EnumCreatedEffectObjects(IDirectInputDevice8W *this,
                                                              LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb,
                                                              LPVOID ref, DWORD flags)
{
    (void)this; (void)cb; (void)ref; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_Escape(IDirectInputDevice8W *this,
                                            LPDIEFFESCAPE esc)
{
    (void)this; (void)esc;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_Poll(IDirectInputDevice8W *this)
{
    (void)this;
    return DI_NOEFFECT;   /* polling is implicit for an XInput backed pad */
}

static HRESULT STDMETHODCALLTYPE dev_SendDeviceData(IDirectInputDevice8W *this,
                                                    DWORD cb,
                                                    LPCDIDEVICEOBJECTDATA data,
                                                    LPDWORD inout, DWORD flags)
{
    (void)this; (void)cb; (void)data; (void)inout; (void)flags;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_EnumEffectsInFile(IDirectInputDevice8W *this,
                                                       LPCWSTR file,
                                                       LPDIENUMEFFECTSINFILECALLBACK cb,
                                                       LPVOID ref, DWORD flags)
{
    (void)this; (void)file; (void)cb; (void)ref; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_WriteEffectToFile(IDirectInputDevice8W *this,
                                                       LPCWSTR file, DWORD count,
                                                       LPDIFILEEFFECT effects, DWORD flags)
{
    (void)this; (void)file; (void)count; (void)effects; (void)flags;
    return DIERR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dev_BuildActionMap(IDirectInputDevice8W *this,
                                                    LPDIACTIONFORMATW fmt,
                                                    LPCWSTR user, DWORD flags)
{
    (void)this; (void)fmt; (void)user; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_SetActionMap(IDirectInputDevice8W *this,
                                                  LPDIACTIONFORMATW fmt,
                                                  LPCWSTR user, DWORD flags)
{
    (void)this; (void)fmt; (void)user; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE dev_GetImageInfo(IDirectInputDevice8W *this,
                                                  LPDIDEVICEIMAGEINFOHEADERW hdr)
{
    (void)this; (void)hdr;
    return DIERR_UNSUPPORTED;
}

static IDirectInputDevice8WVtbl g_dev_vtbl = {
    .QueryInterface = dev_QueryInterface,
    .AddRef = dev_AddRef,
    .Release = dev_Release,
    .GetCapabilities = dev_GetCapabilities,
    .EnumObjects = dev_EnumObjects,
    .GetProperty = dev_GetProperty,
    .SetProperty = dev_SetProperty,
    .Acquire = dev_Acquire,
    .Unacquire = dev_Unacquire,
    .GetDeviceState = dev_GetDeviceState,
    .GetDeviceData = dev_GetDeviceData,
    .SetDataFormat = dev_SetDataFormat,
    .SetEventNotification = dev_SetEventNotification,
    .SetCooperativeLevel = dev_SetCooperativeLevel,
    .GetObjectInfo = dev_GetObjectInfo,
    .GetDeviceInfo = dev_GetDeviceInfo,
    .RunControlPanel = dev_RunControlPanel,
    .Initialize = dev_Initialize,
    .CreateEffect = dev_CreateEffect,
    .EnumEffects = dev_EnumEffects,
    .GetEffectInfo = dev_GetEffectInfo,
    .GetForceFeedbackState = dev_GetForceFeedbackState,
    .SendForceFeedbackCommand = dev_SendForceFeedbackCommand,
    .EnumCreatedEffectObjects = dev_EnumCreatedEffectObjects,
    .Escape = dev_Escape,
    .Poll = dev_Poll,
    .SendDeviceData = dev_SendDeviceData,
    .EnumEffectsInFile = dev_EnumEffectsInFile,
    .WriteEffectToFile = dev_WriteEffectToFile,
    .BuildActionMap = dev_BuildActionMap,
    .SetActionMap = dev_SetActionMap,
    .GetImageInfo = dev_GetImageInfo
};

static MuaDevice *device_create(int slot, const GUID *guid, int wide)
{
    MuaDevice *d = (MuaDevice *)calloc(1, sizeof *d);
    if (!d) return NULL;
    d->iface.lpVtbl = &g_dev_vtbl;
    d->ref = 1;
    d->slot = slot;
    d->wide = wide;
    d->guid = *guid;
    dev_reset_range(d);
    log_msg("device: created slot %d (%s) guid %08lX", slot,
            wide ? "wide" : "ansi", (unsigned long)guid->Data1);
    return d;
}

/* ------------------------------------------------------------------ */
/* DirectInput object                                                  */
/* ------------------------------------------------------------------ */

typedef struct MuaDI {
    IDirectInput8W iface;      /* must stay first */
    LONG ref;
    int  wide;
} MuaDI;

#define DI_FROM_THIS(p) ((MuaDI *)(p))

/* IDirectInput7 is NOT a prefix of IDirectInput8 (slot 9 is CreateDeviceEx in
 * 7 and EnumDevicesBySemantics in 8), so 7W/7A are deliberately absent: a
 * caller gets E_NOINTERFACE instead of a vtable whose slots mean something
 * else entirely. */
static const GUID kIID_DirectInputAny[] = {
    { 0xBF798031, 0x483A, 0x4DA2, { 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00 } }, /* 8W */
    { 0xBF798030, 0x483A, 0x4DA2, { 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00 } }, /* 8A */
    { 0x5944E663, 0xAA8A, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 2W */
    { 0x5944E662, 0xAA8A, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 2A */
    { 0x89521361, 0xAA8A, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }, /* 1W */
    { 0x89521360, 0xAA8A, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } }  /* 1A */
};

static const int kIID_DirectInputWide[] = { 1, 0, 1, 0, 1, 0 };

static HRESULT STDMETHODCALLTYPE di_QueryInterface(IDirectInput8W *this,
                                                   REFIID riid, void **ppv)
{
    MuaDI *o = DI_FROM_THIS(this);
    int i;

    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown)) {
        *ppv = this;
        o->ref++;
        return S_OK;
    }
    for (i = 0; i < (int)(sizeof kIID_DirectInputAny / sizeof kIID_DirectInputAny[0]); i++) {
        if (IsEqualIID(riid, &kIID_DirectInputAny[i])) {
            o->wide = kIID_DirectInputWide[i];
            *ppv = this;
            o->ref++;
            return S_OK;
        }
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE di_AddRef(IDirectInput8W *this)
{
    return (ULONG)InterlockedIncrement(&DI_FROM_THIS(this)->ref);
}

static ULONG STDMETHODCALLTYPE di_Release(IDirectInput8W *this)
{
    MuaDI *o = DI_FROM_THIS(this);
    LONG n = InterlockedDecrement(&o->ref);
    if (n == 0) free(o);
    return (ULONG)n;
}

static HRESULT STDMETHODCALLTYPE di_CreateDevice(IDirectInput8W *this,
                                                 REFGUID guid, LPDIRECTINPUTDEVICE8W *out,
                                                 LPUNKNOWN outer)
{
    MuaDI *o = DI_FROM_THIS(this);
    int slot = -1;
    MuaDevice *d;
    GUID g;

    if (!out) return E_POINTER;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;

    if (!guid_is_pad(guid, &slot)) {
        log_msg("device: CreateDevice for unknown guid refused");
        return DIERR_DEVICENOTREG;
    }

    pad_guid(slot, &g);
    d = device_create(slot, &g, o->wide);
    if (!d) return E_OUTOFMEMORY;
    *out = &d->iface;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_EnumDevices(IDirectInput8W *this, DWORD devtype,
                                                LPDIENUMDEVICESCALLBACKW cb, LPVOID ref,
                                                DWORD flags)
{
    MuaDI *o = DI_FROM_THIS(this);
    int i;
    int reported = 0;
    DWORD kind = devtype & 0xFF;

    (void)flags;
    if (!cb) return DIERR_INVALIDPARAM;

    if (!(devtype == DI8DEVCLASS_ALL || devtype == DI8DEVCLASS_GAMECTRL ||
          kind == DI8DEVTYPE_GAMEPAD || kind == DI8DEVTYPE_JOYSTICK ||
          kind == DI8DEVTYPE_DRIVING || kind == DI8DEVTYPE_1STPERSON))
        return DI_OK;

    for (i = 0; i < g_cfg.slots && i < MUA_MAX_SLOTS; i++) {
        DIDEVICEINSTANCEW di;
        MuaPadState pad;
        int present = read_pad_state(i, &pad);
        BOOL cont;

        if (!present && !g_cfg.always_present) continue;

        memset(&di, 0, sizeof di);
        di.dwSize = sizeof di;
        pad_guid(i, &di.guidInstance);
        di.guidProduct = product_guid(g_cfg.vendor_id, g_cfg.product_id);
        di.dwDevType = (DWORD)(DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8));
        widen(g_cfg.instance_name, di.tszInstanceName, MAX_PATH);
        widen(g_cfg.product_name, di.tszProductName, MAX_PATH);

        log_msg("enum: offering slot %d (%s) as %s", i,
                present ? "connected" : "absent", o->wide ? "wide" : "ansi");

        if (o->wide) {
            cont = cb(&di, ref);
        } else {
            DIDEVICEINSTANCEA a;
            memset(&a, 0, sizeof a);
            a.dwSize = sizeof a;
            a.guidInstance = di.guidInstance;
            a.guidProduct = di.guidProduct;
            a.dwDevType = di.dwDevType;
            narrow(di.tszInstanceName, a.tszInstanceName, MAX_PATH);
            narrow(di.tszProductName, a.tszProductName, MAX_PATH);
            cont = ((MuaEnumCbA)(void *)cb)(&a, ref);
        }
        reported++;
        if (cont == DIENUM_STOP) return DI_OK;
    }

    if (!reported)
        log_msg("enum: nothing offered (no pad connected and AlwaysPresent=0)");

    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_GetDeviceStatus(IDirectInput8W *this, REFGUID guid)
{
    int slot = -1;
    MuaPadState pad;

    (void)this;
    if (guid_is_pad(guid, &slot)) {
        if (read_pad_state(slot, &pad)) return DI_OK;
        return DI_NOTATTACHED;
    }
    return DI_NOTATTACHED;
}

static HRESULT STDMETHODCALLTYPE di_RunControlPanel(IDirectInput8W *this, HWND hwnd,
                                                    DWORD flags)
{
    (void)this; (void)hwnd; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_Initialize(IDirectInput8W *this, HINSTANCE hinst,
                                               DWORD ver)
{
    (void)this; (void)hinst; (void)ver;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_FindDevice(IDirectInput8W *this, REFGUID guid,
                                               LPCWSTR name, LPGUID out)
{
    int slot = -1;
    (void)this;
    if (name) return DIERR_DEVICENOTREG;
    if (!guid_is_pad(guid, &slot) || !out) return DIERR_DEVICENOTREG;
    pad_guid(slot, out);
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_EnumDevicesBySemantics(IDirectInput8W *this,
                                                           LPCWSTR user,
                                                           LPDIACTIONFORMATW fmt,
                                                           LPDIENUMDEVICESBYSEMANTICSCBW cb,
                                                           LPVOID ref, DWORD flags)
{
    (void)this; (void)user; (void)fmt; (void)cb; (void)ref; (void)flags;
    return DI_OK;
}

static HRESULT STDMETHODCALLTYPE di_ConfigureDevices(IDirectInput8W *this,
                                                     LPDICONFIGUREDEVICESCALLBACK cb,
                                                     LPDICONFIGUREDEVICESPARAMSW params,
                                                     DWORD flags, LPVOID ref)
{
    (void)this; (void)cb; (void)params; (void)flags; (void)ref;
    return DI_OK;
}

static IDirectInput8WVtbl g_di_vtbl = {
    .QueryInterface = di_QueryInterface,
    .AddRef = di_AddRef,
    .Release = di_Release,
    .CreateDevice = di_CreateDevice,
    .EnumDevices = di_EnumDevices,
    .GetDeviceStatus = di_GetDeviceStatus,
    .RunControlPanel = di_RunControlPanel,
    .Initialize = di_Initialize,
    .FindDevice = di_FindDevice,
    .EnumDevicesBySemantics = di_EnumDevicesBySemantics,
    .ConfigureDevices = di_ConfigureDevices
};

/* ------------------------------------------------------------------ */
/* exported entry point                                                */
/* ------------------------------------------------------------------ */

HRESULT WINAPI DirectInput8Create(HINSTANCE hinst, DWORD version, REFIID riidltf,
                                  LPVOID *ppvOut, LPUNKNOWN punkOuter)
{
    MuaDI *o;

    if (!ppvOut) return E_POINTER;
    *ppvOut = NULL;
    if (punkOuter) return CLASS_E_NOAGGREGATION;

    if (!g_cfg_ok) {
        /* DllMain normally did this; guard against odd loader orders. */
        patch_init();
    }
    ensure_runtime();
    (void)hinst;

    if (riidltf && !IsEqualIID(riidltf, &IID_IDirectInput8W) &&
        !IsEqualIID(riidltf, &IID_IDirectInput8A)) {
        log_msg("DirectInput8Create: unsupported iid");
        return DIERR_OLDDIRECTINPUTVERSION;
    }

    o = (MuaDI *)calloc(1, sizeof *o);
    if (!o) return E_OUTOFMEMORY;
    o->iface.lpVtbl = &g_di_vtbl;
    o->ref = 1;
    o->wide = (riidltf && IsEqualIID(riidltf, &IID_IDirectInput8A)) ? 0 : 1;

    log_msg("DirectInput8Create(version=0x%04lX, %s)", (unsigned long)version,
            o->wide ? "wide" : "ansi");

    *ppvOut = &o->iface;
    return DI_OK;
}

/* ------------------------------------------------------------------ */
/* DLL plumbing                                                        */
/* ------------------------------------------------------------------ */

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        /* Nothing that can block here: no fopen, no malloc, no LoadLibrary.
         * DirectInput8Create runs patch_init() once the loader lock is gone. */
        DisableThreadLibraryCalls(inst);
        break;
    case DLL_PROCESS_DETACH:
        if (g_log) { log_msg("unloaded"); fclose(g_log); g_log = NULL; }
        break;
    default:
        break;
    }
    return TRUE;
}
