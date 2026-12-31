/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ChangeDisplaySettings stores a display mode only when the mode could be applied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
typedef void VOID, *PVOID, *LPVOID;
typedef int LONG, BOOL, NTSTATUS;
typedef unsigned int ULONG, DWORD;
typedef unsigned short WORD, USHORT;
typedef unsigned long long ULONG_PTR, SIZE_T;
typedef void *HKEY;
typedef struct { USHORT Length, MaximumLength; void *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _DEVMODEW
{
    WORD dmSize;
    WORD dmDriverExtra;
    DWORD dmFields;
    DWORD dmBitsPerPel;
    DWORD dmPelsWidth;
    DWORD dmPelsHeight;
    DWORD dmDisplayOrientation;
    DWORD dmDisplayFlags;
    DWORD dmDisplayFrequency;
    DWORD dmICMMethod;
    DWORD dmPanningWidth;
    DWORD dmPanningHeight;
} DEVMODEW, *PDEVMODEW, *LPDEVMODEW;
typedef struct { int Unused; } GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;
typedef struct { PDEVMODEW pdmwDev; PGRAPHICS_DEVICE pGraphicsDevice; } PDEVOBJ, *PPDEVOBJ;
typedef struct { ULONG cDev; } MDEVOBJ;
typedef struct { WORD BitCount; } SERVERINFO;
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define _In_
#define _In_opt_
#define NT_SUCCESS(s) ((s) >= 0)
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define DM_BITSPERPEL 0x00040000
#define DM_PELSWIDTH 0x00080000
#define DM_PELSHEIGHT 0x00100000
#define DM_DISPLAYFREQUENCY 0x00400000
#define CDS_UPDATEREGISTRY 0x00000001
#define CDS_TEST 0x00000002
#define CDS_FULLSCREEN 0x00000004
#define CDS_GLOBAL 0x00000008
#define CDS_RESET 0x40000000
#define CDS_NORESET 0x10000000
#define DISP_CHANGE_SUCCESSFUL 0
#define DISP_CHANGE_RESTART 1
#define DISP_CHANGE_FAILED (-1)
#define DISP_CHANGE_BADMODE (-2)
#define DISP_CHANGE_NOTUPDATED (-3)
#define DISP_CHANGE_BADPARAM (-5)
#define GDITAG_DEVMODE 0
#define PagedPool 1
#define RtlCopyMemory(d, s, l) memcpy((d), (s), (l))
#define ERR(...)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
static int Checks, Failures;
#define CHECK(c) do { Checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); Failures++; } } while (0)
#define ASSERT(c) CHECK(c)

static SERVERINFO ServerInfo = { 32 };
static SERVERINFO *gpsi = &ServerInfo;
static MDEVOBJ *gpmdev;
static GRAPHICS_DEVICE Graphics;
static PDEVOBJ Pdev = { NULL, &Graphics };
static DEVMODEW Registry;
static PDEVMODEW Listed;
static int Switches, Begins, Ends, Notifies, Fullscreens, Infos, Captures, Frees;

static PDEVMODEW NewMode(const DEVMODEW *Template, WORD Extra, unsigned char ExtraByte)
{
    PDEVMODEW Mode = malloc(sizeof(DEVMODEW) + Extra);
    if (!Mode)
        abort();
    memcpy(Mode, Template, sizeof(DEVMODEW));
    Mode->dmSize = sizeof(DEVMODEW);
    Mode->dmDriverExtra = Extra;
    memset(Mode + 1, ExtraByte, Extra);
    return Mode;
}
static NTSTATUS UserEnumRegistryDisplaySettings(PUNICODE_STRING Device, DEVMODEW *Mode) { *Mode = Registry; return 0; }
static LONG UserApplyStoredDisplaySettings(DWORD Flags, BOOL KeepSessionDetach) { CHECK(!"stored settings applied"); return DISP_CHANGE_FAILED; }
static BOOL UserStoredSettingsDetach(PUNICODE_STRING Device) { return FALSE; }
static VOID UserKeepCurrentMode(PUNICODE_STRING Device, DEVMODEW *Mode) { }
static BOOL UserChangeDisplayRearranged(PUNICODE_STRING Device, const DEVMODEW *Mode, DWORD Flags, LONG *Result) { return FALSE; }
static BOOL UserChangeDisplayTopology(PUNICODE_STRING Device, DEVMODEW *Mode, DWORD Flags, LONG *Result) { return FALSE; }
static BOOL UserDisplayTopologyChanged(VOID) { return FALSE; }
static BOOL UserCompletePartialDisplayMode(PUNICODE_STRING Device, DEVMODEW *Mode) { return TRUE; }
static int Joining;
static VOID UserBeginDisplayJoin(DWORD Flags) { CHECK(Joining == 0); Joining++; }
static VOID UserEndDisplayJoin(VOID) { CHECK(Joining == 1); Joining--; }
static PGRAPHICS_DEVICE EngpFindGraphicsDevice(PUNICODE_STRING Device, ULONG Index)
{
    CHECK(!"display looked up without a desktop of several displays");
    return NULL;
}
static NTSTATUS UserEnumArrangedDisplaySettings(PGRAPHICS_DEVICE Device, PPDEVOBJ ppdev, BOOL Stored, DEVMODEW *Mode)
{
    CHECK(!"arranged settings read");
    return 1;
}
static PPDEVOBJ EngpGetPDEV(PUNICODE_STRING Device) { return &Pdev; }
static VOID PDEVOBJ_vRelease(PPDEVOBJ ppdev) { CHECK(ppdev == &Pdev); }
static VOID PDEVOBJ_vRefreshModeList(PPDEVOBJ ppdev) { }
static BOOL LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE Device, DEVMODEW *Request, PDEVMODEW *Selected, BOOL Search)
{
    Captures++;
    *Selected = NewMode(Listed, Listed->dmDriverExtra, Listed->dmDriverExtra ? *(unsigned char *)(Listed + 1) : 0);
    return TRUE;
}
static NTSTATUS KeyStatus;
static int Writes, Opens, Closes;
static DWORD WrittenWidth;
static NTSTATUS UserOpenDisplaySettingsKey(HKEY *Key, PUNICODE_STRING Device, DWORD Global)
{
    if (KeyStatus)
        return KeyStatus;
    Opens++;
    *Key = &Writes;
    return KeyStatus;
}
static NTSTATUS WriteStatus;
static NTSTATUS RegWriteDisplaySettings(HKEY Key, PDEVMODEW Mode)
{
    CHECK(Key == &Writes);
    Writes++;
    if (WriteStatus)
        return WriteStatus;
    WrittenWidth = Mode->dmPelsWidth;
    Registry = *Mode;
    return 0;
}
static int Moves;
static BOOL UserSavedDisplayMode(PGRAPHICS_DEVICE Device, PDEVMODEW Mode) { *Mode = Registry; return TRUE; }
static BOOL EngpIsSavedOffDesktop(PGRAPHICS_DEVICE Device) { return FALSE; }
static VOID UserStoreAwayDisplaysApart(PGRAPHICS_DEVICE Device, const DEVMODEW *Mode, const DEVMODEW *Old)
{
    CHECK(Device == &Graphics && Mode->dmPelsWidth == Registry.dmPelsWidth);
    CHECK(Old != NULL && Old->dmPelsWidth == 1024);
    Moves++;
}
static VOID ZwClose(HKEY Key) { CHECK(Key == &Writes); Closes++; }
static PVOID Cursor = &Cursor;
static PVOID UserSetCursor(PVOID New, BOOL ForceChange) { PVOID Old = Cursor; Cursor = New; return Old; }
static VOID IntRestorePointerShape(VOID) { }
static VOID IntCompositionOnDisplayChangeBegin(VOID) { Begins++; }
static VOID IntCompositionOnDisplayChangeEnd(BOOL Changed) { CHECK(Changed); Ends++; }
static BOOL SwitchResult, RevertResult;
static DWORD HardwareWidth;
static BOOL PDEVOBJ_bSwitchMode(PPDEVOBJ ppdev, PDEVMODEW Mode)
{
    BOOL Result = ++Switches == 1 ? SwitchResult : RevertResult;
    if (Result)
        HardwareWidth = Mode->dmPelsWidth;
    return Result;
}
static VOID UserUpdateFullscreen(DWORD Flags) { Fullscreens++; }
static VOID UserUpdateDisplayInfo(PPDEVOBJ ppdev) { Infos++; }
static VOID UserNotifyDisplayChange(WORD OrigBC, DWORD Flags) { Notifies++; }
static int Allocations;
static PVOID ExAllocatePoolWithTag(int Pool, SIZE_T Size, ULONG Tag) { Allocations++; return malloc(Size); }
static VOID ExFreePoolWithTag(PVOID Pool, ULONG Tag) { Frees++; free(Pool); }
static SIZE_T RtlCompareMemory(const void *A, const void *B, SIZE_T Length)
{
    SIZE_T Index = 0;
    while (Index < Length && ((const unsigned char *)A)[Index] == ((const unsigned char *)B)[Index])
        Index++;
    return Index;
}
#include "failed_mode_registry_code.h"

static VOID Reset(const DEVMODEW *Active, const DEVMODEW *Mode, BOOL Switch)
{
    if (Pdev.pdmwDev)
        free(Pdev.pdmwDev);
    Pdev.pdmwDev = NewMode(Active, 0, 0);
    if (Listed)
        free(Listed);
    Listed = NewMode(Mode, 0, 0);
    Switches = Begins = Ends = Notifies = Fullscreens = Infos = Captures = Frees = Writes = Opens = Closes = 0;
    Allocations = Moves = 0;
    WrittenWidth = 0;
    KeyStatus = 0;
    WriteStatus = 0;
    SwitchResult = Switch;
    RevertResult = TRUE;
    HardwareWidth = Active->dmPelsWidth;
    Registry = *Active;
}

int main(void)
{
    DEVMODEW Active = { 0 }, Other;
    PDEVMODEW Before;
    LONG Result;

    Active.dmSize = sizeof(DEVMODEW);
    Active.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    Active.dmBitsPerPel = 32;
    Active.dmPelsWidth = 1024;
    Active.dmPelsHeight = 768;
    Active.dmDisplayFrequency = 60;
    Registry = Active;
    Other = Active;
    Other.dmPelsWidth = 1600;

    /* The driver refuses the mode: the caller gets DISP_CHANGE_FAILED and the stored mode stays. */
    Reset(&Active, &Other, FALSE);
    Before = Pdev.pdmwDev;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_FAILED);
    CHECK(Switches == 1);
    CHECK(Writes == 0 && Moves == 0);
    CHECK(Opens == Closes);
    CHECK(Pdev.pdmwDev == Before && Pdev.pdmwDev->dmPelsWidth == 1024);
    CHECK(Notifies == 1);
    CHECK(Frees == Allocations + 1);

    /* The same without CDS_UPDATEREGISTRY. */
    Reset(&Active, &Other, FALSE);
    Result = UserChangeDisplaySettings(NULL, &Other, 0, NULL);
    CHECK(Result == DISP_CHANGE_FAILED);
    CHECK(Writes == 0);

    /* An applied mode is stored. */
    Reset(&Active, &Other, TRUE);
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Writes == 1 && WrittenWidth == 1600 && Moves == 1);
    CHECK(Opens == 1 && Closes == 1);
    CHECK(Pdev.pdmwDev->dmPelsWidth == 1600);

    /* A mode whose key cannot be opened reports DISP_CHANGE_NOTUPDATED and leaves the active mode in place. */
    Reset(&Active, &Other, TRUE);
    Before = Pdev.pdmwDev;
    KeyStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0);
    CHECK(Writes == 0);
    CHECK(Notifies == 0);
    CHECK(Pdev.pdmwDev == Before && Pdev.pdmwDev->dmPelsWidth == 1024);
    CHECK(Frees == 1);

    /* The same for the active mode and for CDS_NORESET. */
    Reset(&Active, &Active, TRUE);
    KeyStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0 && Writes == 0);
    Reset(&Active, &Other, TRUE);
    KeyStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0 && Writes == 0);

    /* CDS_NORESET stores the mode without applying it. */
    Reset(&Active, &Other, FALSE);
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0);
    CHECK(Writes == 1 && WrittenWidth == 1600 && Moves == 1);

    /* The active mode is stored without a switch. */
    Reset(&Active, &Active, FALSE);
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0);
    CHECK(Writes == 1 && WrittenWidth == 1024 && Moves == 1);

    Reset(&Active, &Other, TRUE);
    WriteStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0 && Writes == 1 && Moves == 0);
    CHECK(Registry.dmPelsWidth == 1024);
    CHECK(Pdev.pdmwDev->dmPelsWidth == 1024 && HardwareWidth == 1024);
    CHECK(Opens == 1 && Closes == 1);

    Reset(&Active, &Other, TRUE);
    Before = Pdev.pdmwDev;
    WriteStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 2 && Writes == 1 && Moves == 0);
    CHECK(Registry.dmPelsWidth == 1024);
    CHECK(HardwareWidth == 1024);
    CHECK(Pdev.pdmwDev == Before && Pdev.pdmwDev->dmPelsWidth == 1024);
    CHECK(Infos == 0);
    CHECK(Begins == 1 && Ends == 1);
    CHECK(Frees == Allocations + 1);
    CHECK(Opens == 1 && Closes == 1);

    Reset(&Active, &Other, TRUE);
    WriteStatus = -1;
    RevertResult = FALSE;
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 2);
    CHECK(Registry.dmPelsWidth == 1024);
    CHECK(HardwareWidth == 1600 && Pdev.pdmwDev->dmPelsWidth == 1600);
    CHECK(Infos == 1);

    Reset(&Active, &Active, TRUE);
    WriteStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0 && Writes == 1 && Moves == 0);

    Reset(&Active, &Active, TRUE);
    WriteStatus = -1;
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_UPDATEREGISTRY | CDS_RESET, NULL);
    CHECK(Result == DISP_CHANGE_NOTUPDATED);
    CHECK(Switches == 0 && Notifies == 0);

    /* CDS_TEST neither applies nor stores. */
    Reset(&Active, &Other, TRUE);
    Result = UserChangeDisplaySettings(NULL, &Other, CDS_TEST | CDS_UPDATEREGISTRY, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Writes == 0);

    free(Pdev.pdmwDev);
    free(Listed);
    printf("failed mode registry: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
