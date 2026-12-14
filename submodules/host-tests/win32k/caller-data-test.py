#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check how the window manager services read and write the data of their caller
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
sources = {name: (root / 'subsystems/win/win32k/user/ntuser' / name).read_text(encoding='latin-1')
           for name in ('class.c', 'clipboard.c', 'display.c', 'ime.c', 'scrollex.c', 'sysparams.c')}
probe = (root / 'sdk/include/libernt/probe.h').read_text(encoding='latin-1')


def function(name, title, optional=False):
    found = re.search(r'(?ms)^' + title + r'\(.*?^\}\n', sources[name])
    if found is None and not optional:
        raise SystemExit(f'{name}: {title} not found')
    return found.group(0) if found else ''


def macro(title):
    found = re.search(r'(?m)^#define ' + title + r'\((?:.*\\\n)*.*\n', probe)
    if found is None:
        raise SystemExit(f'probe.h: {title} not found')
    return found.group(0)


def probe_array(name):
    found = re.search(r'(?ms)^static __inline\nVOID\nProbeArrayFor' + name + r'\(.*?^\}\n', probe)
    if found is None:
        raise SystemExit(f'probe.h: ProbeArrayFor{name} not found')
    return found.group(0)


def case(title):
    found = re.search(r'(?ms)^        case ' + title + r':\n        \{\n.*?^        \}\n', sources['sysparams.c'])
    if found is None:
        raise SystemExit(f'sysparams.c: {title} not found')
    return found.group(0)


ACCESS = ('FILTERKEYS', 'TOGGLEKEYS', 'MOUSEKEYS', 'STICKYKEYS', 'ACCESSTIMEOUT', 'SERIALKEYS', 'SOUNDSENTRY', 'HIGHCONTRAST')
METRICS = ('NONCLIENTMETRICS', 'MINIMIZEDMETRICS', 'ICONMETRICS')
ACTIONS = ['SPI_' + verb + name for name in ACCESS for verb in ('GET', 'SET')] + ['SPI_SET' + name for name in METRICS]

PREFIX = r'''
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define VOID void
#define CONST const
#define IN
#define APIENTRY
#define FASTCALL
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define NTAPI
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define ERROR 0
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INVALID_FLAGS 1004
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOACCESS 998
#define EXCEPTION_EXECUTE_HANDLER 1
#define CCHDEVICENAME 32
#define DISP_CHANGE_SUCCESSFUL 0
#define DISP_CHANGE_FAILED (-1)
#define DISP_CHANGE_BADFLAGS (-4)
#define DISP_CHANGE_BADPARAM (-5)
#define CDS_UPDATEREGISTRY 1
#define CDS_GLOBAL 8
#define CDS_VIDEOPARAMETERS 0x20
#define CDS_RESET 0x40000000
#define CDS_NORESET 0x10000000
#define JOB_OBJECT_UILIMIT_DISPLAYSETTINGS 0x10
#define CSF_ANSIPROC 8
#define W32PF_CLASSESREGISTERED 1
#define SPIF_PROTECT 0x80000
#define SPIF_UPDATEINIFILE 1
#define HCF_HOTKEYAVAILABLE 0x40
#define HCF_OPTION_NOTHEMECHANGE 0x1000
#define MKF_LEFTBUTTONDOWN 0x01000000
#define MKF_LEFTBUTTONSEL 0x10000000
#define MKF_MOUSEMODE 0x80000000
#define MKF_RIGHTBUTTONDOWN 0x02000000
#define MKF_RIGHTBUTTONSEL 0x20000000
#define KEY_DESKTOP 3
#define KEY_METRIC 5
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define IS_ATOM(x) (((ULONG_PTR)(x) > 0) && ((ULONG_PTR)(x) < 0x10000))
#define IS_INTRESOURCE(x) ((ULONG_PTR)(x) < 0x10000)
#define IsCallProcHandle(x) (((ULONG_PTR)(x) >> 16) == 0xFFFF)
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (OtherThread(), (a)) : (OtherThread(), (b)))
#define SpiStoreSzInt(...) ((void)0)
#define SpiStoreSz(...) ((void)0)
#define SpiStoreMetric(...) ((void)0)
#define SpiStoreFont(...) ((void)0)
typedef void *PVOID, *LPVOID, *HWND, *HRGN, *HINSTANCE, *HICON, *HCURSOR, *HBRUSH, *WNDPROC;
typedef unsigned char UCHAR;
typedef unsigned short USHORT, WORD, WCHAR, *PWSTR, *LPWSTR, RTL_ATOM;
typedef int INT, LONG, BOOL, NTSTATUS;
typedef unsigned int ULONG, DWORD, UINT, FLONG, *LPDWORD;
typedef uintptr_t ULONG_PTR, UINT_PTR, SIZE_T;
typedef char *LPSTR;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { LONG left, top, right, bottom; } RECT, RECTL, *LPRECT;
typedef struct { WCHAR dmDeviceName[32]; WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra; DWORD dmFields, Rest[36]; } DEVMODEW, *LPDEVMODEW, *PDEVMODEW;
typedef struct { DWORD cb; WCHAR DeviceName[32], DeviceString[128]; DWORD StateFlags; WCHAR DeviceID[128], DeviceKey[128]; } DISPLAY_DEVICEW, *PDISPLAY_DEVICEW;
typedef struct { UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPWSTR lpszMenuName, lpszClassName; HICON hIconSm; } WNDCLASSEXW;
typedef struct { LPSTR pszClientAnsiMenuName; LPWSTR pwszClientUnicodeMenuName; PUNICODE_STRING pusMenuName; } CLSMENUNAME, *PCLSMENUNAME;
typedef struct { char Class[160]; } CLS;
typedef struct { int Reference; } WND, *PWND;
typedef struct { int Unused; } USER_REFERENCE_ENTRY;
typedef struct { DWORD W32PF_flags; } PROCESSINFO, *PPROCESSINFO;
typedef struct { PVOID rpdesk; } THREADINFO, *PTHREADINFO;
typedef struct { ULONG cbSize; DWORD dwFlags, Rest[8]; } FILTERKEYS, *LPFILTERKEYS, TOGGLEKEYS, *LPTOGGLEKEYS, MOUSEKEYS, *LPMOUSEKEYS,
    STICKYKEYS, *LPSTICKYKEYS, ACCESSTIMEOUT, *LPACCESSTIMEOUT, SERIALKEYS, *LPSERIALKEYS, SOUNDSENTRYW, *LPSOUNDSENTRYW;
typedef struct { ULONG cbSize; DWORD dwFlags; LPWSTR lpszDefaultScheme; } HIGHCONTRASTW, *LPHIGHCONTRASTW;
typedef struct { ULONG cbSize; DWORD Rest[125]; } NONCLIENTMETRICSW, *LPNONCLIENTMETRICSW;
typedef struct { ULONG cbSize; int iWidth, iHorzGap, iVertGap, iArrange; } MINIMIZEDMETRICS, *LPMINIMIZEDMETRICS;
typedef struct { ULONG cbSize; DWORD Rest[26]; } ICONMETRICSW, *LPICONMETRICSW;
static struct
{
    FILTERKEYS filterkeys; TOGGLEKEYS togglekeys; MOUSEKEYS mousekeys; STICKYKEYS stickykeys; ACCESSTIMEOUT accesstimeout;
    SERIALKEYS serialkeys; SOUNDSENTRYW soundsentry; HIGHCONTRASTW highcontrast;
    NONCLIENTMETRICSW ncm; MINIMIZEDMETRICS mm; ICONMETRICSW im;
} gspv;
static const UNICODE_STRING __emptyUnicodeString;
typedef UINT HIMC;
typedef DWORD *PDWORD;
typedef struct { PVOID pClipBase; } WINSTATION_OBJECT, *PWINSTATION_OBJECT;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s: %s\n", Title, #c); fflush(stdout); _exit(1); } } while (0)
static const char *Title = "";
static unsigned char *User, *Kernel;
static size_t Page;
static sigjmp_buf Frames[8];
static volatile int Depth;
static void (*Other)(void);
static ULONG LastError;
static int Entered, References;

static void Fault(int Signal)
{
    if (Depth)
        siglongjmp(Frames[--Depth], 1);
    static const char Text[] = "FAIL the memory of the caller is used outside a guarded block\n";
    (void)!write(1, Text, sizeof(Text) - 1);
    _exit(1);
}
static void OtherThread(void)
{
    void (*Run)(void) = Other;
    Other = NULL;
    if (Run)
        Run();
}
static int Steps;
static void (*Action)(void);
static void Step(void)
{
    if (Steps-- > 0)
        Other = Step;
    else
        Action();
}
#define _SEH2_TRY if (!sigsetjmp(Frames[Depth++], 1)) { do
#define _SEH2_LEAVE break
#define _SEH2_EXCEPT(x) while (0); Depth--; } else
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION
static void ExRaiseAccessViolation(void)
{
    Fault(0);
}
static BOOL IsUserAddress(const volatile void *Address)
{
    return (const unsigned char *)Address >= User && (const unsigned char *)Address < Kernel;
}
#define MmUserProbeAddress (OtherThread(), (ULONG_PTR)Kernel)
static void ProbeForRead(const volatile void *Address, size_t Length, ULONG Alignment)
{
    if (Length && (!IsUserAddress(Address) || Length > (size_t)(Kernel - (const unsigned char *)Address)))
        ExRaiseAccessViolation();
}
static void ProbeForWrite(volatile void *Address, size_t Length, ULONG Alignment)
{
    ProbeForRead(Address, Length, Alignment);
    for (size_t n = 0; n < Length; n++)
        ((volatile unsigned char *)Address)[n] = ((volatile unsigned char *)Address)[n];
}
static ULONG ReadULongNoFence(const volatile void *Address)
{
    ULONG Value = *(const volatile ULONG *)Address;
    OtherThread();
    return Value;
}
#define RtlCopyMemory(d, s, n) CopyMemory((d), (s), (n), __builtin_object_size((d), 0), __builtin_object_size((s), 0))
static void CopyMemory(void *Target, const void *Source, size_t Length, size_t Room, size_t Available)
{
    CHECK(Length <= Room);
    CHECK(Length <= Available);
    for (size_t n = 0; n < Length; n++)
        ((volatile unsigned char *)Target)[n] = ((const volatile unsigned char *)Source)[n];
}
#define RtlZeroMemory(d, n) memset((d), 0, (n))
static void RtlInitEmptyUnicodeString(PUNICODE_STRING String, PWSTR Buffer, USHORT Size)
{
    String->Length = 0;
    String->MaximumLength = Size;
    String->Buffer = Buffer;
}
static void RtlCopyUnicodeString(PUNICODE_STRING Target, const UNICODE_STRING *Source)
{
    Target->Length = Source->Length < Target->MaximumLength ? Source->Length : Target->MaximumLength;
    memcpy(Target->Buffer, Source->Buffer, Target->Length);
}
static void SetLastNtError(NTSTATUS Status) { LastError = ERROR_NOACCESS; }
static void EngSetLastError(ULONG Error) { LastError = Error; }
static void UserEnterExclusive(void) { Entered++; }
static void UserEnterShared(void) { Entered++; }
static void UserLeave(void) { Entered--; }
static BOOL IntIsJobUiLimited(ULONG Limit) { return FALSE; }
static PVOID UserGetRemoteDisplayDevice(void) { return NULL; }
static PVOID gpdeskInputDesktop = &gpdeskInputDesktop;
static PTHREADINFO GetW32ThreadInfo(void) { static THREADINFO Thread; Thread.rpdesk = gpdeskInputDesktop; return &Thread; }
static PPROCESSINFO GetW32ProcessInfo(void) { static PROCESSINFO Process = { W32PF_CLASSESREGISTERED }; return &Process; }
static void UserRegisterSystemClasses(void) { }
static WND Window;
static PWND UserGetWindowObject(HWND Handle) { return Handle ? &Window : NULL; }
static void UserRefObjectCo(PWND Object, USER_REFERENCE_ENTRY *Entry) { References++; }
static void UserDerefObjectCo(PWND Object) { References--; }
static BOOL CheckWinstaAttributeAccess(DWORD Access, ULONG Error) { return TRUE; }
#define WINSTA_READATTRIBUTES 2
#define WINSTA_WRITEATTRIBUTES 0x10
#define ERROR_SUCCESS 0
#define ERROR_REQUIRES_INTERACTIVE_WINDOWSTATION 1459
static void UserAccessSettingsChanged(void) { }
static void SpiFixupValues(void) { }
static void InitMetrics(void) { }
enum { SM_CYCAPTION, SM_CYMENU, SM_CXSIZEFRAME, SM_CXPADDEDBORDER };
static INT UserGetSystemMetrics(INT Index) { return 0; }
static BOOL SpiNotifyNCMetricsChanged(INT Caption, INT Menu, INT Border) { return TRUE; }
static WCHAR gawcHighContrastScheme[8];
static BOOL SpiCopyHighContrastScheme(PWSTR Target, FLONG fl) { return TRUE; }
static BOOL SpiCaptureHighContrastScheme(PWSTR Source, FLONG fl) { return TRUE; }

#define IN
#define OUT
#define _In_
#define _Out_
#define _PRAGMA_WARNING_SUPPRESS(x)
#define INVALID_THREAD_ID 0xFFFFFFFFU
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define ERROR_CALL_NOT_IMPLEMENTED 120
#define IS_IMM_MODE() TRUE
#define UlongToHandle(x) ((PVOID)(ULONG_PTR)(x))
#define ExRaiseStatus(s) ExRaiseAccessViolation()
static PTHREADINFO gptiCurrent;
static PTHREADINFO IntTID2PTI(PVOID Id) { return NULL; }
static DWORD UserBuildHimcList(PTHREADINFO Thread, DWORD Count, HIMC *List)
{
    DWORD n;
    for (n = 0; n < Count && n < 2; n++)
        ((volatile HIMC *)List)[n] = 0x100 + n;
    return n;
}
static volatile int Asked;
static WINSTATION_OBJECT Station = { &Station };
static PWINSTATION_OBJECT IntGetWinStaForCbAccess(void) { References++; return &Station; }
static void ObDereferenceObject(PVOID Object) { References--; }
static BOOL IntIsFormatAvailable(PWINSTATION_OBJECT Object, UINT Format) { Asked++; return Format == 13; }

static DEVMODEW PassedMode;
static int Changes;
static LONG UserChangeDisplaySettings(PUNICODE_STRING Device, LPDEVMODEW Mode, DWORD Flags, LPVOID Parameter)
{
    Changes++;
    if (Mode)
        PassedMode = *Mode;
    return DISP_CHANGE_SUCCESSFUL;
}
static NTSTATUS UserEnumDisplayDevices(PUNICODE_STRING Device, DWORD Number, PDISPLAY_DEVICEW Data, DWORD Flags)
{
    Data->DeviceName[0] = 'D'; Data->DeviceName[1] = 0;
    Data->DeviceString[0] = 'S'; Data->DeviceString[1] = 0;
    Data->StateFlags = 5;
    Data->DeviceID[0] = 0;
    return STATUS_SUCCESS;
}
static int ScrollFails;
static DWORD IntScrollWindowEx(PWND Object, INT dx, INT dy, const RECT *Scroll, const RECT *Clip, HRGN Region, LPRECT Update, UINT Flags)
{
    if (ScrollFails)
        return ERROR;
    if (Update)
        *Update = (RECT){ 1, 2, 3, 4 };
    return 2;
}
static int Registrations;
static WNDCLASSEXW Registered;
static WCHAR RegisteredMenu[4];
static RTL_ATOM UserRegisterClass(const WNDCLASSEXW *Info, PUNICODE_STRING Name, PUNICODE_STRING Version, PUNICODE_STRING Menu, DWORD Id, DWORD Flags)
{
    Registrations++;
    Registered = *Info;
    if (Menu->Length)
        memcpy(RegisteredMenu, Menu->Buffer, Menu->Length < 8 ? Menu->Length : 8);
    return 0xC123;
}
'''

DRIVER = r'''
static void Protect(int Access) { CHECK(!mprotect(User, Page, Access)); }
static void Free(void) { Protect(PROT_NONE); }

static DEVMODEW *Mode(WORD Size)
{
    DEVMODEW *Input = (DEVMODEW *)User;
    memset(User, 0x77, Page);
    Input->dmSize = Size;
    Input->dmDriverExtra = 0;
    return Input;
}
static void GrowMode(void) { ((DEVMODEW *)User)->dmSize = 4000; }
static void CheckMode(LONG Result, WORD Size)
{
    CHECK(Result == DISP_CHANGE_SUCCESSFUL && Changes == 1);
    CHECK(PassedMode.dmSize == Size);
    CHECK(PassedMode.dmDriverExtra == 0);
    for (size_t n = Size; n < sizeof(PassedMode); n++)
        if (n < offsetof(DEVMODEW, dmSize) || n >= offsetof(DEVMODEW, dmFields))
            CHECK(((unsigned char *)&PassedMode)[n] == 0);
}
static void ModeWhole(void) { CheckMode(NtUserChangeDisplaySettings(NULL, Mode(sizeof(DEVMODEW)), 0, NULL), sizeof(DEVMODEW)); CHECK(PassedMode.Rest[35] == 0x77777777); }
static void ModeShort(void) { CheckMode(NtUserChangeDisplaySettings(NULL, Mode(100), 0, NULL), 100); }
static void ModeEmpty(void) { CheckMode(NtUserChangeDisplaySettings(NULL, Mode(0), 0, NULL), 0); }
static void ModeLong(void) { CheckMode(NtUserChangeDisplaySettings(NULL, Mode(500), 0, NULL), sizeof(DEVMODEW)); }
static void ModeGrows(void)
{
    for (int n = 0; n < 4; n++)
    {
        Mode(100);
        Changes = 0;
        Steps = n;
        Action = GrowMode;
        Other = Step;
        LONG Result = NtUserChangeDisplaySettings(NULL, (DEVMODEW *)User, 0, NULL);
        CHECK(PassedMode.dmSize <= sizeof(DEVMODEW));
        CheckMode(Result, PassedMode.dmSize);
    }
}
static void ModeNone(void) { CHECK(NtUserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL && Changes == 1); }
static void ModeFreed(void) { Free(); CHECK(NtUserChangeDisplaySettings(NULL, (DEVMODEW *)User, 0, NULL) == DISP_CHANGE_BADPARAM && !Changes); }
static void ModeKernel(void) { CHECK(NtUserChangeDisplaySettings(NULL, (DEVMODEW *)Kernel, 0, NULL) == DISP_CHANGE_BADPARAM && !Changes); }

static void GrowDevice(void) { ((PDISPLAY_DEVICEW)User)->cb = 4000; }
static NTSTATUS Device(DWORD Size) { memset(User, 0x77, Page); ((PDISPLAY_DEVICEW)User)->cb = Size; return NtUserEnumDisplayDevices(NULL, 0, (PDISPLAY_DEVICEW)User, 0); }
static void CheckDevice(NTSTATUS Status, size_t Size)
{
    PDISPLAY_DEVICEW Data = (PDISPLAY_DEVICEW)User;
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Data->cb == sizeof(*Data) && Data->DeviceName[0] == 'D');
    for (size_t n = offsetof(DISPLAY_DEVICEW, DeviceName) + 4; n < Size && n < offsetof(DISPLAY_DEVICEW, DeviceString); n++)
        CHECK(User[n] == 0);
    for (size_t n = offsetof(DISPLAY_DEVICEW, DeviceID); n < Size; n++)
        CHECK(User[n] == 0);
    CHECK(User[Size] == 0x77);
}
static void DeviceWhole(void) { CheckDevice(Device(sizeof(DISPLAY_DEVICEW)), sizeof(DISPLAY_DEVICEW)); }
static void DeviceShort(void) { CheckDevice(Device(424), 424); }
static void DeviceLong(void) { CheckDevice(Device(2000), sizeof(DISPLAY_DEVICEW)); }
static void DeviceGrows(void) { Other = GrowDevice; CheckDevice(Device(424), 424); }
static void DeviceEmpty(void) { CHECK(!NT_SUCCESS(Device(0))); }
static void DeviceFreed(void) { Free(); CHECK(!NT_SUCCESS(NtUserEnumDisplayDevices(NULL, 0, (PDISPLAY_DEVICEW)User, 0))); }

static const RECT Untouched = { 9, 9, 9, 9 };
static void ScrollWorks(void) { LPRECT Rect = (LPRECT)User; *Rect = Untouched; CHECK(NtUserScrollWindowEx(&Window, 1, 1, NULL, NULL, NULL, Rect, 0) == 2); CHECK(Rect->left == 1 && Rect->bottom == 4); }
static void ScrollRefused(void) { LPRECT Rect = (LPRECT)User; *Rect = Untouched; ScrollFails = 1; CHECK(NtUserScrollWindowEx(&Window, 1, 1, NULL, NULL, NULL, Rect, 0) == ERROR); CHECK(!memcmp(Rect, &Untouched, sizeof(RECT))); }
static void ScrollFreed(void) { Free(); CHECK(NtUserScrollWindowEx(&Window, 1, 1, NULL, NULL, NULL, (LPRECT)User, 0) == ERROR); CHECK(LastError == ERROR_NOACCESS); }
static void ScrollNone(void) { CHECK(NtUserScrollWindowEx(&Window, 1, 1, NULL, NULL, NULL, NULL, 0) == 2); }

static struct CALL { WNDCLASSEXW Info; UNICODE_STRING Name, Version, Menu; CLSMENUNAME MenuName; WCHAR Text[4], MenuText[4]; } *Call;
static RTL_ATOM Register(void) { return NtUserRegisterClassExWOW(&Call->Info, &Call->Name, &Call->Version, &Call->MenuName, 0, 0, NULL); }
static void NewClass(void)
{
    Call = (struct CALL *)User;
    memset(Call, 0, sizeof(*Call));
    Call->Info.cbSize = sizeof(WNDCLASSEXW);
    Call->Info.hInstance = User;
    Call->Text[0] = 'C'; Call->MenuText[0] = 'M';
    Call->Name = Call->Version = (UNICODE_STRING){ 2, 4, Call->Text };
    Call->Menu = (UNICODE_STRING){ 2, 4, Call->MenuText };
    Call->MenuName.pusMenuName = &Call->Menu;
}
static void Refused(void) { CHECK(Register() == 0); CHECK(Registrations == 0); CHECK(LastError == ERROR_INVALID_PARAMETER); }
static void ClassGood(void) { NewClass(); CHECK(Register() == 0xC123); CHECK(Registrations == 1 && RegisteredMenu[0] == 'M' && !LastError); }
static void ClassSize(void) { NewClass(); Call->Info.cbSize = 4; Refused(); }
static void ClassExtra(void) { NewClass(); Call->Info.cbClsExtra = -100; Refused(); }
static void WindowExtra(void) { NewClass(); Call->Info.cbWndExtra = -1; Refused(); }
static void ClassInstance(void) { NewClass(); Call->Info.hInstance = NULL; Refused(); }
static void ClassOddName(void) { NewClass(); Call->Name.Length = 3; Refused(); }
static void ClassOddMenu(void) { NewClass(); Call->Menu.Length = 3; Refused(); }
static void ClassNoName(void) { NewClass(); Call->Name.Length = 0; Refused(); }
static void ClassNoVersion(void) { NewClass(); Call->Version.Length = 0; Refused(); }
static void ClassMenu(void) { NewClass(); Call->Menu.Length = 0; Refused(); }
static void ClassFreed(void) { NewClass(); Free(); CHECK(Register() == 0); CHECK(Registrations == 0 && LastError == ERROR_NOACCESS); }
static void ClassKernelName(void) { NewClass(); Call->Name.Buffer = (PWSTR)Kernel; CHECK(Register() == 0); CHECK(Registrations == 0 && LastError == ERROR_NOACCESS); }
static void MoveMenu(void) { Call->MenuName.pusMenuName = (PUNICODE_STRING)Kernel; }
static void ClassMenuMoves(void)
{
    for (int n = 0; n < 12; n++)
    {
        NewClass();
        *(PUNICODE_STRING)Kernel = (UNICODE_STRING){ 2, 4, (PWSTR)User + 1000 };
        ((PWSTR)User)[1000] = 'K';
        RegisteredMenu[0] = 0;
        Steps = n;
        Action = MoveMenu;
        Other = Step;
        Register();
        Other = NULL;
        CHECK(RegisteredMenu[0] != 'K');
    }
}

#define CALL(a) SpiGetSet(a, 0, User, SPIF_PROTECT)
static int Cases, Failures;
static void FillActions(ULONG Size) { memset(User, 0x33, Page); *(ULONG *)User = Size; memset(&gspv, 0x44, sizeof(gspv)); }
static void ListGood(void)
{
    HIMC *List = (HIMC *)User;
    DWORD *Count = (DWORD *)(User + 64);

    memset(User, 0, Page);
    CHECK(NtUserBuildHimcList(0, 5, List, Count) == STATUS_SUCCESS);
    CHECK(*Count == 2 && List[0] == 0x100 && List[1] == 0x101 && !List[2]);
}
static void ListWraps(void)
{
    memset(Kernel, 0xEE, Page);
    NTSTATUS Status = NtUserBuildHimcList(0, 0x40000000, (HIMC *)Kernel, (DWORD *)User);
    for (size_t n = 0; n < Page; n++)
        CHECK(Kernel[n] == 0xEE);
    CHECK(Status == STATUS_UNSUCCESSFUL);
}
static void FormatsGood(void)
{
    UINT *Formats = (UINT *)User;

    Formats[0] = 1;
    Formats[1] = 13;
    CHECK(NtUserGetPriorityClipboardFormat(Formats, 2) == 13 && NtUserGetPriorityClipboardFormat(Formats, 1) == -1);
}
static void FormatsNone(void)
{
    CHECK(NtUserGetPriorityClipboardFormat((UINT *)User, 0) == -1 && !Asked);
}
static void FormatsWrap(void)
{
    memset(Kernel, 0, Page);
    CHECK(NtUserGetPriorityClipboardFormat((UINT *)Kernel, 0x40000000) == 0 && !Asked);
}

static void Run(const char *Name, void (*Case)(void))
{
    pid_t Child = fork();
    int Status;

    Cases++;
    if (!Child)
    {
        Title = Name;
        Case();
        CHECK(!Entered && !References && !Depth);
        _exit(0);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child)
    {
        printf("the case %s could not run\n", Name);
        exit(2);
    }
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        printf("FAIL %s\n", Name);
        Failures++;
    }
}
static const struct { const char *Name; UINT Number; ULONG Size; void *Value; } *Current, Actions[] = { ACTIONS };
static BOOL Sets(void) { return !strncmp(Current->Name, "SPI_SET", 7); }
static BOOL Metrics(void) { return Sets() && strstr(Current->Name, "METRICS"); }
static void ActionWorks(void)
{
    FillActions(Metrics() ? 4 : Current->Size);
    CHECK(CALL(Current->Number) != 0);
    if (Current->Number == SPI_SETHIGHCONTRAST)
        CHECK(gspv.highcontrast.dwFlags == 0x33332373 && gspv.highcontrast.lpszDefaultScheme == gawcHighContrastScheme);
    else
        CHECK(*(ULONG *)Current->Value == (Sets() ? Current->Size : 0x44444444));
    if (Sets() && Current->Number != SPI_SETHIGHCONTRAST)
        CHECK(((unsigned char *)Current->Value)[Metrics() ? 4 : Current->Size - 1] == 0x33);
    if (!Sets())
        CHECK(User[4] == 0x44);
}
static void ActionFreed(void) { FillActions(Current->Size); Free(); CHECK(CALL(Current->Number) == 0); CHECK(LastError == ERROR_NOACCESS); }
static void ActionReadOnly(void)
{
    FillActions(Current->Size);
    Protect(PROT_READ);
    CHECK(!CALL(Current->Number) == !Sets());
}
static void ActionSize(void) { FillActions(Current->Size - 4); CHECK(CALL(Current->Number) == 0); CHECK(((unsigned char *)Current->Value)[5] == 0x44); }
static void ActionNull(void) { CHECK(SpiGetSet(Current->Number, 0, NULL, SPIF_PROTECT) == 0); }

int main(void)
{
    char Name[80];

    Page = sysconf(_SC_PAGESIZE);
    User = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (User == MAP_FAILED)
        return 2;
    Kernel = User + Page;
    signal(SIGSEGV, Fault);
    signal(SIGBUS, Fault);
    setvbuf(stdout, NULL, _IONBF, 0);
    Run("mode: whole structure", ModeWhole);
    Run("mode: shorter structure", ModeShort);
    Run("mode: size 0", ModeEmpty);
    Run("mode: longer structure", ModeLong);
    Run("mode: size grows during the call", ModeGrows);
    Run("mode: none", ModeNone);
    Run("mode: freed", ModeFreed);
    Run("mode: kernel address", ModeKernel);
    Run("device: whole structure", DeviceWhole);
    Run("device: shorter structure", DeviceShort);
    Run("device: longer structure", DeviceLong);
    Run("device: size grows during the call", DeviceGrows);
    Run("device: size 0", DeviceEmpty);
    Run("device: freed", DeviceFreed);
    Run("scroll: works", ScrollWorks);
    Run("scroll: fails", ScrollRefused);
    Run("scroll: rectangle freed", ScrollFreed);
    Run("scroll: no rectangle", ScrollNone);
    Run("class: good", ClassGood);
    Run("class: wrong size", ClassSize);
    Run("class: negative class bytes", ClassExtra);
    Run("class: negative window bytes", WindowExtra);
    Run("class: no instance", ClassInstance);
    Run("class: odd name length", ClassOddName);
    Run("class: odd menu length", ClassOddMenu);
    Run("class: empty name", ClassNoName);
    Run("class: empty version", ClassNoVersion);
    Run("class: empty menu name", ClassMenu);
    Run("class: freed", ClassFreed);
    Run("class: name in the kernel", ClassKernelName);
    Run("class: menu name moves during the call", ClassMenuMoves);
    Run("context list: good", ListGood);
    Run("context list: size wraps", ListWraps);
    Run("format list: good", FormatsGood);
    Run("format list: empty", FormatsNone);
    Run("format list: size wraps", FormatsWrap);
    for (size_t n = 0; n < sizeof(Actions) / sizeof(Actions[0]); n++)
    {
        Current = &Actions[n];
        snprintf(Name, sizeof(Name), "%s: works", Current->Name);
        Run(Name, ActionWorks);
        snprintf(Name, sizeof(Name), "%s: freed", Current->Name);
        Run(Name, ActionFreed);
        snprintf(Name, sizeof(Name), "%s: read only", Current->Name);
        Run(Name, ActionReadOnly);
        if (Metrics())
            continue;
        snprintf(Name, sizeof(Name), "%s: wrong size", Current->Name);
        Run(Name, ActionSize);
        snprintf(Name, sizeof(Name), "%s: no structure", Current->Name);
        Run(Name, ActionNull);
    }
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

MEMBERS = dict(zip(ACCESS + METRICS, ('filterkeys', 'togglekeys', 'mousekeys', 'stickykeys', 'accesstimeout', 'serialkeys',
                                      'soundsentry', 'highcontrast', 'ncm', 'mm', 'im')))
TYPES = {'SOUNDSENTRY': 'SOUNDSENTRYW', 'HIGHCONTRAST': 'HIGHCONTRASTW', 'NONCLIENTMETRICS': 'NONCLIENTMETRICSW', 'ICONMETRICS': 'ICONMETRICSW'}

copy = function('sysparams.c', r'static\nUINT_PTR\nSpiMemCopy')
if copy.count('(ULONG_PTR)pvDst < MmUserProbeAddress') != 1:
    raise SystemExit('SpiMemCopy: the test of the address has changed')
parts = [PREFIX]
parts += ['enum { ' + ', '.join(ACTIONS) + ' };\n']
parts += [macro(name) for name in ('ProbeForReadGenericType', 'ProbeForReadUshort', 'ProbeForReadUint', 'ProbeForReadPointer',
                                   'ProbeForReadUnicodeString')]
parts += [copy.replace('(ULONG_PTR)pvDst < MmUserProbeAddress', 'IsUserAddress(pvDst)')]
parts += [function('sysparams.c', r'static inline\nBOOL\nSpiCallerMay' + name) for name in ('Read', 'Write')]
parts += [function('sysparams.c', r'static\nBOOL\nSpiCheckSize', True)]
parts += [function('sysparams.c', r'static(?: inline)?\nUINT_PTR\n' + name) for name in ('SpiGet', 'SpiSet', 'SpiGetEx')]
parts += ['static UINT_PTR SpiGetSet(UINT uiAction, UINT uiParam, PVOID pvParam, FLONG fl)\n{\n    switch (uiAction)\n    {\n',
          *map(case, ACTIONS), '    }\n    return 0;\n}\n']
parts += [function('display.c', r'LONG\nAPIENTRY\nNtUserChangeDisplaySettings'),
          function('display.c', r'NTSTATUS\nNTAPI\nNtUserEnumDisplayDevices'),
          function('scrollex.c', r'DWORD APIENTRY\nNtUserScrollWindowEx'),
          function('class.c', r'RTL_ATOM\nAPIENTRY\nNtUserRegisterClassExWOW')]
parts += [probe_array('Read'), probe_array('Write'), '#define sizeof (ULONG)sizeof\n',
          function('ime.c', r'NTSTATUS\s+(?:APIENTRY|NTAPI)\nNtUserBuildHimcList'),
          function('clipboard.c', r'INT APIENTRY\nNtUserGetPriorityClipboardFormat'), '#undef sizeof\n']
table = ', '.join('{ "%s", %s, sizeof(%s), &gspv.%s }' % (name, name, TYPES.get(name[7:], name[7:]), MEMBERS[name[7:]]) for name in ACTIONS)
parts += [DRIVER.replace('ACTIONS', table, 1)]

with tempfile.TemporaryDirectory(prefix='caller-data-') as work:
    work = pathlib.Path(work)
    (work / 'test.c').write_text('\n'.join(parts), encoding='latin-1')
    subprocess.run([args.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration', '-ftrivial-auto-var-init=pattern',
                    str(work / 'test.c'), '-o', str(work / 'test')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
