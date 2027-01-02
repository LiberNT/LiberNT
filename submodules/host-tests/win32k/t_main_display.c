/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The main display is the one at the origin, after a change, a change stored first, the start of a session and a join
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/monitor.c"
#include "subsystems/win/win32k/win32kbase/displayout.c"
#include <hostrt.h>
#include "session.h"

#define DISPLAYS 2
#define WIDTH 1280
#define HEIGHT 800
#define MAP_KEY 0x40
#define DISPLAY_KEY 0x50
#define STORED_VALUES 12

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kMonitorSessionPart, &W32kDisplayLayoutSessionPart };

W32K_FULL_CALLBACKS W32kFullCallbacks;

static W32K_PDEV Pdevs[DISPLAYS];
static W32K_DRIVER Driver;
static FILE_OBJECT DeviceFile;
static PW32K_PDEV Primary;
static LONG UserDepth, TopologyDepth;
static ULONG AttachReads[DISPLAYS], OtherAttach;
static BOOLEAN OffDesktop[DISPLAYS];
static BOOLEAN Console = TRUE;
static ULONG KeyOpens;
static W32K_DISPLAY_SIGNALS Signals;
static struct { WCHAR Name[40]; ULONG Data; } Stored[DISPLAYS][STORED_VALUES];

VOID NTAPI W32kEnterUserExclusive(VOID) { UserDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { UserDepth++; }
VOID NTAPI W32kLeaveUser(VOID) { HOST_CHECK(UserDepth > 0); UserDepth--; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return UserDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return UserDepth > 0; }
VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID) { }
VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID) { }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { (VOID)Semaphore; HOST_CHECK(UserDepth == 0 && TopologyDepth == 0); TopologyDepth++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { (VOID)Semaphore; TopologyDepth--; }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE Semaphore) { (VOID)Semaphore; return TopologyDepth > 0; }
LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { (VOID)Object; return 1; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { (VOID)Object; return 1; }
VOID NTAPI W32kReferencePdev(PW32K_PDEV Pdev) { (VOID)Pdev; }
VOID NTAPI W32kDereferencePdev(PW32K_PDEV Pdev) { (VOID)Pdev; }
PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID) { return Primary; }
VOID W32kSetPrimaryPdevLocked(PW32K_PDEV Pdev) { HOST_CHECK(UserDepth > 0); Primary = Pdev; }
VOID NTAPI W32kDestroyUserObject(PVOID Object) { free(Object); }
ULONG W32kGetSystemDpi(VOID) { return USER_DEFAULT_SCREEN_DPI; }
VOID W32kPublishSystemInfo(VOID) { }
VOID W32kFitCursorToScreen(VOID) { }
VOID W32kCountDisplayChange(VOID) { }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return NULL; }
BOOLEAN W32kSourceHasMonitor(PW32K_PDEV Pdev) { (VOID)Pdev; return TRUE; }
BOOLEAN W32kIsDisplayDevicePresent(ULONG Number) { (VOID)Number; return TRUE; }
BOOLEAN W32kQueryOtherDisplayDevice(const ULONG *Known, ULONG Count, ULONG Index, PULONG Number)
{
    ULONG Display, Slot;

    for (Display = 0; Display < DISPLAYS; Display++)
    {
        for (Slot = 0; Slot < Count && Known[Slot] != Display; Slot++);
        if (Slot == Count && Index-- == 0)
        {
            *Number = Display;
            return TRUE;
        }
    }
    return FALSE;
}
BOOLEAN NTAPI W32kSessionOwnsConsole(VOID) { return Console; }
NTSTATUS W32kDisplayName(PW32K_PDEV Pdev, PWCHAR Name)
{
    wcscpy(Name, W32kIsStubDisplay(Pdev) ? W32K_STUB_DISPLAY_NAME : L"\\\\.\\DISPLAY1");
    if (!W32kIsStubDisplay(Pdev))
        Name[11] += (WCHAR)Pdev->DeviceNumber;
    return STATUS_SUCCESS;
}
DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    (VOID)Device; (VOID)Code; (VOID)In; (VOID)InSize; (VOID)Out; (VOID)OutSize; (VOID)Returned;
    return ERROR_INVALID_FUNCTION;
}
VOID W32kLeavePdev(PW32K_PDEV Pdev) { HOST_CHECK(!OffDesktop[Pdev->DeviceNumber]); OffDesktop[Pdev->DeviceNumber] = TRUE; }
PW32K_PDEV W32kOpenDetachedPdev(ULONG Number) { HOST_CHECK(OffDesktop[Number]); return &Pdevs[Number]; }
VOID W32kCloseDetachedPdev(PW32K_PDEV Pdev) { HOST_CHECK(OffDesktop[Pdev->DeviceNumber]); }
NTSTATUS W32kJoinPdev(ULONG Number, const DEVMODEW *Mode, PW32K_PDEV *Result)
{
    HOST_CHECK(OffDesktop[Number] && Mode == NULL);
    OffDesktop[Number] = FALSE;
    *Result = &Pdevs[Number];
    return STATUS_SUCCESS;
}
LONG W32kLoadMonitorScale(BOOLEAN DefaultUser, PCWSTR Monitor) { (VOID)DefaultUser; (VOID)Monitor; return 0; }
NTSTATUS NTAPI IoGetDeviceInterfaces(CONST GUID *Class, PDEVICE_OBJECT Device, ULONG Flags, PWSTR *List)
{
    (VOID)Class;
    (VOID)Device;
    (VOID)Flags;
    *List = NULL;
    return STATUS_NOT_FOUND;
}
NTSTATUS WddmBridgeQueryDisplayTarget(PCWSTR Device, LUID *Adapter, ULONG *Source, RXGK_TARGET_INFO_PACKET *Target)
{
    (VOID)Device;
    (VOID)Adapter;
    (VOID)Source;
    (VOID)Target;
    return STATUS_NOT_FOUND;
}

ULONG W32kQueryDisplayPdevs(PW32K_PDEV *Out, ULONG Count)
{
    ULONG Index, Found = 1;

    HOST_CHECK(Count >= DISPLAYS);
    Out[0] = Primary;
    for (Index = 0; Index < DISPLAYS; Index++)
    {
        if (&Pdevs[Index] != Primary && !OffDesktop[Index])
            Out[Found++] = &Pdevs[Index];
    }
    return Found;
}

PVOID NTAPI W32kCreateUserObject(W32K_USER_TYPE Type, SIZE_T Size, PVOID Owner, PHANDLE Handle)
{
    static ULONG Handles;
    PW32K_USER_OBJECT Object = calloc(1, Size);

    HOST_CHECK(Type == W32kUserMonitor && Owner == NULL);
    Object->Handle = (HANDLE)(ULONG_PTR)(0x00010000 + ++Handles * 0x10);
    Object->References = 1;
    *Handle = Object->Handle;
    return Object;
}

static DWORD APIENTRY GetModes(HANDLE Device, DWORD Size, DEVMODEW *Mode)
{
    (VOID)Device;
    if (Mode == NULL)
        return sizeof(*Mode);
    HOST_CHECK(Size >= sizeof(*Mode));
    memset(Mode, 0, sizeof(*Mode));
    Mode->dmSize = sizeof(*Mode);
    Mode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS | DM_DISPLAYORIENTATION;
    Mode->dmBitsPerPel = 32;
    Mode->dmPelsWidth = WIDTH;
    Mode->dmPelsHeight = HEIGHT;
    Mode->dmDisplayFrequency = 60;
    return sizeof(*Mode);
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    PCUNICODE_STRING Name = Attributes->ObjectName;
    WCHAR Last = Name->Buffer[Name->Length / sizeof(WCHAR) - 1];

    (VOID)Access;
    KeyOpens++;
    *Key = (HANDLE)(ULONG_PTR)(Last == L'O' ? MAP_KEY : DISPLAY_KEY + (Last - L'0'));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { (VOID)Key; return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length,
                               PULONG Returned)
{
    WCHAR Service[] = L"\\Registry\\Machine\\System\\Video0";
    PKEY_VALUE_PARTIAL_INFORMATION Info = Buffer;
    const VOID *Data = Service;
    ULONG Size = sizeof(Service);
    ULONG Index, Display;

    HOST_CHECK(Class == KeyValuePartialInformation);
    Info->Type = REG_SZ;
    if (Key == (HANDLE)(ULONG_PTR)MAP_KEY)
    {
        Service[RTL_NUMBER_OF(Service) - 2] = Name->Buffer[Name->Length / sizeof(WCHAR) - 1];
    }
    else
    {
        Display = (ULONG)((ULONG_PTR)Key - DISPLAY_KEY);
        HOST_CHECK(Display < DISPLAYS);
        for (Index = 0; Index < STORED_VALUES && wcscmp(Stored[Display][Index].Name, Name->Buffer) != 0; Index++);
        if (Index == STORED_VALUES)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        Info->Type = REG_DWORD;
        Data = &Stored[Display][Index].Data;
        Size = sizeof(ULONG);
        /* A second read gets the other answer, which changes nothing when each display is asked for once */
        if (wcscmp(Name->Buffer, L"Attach.ToDesktop") == 0 && AttachReads[Display]++ != 0)
        {
            OtherAttach = !Stored[Display][Index].Data;
            Data = &OtherAttach;
        }
    }
    Info->DataLength = Size;
    *Returned = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Size;
    HOST_CHECK(*Returned <= Length);
    memcpy(Info->Data, Data, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Size)
{
    ULONG Display = (ULONG)((ULONG_PTR)Key - DISPLAY_KEY);
    ULONG Index;

    (VOID)TitleIndex;
    HOST_CHECK(Display < DISPLAYS && Type == REG_DWORD && Size == sizeof(ULONG));
    for (Index = 0; Index < STORED_VALUES; Index++)
    {
        if (Stored[Display][Index].Name[0] == UNICODE_NULL)
            wcscpy(Stored[Display][Index].Name, Name->Buffer);
        if (wcscmp(Stored[Display][Index].Name, Name->Buffer) == 0)
        {
            Stored[Display][Index].Data = *(PULONG)Data;
            return STATUS_SUCCESS;
        }
    }
    HOST_CHECK_MSG(FALSE, "too many stored values");
    return STATUS_INSUFFICIENT_RESOURCES;
}

static LONG Place(ULONG Display, LONG x, LONG y, DWORD Flags)
{
    static const PCWSTR Names[DISPLAYS] = { L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY2" };
    UNICODE_STRING Name;
    DEVMODEW Mode;

    memset(&Mode, 0, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    RtlInitUnicodeString(&Name, Names[Display]);
    return W32kChangeDisplayMode(&Name, &Mode, Flags);
}

static VOID CheckReads(PCSTR Step)
{
    ULONG Display;

    for (Display = 0; Display < DISPLAYS; Display++)
    {
        HOST_CHECK_MSG(AttachReads[Display] <= 1, "%s: display %lu was asked for %lu times", Step, (unsigned long)Display + 1,
                       (unsigned long)AttachReads[Display]);
    }
}

static LONG Apply(VOID)
{
    UNICODE_STRING Name = { 0 };
    LONG Result;

    memset(AttachReads, 0, sizeof(AttachReads));
    Result = W32kChangeDisplayMode(&Name, NULL, 0);
    CheckReads("applied");
    return Result;
}

static VOID Check(PCSTR Step, ULONG Case, ULONG Main, LONG x, LONG y)
{
    const RECT *Monitor = &W32kMonitorViews[0].Monitor;
    const RECT *Other = &W32kMonitorViews[1].Monitor;

    HOST_CHECK(W32kMonitorCount == DISPLAYS && UserDepth == 0 && TopologyDepth == 0);
    HOST_CHECK_MSG(W32kMonitors[0]->Pdev == &Pdevs[Main] && Primary == &Pdevs[Main], "%s, case %lu: display %lu is the main one", Step,
                   (unsigned long)Case, (unsigned long)Primary->DeviceNumber + 1);
    HOST_CHECK(Monitor->left == 0 && Monitor->top == 0 && Monitor->right == WIDTH && Monitor->bottom == HEIGHT);
    HOST_CHECK_MSG(Other->left == x && Other->top == y && Other->right == x + WIDTH && Other->bottom == y + HEIGHT,
                   "%s, case %lu: the other display is at (%ld,%ld), not (%ld,%ld)", Step, (unsigned long)Case, (long)Other->left,
                   (long)Other->top, (long)x, (long)y);
}

#define STORE (CDS_UPDATEREGISTRY | CDS_NORESET)

/* The places of the second display beside the first one */
static const POINTL Beside[] = { { WIDTH, 0 }, { -WIDTH, 0 }, { 0, -HEIGHT }, { 0, HEIGHT } };

static VOID Arrange(ULONG Case)
{
    HOST_CHECK(Place(0, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Place(1, Beside[Case].x, Beside[Case].y, STORE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Apply() == DISP_CHANGE_SUCCESSFUL);
    Check("arranged", Case, 0, Beside[Case].x, Beside[Case].y);
}

static VOID TestStoredFirst(ULONG Case, DWORD Flag)
{
    Arrange(Case);
    HOST_CHECK(Place(1, 0, 0, STORE | Flag) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Place(0, -Beside[Case].x, -Beside[Case].y, STORE) == DISP_CHANGE_SUCCESSFUL);
    Check("stored", Case, 0, Beside[Case].x, Beside[Case].y);
    HOST_CHECK(Apply() == DISP_CHANGE_SUCCESSFUL);
    Check("applied", Case, 1, -Beside[Case].x, -Beside[Case].y);
}

static VOID TestStoredTwice(ULONG Case)
{
    Arrange(Case);
    HOST_CHECK(Place(1, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Apply() == DISP_CHANGE_SUCCESSFUL);
    Check("both stored at the origin", Case, 0, WIDTH, 0);
}

static VOID TestOneCall(ULONG Case, DWORD Flags)
{
    Arrange(Case);
    HOST_CHECK(Place(1, Beside[Case].x, Beside[Case].y, Flags) == DISP_CHANGE_SUCCESSFUL);
    Check("its own place", Case, 0, Beside[Case].x, Beside[Case].y);
    HOST_CHECK(Place(1, 0, 0, Flags) == DISP_CHANGE_SUCCESSFUL);
    Check("the place of the main display", Case, 0, WIDTH, 0);
}

static VOID StartSession(VOID)
{
    ULONG Index;

    for (Index = 0; Index < W32kMonitorCount; Index++)
        free(W32kMonitors[Index]);
    W32kMonitorCount = 0;
    Primary = OffDesktop[0] ? &Pdevs[1] : &Pdevs[0];
    HOST_CHECK(NT_SUCCESS(W32kCreateMonitors()));
    memset(AttachReads, 0, sizeof(AttachReads));
    W32kRestoreDisplayPlaces();
    CheckReads("a session");
}

static VOID TestSessionStart(ULONG Case)
{
    TestStoredFirst(Case, CDS_SET_PRIMARY);
    StartSession();
    Check("the next session", Case, 1, -Beside[Case].x, -Beside[Case].y);
    Arrange(Case);
    StartSession();
    Check("the session after it", Case, 0, Beside[Case].x, Beside[Case].y);
}

static VOID StartLate(ULONG Late)
{
    OffDesktop[Late] = TRUE;
    StartSession();
    HOST_CHECK(W32kMonitorCount == 1 && Primary == &Pdevs[!Late]);
    memset(AttachReads, 0, sizeof(AttachReads));
    InterlockedExchange(&Signals.Scan, TRUE);
    W32kProcessDisplayChanges();
    CheckReads("joined");
}

static VOID TestLateDisplay(ULONG Case, ULONG Late)
{
    TestStoredFirst(Case, CDS_SET_PRIMARY);
    StartLate(Late);
    Check(Late ? "the main one joined late" : "the other one joined late", Case, 1, -Beside[Case].x, -Beside[Case].y);
    Arrange(Case);
    StartLate(Late);
    Check(Late ? "the other one joined late again" : "the main one joined late again", Case, 0, Beside[Case].x, Beside[Case].y);
}

static VOID StoreAttach(ULONG Display, ULONG Attach)
{
    ULONG Index;

    for (Index = 0; Index < STORED_VALUES && wcscmp(Stored[Display][Index].Name, L"Attach.ToDesktop") != 0; Index++);
    HOST_CHECK(Index < STORED_VALUES);
    Stored[Display][Index].Data = Attach;
}

static VOID TestMainReturns(ULONG Case)
{
    TestStoredFirst(Case, CDS_SET_PRIMARY);
    HOST_CHECK(Place(0, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL);
    StoreAttach(1, FALSE);
    HOST_CHECK(Apply() == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(W32kMonitorCount == 1 && Primary == &Pdevs[0] && OffDesktop[1]);
    HOST_CHECK(Place(0, -Beside[Case].x, -Beside[Case].y, STORE) == DISP_CHANGE_SUCCESSFUL);
    StoreAttach(1, TRUE);
    HOST_CHECK(Apply() == DISP_CHANGE_SUCCESSFUL);
    Check("the main display is back", Case, 1, -Beside[Case].x, -Beside[Case].y);
}

/* The display in memory has the number of the first display, whose stored place is not its own */
static VOID TestServiceSession(ULONG Case)
{
    const RECT *Monitor = &W32kMonitorViews[0].Monitor;
    PW32K_MONITOR Created;
    ULONG Index;

    TestStoredFirst(Case, CDS_SET_PRIMARY);
    for (Index = 0; Index < W32kMonitorCount; Index++)
        free(W32kMonitors[Index]);
    W32kMonitorCount = 0;
    Console = FALSE;
    OffDesktop[0] = FALSE;
    OffDesktop[1] = TRUE;
    Primary = &Pdevs[0];
    Pdevs[0].Device = NULL;
    Pdevs[0].DeviceFile = NULL;
    HOST_CHECK(NT_SUCCESS(W32kCreateMonitors()));
    Created = W32kMonitors[0];
    KeyOpens = 0;
    W32kRestoreDisplayPlaces();
    HOST_CHECK_MSG(KeyOpens == 0, "a service, case %lu: %lu keys of a real display opened", (unsigned long)Case, (unsigned long)KeyOpens);
    HOST_CHECK(W32kMonitorCount == 1 && W32kMonitors[0] == Created && Primary == &Pdevs[0]);
    HOST_CHECK(wcscmp(W32kMonitorViews[0].Device, W32K_STUB_DISPLAY_NAME) == 0);
    HOST_CHECK_MSG(Monitor->left == 0 && Monitor->top == 0 && Monitor->right == WIDTH && Monitor->bottom == HEIGHT,
                   "a service, case %lu: its display is at (%ld,%ld)", (unsigned long)Case, (long)Monitor->left, (long)Monitor->top);
    HOST_CHECK(UserDepth == 0 && TopologyDepth == 0);
    Pdevs[0].Device = (PVOID)&DeviceFile;
    Pdevs[0].DeviceFile = &DeviceFile;
    OffDesktop[1] = FALSE;
    Console = TRUE;
    StartSession();
}

int main(void)
{
    ULONG Index;

    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    W32kTopologyLock = (HSEMAPHORE)(ULONG_PTR)1;
    W32kDisplaySignals = &Signals;
    for (Index = 0; Index < DISPLAYS; Index++)
    {
        Pdevs[Index].DeviceNumber = Index;
        Pdevs[Index].Device = (PVOID)&DeviceFile;
        Pdevs[Index].DeviceFile = &DeviceFile;
        Pdevs[Index].Driver = &Driver;
        Pdevs[Index].GdiInfo.ulHorzRes = WIDTH;
        Pdevs[Index].GdiInfo.ulVertRes = HEIGHT;
        Pdevs[Index].GdiInfo.cBitsPixel = 32;
        Pdevs[Index].GdiInfo.cPlanes = 1;
        Pdevs[Index].GdiInfo.ulVRefresh = 60;
    }
    Driver.Functions[INDEX_DrvGetModes] = (PFN)GetModes;

    StartSession();
    Check("nothing stored", 0, 0, WIDTH, 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Beside); Index++)
    {
        TestStoredFirst(Index, CDS_SET_PRIMARY);
        TestStoredFirst(Index, 0);
        TestStoredTwice(Index);
        TestOneCall(Index, CDS_SET_PRIMARY | CDS_UPDATEREGISTRY);
        TestOneCall(Index, CDS_SET_PRIMARY);
        TestSessionStart(Index);
        TestLateDisplay(Index, 1);
        TestLateDisplay(Index, 0);
        TestMainReturns(Index);
        TestServiceSession(Index);
    }
    return HOST_CHECK_DONE();
}
