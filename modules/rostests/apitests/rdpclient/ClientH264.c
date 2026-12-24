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

static BOOL SaveServerValue(HKEY *server, DWORD *value, BOOL *present)
{
    DWORD size = sizeof(*value), type;
    LONG error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPENH264_PARAMETERS_KEY, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                                 NULL, server, NULL);
    if (error == ERROR_ACCESS_DENIED)
    {
        skip("Cannot write %ls\n", OPENH264_PARAMETERS_KEY);
        return FALSE;
    }
    ok(error == ERROR_SUCCESS, "RegCreateKeyEx failed %ld\n", error);
    if (error)
        return FALSE;
    *present = !RegQueryValueExW(*server, OPENH264_VALUE, NULL, &type, (BYTE *)value, &size) && type == REG_DWORD;
    return TRUE;
}

static void RestoreServerValue(HKEY server, DWORD value, BOOL present)
{
    if (present)
        RegSetValueExW(server, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    else
        RegDeleteValueW(server, OPENH264_VALUE);
    RegCloseKey(server);
}

static BOOL CreateClientKey(HKEY *client)
{
    DWORD disposition;
    LONG error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY, 0, NULL, REG_OPTION_VOLATILE,
                                 KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, client, &disposition);
    ok(error == ERROR_SUCCESS, "RegCreateKeyEx failed %ld\n", error);
    if (error)
        return FALSE;
    if (disposition != REG_CREATED_NEW_KEY)
    {
        skip("%ls already exists: the client option is not changed\n", OPENH264_CLIENT_KEY);
        RegCloseKey(*client);
        return FALSE;
    }
    return TRUE;
}

static DWORD ClientValue(HKEY client)
{
    DWORD value = 0, size = sizeof(value), type;
    if (RegQueryValueExW(client, OPENH264_VALUE, NULL, &type, (BYTE *)&value, &size) || type != REG_DWORD)
        return MAXDWORD;
    return value;
}

static void TestClientRemoveKeepsServerLibrary(void)
{
    WCHAR system[MAX_PATH], library[MAX_PATH], saved[MAX_PATH];
    DWORD value = 0, one = 1, written;
    BOOL present, moved;
    HKEY server, client;
    HANDLE file;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(library, ARRAYSIZE(library), L"%ls\\rdpserver\\openh264.dll", system);
    _snwprintf(saved, ARRAYSIZE(saved), L"%ls.test-saved", library);
    if (!SaveServerValue(&server, &value, &present))
        return;
    if (!CreateClientKey(&client))
    {
        RestoreServerValue(server, value, present);
        return;
    }
    moved = MoveFileExW(library, saved, MOVEFILE_REPLACE_EXISTING);
    ok(moved || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND,
       "Cannot move %ls aside: %lu\n", library, GetLastError());
    file = CreateFileW(library, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        skip("Cannot create %ls: %lu\n", library, GetLastError());
    else
    {
        ok(WriteFile(file, "x", 1, &written, NULL), "WriteFile failed %lu\n", GetLastError());
        CloseHandle(file);
        ok(RegSetValueExW(client, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&one, sizeof(one)) == ERROR_SUCCESS,
           "RegSetValueEx failed\n");
        ok(RegSetValueExW(server, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&one, sizeof(one)) == ERROR_SUCCESS,
           "RegSetValueEx failed\n");
        ok(OpenH264ClientRemove() == ERROR_SUCCESS, "OpenH264ClientRemove failed\n");
        ok(ClientValue(client) == 0, "The client option is %lu\n", ClientValue(client));
        ok(GetFileAttributesW(library) != INVALID_FILE_ATTRIBUTES, "The library was removed while the server uses it\n");
        ok(!OpenH264ClientEnabled(), "The client still uses OpenH264\n");
        ok(OpenH264Enabled(), "The server no longer uses OpenH264\n");
        RegDeleteValueW(server, OPENH264_VALUE);
        ok(OpenH264ClientRemove() == ERROR_SUCCESS, "OpenH264ClientRemove failed\n");
        ok(GetFileAttributesW(library) == INVALID_FILE_ATTRIBUTES, "The library was kept with no user\n");
        DeleteFileW(library);
    }
    RegCloseKey(client);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY);
    RestoreServerValue(server, value, present);
    if (moved)
        ok(MoveFileExW(saved, library, 0), "Cannot put %ls back: %lu\n", library, GetLastError());
}

static void TestClientInstallKeepsLibrary(void)
{
    WCHAR system[MAX_PATH], library[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    HMODULE module = OpenH264Load();
    DWORD error;
    HKEY client;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(library, ARRAYSIZE(library), L"%ls\\rdpserver\\openh264.dll", system);
    if (!module)
    {
        skip("%ls is not Cisco's OpenH264: the installed library is not checked\n", library);
        return;
    }
    if (!CreateClientKey(&client))
        return;
    ok(GetFileAttributesExW(library, GetFileExInfoStandard, &before), "GetFileAttributesEx failed %lu\n", GetLastError());
    error = OpenH264ClientInstall();
    ok(error == ERROR_SUCCESS, "OpenH264ClientInstall failed %lu with the library loaded\n", error);
    ok(ClientValue(client) == 1, "The client option is %lu\n", ClientValue(client));
    ok(OpenH264ClientEnabled(), "The client does not use OpenH264\n");
    ok(GetFileAttributesExW(library, GetFileExInfoStandard, &after), "GetFileAttributesEx failed %lu\n", GetLastError());
    ok(!memcmp(&before.ftLastWriteTime, &after.ftLastWriteTime, sizeof(FILETIME)), "The library was written again\n");
    RegCloseKey(client);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY);
}

static void TestAdmin(void)
{
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    TOKEN_GROUPS *groups;
    PSID admins = NULL;
    HANDLE token;
    DWORD size = 0, i;
    BOOL expected = FALSE;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token), "OpenProcessToken failed: %lu\n", GetLastError());
    ok(AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                &admins),
       "AllocateAndInitializeSid failed: %lu\n", GetLastError());
    GetTokenInformation(token, TokenGroups, NULL, 0, &size);
    groups = malloc(size);
    ok(groups && GetTokenInformation(token, TokenGroups, groups, size, &size), "TokenGroups failed: %lu\n",
       GetLastError());
    for (i = 0; groups && admins && i < groups->GroupCount; ++i)
    {
        if (EqualSid(groups->Groups[i].Sid, admins) && (groups->Groups[i].Attributes & SE_GROUP_ENABLED) &&
            !(groups->Groups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY))
            expected = TRUE;
    }
    ok(RdpClientIsAdmin() == expected, "RdpClientIsAdmin returned %d, the token says %d\n", RdpClientIsAdmin(),
       expected);
    free(groups);
    FreeSid(admins);
    CloseHandle(token);
}

START_TEST(ClientH264)
{
    TestAdmin();
    TestPlantedLibrary();
    TestClientOption();
    TestClientRemoveKeepsServerLibrary();
    TestClientInstallKeepsLibrary();
}
