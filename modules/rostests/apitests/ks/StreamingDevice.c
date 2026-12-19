/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation of software devices by the routines for rundll32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

#define DEVICE L"{6f1d2c50-0a59-4e71-b247-1c8d935ea064}"
#define INTERFACE_CLASS L"{6f1d2c51-0a59-4e71-b247-1c8d935ea064}"
#define LINE(Reference) DEVICE L"," Reference L"," INTERFACE_CLASS

typedef LONG_PTR (WINAPI *DEVICE_ROUTINE_W)(HWND, HINSTANCE, PWSTR, INT);
typedef LONG_PTR (WINAPI *DEVICE_ROUTINE_A)(HWND, HINSTANCE, PSTR, INT);
typedef DWORD (WINAPI *CLASS_INSTALLER)(DI_FUNCTION, HDEVINFO, PSP_DEVINFO_DATA);
typedef DWORD (WINAPI *CO_INSTALLER)(DI_FUNCTION, HDEVINFO, PSP_DEVINFO_DATA, PCOINSTALLER_CONTEXT_DATA);

static const GUID StreamInterface = { 0x6f1d2c51, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID MediaClass = { 0x4d36e96c, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
static WCHAR Names[2048];

/* The interfaces that are there, and the end of the name of the first one */
#define CheckInterfaces(Count, Reference) CheckInterfaces_(__LINE__, Count, Reference)
static void CheckInterfaces_(unsigned Line, ULONG Expected, PCWSTR Reference)
{
    ULONG Count = 0;
    CONFIGRET Result;
    PCWSTR Name, End;

    ZeroMemory(Names, sizeof(Names));
    Result = CM_Get_Device_Interface_ListW((LPGUID)&StreamInterface, NULL, Names, _countof(Names), CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    ok_(__FILE__, Line)(Result == CR_SUCCESS, "result 0x%lx\n", Result);
    for (Name = Names; *Name != UNICODE_NULL; Name += wcslen(Name) + 1)
        Count++;
    ok_(__FILE__, Line)(Count == Expected, "%lu interfaces, expected %lu\n", Count, Expected);
    if (Reference == NULL || Count == 0)
        return;
    End = wcsrchr(Names, L'\\');
    ok_(__FILE__, Line)(End != NULL && _wcsnicmp(End + 1, DEVICE L"&", _countof(DEVICE)) == 0 && _wcsicmp(End + 1 + _countof(DEVICE), Reference) == 0,
                        "the interface is %ls, expected %ls\n", Names, Reference);
}

static void Run(DEVICE_ROUTINE_W Routine, PCWSTR Line)
{
    WCHAR Copy[600];

    lstrcpynW(Copy, Line, _countof(Copy));
    Routine(NULL, GetModuleHandleW(NULL), Copy, SW_HIDE);
}

static void TestLines(DEVICE_ROUTINE_W Setup, DEVICE_ROUTINE_W Remove)
{
    CheckInterfaces(0, NULL);
    Run(Setup, L"");
    Run(Setup, DEVICE);
    Run(Setup, DEVICE L",one");
    Run(Setup, DEVICE L",one,nonsense");
    Run(Setup, L"nonsense,one," INTERFACE_CLASS);
    Run(Setup, L" " DEVICE L" , one , " INTERFACE_CLASS);
    CheckInterfaces(0, NULL);

    Run(Setup, LINE(L"one"));
    CheckInterfaces(1, L"one");
    Run(Setup, LINE(L"one"));
    CheckInterfaces(1, L"one");
    Run(Remove, LINE(L"two"));
    CheckInterfaces(1, L"one");
    Run(Remove, LINE(L"one"));
    CheckInterfaces(0, NULL);
    Run(Remove, LINE(L"one"));
    CheckInterfaces(0, NULL);

    Run(Setup, L"\"" DEVICE L"\",\"three\",\"" INTERFACE_CLASS L"\"");
    CheckInterfaces(1, L"three");
    Run(Remove, L"\"" DEVICE L"\",\"three\",\"" INTERFACE_CLASS L"\"");
    CheckInterfaces(0, NULL);
}

/* The section of an installation file fills the key of the interface, which goes away with it */
static void TestSection(DEVICE_ROUTINE_W Setup, DEVICE_ROUTINE_W Remove)
{
    static const CHAR Text[] = "[Version]\r\nSignature=\"$Windows NT$\"\r\n[Link.Interface]\r\nAddReg=Link.Reg\r\n"
                               "[Link.Reg]\r\nHKR,,FriendlyName,,\"Streaming test\"\r\nHKR,,Number,0x00010001,7\r\n";
    WCHAR FileName[MAX_PATH + 20], Line[600], Name[32] = L"";
    DWORD Written, Type = 0, Number = 0, Size;
    CONFIGRET Result;
    HANDLE File;
    HKEY Key;

    GetTempPathW(MAX_PATH, FileName);
    lstrcatW(FileName, L"streamdev.inf");
    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", FileName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL);
    CloseHandle(File);

    wsprintfW(Line, LINE(L"four") L",%s,Link.Interface", FileName);
    Run(Setup, Line);
    CheckInterfaces(1, L"four");
    Result = CM_Open_Device_Interface_KeyW(Names, KEY_READ, RegDisposition_OpenExisting, &Key, 0);
    ok_hex(Result, CR_SUCCESS);
    if (Result == CR_SUCCESS)
    {
        Size = sizeof(Name);
        ok_dec(RegQueryValueExW(Key, L"FriendlyName", NULL, &Type, (PBYTE)Name, &Size), (LONG)ERROR_SUCCESS);
        ok_dec(Type, (DWORD)REG_SZ);
        ok_wstr(Name, L"Streaming test");
        Size = sizeof(Number);
        ok_dec(RegQueryValueExW(Key, L"Number", NULL, &Type, (PBYTE)&Number, &Size), (LONG)ERROR_SUCCESS);
        ok_dec(Type, (DWORD)REG_DWORD);
        ok_dec(Number, 7UL);
        RegCloseKey(Key);
    }
    Run(Remove, Line);
    CheckInterfaces(0, NULL);

    Run(Setup, LINE(L"four"));
    CheckInterfaces(1, L"four");
    Result = CM_Open_Device_Interface_KeyW(Names, KEY_READ, RegDisposition_OpenExisting, &Key, 0);
    ok_hex(Result, CR_NO_SUCH_REGISTRY_KEY);
    if (Result == CR_SUCCESS)
        RegCloseKey(Key);
    Run(Remove, LINE(L"four"));
    CheckInterfaces(0, NULL);

    /* A file or section that is missing keeps nobody from using the device */
    wsprintfW(Line, LINE(L"five") L",%s,Missing", FileName);
    Run(Setup, Line);
    CheckInterfaces(1, L"five");
    Run(Remove, LINE(L"five"));
    Run(Setup, LINE(L"six") L",C:\\nowhere.inf,Link.Interface");
    CheckInterfaces(1, L"six");
    Run(Remove, LINE(L"six"));
    CheckInterfaces(0, NULL);
    DeleteFileW(FileName);
}

static void TestInstallers(CLASS_INSTALLER ClassInstaller, CO_INSTALLER CoInstaller)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    COINSTALLER_CONTEXT_DATA Context = { 0 };
    HDEVINFO Devices;
    DWORD Installed;
    DI_FUNCTION i;

    Devices = SetupDiCreateDeviceInfoList(&MediaClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(SetupDiCreateDeviceInfoW(Devices, L"KSSTREAMTEST", &MediaClass, NULL, NULL, DICD_GENERATE_ID, &Device), "error %lu\n", GetLastError());

    /* The class installer installs the device the way everybody can, and leaves the rest to the system */
    Installed = SetupDiInstallDevice(Devices, &Device) ? NO_ERROR : GetLastError();
    for (i = DIF_SELECTDEVICE; i <= DIF_FINISHINSTALL_ACTION; i++)
    {
        winetest_push_context("function 0x%x", i);
        ok_hex(CoInstaller(i, Devices, &Device, &Context), NO_ERROR);
        ok(Context.PrivateData == NULL && !Context.PostProcessing, "private data %p\n", Context.PrivateData);
        ok_hex(ClassInstaller(i, Devices, &Device), i == DIF_INSTALLDEVICE ? Installed : ERROR_DI_DO_DEFAULT);
        winetest_pop_context();
    }
    SetupDiDestroyDeviceInfoList(Devices);
}

START_TEST(StreamingDevice)
{
    HMODULE Module = LoadLibraryW(L"streamci.dll");
    static const CHAR *const Plain[] = { "StreamingDeviceSetup", "StreamingDeviceSetupA", "StreamingDeviceRemove", "StreamingDeviceRemoveA" };
    DEVICE_ROUTINE_W Setup, Remove;
    DEVICE_ROUTINE_A Routine;
    CHAR Line[256];
    ULONG i;

    ok(Module != NULL, "error %lu\n", GetLastError());
    if (Module == NULL)
        return;
    Setup = (DEVICE_ROUTINE_W)GetProcAddress(Module, "StreamingDeviceSetupW");
    Remove = (DEVICE_ROUTINE_W)GetProcAddress(Module, "StreamingDeviceRemoveW");
    ok(Setup != NULL && Remove != NULL, "a routine is missing\n");
    if (Setup == NULL || Remove == NULL)
        return;
    TestLines(Setup, Remove);
    TestSection(Setup, Remove);

    /* These do nothing */
    for (i = 0; i < _countof(Plain); i++)
    {
        Routine = (DEVICE_ROUTINE_A)GetProcAddress(Module, Plain[i]);
        ok(Routine != NULL, "%s is missing\n", Plain[i]);
        if (Routine == NULL)
            continue;
        WideCharToMultiByte(CP_ACP, 0, LINE(L"ansi"), -1, Line, sizeof(Line), NULL, NULL);
        Routine(NULL, GetModuleHandleW(NULL), Line, SW_HIDE);
        CheckInterfaces(0, NULL);
    }
    TestInstallers((CLASS_INSTALLER)GetProcAddress(Module, "StreamingDeviceClassInstaller"), (CO_INSTALLER)GetProcAddress(Module, "SwEnumCoInstaller"));
    FreeLibrary(Module);
}
