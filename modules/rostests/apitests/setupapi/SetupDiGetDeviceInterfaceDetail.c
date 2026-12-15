/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SetupDiGetDeviceInterfaceDetailA with each kind of buffer size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <objbase.h>
#include <setupapi.h>
#include <string.h>

#define PATH_OFFSET FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath)
#define HUGE_SIZE 0x80000002u

static const GUID VolumeClass = {0x53f5630d, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}};

static VOID
TestSize(HDEVINFO Set, PSP_DEVICE_INTERFACE_DATA Data, PSP_DEVICE_INTERFACE_DETAIL_DATA_A Detail, DWORD Size,
         DWORD Needed, PCSTR Path)
{
    BOOL Expected = Size >= Needed, Ret;
    DWORD Error = Size > PATH_OFFSET ? ERROR_INSUFFICIENT_BUFFER : ERROR_INVALID_USER_BUFFER, Required = 0;

    Detail->cbSize = sizeof(*Detail);
    Detail->DevicePath[0] = '?';
    SetLastError(0xdeadbeef);
    Ret = SetupDiGetDeviceInterfaceDetailA(Set, Data, Detail, Size, &Required, NULL);
    ok(Ret == Expected, "Size 0x%lx: returned %d, error %lu\n", Size, Ret, GetLastError());
    if (Expected)
    {
        ok(!strcmp(Detail->DevicePath, Path), "Size 0x%lx: the path is %s\n", Size, Detail->DevicePath);
        ok(Required == Needed, "Size 0x%lx: %lu bytes needed, not %lu\n", Size, Required, Needed);
        return;
    }

    ok(GetLastError() == Error, "Size 0x%lx: error %lu, expected %lu\n", Size, GetLastError(), Error);
    if (Error == ERROR_INSUFFICIENT_BUFFER)
        ok(Required == Needed, "Size 0x%lx: %lu bytes needed, not %lu\n", Size, Required, Needed);
}

START_TEST(SetupDiGetDeviceInterfaceDetail)
{
    SP_DEVICE_INTERFACE_DATA Data = {sizeof(Data)};
    PSP_DEVICE_INTERFACE_DETAIL_DATA_A Detail;
    CHAR Path[1024];
    DWORD Needed = 0, Size;
    HDEVINFO Set;
    BOOL Ret;

    Set = SetupDiGetClassDevsA(&VolumeClass, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsA failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    if (!SetupDiEnumDeviceInterfaces(Set, NULL, &VolumeClass, 0, &Data))
    {
        skip("No volume: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }

    SetLastError(0xdeadbeef);
    Ret = SetupDiGetDeviceInterfaceDetailA(Set, &Data, NULL, 0, &Needed, NULL);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Returned %d, error %lu\n", Ret, GetLastError());
    ok(Needed > PATH_OFFSET + 1 && Needed <= sizeof(Path), "%lu bytes needed\n", Needed);

    Detail = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Detail != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (Detail && Needed > PATH_OFFSET + 1 && Needed <= sizeof(Path))
    {
        Detail->cbSize = sizeof(*Detail);
        Ret = SetupDiGetDeviceInterfaceDetailA(Set, &Data, Detail, Needed, NULL, NULL);
        ok(Ret, "SetupDiGetDeviceInterfaceDetailA failed: %lu\n", GetLastError());
        ok(strlen(Detail->DevicePath) == Needed - PATH_OFFSET - 1, "The path is %s\n", Detail->DevicePath);
        lstrcpynA(Path, Detail->DevicePath, sizeof(Path));

        for (Size = 0; Size <= Needed + 1; Size++)
            TestSize(Set, &Data, Detail, Size, Needed, Path);
        TestSize(Set, &Data, Detail, 0x10000, Needed, Path);
    }
    if (Detail)
        VirtualFree(Detail, 0, MEM_RELEASE);

#ifdef _WIN64
    Detail = VirtualAlloc(NULL, HUGE_SIZE, MEM_RESERVE, PAGE_READWRITE);
    if (Detail && VirtualAlloc(Detail, 0x10000, MEM_COMMIT, PAGE_READWRITE))
        TestSize(Set, &Data, Detail, HUGE_SIZE, Needed, Path);
    else
        skip("No room for a buffer of 2 GB: %lu\n", GetLastError());
    if (Detail)
        VirtualFree(Detail, 0, MEM_RELEASE);
#endif

    SetupDiDestroyDeviceInfoList(Set);
}
