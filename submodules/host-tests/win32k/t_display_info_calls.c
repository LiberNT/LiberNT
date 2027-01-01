/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A question about one source or target does not list the display devices for every path of the card,
 *              and the signal of a path has no refresh rate if its driver names none
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "subsystems/win/win32k/user/user32/wine/sysparams.c"

#include <hostcheck.h>

#define CARD 10
#define SOURCES 4
#define TARGETS 20

#define UNSPECIFIED 0xFFFFFFFEu

static const UINT32 ShownTarget[2] = { 5, 1 };
/* The driver names no rate for the first display, which the mode list has at 64 Hz */
static const UINT32 ListedRate[2] = { 64, 60 }, NamedRate[2] = { UNSPECIFIED, 60 };
static UINT32 Enumerations;
static LONG OpenAdapters;

static VOID CopyText(WCHAR *To, const WCHAR *From, UINT32 Capacity)
{
    UINT32 i;

    for (i = 0; i + 1 < Capacity && From[i] != 0; i++)
        To[i] = From[i];
    To[i] = 0;
}

static VOID NumberedName(WCHAR *Name, const WCHAR *Prefix, UINT32 Number)
{
    CopyText(Name, Prefix, 24);
    while (*Name != 0)
        Name++;
    Name[0] = (WCHAR)(L'0' + Number);
    Name[1] = 0;
}

static BOOL SameText(const WCHAR *First, const WCHAR *Second)
{
    while (*First != 0 && *First == *Second)
    {
        First++;
        Second++;
    }
    return *First == *Second;
}

LPWSTR WINAPI lstrcpynW(LPWSTR To, LPCWSTR From, int Capacity) { CopyText(To, From, Capacity); return To; }
int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return !SameText(First, Second); }

int WINAPIV wsprintfW(LPWSTR Text, LPCWSTR Format, ...)
{
    __builtin_va_list Arguments;

    __builtin_va_start(Arguments, Format);
    NumberedName(Text, L"\\Device\\Video", __builtin_va_arg(Arguments, UINT));
    __builtin_va_end(Arguments);
    return 1;
}

BOOL WINAPI EnumDisplayDevicesW(LPCWSTR Name, DWORD Index, PDISPLAY_DEVICEW Device, DWORD Flags)
{
    Enumerations++;
    if (Name != NULL)
    {
        CopyText(Device->DeviceID, L"monitor", ARRAYSIZE(Device->DeviceID));
        return Index == 0;
    }
    if (Index >= SOURCES)
        return FALSE;
    NumberedName(Device->DeviceName, L"\\\\.\\DISPLAY", Index + 1);
    NumberedName(Device->DeviceKey, L"key", Index);
    CopyText(Device->DeviceID, L"card", ARRAYSIZE(Device->DeviceID));
    Device->StateFlags = Index < ARRAYSIZE(ShownTarget) ? DISPLAY_DEVICE_ATTACHED_TO_DESKTOP : 0;
    if (Index == 0)
        Device->StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
    return TRUE;
}

BOOL WINAPI EnumDisplaySettingsW(LPCWSTR Name, DWORD Number, LPDEVMODEW Mode)
{
    while (Name[1] != 0)
        Name++;
    Mode->dmPelsWidth = 1280;
    Mode->dmPelsHeight = 800;
    Mode->dmDisplayFrequency = ListedRate[Name[0] - L'1'];
    return TRUE;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result) { *Result = Key; return ERROR_SUCCESS; }
LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    while (Name[1] != 0)
        Name++;
    NumberedName((WCHAR *)Data, L"key", Name[0] - L'0');
    return ERROR_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    const WCHAR *Last = Open->DeviceName;

    while (Last[1] != 0)
        Last++;
    Open->hAdapter = 1;
    Open->AdapterLuid.LowPart = CARD;
    Open->VidPnSourceId = Last[0] - L'1';
    OpenAdapters++;
    return 0;
}

NTSTATUS APIENTRY D3DKMTOpenAdapterFromLuid(const D3DKMT_OPENADAPTERFROMLUID *Open)
{
    ((D3DKMT_OPENADAPTERFROMLUID *)Open)->hAdapter = 1;
    OpenAdapters++;
    return 0;
}

NTSTATUS APIENTRY D3DKMTEnumAdapters2(const D3DKMT_ENUMADAPTERS2 *Enum)
{
    ((D3DKMT_ENUMADAPTERS2 *)Enum)->NumAdapters = 1;
    if (Enum->pAdapters != NULL)
    {
        Enum->pAdapters[0].hAdapter = 1;
        Enum->pAdapters[0].AdapterLuid.LowPart = CARD;
        Enum->pAdapters[0].NumOfSources = SOURCES;
        OpenAdapters++;
    }
    return 0;
}

NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    OpenAdapters--;
    return 0;
}

NTSTATUS APIENTRY D3DKMTEscape(const D3DKMT_ESCAPE *Escape)
{
    if (Escape->Type == (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_INFO)
    {
        RXGK_TARGET_INFO_PACKET *Info = Escape->pPrivateDriverData;

        Info->VidPnTargetId = ShownTarget[Info->VidPnSourceId];
        Info->OutputTechnology = 100 + Info->VidPnTargetId;
        Info->Flags = RXGK_TARGET_INFO_CONNECTED;
        return 0;
    }
    if (Escape->Type == (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_ENUM)
    {
        RXGK_TARGET_ENUM_PACKET *Target = Escape->pPrivateDriverData;

        if (Target->Index >= TARGETS)
            return -1;
        Target->VidPnTargetId = Target->Index;
        Target->OutputTechnology = 100 + Target->Index;
        return 0;
    }
    if (Escape->Type == (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_SOURCE_DEVICE)
    {
        RXGK_SOURCE_DEVICE_PACKET *Source = Escape->pPrivateDriverData;

        Source->DeviceNumber = Source->VidPnSourceId;
        return 0;
    }
    return -1;
}

NTSTATUS APIENTRY D3DKMTQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_CURRENTDISPLAYMODE *Current = Query->pPrivateDriverData;

    HOST_CHECK(Query->hAdapter == 1 && Query->Type == KMTQAITYPE_CURRENTDISPLAYMODE && Query->PrivateDriverDataSize == sizeof(*Current));
    Current->DisplayMode.RefreshRate.Numerator = NamedRate[Current->VidPnSourceId];
    Current->DisplayMode.RefreshRate.Denominator = NamedRate[Current->VidPnSourceId] == UNSPECIFIED ? UNSPECIFIED : 1;
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return &OpenAdapters; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }

static LONG AskTarget(UINT32 Card, UINT32 Id, DISPLAYCONFIG_TARGET_DEVICE_NAME *Name)
{
    memset(Name, 0, sizeof(*Name));
    Name->header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    Name->header.size = sizeof(*Name);
    Name->header.adapterId.LowPart = Card;
    Name->header.id = Id;
    Enumerations = 0;
    return DisplayConfigGetDeviceInfo(&Name->header);
}

static LONG AskSource(UINT32 Id, DISPLAYCONFIG_SOURCE_DEVICE_NAME *Name)
{
    memset(Name, 0, sizeof(*Name));
    Name->header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    Name->header.size = sizeof(*Name);
    Name->header.adapterId.LowPart = CARD;
    Name->header.id = Id;
    Enumerations = 0;
    return DisplayConfigGetDeviceInfo(&Name->header);
}

static VOID CheckSignals(VOID)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    DISPLAYCONFIG_MODE_INFO Modes[4];
    UINT32 i, PathCount = ARRAYSIZE(Paths), ModeCount = ARRAYSIZE(Modes);

    HOST_CHECK(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL) == ERROR_SUCCESS && PathCount == 2);
    for (i = 0; i < PathCount; i++)
    {
        const DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal = &Modes[Paths[i].targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
        const BOOL None = NamedRate[i] == UNSPECIFIED;

        HOST_CHECK(Paths[i].targetInfo.refreshRate.Numerator == ListedRate[i] && Paths[i].targetInfo.refreshRate.Denominator == 1);
        HOST_CHECK(Signal->activeSize.cx == 1280 && Signal->activeSize.cy == 800);
        HOST_CHECK_MSG(Signal->vSyncFreq.Numerator == NamedRate[i] && Signal->vSyncFreq.Denominator == (None ? UNSPECIFIED : 1),
                       "display %u: the vertical rate is %u/%u", i + 1, Signal->vSyncFreq.Numerator, Signal->vSyncFreq.Denominator);
        HOST_CHECK_MSG(Signal->hSyncFreq.Numerator == (None ? UNSPECIFIED : 48000) && Signal->hSyncFreq.Denominator == (None ? UNSPECIFIED : 1),
                       "display %u: the horizontal rate is %u/%u", i + 1, Signal->hSyncFreq.Numerator, Signal->hSyncFreq.Denominator);
        HOST_CHECK(Signal->pixelRate == (None ? UNSPECIFIED : 61440000));
    }
    HOST_CHECK(OpenAdapters == 0);
}

int main(void)
{
    const UINT32 OneList = SOURCES + 1;
    DISPLAYCONFIG_LOCAL_PATH *Paths = calloc(DISPLAYCONFIG_MAX_ALL_PATHS, sizeof(*Paths));
    DISPLAYCONFIG_TARGET_DEVICE_NAME Target;
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source;
    WCHAR Expected[24];
    UINT32 i, Total, Wrong = 0;

    for (i = 0; i < ARRAYSIZE(ShownTarget); i++)
    {
        HOST_CHECK(AskTarget(CARD, ShownTarget[i], &Target) == ERROR_SUCCESS);
        HOST_CHECK(Target.outputTechnology == 100 + ShownTarget[i] && SameText(Target.monitorDevicePath, L"monitor"));
        HOST_CHECK_MSG(Enumerations <= OneList + 1, "target %u in use: %u device queries, one list takes %u", ShownTarget[i], Enumerations, OneList);
    }
    for (i = 0; i < SOURCES; i++)
    {
        NumberedName(Expected, L"\\\\.\\DISPLAY", i + 1);
        HOST_CHECK(AskSource(i, &Source) == ERROR_SUCCESS && SameText(Source.viewGdiDeviceName, Expected));
        HOST_CHECK_MSG(Enumerations <= OneList * (i < ARRAYSIZE(ShownTarget) ? 1 : 1 + SOURCES), "source %u: %u device queries", i, Enumerations);
    }

    HOST_CHECK(AskTarget(CARD, 7, &Target) == ERROR_SUCCESS && Target.outputTechnology == 107);
    HOST_CHECK_MSG(Enumerations <= OneList * (1 + SOURCES), "target out of use: %u device queries", Enumerations);
    HOST_CHECK(AskTarget(CARD, TARGETS, &Target) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(AskTarget(CARD + 1, 1, &Target) == ERROR_GEN_FAILURE);

    Total = DisplayConfigCollectPaths(Paths, DISPLAYCONFIG_MAX_ALL_PATHS);
    HOST_CHECK(Total == ARRAYSIZE(ShownTarget));
    Total = DisplayConfigCollectInactivePaths(Paths, Total, DISPLAYCONFIG_MAX_ALL_PATHS, TRUE);
    HOST_CHECK(Total == SOURCES * TARGETS);
    for (i = 0; i < Total; i++)
    {
        NumberedName(Expected, L"\\\\.\\DISPLAY", Paths[i].SourceId + 1);
        Wrong += !SameText(Paths[i].GdiDeviceName, Expected) || !SameText(Paths[i].AdapterDeviceId, L"card");
    }
    HOST_CHECK_MSG(Wrong == 0, "%u paths name another source", Wrong);
    CheckSignals();
    HOST_CHECK(OpenAdapters == 0);
    free(Paths);
    return HOST_CHECK_DONE();
}
