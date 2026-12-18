/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when the Remote Desktop client uses H.264 and where it may load OpenH264 from
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <freerdp/client.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/codec/h264.h>
#include <freerdp/settings.h>
#include "client.h"
#include "openh264.h"

typedef struct NOTIFIED_STRING
{
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
} NOTIFIED_STRING;

typedef struct NOTIFIED_DLL
{
    ULONG Flags;
    const NOTIFIED_STRING *FullDllName;
    const NOTIFIED_STRING *BaseDllName;
    PVOID DllBase;
    ULONG SizeOfImage;
} NOTIFIED_DLL;

typedef VOID (NTAPI *DLL_NOTIFICATION)(ULONG reason, const NOTIFIED_DLL *data, PVOID context);
typedef LONG (NTAPI *REGISTER_DLL_NOTIFICATION)(ULONG flags, DLL_NOTIFICATION function, PVOID context, PVOID *cookie);
typedef LONG (NTAPI *UNREGISTER_DLL_NOTIFICATION)(PVOID cookie);

#define DLL_LOADED 1

static LONG OpenH264Loads;

static VOID NTAPI CountOpenH264(ULONG reason, const NOTIFIED_DLL *data, PVOID context)
{
    static const WCHAR name[] = L"openh264.dll";
    UNREFERENCED_PARAMETER(context);
    if (reason == DLL_LOADED && data->BaseDllName->Length == sizeof(name) - sizeof(WCHAR) &&
        !_wcsnicmp(data->BaseDllName->Buffer, name, ARRAYSIZE(name) - 1))
        InterlockedIncrement(&OpenH264Loads);
}

static rdpContext *ParseCommandLine(void)
{
    char *argv[] = { "rdpclient", "/v:localhost" };
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    int status;

    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
        return NULL;
    ok(RdpClientPrepareSettings(context->settings), "RdpClientPrepareSettings failed\n");
    status = freerdp_client_settings_parse_command_line(context->settings, ARRAYSIZE(argv), argv, FALSE);
    ok(status == 0, "freerdp_client_settings_parse_command_line returned %d\n", status);
    if (status == 0)
        return context;
    freerdp_client_context_free(context);
    return NULL;
}

static void CheckH264(rdpSettings *settings, BOOL expected, const char *when)
{
    ok(freerdp_settings_get_bool(settings, FreeRDP_GfxH264) == expected, "%s: GfxH264 is %d\n", when,
       freerdp_settings_get_bool(settings, FreeRDP_GfxH264));
    ok(freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444) == expected, "%s: GfxAVC444 is %d\n", when,
       freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444));
    ok(freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444v2) == expected, "%s: GfxAVC444v2 is %d\n", when,
       freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444v2));
}

static void TestPlantedLibrary(void)
{
    REGISTER_DLL_NOTIFICATION reg;
    UNREGISTER_DLL_NOTIFICATION unreg;
    WCHAR temp[MAX_PATH], folder[MAX_PATH], planted[MAX_PATH], system[MAX_PATH], other[MAX_PATH], saved[MAX_PATH];
    H264_CONTEXT *h264;
    PVOID cookie = NULL;
    LONG status;

    reg = (REGISTER_DLL_NOTIFICATION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification");
    unreg = (UNREGISTER_DLL_NOTIFICATION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrUnregisterDllNotification");
    ok(reg && unreg, "ntdll has no DLL notifications\n");
    if (!reg || !unreg)
        return;
    GetTempPathW(ARRAYSIZE(temp), temp);
    _snwprintf(folder, ARRAYSIZE(folder), L"%lsrdpclient-h264-%lu", temp, GetCurrentProcessId());
    _snwprintf(planted, ARRAYSIZE(planted), L"%ls\\openh264.dll", folder);
    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(other, ARRAYSIZE(other), L"%ls\\version.dll", system);
    GetCurrentDirectoryW(ARRAYSIZE(saved), saved);
    ok(CreateDirectoryW(folder, NULL), "CreateDirectory failed %lu\n", GetLastError());
    ok(CopyFileW(other, planted, FALSE), "Cannot plant openh264.dll: %lu\n", GetLastError());
    ok(SetCurrentDirectoryW(folder), "SetCurrentDirectory failed %lu\n", GetLastError());

    ok(RdpClientRestrictLibraries(), "RdpClientRestrictLibraries failed %lu\n", GetLastError());
    status = reg(0, CountOpenH264, NULL, &cookie);
    ok(status == 0, "LdrRegisterDllNotification returned 0x%lx\n", status);
    OpenH264Loads = 0;
    h264 = h264_context_new(FALSE);
    if (h264)
        h264_context_free(h264);
    ok(OpenH264Loads == 0, "openh264.dll was loaded %ld times from the current directory\n", OpenH264Loads);
    if (cookie)
        unreg(cookie);

    SetCurrentDirectoryW(saved);
    ok(DeleteFileW(planted), "DeleteFile failed %lu\n", GetLastError());
    ok(RemoveDirectoryW(folder), "RemoveDirectory failed %lu\n", GetLastError());
}

static void TestClientOption(void)
{
    WCHAR system[MAX_PATH], library[MAX_PATH];
    rdpContext *context;
    DWORD one = 1, disposition;
    HKEY key;
    LONG error;
    BOOL installed;

    context = ParseCommandLine();
    if (!context)
        return;
    ok(freerdp_settings_get_bool(context->settings, FreeRDP_GfxH264), "H.264 is not asked for before the client decides\n");
    ok(RdpClientCompleteSettings(context->settings), "RdpClientCompleteSettings failed\n");
    CheckH264(context->settings, OpenH264ClientEnabled() && GetModuleHandleW(L"openh264.dll") != NULL,
              "the option as it stands");
    freerdp_client_context_free(context);

    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL,
                            &key, &disposition);
    if (error == ERROR_ACCESS_DENIED)
    {
        skip("Cannot write %ls\n", OPENH264_CLIENT_KEY);
        return;
    }
    ok(error == ERROR_SUCCESS, "RegCreateKeyEx failed %ld\n", error);
    if (error)
        return;
    if (disposition != REG_CREATED_NEW_KEY)
    {
        skip("%ls already exists: the option is not changed\n", OPENH264_CLIENT_KEY);
        RegCloseKey(key);
        return;
    }

    ok(RegSetValueExW(key, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&one, sizeof(one)) == ERROR_SUCCESS,
       "RegSetValueEx failed\n");
    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(library, ARRAYSIZE(library), L"%ls\\rdpserver\\openh264.dll", system);
    installed = GetFileAttributesW(library) != INVALID_FILE_ATTRIBUTES;
    ok(OpenH264ClientEnabled() == installed, "OpenH264ClientEnabled is %d with the library %s\n",
       OpenH264ClientEnabled(), installed ? "installed" : "missing");
    context = ParseCommandLine();
    if (context)
    {
        ok(RdpClientCompleteSettings(context->settings), "RdpClientCompleteSettings failed\n");
        CheckH264(context->settings, installed, installed ? "the option on" : "the option on without the library");
        ok((GetModuleHandleW(L"openh264.dll") != NULL) == installed, "openh264.dll is %s\n",
           GetModuleHandleW(L"openh264.dll") ? "loaded" : "not loaded");
        freerdp_client_context_free(context);
    }
    if (!installed)
        skip("%ls is not installed: H.264 with the option on is not checked\n", library);

    RegDeleteValueW(key, OPENH264_VALUE);
    RegCloseKey(key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY);
}

START_TEST(ClientH264)
{
    TestPlantedLibrary();
    TestClientOption();
}
