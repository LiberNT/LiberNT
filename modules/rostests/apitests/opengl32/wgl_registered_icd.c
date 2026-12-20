/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the registered software OpenGL driver serves a display without a driver of its own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <apitest.h>
#include <ndk/ntndk.h>
#include <d3dkmthk.h>

/* Any system DLL this process has not loaded: the loader must try it, and refuses it for its missing entry points. */
#define PROBE_DLL L"cabinet.dll"

static const WCHAR DriverKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\OpenGLDrivers\\MSOGL";

static const struct
{
    PCWSTR Name;
    DWORD Type;
    DWORD Value;
} DriverValues[] =
{
    { L"DLL", REG_SZ, 0 },
    { L"Version", REG_DWORD, 2 },
    { L"DriverVersion", REG_DWORD, 1 },
    { L"Flags", REG_DWORD, 1 },
};

static volatile LONG ProbeLoaded;

static VOID CALLBACK
DllLoaded(ULONG Reason, PCLDR_DLL_NOTIFICATION_DATA Data, PVOID Context)
{
    const UNICODE_STRING *Name;
    SIZE_T Index;

    if (Reason != LDR_DLL_NOTIFICATION_REASON_LOADED)
        return;
    Name = Data->Loaded.BaseDllName;
    if (Name->Length != sizeof(PROBE_DLL) - sizeof(WCHAR))
        return;
    for (Index = 0; Index < ARRAYSIZE(PROBE_DLL) - 1; ++Index)
    {
        WCHAR Ch = Name->Buffer[Index];
        if (Ch >= L'A' && Ch <= L'Z')
            Ch += L'a' - L'A';
        if (Ch != PROBE_DLL[Index])
            return;
    }
    InterlockedExchange(&ProbeLoaded, TRUE);
}

static BOOL
AdapterDriverInstalled(D3DKMT_HANDLE Adapter)
{
    D3DKMT_QUERYADAPTERINFO Query = { 0 };
    D3DKMT_OPENGLINFO Info = { 0 };

    Query.hAdapter = Adapter;
    Query.Type = KMTQAITYPE_UMOPENGLINFO;
    Query.pPrivateDriverData = &Info;
    Query.PrivateDriverDataSize = sizeof(Info);
    if (!NT_SUCCESS(D3DKMTQueryAdapterInfo(&Query)) || !Info.UmdOpenGlIcdFileName[0])
        return FALSE;

    trace("an adapter names the OpenGL driver '%ls'\n", Info.UmdOpenGlIcdFileName);
    return SearchPathW(NULL, Info.UmdOpenGlIcdFileName, NULL, 0, NULL, NULL) != 0;
}

static BOOL
AnyDriverInstalled(VOID)
{
    D3DKMT_ENUMADAPTERS2 Enum = { 0 };
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_CLOSEADAPTER Close;
    BOOL Installed = FALSE;
    ULONG Index;

    Enum.NumAdapters = ARRAYSIZE(Adapters);
    Enum.pAdapters = Adapters;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&Enum)))
        return FALSE;

    for (Index = 0; Index < Enum.NumAdapters && Index < ARRAYSIZE(Adapters); Index++)
    {
        if (AdapterDriverInstalled(Adapters[Index].hAdapter))
            Installed = TRUE;
        Close.hAdapter = Adapters[Index].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    return Installed;
}

static VOID
DescribeFormats(VOID)
{
    PIXELFORMATDESCRIPTOR Format = { sizeof(Format), 1 };
    HWND Window;
    HDC Dc;

    Window = CreateWindowW(L"static", L"registered icd", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindow failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    Dc = GetDC(Window);
    ok(DescribePixelFormat(Dc, 1, sizeof(Format), &Format) > 0, "no pixel format, error %lu\n", GetLastError());
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static VOID
CheckRegisteredDriver(HKEY Key)
{
    PVOID Cookie = NULL;
    NTSTATUS Status;
    LSTATUS Error;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(DriverValues); Index++)
    {
        if (DriverValues[Index].Type == REG_SZ)
            Error = RegSetValueExW(Key, DriverValues[Index].Name, 0, REG_SZ, (const BYTE *)PROBE_DLL, sizeof(PROBE_DLL));
        else
            Error = RegSetValueExW(Key, DriverValues[Index].Name, 0, REG_DWORD, (const BYTE *)&DriverValues[Index].Value,
                                   sizeof(DWORD));
        ok(Error == ERROR_SUCCESS, "writing %ls failed, error %lu\n", DriverValues[Index].Name, Error);
        if (Error != ERROR_SUCCESS)
            return;
    }

    Status = LdrRegisterDllNotification(0, DllLoaded, NULL, &Cookie);
    ok(NT_SUCCESS(Status), "LdrRegisterDllNotification returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    DescribeFormats();
    Status = LdrUnregisterDllNotification(Cookie);
    ok(NT_SUCCESS(Status), "LdrUnregisterDllNotification returned 0x%lx\n", Status);
    ok(ProbeLoaded, "the registered OpenGL driver was not tried\n");
}

START_TEST(wgl_registered_icd)
{
    DWORD Disposition = 0;
    LSTATUS Error;
    HKEY Key;

    if (GetModuleHandleW(PROBE_DLL))
    {
        skip("%ls is already loaded\n", PROBE_DLL);
        return;
    }
    if (AnyDriverInstalled())
    {
        skip("an adapter has an OpenGL driver of its own\n");
        return;
    }

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, DriverKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Key, &Disposition);
    if (Error != ERROR_SUCCESS)
    {
        skip("the driver key cannot be written, error %lu\n", Error);
        return;
    }
    if (Disposition == REG_CREATED_NEW_KEY)
        CheckRegisteredDriver(Key);
    else
        skip("a software OpenGL driver is already registered\n");
    RegCloseKey(Key);
    if (Disposition == REG_CREATED_NEW_KEY)
        ok(!RegDeleteKeyW(HKEY_LOCAL_MACHINE, DriverKey), "failed to remove test registration\n");
}
