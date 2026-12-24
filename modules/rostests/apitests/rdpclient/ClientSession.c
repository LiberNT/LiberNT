/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the session window settings of the Remote Desktop client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/settings.h>
#include <wf_event.h>
#include <wf_floatbar.h>
#include "client.h"

#define PRODUCT "Remote Desktop Connection"
#define BAR_ENABLED 0x01
#define BAR_PINNED 0x02
#define BAR_FULL_SCREEN 0x10

static rdpContext *Parse(const char *text, int argc, char **argv)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpFile *file = NULL;
    rdpContext *context;
    int status;

    if (text)
    {
        file = freerdp_client_rdp_file_new();
        ok(file && freerdp_client_parse_rdp_file_buffer(file, (const BYTE *)text, strlen(text)),
           "Cannot parse %s\n", text);
    }
    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
    {
        freerdp_client_rdp_file_free(file);
        return NULL;
    }
    ok(RdpClientPrepareSettings(context->settings), "RdpClientPrepareSettings failed\n");
    ok(RdpClientApplyFile(context->settings, file), "RdpClientApplyFile failed\n");
    freerdp_client_rdp_file_free(file);
    status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
    ok(status == 0, "%s: the command line returned %d\n", argv[argc - 1], status);
    ok(RdpClientCompleteSettings(context->settings), "%s: RdpClientCompleteSettings failed\n", argv[argc - 1]);
    if (status == 0)
        return context;
    freerdp_client_context_free(context);
    return NULL;
}

static void ExpectTitle(const char *file, int argc, char **argv, const char *expected)
{
    rdpContext *context = Parse(NULL, argc, argv);
    const char *title;

    if (!context)
        return;
    ok(RdpClientSetTitle(context->settings, file, PRODUCT), "RdpClientSetTitle failed\n");
    title = freerdp_settings_get_string(context->settings, FreeRDP_WindowTitle);
    ok(title && !strcmp(title, expected), "%s: the title is %s, not %s\n", argv[argc - 1], title ? title : "(none)",
       expected);
    freerdp_client_context_free(context);
}

static void TestTitle(void)
{
    char *host[] = { "rdpclient", "/v:alpha" };
    char *port[] = { "rdpclient", "/v:alpha:13390" };
    char *named[] = { "rdpclient", "/title:Named session", "/v:alpha" };

    ExpectTitle(NULL, ARRAYSIZE(host), host, "alpha - " PRODUCT);
    ExpectTitle(NULL, ARRAYSIZE(port), port, "alpha:13390 - " PRODUCT);
    ExpectTitle("C:\\Users\\tester\\Documents\\t2.rdp", ARRAYSIZE(port), port, "t2 - alpha:13390 - " PRODUCT);
    ExpectTitle("work.session.rdp", ARRAYSIZE(host), host, "work.session - alpha - " PRODUCT);
    ExpectTitle(NULL, ARRAYSIZE(named), named, "Named session");
}

static void ExpectBar(const char *text, BOOL fullScreen, BOOL pinned)
{
    char *argv[] = { "rdpclient", "/v:alpha" };
    rdpContext *context = Parse(text, ARRAYSIZE(argv), argv);
    UINT32 bar;

    if (!context)
        return;
    bar = freerdp_settings_get_uint32(context->settings, FreeRDP_Floatbar);
    ok(((bar & BAR_ENABLED) && (bar & BAR_FULL_SCREEN)) == fullScreen, "%s: the connection bar is 0x%x\n",
       text ? text : "no file", bar);
    if (fullScreen)
        ok(!!(bar & BAR_PINNED) == pinned, "%s: the connection bar is 0x%x\n", text ? text : "no file", bar);
    freerdp_client_context_free(context);
}

static void TestConnectionBar(void)
{
    ExpectBar(NULL, TRUE, TRUE);
    ExpectBar("full address:s:alpha\r\n", TRUE, TRUE);
    ExpectBar("displayconnectionbar:i:1\r\n", TRUE, TRUE);
    ExpectBar("displayconnectionbar:i:0\r\n", FALSE, FALSE);
    ExpectBar("pinconnectionbar:i:0\r\n", TRUE, FALSE);
    ExpectBar("displayconnectionbar:i:1\r\npinconnectionbar:i:1\r\n", TRUE, TRUE);
}

static void ExpectLabel(const char *text, int argc, char **argv, const WCHAR *expected)
{
    rdpContext *context = Parse(text, argc, argv);
    WCHAR *label;

    if (!context)
        return;
    ok(RdpClientSetTitle(context->settings, text ? "C:\\Users\\tester\\Documents\\t2.rdp" : NULL, PRODUCT),
       "RdpClientSetTitle failed\n");
    label = wf_floatbar_label(context->settings);
    ok(label && !wcscmp(label, expected), "%s: the connection bar shows %ls, not %ls\n", argv[argc - 1],
       label ? label : L"(none)", expected);
    free(label);
    freerdp_client_context_free(context);
}

static void TestBarLabel(void)
{
    char *host[] = { "rdpclient", "/v:alpha" };
    char *port[] = { "rdpclient", "/v:alpha:13390" };
    char *named[] = { "rdpclient", "/title:Named session", "/v:alpha" };
    char *file[] = { "rdpclient", "/bpp:32" };

    ExpectLabel(NULL, ARRAYSIZE(host), host, L"alpha");
    ExpectLabel(NULL, ARRAYSIZE(port), port, L"alpha");
    ExpectLabel(NULL, ARRAYSIZE(named), named, L"alpha");
    ExpectLabel("full address:s:192.168.0.50:13390\r\n", ARRAYSIZE(file), file, L"192.168.0.50");
}

static void ExpectSize(const char *text, int argc, char **argv, BOOL dynamic, BOOL smart)
{
    rdpContext *context = Parse(text, argc, argv);

    if (!context)
        return;
    ok(freerdp_settings_get_bool(context->settings, FreeRDP_DynamicResolutionUpdate) == dynamic,
       "%s %s: DynamicResolutionUpdate is %d\n", text ? text : "", argv[argc - 1],
       freerdp_settings_get_bool(context->settings, FreeRDP_DynamicResolutionUpdate));
    ok(freerdp_settings_get_bool(context->settings, FreeRDP_SmartSizing) == smart, "%s %s: SmartSizing is %d\n",
       text ? text : "", argv[argc - 1], freerdp_settings_get_bool(context->settings, FreeRDP_SmartSizing));
    freerdp_client_context_free(context);
}

static void TestSize(void)
{
    char *host[] = { "rdpclient", "/v:alpha" };
    char *fixed[] = { "rdpclient", "/v:alpha", "-dynamic-resolution" };
    char *smart[] = { "rdpclient", "/v:alpha", "/smart-sizing" };

    ExpectSize(NULL, ARRAYSIZE(host), host, TRUE, FALSE);
    ExpectSize(NULL, ARRAYSIZE(fixed), fixed, FALSE, FALSE);
    ExpectSize(NULL, ARRAYSIZE(smart), smart, FALSE, TRUE);
    ExpectSize("dynamic resolution:i:1\r\n", ARRAYSIZE(host), host, TRUE, FALSE);
    ExpectSize("dynamic resolution:i:0\r\n", ARRAYSIZE(host), host, FALSE, FALSE);
    ExpectSize("smart sizing:i:1\r\n", ARRAYSIZE(host), host, FALSE, TRUE);
}

static void TestKeyboard(void)
{
    char *argv[] = { "rdpclient", "/v:alpha" };
    rdpContext *context = Parse(NULL, ARRAYSIZE(argv), argv);

    ok(context && freerdp_settings_get_uint32(context->settings, FreeRDP_KeyboardHook) == 2, "KeyboardHook is %u\n",
       context ? freerdp_settings_get_uint32(context->settings, FreeRDP_KeyboardHook) : 0);
    freerdp_client_context_free(context);
    ok(!wf_event_grabs_keyboard(0, FALSE), "Local key combinations go to the remote computer in a window\n");
    ok(!wf_event_grabs_keyboard(0, TRUE), "Local key combinations go to the remote computer in full screen\n");
    ok(wf_event_grabs_keyboard(1, FALSE), "Remote key combinations stay local in a window\n");
    ok(wf_event_grabs_keyboard(1, TRUE), "Remote key combinations stay local in full screen\n");
    ok(!wf_event_grabs_keyboard(2, FALSE), "Full screen key combinations go to the remote computer in a window\n");
    ok(wf_event_grabs_keyboard(2, TRUE), "Full screen key combinations stay local in full screen\n");
}

static BOOL KeyMenu;

static LRESULT CALLBACK SessionProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_KEYMENU)
    {
        KeyMenu = TRUE;
        return 0;
    }
    if (message == WM_SYSKEYDOWN || message == WM_SYSKEYUP || message == WM_SYSCHAR)
        return wf_event_proc(hwnd, message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void ExpectKeyMenu(HWND hwnd, WCHAR character, BOOL expected)
{
    KeyMenu = FALSE;
    SendMessageW(hwnd, WM_SYSCHAR, character, 0x20000001 | (MapVirtualKeyW(VkKeyScanW(character) & 0xFF, MAPVK_VK_TO_VSC) << 16));
    ok(KeyMenu == expected, "Alt+%lc %s the window menu\n", character, KeyMenu ? "opens" : "does not open");
}

static void TestAltSpace(void)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    WNDCLASSW windowClass = { 0 };
    rdpContext *context;
    HWND hwnd;

    RdpClientEntry(&entryPoints);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
        return;
    ok(freerdp_settings_set_uint32(context->settings, FreeRDP_KeyboardHook, KEYBOARD_HOOK_FULLSCREEN_ONLY),
       "Cannot set the keyboard hook\n");
    windowClass.lpfnWndProc = SessionProc;
    windowClass.hInstance = GetModuleHandleW(NULL);
    windowClass.lpszClassName = L"RdpClientSessionTest";
    RegisterClassW(&windowClass);
    hwnd = CreateWindowW(windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                         windowClass.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (hwnd)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)context);
        ExpectKeyMenu(hwnd, L' ', TRUE);
        ExpectKeyMenu(hwnd, L'x', FALSE);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        DestroyWindow(hwnd);
    }
    UnregisterClassW(windowClass.lpszClassName, windowClass.hInstance);
    freerdp_client_context_free(context);
}

static void TestCtrlAlt(void)
{
    ok(!wf_event_ctrl_alt_down(), "Ctrl+Alt is down before any key\n");
    wf_event_track_key(VK_LCONTROL, 0x1D, TRUE);
    ok(!wf_event_ctrl_alt_down(), "Ctrl alone is Ctrl+Alt\n");
    ok(wf_event_track_key(VK_LMENU, 0x38, TRUE) == FALSE, "Alt was already down\n");
    ok(wf_event_ctrl_alt_down(), "Left Ctrl+Alt is not Ctrl+Alt\n");
    ok(wf_event_track_key(VK_LMENU, 0x38, TRUE) == TRUE, "A held Alt is not a repeat\n");
    wf_event_track_key(VK_LMENU, 0x38, FALSE);
    ok(!wf_event_ctrl_alt_down(), "Ctrl+Alt is still down after Alt was released\n");
    wf_event_track_key(VK_RMENU, 0x38, TRUE);
    ok(wf_event_ctrl_alt_down(), "Left Ctrl with right Alt is not Ctrl+Alt\n");
    wf_event_track_key(VK_LCONTROL, 0x1D, FALSE);
    ok(!wf_event_ctrl_alt_down(), "Right Alt alone is Ctrl+Alt\n");
    wf_event_track_key(VK_RCONTROL, 0x1D, TRUE);
    ok(wf_event_ctrl_alt_down(), "Right Ctrl+Alt is not Ctrl+Alt\n");
    wf_event_track_key(VK_RCONTROL, 0x1D, FALSE);
    wf_event_track_key(VK_RMENU, 0x38, FALSE);
    wf_event_track_key('W', 0x11, TRUE);
    wf_event_track_key('E', 0x12, TRUE);
    ok(!wf_event_ctrl_alt_down(), "W and E are Ctrl+Alt\n");
    wf_event_track_key('W', 0x11, FALSE);
    wf_event_track_key('E', 0x12, FALSE);
}

static void ExpectKeySync(const BYTE *keyState, UINT downIndex, UINT32 toggles)
{
    static const UINT8 Codes[] = { 0x0F, 0x2A, 0x36, 0x1D, 0x1D, 0x0F, 0x38, 0x0F, 0x38, 0x0F };
    static const UINT16 Extended[] = { 0, 0, 0, 0, KBD_FLAGS_EXTENDED, 0, 0, 0, KBD_FLAGS_EXTENDED, 0 };
    wfKeySync events[ARRAYSIZE(Codes) + 1];
    UINT32 toggleFlags = 0xFFFF;
    size_t count;

    memset(events, 0xCC, sizeof(events));
    count = wf_event_key_sync(keyState, events, ARRAYSIZE(events), &toggleFlags);
    ok(count == ARRAYSIZE(Codes), "The key sync has %Iu events\n", count);
    ok(toggleFlags == toggles, "The toggle flags are 0x%x, expected 0x%x\n", toggleFlags, toggles);
    for (UINT i = 0; i < ARRAYSIZE(Codes) && i < count; i++)
    {
        UINT16 flags = Extended[i] | (i == downIndex ? 0 : KBD_FLAGS_RELEASE);
        ok(events[i].code == Codes[i] && events[i].flags == flags, "Event %u is 0x%x with flags 0x%x, expected 0x%x with 0x%x\n",
           i, events[i].code, events[i].flags, Codes[i], flags);
    }
    ok(events[ARRAYSIZE(Codes)].code == 0xCC, "The key sync wrote past its events\n");
}

static void TestKeySync(void)
{
    BYTE keyState[256] = { 0 };
    wfKeySync event;
    UINT32 toggleFlags;

    ExpectKeySync(keyState, ~0u, 0);
    keyState[VK_MENU] = keyState[VK_LMENU] = 0x80;
    ExpectKeySync(keyState, 6, 0);
    keyState[VK_MENU] = keyState[VK_LMENU] = 0;
    keyState[VK_CONTROL] = keyState[VK_RCONTROL] = 0x80;
    ExpectKeySync(keyState, 4, 0);
    keyState[VK_CONTROL] = keyState[VK_RCONTROL] = 0;
    keyState[VK_RMENU] = 0x80;
    ExpectKeySync(keyState, 8, 0);
    keyState[VK_RMENU] = 0;
    keyState[VK_NUMLOCK] = 0x80;
    ExpectKeySync(keyState, ~0u, 0);
    keyState[VK_NUMLOCK] = 0x01;
    keyState[VK_CAPITAL] = 0x81;
    keyState[VK_SCROLL] = 0x01;
    keyState[VK_KANA] = 0x01;
    ExpectKeySync(keyState, ~0u, KBD_SYNC_NUM_LOCK | KBD_SYNC_CAPS_LOCK | KBD_SYNC_SCROLL_LOCK | KBD_SYNC_KANA_LOCK);
    memset(&event, 0xCC, sizeof(event));
    ok(wf_event_key_sync(keyState, &event, 0, &toggleFlags) == 10 && event.code == 0xCC,
       "The key sync wrote into an empty buffer\n");
}

START_TEST(ClientSession)
{
    TestTitle();
    TestConnectionBar();
    TestBarLabel();
    TestSize();
    TestKeyboard();
    TestCtrlAlt();
    TestAltSpace();
    TestKeySync();
}
