/*
 * PROJECT:     LiberNT API tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Concurrent MMDevice endpoint discovery parity tests
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <stdio.h>
#include <stdlib.h>

#define ENUM_THREADS     8
#define ENUM_ITERATIONS  32

typedef struct _ENUM_CONTEXT
{
    LONG Completed;
    LONG Failures;
} ENUM_CONTEXT;

static DWORD WINAPI EnumWorker(void *Parameter)
{
    ENUM_CONTEXT *Context = Parameter;
    IMMDeviceEnumerator *Enumerator;
    IMMDeviceCollection *Collection;
    HRESULT hr;
    UINT Count, Iteration;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    {
        InterlockedIncrement(&Context->Failures);
        return 1;
    }

    for (Iteration = 0; Iteration < ENUM_ITERATIONS; ++Iteration)
    {
        Enumerator = NULL;
        hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                              &IID_IMMDeviceEnumerator, (void **)&Enumerator);
        if (FAILED(hr))
        {
            InterlockedIncrement(&Context->Failures);
            continue;
        }

        Collection = NULL;
        hr = IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eAll,
                                                     DEVICE_STATEMASK_ALL, &Collection);
        if (FAILED(hr) || !Collection)
            InterlockedIncrement(&Context->Failures);
        else
        {
            Count = ~0u;
            hr = IMMDeviceCollection_GetCount(Collection, &Count);
            if (FAILED(hr) || Count == ~0u)
                InterlockedIncrement(&Context->Failures);
            IMMDeviceCollection_Release(Collection);
        }
        IMMDeviceEnumerator_Release(Enumerator);
    }

    CoUninitialize();
    InterlockedIncrement(&Context->Completed);
    return 0;
}

#define STORED_ENDPOINT_GUID  L"{6C1E6A5D-3D6B-4E0C-9A5A-1F2E3D4C5B6A}"
#define STORED_ENDPOINT_ID    L"{0.0.0.00000000}." STORED_ENDPOINT_GUID
#define STORED_ENDPOINT_KEY   L"Software\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\" STORED_ENDPOINT_GUID
#define STORED_ENDPOINT_NAME  L"LiberNT Stored Endpoint"
#define STORED_FRIENDLY_NAME  L"Speakers (LiberNT Stored Endpoint)"

static const PROPERTYKEY DeviceFriendlyNameKey =
    { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
static const PROPERTYKEY InterfaceFriendlyNameKey =
    { { 0x026e516e, 0xb814, 0x414b, { 0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22 } }, 2 };

static LSTATUS SetStoredString(HKEY Key, const WCHAR *Name, const WCHAR *Value)
{
    return RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value,
                          (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
}

static LSTATUS CreateStoredEndpoint(void)
{
    DWORD State = DEVICE_STATE_NOTPRESENT;
    HKEY Key, Properties;
    LSTATUS Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, STORED_ENDPOINT_KEY, 0, NULL, 0,
                            KEY_WRITE | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, L"DeviceState", 0, REG_DWORD, (const BYTE *)&State, sizeof(State));
    if (Error == ERROR_SUCCESS)
        Error = RegCreateKeyExW(Key, L"Properties", 0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY,
                                NULL, &Properties, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = SetStoredString(Properties, L"{a45c254e-df1c-4efd-8020-67d146a850e0},2", L"Speakers");
        if (Error == ERROR_SUCCESS)
            Error = SetStoredString(Properties, L"{026e516e-b814-414b-83cd-856d6fef4822},2",
                                    STORED_ENDPOINT_NAME);
        if (Error == ERROR_SUCCESS)
            Error = SetStoredString(Properties, L"{a45c254e-df1c-4efd-8020-67d146a850e0},14",
                                    STORED_FRIENDLY_NAME);
        RegCloseKey(Properties);
    }
    RegCloseKey(Key);
    return Error;
}

static BOOL ReadEndpointString(IPropertyStore *Store, const PROPERTYKEY *Key, WCHAR *Buffer, SIZE_T Count)
{
    PROPVARIANT Value;
    BOOL Result = FALSE;

    PropVariantInit(&Value);
    if (SUCCEEDED(IPropertyStore_GetValue(Store, Key, &Value)) && Value.vt == VT_LPWSTR)
    {
        Result = TRUE;
        lstrcpynW(Buffer, Value.pwszVal, (int)Count);
    }
    PropVariantClear(&Value);
    return Result;
}

static int StoredEndpointChild(void)
{
    IMMDeviceEnumerator *Enumerator;
    IPropertyStore *Store;
    IMMDevice *Device;
    WCHAR Friendly[256] = L"", Interface[256] = L"";
    DWORD State = 0;
    int Result = 5;

    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED)))
        return 4;
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_IMMDeviceEnumerator, (void **)&Enumerator)))
    {
        if (FAILED(IMMDeviceEnumerator_GetDevice(Enumerator, STORED_ENDPOINT_ID, &Device)))
        {
            IMMDeviceCollection *Active;
            UINT Count = 0;

            Result = 2;
            if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eAll, DEVICE_STATE_ACTIVE, &Active)))
            {
                if (SUCCEEDED(IMMDeviceCollection_GetCount(Active, &Count)) && Count == 0)
                    Result = 5;
                IMMDeviceCollection_Release(Active);
            }
        }
        else
        {
            Result = 1;
            if (SUCCEEDED(IMMDevice_GetState(Device, &State)) && State == DEVICE_STATE_NOTPRESENT &&
                SUCCEEDED(IMMDevice_OpenPropertyStore(Device, STGM_READ, &Store)))
            {
                Result = ReadEndpointString(Store, &DeviceFriendlyNameKey, Friendly, ARRAYSIZE(Friendly)) &&
                         ReadEndpointString(Store, &InterfaceFriendlyNameKey, Interface, ARRAYSIZE(Interface)) &&
                         !wcscmp(Friendly, STORED_FRIENDLY_NAME) &&
                         !wcscmp(Interface, STORED_ENDPOINT_NAME) ? 0 : 1;
                printf("state %lu friendly '%ls' interface '%ls'\n", State, Friendly, Interface);
                IPropertyStore_Release(Store);
            }
            IMMDevice_Release(Device);
        }
        IMMDeviceEnumerator_Release(Enumerator);
    }
    CoUninitialize();
    return Result;
}

static DWORD RunStoredEndpointChild(void)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    PROCESS_INFORMATION Process = { 0 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    DWORD Code = 0xdead;

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    swprintf(Command, ARRAYSIZE(Command), L"\"%s\" deviceenum stored", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return GetLastError();
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "the child did not finish\n");
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return Code;
}

static void TestStoredEndpointName(void)
{
    LSTATUS Error;
    UINT Load;

    Error = CreateStoredEndpoint();
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("the endpoint store is not writable\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "creating the stored endpoint failed: %ld\n", Error);
    for (Load = 0; Error == ERROR_SUCCESS && Load < 2; ++Load)
    {
        DWORD Code = RunStoredEndpointChild();
        if (Code == 5)
        {
            skip("no audio stack serves the endpoint store\n");
            break;
        }
        ok(Code == 0, "load %u: stored endpoint names changed, child result %lu\n", Load, Code);
    }
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, STORED_ENDPOINT_KEY L"\\Properties", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, STORED_ENDPOINT_KEY, KEY_WOW64_64KEY, 0);
}

START_TEST(deviceenum)
{
    ENUM_CONTEXT Context = {0};
    HANDLE Threads[ENUM_THREADS] = {0};
    DWORD Wait;
    UINT Created = 0, i;
    char **argv;
    int argc;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3 && !strcmp(argv[2], "stored"))
        ExitProcess(StoredEndpointChild());

    TestStoredEndpointName();

    for (i = 0; i < ARRAYSIZE(Threads); ++i)
    {
        Threads[i] = CreateThread(NULL, 0, EnumWorker, &Context, 0, NULL);
        ok(Threads[i] != NULL, "CreateThread %u failed: %lu\n", i, GetLastError());
        if (!Threads[i])
            break;
        ++Created;
    }

    if (Created)
    {
        Wait = WaitForMultipleObjects(Created, Threads, TRUE, 30000);
        ok_eq_ulong(Wait, (ULONG)WAIT_OBJECT_0);
    }
    for (i = 0; i < Created; ++i)
        CloseHandle(Threads[i]);

    ok_eq_long(Context.Completed, Created);
    ok_eq_long(Context.Failures, 0);
    trace("Completed %u concurrent endpoint enumerations\n",
          Created * ENUM_ITERATIONS);
}
