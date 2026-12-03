/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/*
 * Windows console harness for the proxy DLL, run under Proton/Wine.
 *
 * It loads ./dinput8.dll explicitly and then makes the calls Marvel.exe makes:
 * DirectInput8Create, EnumDevices, CreateDevice, GetDeviceInfo,
 * GetCapabilities, GetObjectInfo, GetProperty(DIPROP_GUIDANDPATH) and
 * GetDeviceState.  Both the ANSI and the wide interface are exercised, because
 * the game is an ANSI build and that path is easy to get wrong.
 *
 * The check that matters most is guidProduct.  Marvel.exe picks its button
 * layout by looking the device up in its own table of DirectInput product
 * GUIDs; anything it does not recognise gets a generic layout in which A and X
 * are swapped.  The wired 360 pad is {028E045E-0000-0000-0000-504944564944}.
 *
 * Results go to stdout and to harness_report.txt, because `proton run` does not
 * pass a child's console output through.  The last line of the report is
 * "RESULT: PASS" or "RESULT: FAIL".
 *
 * Build and run:
 *   ZIG=/path/to/zig ./src/build.sh                                   # DLL
 *   PROTON=/path/to/proton ./src/build.sh                             # + this
 *
 * PROTON must be the `proton` launcher script, e.g.
 *   "$HOME/.steam/steam/steamapps/common/Proton 10.0/proton"
 */
#define INITGUID
#define DIRECTINPUT_VERSION 0x0800

#include <windows.h>
#include <dinput.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef HRESULT (WINAPI *PFN_Create)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);

static int   g_pass;
static int   g_fail;
static FILE *g_report;

static void say(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    if (g_report) {
        va_start(ap, fmt);
        vfprintf(g_report, fmt, ap);
        va_end(ap);
        fflush(g_report);
    }
}

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (cond) {                                                          \
            g_pass++;                                                        \
        } else {                                                             \
            g_fail++;                                                        \
            say("FAIL line %d: %s\n", __LINE__, #cond);                      \
        }                                                                    \
    } while (0)

/* {028E045E-0000-0000-0000-504944564944}: the marker is the last six bytes of
 * Data4, which is what the literal inside Marvel.exe spells. */
static const GUID kExpected360 =
    { 0x028E045E, 0x0000, 0x0000, { 0, 0, 'P', 'I', 'D', 'V', 'I', 'D' } };

static GUID g_found_instance;
static int  g_found;
static int  g_product_ok;

static void guid_text(const GUID *g, char *out)
{
    sprintf(out, "{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
            (unsigned long)g->Data1, g->Data2, g->Data3,
            g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3],
            g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

static BOOL CALLBACK on_device_a(LPCDIDEVICEINSTANCEA di, LPVOID ref)
{
    char t[64];
    (void)ref;
    guid_text(&di->guidProduct, t);
    say("  enum(A): product=%s name=\"%s\"\n", t, di->tszProductName);
    if (IsEqualGUID(&di->guidProduct, &kExpected360)) g_product_ok = 1;
    if (di->dwSize == sizeof(DIDEVICEINSTANCEA)) {
        g_found = 1;
        g_found_instance = di->guidInstance;
    }
    return DIENUM_CONTINUE;
}

static BOOL CALLBACK on_device_w(LPCDIDEVICEINSTANCEW di, LPVOID ref)
{
    char t[64];
    (void)ref;
    guid_text(&di->guidProduct, t);
    say("  enum(W): product=%s name=\"%ls\"\n", t, di->tszProductName);
    if (IsEqualGUID(&di->guidProduct, &kExpected360)) g_product_ok = 1;
    if (di->dwSize == sizeof(DIDEVICEINSTANCEW)) {
        g_found = 1;
        g_found_instance = di->guidInstance;
    }
    return DIENUM_CONTINUE;
}

/* The two face buttons the user reported as swapped: instance 0 must be A and
 * instance 2 must be X, exactly like the hardware the game's table describes. */
static void check_button_names_a(IDirectInputDevice8A *dev)
{
    static const char *const kWant[4] = { "A", "B", "X", "Y" };
    int i;

    for (i = 0; i < 4; i++) {
        DIDEVICEOBJECTINSTANCEA obj;
        HRESULT hr;

        memset(&obj, 0, sizeof obj);
        obj.dwSize = sizeof obj;
        hr = IDirectInputDevice8_GetObjectInfo(dev, &obj,
                 DIDFT_PSHBUTTON | DIDFT_MAKEINSTANCE((DWORD)i), DIPH_BYID);
        CHECK(SUCCEEDED(hr));
        say("  button %d = \"%s\"\n", i + 1, obj.tszName);
        CHECK(strcmp(obj.tszName, kWant[i]) == 0);
    }
}

static void check_button_names_w(IDirectInputDevice8W *dev)
{
    static const WCHAR *const kWant[4] = { L"A", L"B", L"X", L"Y" };
    int i;

    for (i = 0; i < 4; i++) {
        DIDEVICEOBJECTINSTANCEW obj;

        memset(&obj, 0, sizeof obj);
        obj.dwSize = sizeof obj;
        CHECK(SUCCEEDED(IDirectInputDevice8_GetObjectInfo(dev, &obj,
                DIDFT_PSHBUTTON | DIDFT_MAKEINSTANCE((DWORD)i), DIPH_BYID)));
        CHECK(wcscmp(obj.tszName, kWant[i]) == 0);
    }
}

static void run_ansi(PFN_Create create, HINSTANCE inst)
{
    IDirectInput8A *di = NULL;
    IDirectInputDevice8A *dev = NULL;
    DIDEVICEINSTANCEA dvi;
    DIDEVICEOBJECTINSTANCEA obj;
    DIPROPGUIDANDPATH gp;
    DIDEVCAPS caps;
    DIDATAFORMAT fmt;
    DIJOYSTATE st;
    int i;

    say("-- ANSI interface --\n");

    CHECK(SUCCEEDED(create(inst, DIRECTINPUT_VERSION, &IID_IDirectInput8A,
                           (LPVOID *)&di, NULL)));
    if (!di) return;

    g_found = 0;
    g_product_ok = 0;
    CHECK(SUCCEEDED(IDirectInput8_EnumDevices(di, DI8DEVCLASS_GAMECTRL,
                                              on_device_a, NULL,
                                              DIEDFL_ATTACHEDONLY)));
    CHECK(g_found == 1);
    CHECK(g_product_ok == 1);

    CHECK(SUCCEEDED(IDirectInput8_CreateDevice(di, &g_found_instance, &dev, NULL)));
    if (!dev) { IDirectInput8_Release(di); return; }

    memset(&dvi, 0, sizeof dvi);
    dvi.dwSize = sizeof dvi;
    CHECK(SUCCEEDED(IDirectInputDevice8_GetDeviceInfo(dev, &dvi)));
    CHECK(dvi.dwSize == sizeof dvi);
    CHECK(IsEqualGUID(&dvi.guidProduct, &kExpected360));
    say("  info: product=\"%s\" instance=\"%s\"\n",
        dvi.tszProductName, dvi.tszInstanceName);

    memset(&caps, 0, sizeof caps);
    caps.dwSize = sizeof caps;
    CHECK(SUCCEEDED(IDirectInputDevice8_GetCapabilities(dev, &caps)));
    CHECK(caps.dwAxes == 5);
    CHECK(caps.dwButtons == 10);
    CHECK(caps.dwPOVs == 1);

    {
        DIPROPDWORD jid;
        memset(&jid, 0, sizeof jid);
        jid.diph.dwSize = sizeof jid;
        jid.diph.dwHow = DIPH_DEVICE;
        CHECK(SUCCEEDED(IDirectInputDevice8_GetProperty(dev, DIPROP_JOYSTICKID,
                                                        &jid.diph)));
        CHECK(jid.dwData == 0);   /* first pad is id 0, as real hardware is */
    }

    check_button_names_a(dev);

    memset(&obj, 0, sizeof obj);
    obj.dwSize = sizeof obj;
    CHECK(SUCCEEDED(IDirectInputDevice8_GetObjectInfo(dev, &obj,
              DIDFT_ABSAXIS | DIDFT_MAKEINSTANCE(2), DIPH_BYID)));
    CHECK(obj.dwOfs == 8);           /* lZ */

    memset(&gp, 0, sizeof gp);
    gp.diph.dwSize = sizeof gp;
    gp.diph.dwHow = DIPH_DEVICE;
    CHECK(SUCCEEDED(IDirectInputDevice8_GetProperty(dev, DIPROP_GUIDANDPATH,
                                                    &gp.diph)));
    say("  path: %ls\n", gp.wszPath);
    CHECK(wcsstr(gp.wszPath, L"HID#VID_045E&PID_028E") != NULL);

    memset(&fmt, 0, sizeof fmt);
    fmt.dwSize = sizeof fmt;
    CHECK(SUCCEEDED(IDirectInputDevice8_SetDataFormat(dev, &fmt)));
    CHECK(SUCCEEDED(IDirectInputDevice8_Acquire(dev)));

    memset(&st, 0, sizeof st);
    CHECK(SUCCEEDED(IDirectInputDevice8_GetDeviceState(dev, sizeof st, &st)));
    /* No pad on this host: the device must report the exact rest picture of a
     * wired 360 pad, never an error. */
    CHECK(st.lX == 32767);
    CHECK(st.lY == 32767);
    CHECK(st.lZ == 32767);
    CHECK(st.lRx == 32767);
    CHECK(st.lRy == 32767);
    CHECK(st.lRz == 0);
    CHECK(st.rgdwPOV[0] == 0xFFFFFFFFUL);
    for (i = 0; i < 32; i++) CHECK(st.rgbButtons[i] == 0);

    /* DIPROP_RANGE: the whole-device default, then a per-axis override that the
     * state path has to honour. */
    {
        DIPROPRANGE pr;

        memset(&pr, 0, sizeof pr);
        pr.diph.dwSize = sizeof pr;
        pr.diph.dwHow = DIPH_DEVICE;
        CHECK(SUCCEEDED(IDirectInputDevice8_GetProperty(dev, DIPROP_RANGE, &pr.diph)));
        CHECK(pr.lMin == 0);
        CHECK(pr.lMax == 65535);

        memset(&pr, 0, sizeof pr);
        pr.diph.dwSize = sizeof pr;
        pr.diph.dwHow = DIPH_BYOFFSET;
        pr.diph.dwObj = 8;              /* lZ */
        pr.lMin = -32767;
        pr.lMax = 32767;
        CHECK(SUCCEEDED(IDirectInputDevice8_SetProperty(dev, DIPROP_RANGE, &pr.diph)));

        memset(&pr, 0, sizeof pr);
        pr.diph.dwSize = sizeof pr;
        pr.diph.dwHow = DIPH_BYOFFSET;
        pr.diph.dwObj = 8;
        CHECK(SUCCEEDED(IDirectInputDevice8_GetProperty(dev, DIPROP_RANGE, &pr.diph)));
        CHECK(pr.lMin == -32767);
        CHECK(pr.lMax == 32767);

        memset(&st, 0, sizeof st);
        CHECK(SUCCEEDED(IDirectInputDevice8_GetDeviceState(dev, sizeof st, &st)));
        CHECK(st.lZ == 0);              /* centred, now in the new window */
        CHECK(st.lX == 32767);          /* other axes untouched */
    }

    IDirectInputDevice8_Release(dev);
    IDirectInput8_Release(di);
}

static void run_wide(PFN_Create create, HINSTANCE inst)
{
    IDirectInput8W *di = NULL;
    IDirectInputDevice8W *dev = NULL;
    DIDEVICEINSTANCEW dvi;

    say("-- wide interface --\n");

    CHECK(SUCCEEDED(create(inst, DIRECTINPUT_VERSION, &IID_IDirectInput8W,
                           (LPVOID *)&di, NULL)));
    if (!di) return;

    g_found = 0;
    g_product_ok = 0;
    CHECK(SUCCEEDED(IDirectInput8_EnumDevices(di, DI8DEVCLASS_GAMECTRL,
                                              on_device_w, NULL,
                                              DIEDFL_ATTACHEDONLY)));
    CHECK(g_found == 1);
    CHECK(g_product_ok == 1);

    CHECK(SUCCEEDED(IDirectInput8_CreateDevice(di, &g_found_instance, &dev, NULL)));
    if (!dev) { IDirectInput8_Release(di); return; }

    memset(&dvi, 0, sizeof dvi);
    dvi.dwSize = sizeof dvi;
    CHECK(SUCCEEDED(IDirectInputDevice8_GetDeviceInfo(dev, &dvi)));
    CHECK(IsEqualGUID(&dvi.guidProduct, &kExpected360));
    CHECK(wcscmp(dvi.tszProductName, L"Controller (XBOX 360 For Windows)") == 0);

    check_button_names_w(dev);

    IDirectInputDevice8_Release(dev);
    IDirectInput8_Release(di);
}

int main(void)
{
    HMODULE mod;
    PFN_Create create;
    HINSTANCE self = GetModuleHandleA(NULL);

    setvbuf(stdout, NULL, _IONBF, 0);
    g_report = fopen("harness_report.txt", "w");

    mod = LoadLibraryA("dinput8.dll");
    if (!mod) {
        say("FAIL: cannot load dinput8.dll (error %lu)\n",
            (unsigned long)GetLastError());
        say("RESULT: FAIL\n");
        return 2;
    }
    *(FARPROC *)&create = GetProcAddress(mod, "DirectInput8Create");
    if (!create) {
        say("FAIL: DirectInput8Create is not exported\n");
        say("RESULT: FAIL\n");
        return 2;
    }

    run_ansi(create, self);
    run_wide(create, self);

    say("\n%d passed, %d failed\n", g_pass, g_fail);
    say("RESULT: %s\n", g_fail ? "FAIL" : "PASS");
    if (g_report) fclose(g_report);
    return g_fail ? 1 : 0;
}
