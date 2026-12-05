/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test class and device properties, interface key deletion, published INF names and the text log
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devguid.h>
#include <devpkey.h>
#include <ntddstor.h>

#ifndef LOGTOKEN_SETUPAPI_APPLOG
#define LOGTOKEN_UNSPECIFIED 0
#define LOGTOKEN_NO_LOG 1
#define LOGTOKEN_SETUPAPI_APPLOG 2
#endif
#ifndef DICLASSPROP_INSTALLER
#define DICLASSPROP_INSTALLER 1
#define DICLASSPROP_INTERFACE 2
#endif
#ifndef TXTLOG_ERROR
#define TXTLOG_ERROR 1
#define TXTLOG_APPLICATION 0x00800000
#endif

DEFINE_DEVPROPKEY(DEVPKEY_LiberNT_Test, 0x9c1b0e5a, 0x6d3f, 0x4e21, 0xa8, 0x47, 0x2b, 0x19, 0x6c, 0xd0, 0x33, 0x5e, 2);

static void
TestClassProperties(void)
{
    WCHAR Name[256];
    DEVPROPKEY Keys[64];
    DEVPROPTYPE Type;
    DWORD Size = 0, Count = 0, Value = 0x12345678, Read = 0, i;
    BOOL Ret, Found = FALSE;

    Ret = SetupDiGetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_DeviceClass_Name, &Type, NULL, 0, &Size, DICLASSPROP_INSTALLER);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "size query: %d, %lu\n", Ret, GetLastError());
    ok(Size > sizeof(WCHAR) && Type == DEVPROP_TYPE_STRING, "size query: %lu bytes, type %#lx\n", Size, Type);
    Ret = SetupDiGetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_DeviceClass_Name, &Type, (PBYTE)Name, sizeof(Name), &Size, DICLASSPROP_INSTALLER);
    ok(Ret && Name[0], "class name: %d, %lu\n", Ret, GetLastError());
    Ret = SetupDiGetClassPropertyExW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_DeviceClass_Name, &Type, (PBYTE)Name, sizeof(Name), &Size, DICLASSPROP_INSTALLER, NULL, NULL);
    ok(Ret, "SetupDiGetClassPropertyExW: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetupDiGetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_DeviceClass_Name, &Type, (PBYTE)Name, sizeof(Name), &Size, 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_FLAGS, "flags 0: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetupDiGetClassPropertyExW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_DeviceClass_Name, &Type, (PBYTE)Name, sizeof(Name), &Size, DICLASSPROP_INSTALLER, NULL, (PVOID)1);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "reserved: %d, %lu\n", Ret, GetLastError());

    Ret = SetupDiGetClassPropertyKeys(&GUID_DEVCLASS_DISPLAY, NULL, 0, &Count, DICLASSPROP_INSTALLER);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Count > 0, "keys size query: %d, %lu, %lu\n", Ret, GetLastError(), Count);
    Ret = SetupDiGetClassPropertyKeys(&GUID_DEVCLASS_DISPLAY, Keys, ARRAYSIZE(Keys), &Count, DICLASSPROP_INSTALLER);
    ok(Ret, "SetupDiGetClassPropertyKeys: %lu\n", GetLastError());
    for (i = 0; Ret && i < Count; i++)
        if (!memcmp(&Keys[i], &DEVPKEY_DeviceClass_Name, sizeof(DEVPROPKEY))) Found = TRUE;
    ok(Found, "DEVPKEY_DeviceClass_Name is not among the %lu class keys\n", Count);

    Ret = SetupDiSetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_UINT32, (PBYTE)&Value, sizeof(Value), DICLASSPROP_INSTALLER);
    if (!Ret && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("setting a class property needs administrator rights\n");
        return;
    }
    ok(Ret, "SetupDiSetClassPropertyW: %lu\n", GetLastError());
    Ret = SetupDiGetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_LiberNT_Test, &Type, (PBYTE)&Read, sizeof(Read), &Size, DICLASSPROP_INSTALLER);
    ok(Ret && Read == Value && Type == DEVPROP_TYPE_UINT32 && Size == sizeof(Read), "custom property: %d %#lx %#lx %lu\n", Ret, Read, Type, Size);
    ok(SetupDiSetClassPropertyExW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_EMPTY, NULL, 0, DICLASSPROP_INSTALLER, NULL, NULL),
       "deleting the custom property failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetupDiGetClassPropertyW(&GUID_DEVCLASS_DISPLAY, &DEVPKEY_LiberNT_Test, &Type, (PBYTE)&Read, sizeof(Read), &Size, DICLASSPROP_INSTALLER);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "deleted property: %d, %lu\n", Ret, GetLastError());
}

static void
TestDevNodeProperty(void)
{
    DEVINST Root;
    DEVPROPTYPE Type;
    DWORD Value = 0xabcdef01, Read = 0;
    ULONG Size;
    CONFIGRET cr;

    ok(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "CM_Locate_DevNodeW failed\n");
    cr = CM_Set_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_UINT32, (PBYTE)&Value, sizeof(Value), 0);
    if (cr == CR_ACCESS_DENIED)
    {
        skip("setting a devnode property needs administrator rights\n");
        return;
    }
    ok(cr == CR_SUCCESS, "CM_Set_DevNode_PropertyW: %lu\n", cr);
    Size = sizeof(Read);
    cr = CM_Get_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, &Type, (PBYTE)&Read, &Size, 0);
    ok(cr == CR_SUCCESS && Read == Value && Type == DEVPROP_TYPE_UINT32, "read back: %lu %#lx %#lx\n", cr, Read, Type);
    ok(CM_Set_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_EMPTY, NULL, 0, 0) == CR_SUCCESS, "deleting failed\n");
    Size = sizeof(Read);
    cr = CM_Get_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, &Type, (PBYTE)&Read, &Size, 0);
    ok(cr == CR_NO_SUCH_VALUE, "deleted property: %lu\n", cr);
    cr = CM_Set_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_UINT32, (PBYTE)&Value, sizeof(Value), 1);
    ok(cr == CR_INVALID_FLAG, "flag 1: %lu\n", cr);
    cr = CM_Set_DevNode_PropertyW(Root, &DEVPKEY_LiberNT_Test, DEVPROP_TYPE_UINT32, NULL, sizeof(Value), 0);
    ok(cr == CR_INVALID_POINTER, "NULL buffer: %lu\n", cr);
    cr = CM_Set_DevNode_PropertyW(Root, &DEVPKEY_Device_InstanceId, DEVPROP_TYPE_STRING, (PBYTE)L"X", sizeof(L"X"), 0);
    ok(cr == CR_ACCESS_DENIED, "instance ID: %lu\n", cr);
}

static void
TestInterfaceKey(void)
{
    WCHAR List[4096];
    HKEY Key;
    CONFIGRET cr;

    if (CM_Get_Device_Interface_ListW((GUID *)&GUID_DEVINTERFACE_VOLUME, NULL, List, ARRAYSIZE(List), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !List[0])
    {
        skip("no volume interface\n");
        return;
    }
    cr = CM_Open_Device_Interface_KeyW(List, KEY_ALL_ACCESS, RegDisposition_OpenAlways, &Key, 0);
    if (cr != CR_SUCCESS)
    {
        skip("opening the interface key failed: %lu\n", cr);
        return;
    }
    RegCloseKey(Key);
    cr = CM_Delete_Device_Interface_KeyW(List, 0);
    ok(cr == CR_SUCCESS, "CM_Delete_Device_Interface_KeyW: %lu\n", cr);
    cr = CM_Open_Device_Interface_KeyW(List, KEY_READ, RegDisposition_OpenExisting, &Key, 0);
    ok(cr == CR_NO_SUCH_REGISTRY_KEY, "the deleted key still opens: %lu\n", cr);
    if (cr == CR_SUCCESS)
        RegCloseKey(Key);
    cr = CM_Delete_Device_Interface_KeyW(List, 0);
    ok(cr == CR_NO_SUCH_REGISTRY_KEY, "deleting twice: %lu\n", cr);
    cr = CM_Delete_Device_Interface_KeyW(List, 1);
    ok(cr == CR_INVALID_FLAG, "flag 1: %lu\n", cr);
    cr = CM_Delete_Device_Interface_KeyW(L"\\\\?\\LiberNT#NoSuch#Interface#{00000000-0000-0000-0000-000000000000}", 0);
    ok(cr == CR_NO_SUCH_DEVICE_INTERFACE, "unknown interface: %lu\n", cr);
}

static void
TestForwards(void)
{
    static const char *Names[] = { "CM_Delete_Device_Interface_KeyW", "CM_Delete_Device_Interface_Key_ExA", "CM_Open_Device_Interface_KeyW" };
    HMODULE Setupapi = GetModuleHandleW(L"setupapi.dll"), Cfgmgr32 = LoadLibraryW(L"cfgmgr32.dll");
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        ok(GetProcAddress(Setupapi, Names[i]) && GetProcAddress(Setupapi, Names[i]) == GetProcAddress(Cfgmgr32, Names[i]),
           "%s is not cfgmgr32's\n", Names[i]);
}

static void
TestPublishedName(void)
{
    WCHAR Inf[MAX_PATH], Result[MAX_PATH];
    DWORD Size = 0;
    BOOL Ret;

    GetSystemWindowsDirectoryW(Inf, MAX_PATH);
    lstrcatW(Inf, L"\\inf\\machine.inf");
    SetLastError(0xdeadbeef);
    Ret = SetupGetInfPublishedNameW(Inf, NULL, 0, &Size);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER && Size == sizeof("machine.inf"), "size query: %d, %lu, %lu\n", Ret, GetLastError(), Size);
    SetLastError(0xdeadbeef);
    Ret = SetupGetInfPublishedNameW(Inf, Result, 4, &Size);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == sizeof("machine.inf"), "short buffer: %d, %lu, %lu\n", Ret, GetLastError(), Size);
    Ret = SetupGetInfPublishedNameW(Inf, Result, ARRAYSIZE(Result), &Size);
    ok(Ret && !lstrcmpiW(Result, L"machine.inf"), "an INF of the INF directory: %d %ls\n", Ret, Ret ? Result : L"");
    SetLastError(0xdeadbeef);
    Ret = SetupGetInfPublishedNameW(L"C:\\LiberNTNoSuch\\nosuch.inf", Result, ARRAYSIZE(Result), &Size);
    ok(!Ret && GetLastError() == ERROR_PATH_NOT_FOUND, "missing directory: %d, %lu\n", Ret, GetLastError());
}

static void
TestLogToken(void)
{
    WCHAR Path[MAX_PATH];
    CHAR Buffer[65536];
    HANDLE File;
    DWORD Read = 0;

    ok(SetupGetThreadLogToken() == LOGTOKEN_UNSPECIFIED, "default token %I64u\n", SetupGetThreadLogToken());
    SetupSetThreadLogToken(LOGTOKEN_NO_LOG);
    ok(SetupGetThreadLogToken() == LOGTOKEN_NO_LOG, "token after setting it %I64u\n", SetupGetThreadLogToken());
    SetupSetThreadLogToken(LOGTOKEN_UNSPECIFIED);
    ok(SetupGetThreadLogToken() == LOGTOKEN_UNSPECIFIED, "token after resetting it %I64u\n", SetupGetThreadLogToken());

    SetupWriteTextLog(LOGTOKEN_SETUPAPI_APPLOG, TXTLOG_APPLICATION, TXTLOG_ERROR, "LiberNT text log %s %d", "marker", 4242);
    GetSystemWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\inf\\setupapi.app.log");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        skip("setupapi.app.log does not exist: %lu\n", GetLastError());
    else
    {
        LARGE_INTEGER Length;

        GetFileSizeEx(File, &Length);
        if (Length.QuadPart > (LONGLONG)sizeof(Buffer) - 1)
            SetFilePointer(File, -(LONG)(sizeof(Buffer) - 1), NULL, FILE_END);
        ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL);
        Buffer[Read] = 0;
        ok(strstr(Buffer, "LiberNT text log marker 4242") != NULL, "the message is not in setupapi.app.log\n");
        CloseHandle(File);
    }
}

static void
TestDriverSearch(void)
{
    HDEVINFO Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DRVINFO_DATA_A Driver = { sizeof(Driver) };
    SP_DRVINSTALL_PARAMS Params = { sizeof(Params) };
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = SetupDiCancelDriverInfoSearch(Set);
    ok(!Ret && GetLastError() == ERROR_INVALID_HANDLE, "no search running: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetupDiCancelDriverInfoSearch(INVALID_HANDLE_VALUE);
    ok(!Ret && GetLastError() == ERROR_INVALID_HANDLE, "invalid set: %d, %lu\n", Ret, GetLastError());

    SetLastError(0xdeadbeef);
    Ret = SetupDiGetDriverInstallParamsA(Set, NULL, &Driver, &Params);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "no driver type: %d, %lu\n", Ret, GetLastError());
    Driver.cbSize = 1;
    SetLastError(0xdeadbeef);
    Ret = SetupDiGetDriverInstallParamsA(Set, NULL, &Driver, &Params);
    ok(!Ret && GetLastError() == ERROR_INVALID_USER_BUFFER, "bad size: %d, %lu\n", Ret, GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(ClassPropertyAndLog)
{
    TestClassProperties();
    TestDevNodeProperty();
    TestInterfaceKey();
    TestForwards();
    TestPublishedName();
    TestLogToken();
    TestDriverSearch();
}
