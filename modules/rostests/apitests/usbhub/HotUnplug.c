/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the system survives USB devices that are unplugged while the hub enumerates them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>

static const GUID UsbDeviceInterface = { 0xa5dcbf10, 0x6530, 0x11d2, { 0x90, 0x1f, 0x00, 0xc0, 0x4f, 0xb9, 0x51, 0xed } };

/*
 * The host gives the device this serial number, and unplugs it most times about 0.3 seconds after it was plugged in and
 * otherwise after 1.5 seconds, with the QEMU monitor:
 *   device_del ux
 *   device_add usb-storage,id=ux,bus=uhc1.0,port=1,drive=uxd,serial=LNTUNPLUG
 */
#define TEST_SERIAL L"lntunplug"
#define TEST_TIME 90000
#define TEST_LIMIT 60000

static BOOL FindDevice(VOID)
{
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        BYTE Space[1024];
    } Buffer;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    BOOL Found = FALSE;
    HDEVINFO Set;
    ULONG Index;

    Set = SetupDiGetClassDevsW(&UsbDeviceInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; !Found && SetupDiEnumDeviceInterfaces(Set, NULL, &UsbDeviceInterface, Index, &Interface); Index++)
    {
        Buffer.Detail.cbSize = sizeof(Buffer.Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Interface, &Buffer.Detail, sizeof(Buffer), NULL, NULL))
            continue;
        _wcslwr(Buffer.Detail.DevicePath);
        Found = wcsstr(Buffer.Detail.DevicePath, TEST_SERIAL) != NULL;
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

static BOOL WaitDevice(BOOL Present, DWORD Limit)
{
    DWORD Start = GetTickCount();

    while (FindDevice() != Present)
    {
        if (GetTickCount() - Start > Limit)
            return FALSE;
        Sleep(10);
    }
    return TRUE;
}

START_TEST(HotUnplug)
{
    ULONG Arrivals = 0;
    DWORD Start;

    if (!WaitDevice(TRUE, 10000) || !WaitDevice(FALSE, 10000))
    {
        skip("No USB device that the host unplugs\n");
        return;
    }
    Start = GetTickCount();
    while (GetTickCount() - Start < TEST_TIME)
    {
        if (!WaitDevice(TRUE, TEST_LIMIT))
        {
            ok(FALSE, "the device did not come back after %lu arrivals\n", Arrivals);
            break;
        }
        Arrivals++;
        if (!WaitDevice(FALSE, TEST_LIMIT))
        {
            ok(FALSE, "the device did not go away after %lu arrivals\n", Arrivals);
            break;
        }
    }
    ok(Arrivals > 1, "the device arrived %lu times\n", Arrivals);
    ok(GetTickCount() - Start >= TEST_TIME, "stopped after %lu ms\n", GetTickCount() - Start);
    trace("%lu arrivals\n", Arrivals);
}
