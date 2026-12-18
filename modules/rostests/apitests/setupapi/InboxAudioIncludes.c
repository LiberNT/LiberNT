/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the inbox INF HD Audio packages include gives them their sections and the device descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>

#define AUDIO_DEVICE_SDDL L"D:P(A;;GA;;;SY)(A;;GRGWGX;;;BA)(A;;GRGWGX;;;WD)(A;;GRGWGX;;;RC)"

static const PCWSTR NeededSections[] =
{
    L"Audio_Device.NT",
    L"Audio_Device.NT.Services",
    L"Audio_Device.NT.Wdf",
    L"Audio_Device.NT.Interfaces",
    L"Audio_Device.NT.HW",
    L"Audio_Child_Device.NT",
    L"Audio_Child_Device.NT.Services",
    L"Audio_Child_Device.NT.Interfaces",
    L"Audio_Child_Device.NT.HW",
};

static VOID
ScanRegSection(HINF Inf, PCWSTR Section, PBOOL Security, PBOOL DeviceType)
{
    WCHAR Root[16], Subkey[MAX_PATH], Value[64], Data[256];
    INFCONTEXT Line;
    INT Number;
    BOOL Found;

    for (Found = SetupFindFirstLineW(Inf, Section, NULL, &Line); Found; Found = SetupFindNextLine(&Line, &Line))
    {
        if (!SetupGetStringFieldW(&Line, 1, Root, ARRAYSIZE(Root), NULL) || _wcsicmp(Root, L"HKR"))
            continue;
        if (!SetupGetStringFieldW(&Line, 2, Subkey, ARRAYSIZE(Subkey), NULL) || Subkey[0])
            continue;
        if (!SetupGetStringFieldW(&Line, 3, Value, ARRAYSIZE(Value), NULL))
            continue;
        if (!_wcsicmp(Value, L"Security") && SetupGetStringFieldW(&Line, 5, Data, ARRAYSIZE(Data), NULL))
            *Security = !wcscmp(Data, AUDIO_DEVICE_SDDL);
        else if (!_wcsicmp(Value, L"DeviceType") && SetupGetIntField(&Line, 5, &Number))
            *DeviceType = (Number == FILE_DEVICE_SOUND);
    }
}

static VOID
CheckHardwareSection(HINF Inf, PCWSTR Section)
{
    WCHAR RegSection[MAX_PATH];
    BOOL Security = FALSE, DeviceType = FALSE;
    INFCONTEXT Line;
    DWORD Field;
    BOOL Found;

    for (Found = SetupFindFirstLineW(Inf, Section, L"AddReg", &Line); Found;
         Found = SetupFindNextMatchLineW(&Line, L"AddReg", &Line))
    {
        for (Field = 1; Field <= SetupGetFieldCount(&Line); Field++)
        {
            if (SetupGetStringFieldW(&Line, Field, RegSection, ARRAYSIZE(RegSection), NULL))
                ScanRegSection(Inf, RegSection, &Security, &DeviceType);
        }
    }
    ok(Security, "%ls does not give the device %ls\n", Section, AUDIO_DEVICE_SDDL);
    ok(DeviceType, "%ls does not make the device FILE_DEVICE_SOUND\n", Section);
}

START_TEST(InboxAudioIncludes)
{
    static const WCHAR InfName[] = L"\\inf\\acxhdaudiop.inf";
    WCHAR Path[MAX_PATH], Service[64];
    INFCONTEXT Line;
    ULONG Index;
    UINT Length;
    INT Flags = 0;
    BOOL Read;
    HINF Inf;

    Length = GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    ok(Length != 0 && Length + ARRAYSIZE(InfName) <= ARRAYSIZE(Path),
       "GetWindowsDirectoryW returned %u: %lu\n", Length, GetLastError());
    if (Length == 0 || Length + ARRAYSIZE(InfName) > ARRAYSIZE(Path))
        return;
    lstrcatW(Path, InfName);
    Inf = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW(%ls) failed: %lu\n", Path, GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; Index < ARRAYSIZE(NeededSections); Index++)
        ok(SetupGetLineCountW(Inf, NeededSections[Index]) >= 0, "%ls is missing\n", NeededSections[Index]);

    Read = SetupFindFirstLineW(Inf, L"Audio_Device.NT.Services", L"AddService", &Line) &&
           SetupGetStringFieldW(&Line, 1, Service, ARRAYSIZE(Service), NULL) &&
           SetupGetIntField(&Line, 2, &Flags);
    ok(Read, "Audio_Device.NT.Services installs no service: %lu\n", GetLastError());
    if (Read)
    {
        ok(Service[0] != UNICODE_NULL, "Audio_Device.NT.Services names no service\n");
        ok(Flags & SPSVCINST_ASSOCSERVICE, "the service of Audio_Device.NT.Services is not the function driver: 0x%x\n", Flags);
    }

    CheckHardwareSection(Inf, L"Audio_Device.NT.HW");
    CheckHardwareSection(Inf, L"Audio_Child_Device.NT.HW");

    SetupCloseInfFile(Inf);
}
