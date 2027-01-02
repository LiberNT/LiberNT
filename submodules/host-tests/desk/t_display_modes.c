/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The settings page works with every current display mode and without any
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/cpl/desk/settings.c"
#include <hostcheck.h>

int fork(void);
int waitpid(int, int *, int);
void _exit(int);

#define PAGE ((HWND)0x1000)
#define ALWAYS 1000

typedef struct _MODE
{
    DWORD Width, Height, Bits, Frequency;
} MODE;

typedef struct _DISPLAY_CASE
{
    const char *Name;
    UINT Adapters;
    MODE Current;
    DWORD CapsWidth, CapsHeight;
    MODE Listed[5];
    MODE Shown;
    UINT Position;
    BOOL Changes;
} DISPLAY_CASE;

HINSTANCE hApplet;
GLOBAL_DATA g_GlobalData;

static const DISPLAY_CASE *Case;
static PVOID PageData;
static UINT AllocationsLeft, Blocks, Disabled, Changed, Answer;
static MODE Last, Shown;
static UINT Position;
static WCHAR Text[64];
static DWORD ChosenDepth, ChosenPosition;

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Block;

    (void)Heap;
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft != ALWAYS)
        AllocationsLeft--;
    Block = malloc(Size);
    memset(Block, (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xCC, Size);
    Blocks++;
    return Block;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap;
    (void)Flags;
    if (Block)
        Blocks--;
    free(Block);
    return TRUE;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    (void)Window;
    (void)Index;
    return (LONG_PTR)PageData;
}

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    (void)Window;
    (void)Index;
    PageData = (PVOID)Value;
    return 0;
}

HWND WINAPI GetDlgItem(HWND Window, INT Item)
{
    (void)Window;
    return (HWND)(LONG_PTR)Item;
}

HWND WINAPI GetParent(HWND Window)
{
    return Window;
}

BOOL WINAPI EnableWindow(HWND Window, BOOL Enable)
{
    (void)Window;
    if (!Enable)
        Disabled++;
    return TRUE;
}

HDC WINAPI GetDC(HWND Window)
{
    (void)Window;
    return (HDC)3;
}

INT WINAPI ReleaseDC(HWND Window, HDC Dc)
{
    (void)Window;
    (void)Dc;
    return 1;
}

BOOL WINAPI GetClientRect(HWND Window, LPRECT Area)
{
    (void)Window;
    memset(Area, 0, sizeof(*Area));
    return TRUE;
}

HDC WINAPI CreateCompatibleDC(HDC Dc)
{
    (void)Dc;
    return NULL;
}

BOOL WINAPI InvalidateRect(HWND Window, const RECT *Area, BOOL Erase)
{
    (void)Window;
    (void)Area;
    (void)Erase;
    return TRUE;
}

BOOL WINAPI ShowWindow(HWND Window, INT Command)
{
    (void)Window;
    (void)Command;
    return TRUE;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Length)
{
    static const WCHAR Resolution[] = L"%lux%lu";

    (void)Instance;
    (void)Length;
    memcpy(Buffer, Id == IDS_PIXEL ? Resolution : L"", Id == IDS_PIXEL ? sizeof(Resolution) : sizeof(WCHAR));
    return 1;
}

HANDLE WINAPI LoadImageW(HINSTANCE Instance, LPCWSTR Name, UINT Type, INT Width, INT Height, UINT Flags)
{
    (void)Instance;
    (void)Name;
    (void)Type;
    (void)Width;
    (void)Height;
    (void)Flags;
    return NULL;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    (void)Window;
    (void)First;
    (void)Second;
    return Message == MSLM_GETCURSEL ? -1 : 0;
}

LRESULT WINAPI SendDlgItemMessageW(HWND Window, INT Item, UINT Message, WPARAM First, LPARAM Second)
{
    (void)Window;
    (void)First;
    if (Item == IDC_SETTINGS_RESOLUTION && Message == TBM_SETPOS)
        Position = (UINT)Second;
    if (Item == IDC_SETTINGS_RESOLUTION_TEXT && Message == WM_SETTEXT)
        memcpy(Text, (PVOID)Second, sizeof(Text));
    if (Item == IDC_SETTINGS_MONSEL && Message == MSLM_SETMONITORSINFO)
    {
        Shown.Width = ((PMONSL_MONINFO)Second)->Size.cx;
        Shown.Height = ((PMONSL_MONINFO)Second)->Size.cy;
    }
    if (Item == IDC_SETTINGS_BPP && Message == CB_GETITEMDATA)
        return ChosenDepth;
    if (Item == IDC_SETTINGS_RESOLUTION && Message == TBM_GETPOS)
        return ChosenPosition;
    return Message == CB_FINDSTRINGEXACT ? CB_ERR : 0;
}

HDC WINAPI CreateICW(LPCWSTR Driver, LPCWSTR Device, LPCWSTR Port, const DEVMODEW *Mode)
{
    (void)Driver;
    (void)Device;
    (void)Port;
    (void)Mode;
    return (HDC)2;
}

BOOL WINAPI DeleteDC(HDC Dc)
{
    (void)Dc;
    return TRUE;
}

INT WINAPI GetDeviceCaps(HDC Dc, INT Index)
{
    (void)Dc;
    switch (Index)
    {
        case PLANES: return 1;
        case BITSPIXEL: return Case->Current.Bits;
        case HORZRES: return Case->CapsWidth;
        case VERTRES: return Case->CapsHeight;
    }
    return 0;
}

BOOL WINAPI EnumDisplayDevicesW(LPCWSTR Device, DWORD Index, PDISPLAY_DEVICEW Info, DWORD Flags)
{
    (void)Device;
    (void)Flags;
    if (Index >= Case->Adapters)
        return FALSE;
    memset(Info, 0, sizeof(*Info));
    Info->cb = sizeof(*Info);
    Info->DeviceName[0] = Info->DeviceString[0] = Info->DeviceKey[0] = Info->DeviceID[0] = 'D';
    Info->StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    return TRUE;
}

BOOL WINAPI EnumDisplaySettingsExW(LPCWSTR Device, DWORD Index, LPDEVMODEW Info, DWORD Flags)
{
    const MODE *Mode;

    (void)Device;
    (void)Flags;
    if (Index == ENUM_CURRENT_SETTINGS)
        Mode = &Case->Current;
    else if (Index < _countof(Case->Listed) && Case->Listed[Index].Width != 0)
        Mode = &Case->Listed[Index];
    else
        return FALSE;
    Info->dmPelsWidth = Mode->Width;
    Info->dmPelsHeight = Mode->Height;
    Info->dmBitsPerPel = Mode->Bits;
    Info->dmDisplayFrequency = Mode->Frequency;
    Info->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    return TRUE;
}

LONG WINAPI ChangeDisplaySettingsExW(LPCWSTR Device, LPDEVMODEW Info, HWND Window, DWORD Flags, LPVOID Parameter)
{
    (void)Device;
    (void)Window;
    (void)Flags;
    (void)Parameter;
    Changed++;
    Last.Width = Info->dmPelsWidth;
    Last.Height = Info->dmPelsHeight;
    Last.Bits = Info->dmBitsPerPel;
    Last.Frequency = Info->dmDisplayFrequency;
    return DISP_CHANGE_SUCCESSFUL;
}

INT_PTR WINAPI DialogBoxParamW(HINSTANCE Instance, LPCWSTR Name, HWND Parent, DLGPROC Procedure, LPARAM Parameter)
{
    (void)Instance;
    (void)Name;
    (void)Parent;
    (void)Procedure;
    (void)Parameter;
    return Answer;
}

static void PressOk(UINT Button)
{
    NMHDR Header = { PAGE, 0, PSN_APPLY };

    Answer = Button;
    Changed = 0;
    SettingsPageProc(PAGE, WM_NOTIFY, 0, (LPARAM)&Header);
}

static BOOL Same(const MODE *First, const MODE *Second)
{
    return First->Width == Second->Width && First->Height == Second->Height &&
           First->Bits == Second->Bits && First->Frequency == Second->Frequency;
}

static void OpenPage(UINT Allocations)
{
    AllocationsLeft = Allocations;
    SettingsPageProc(PAGE, WM_INITDIALOG, 0, 0);
    AllocationsLeft = ALWAYS;
}

static void ClosePage(void)
{
    SettingsPageProc(PAGE, WM_DESTROY, 0, 0);
    HOST_CHECK_MSG(Blocks == 0, "%s: %u blocks left", Case->Name, Blocks);
}

static BOOL TextIs(const MODE *Mode)
{
    char Wanted[64] = "";
    UINT Index;

    if (Mode->Width != 0)
        snprintf(Wanted, sizeof(Wanted), "%ux%u", (UINT)Mode->Width, (UINT)Mode->Height);
    for (Index = 0; Wanted[Index] != 0 && Text[Index] == (WCHAR)Wanted[Index]; Index++)
        ;
    return Wanted[Index] == 0 && Text[Index] == 0;
}

static void ShowAndApply(UINT Button)
{
    OpenPage(ALWAYS);
    HOST_CHECK_MSG(TextIs(&Case->Shown), "%s: wrong text", Case->Name);
    HOST_CHECK_MSG(Shown.Width == Case->Shown.Width && Shown.Height == Case->Shown.Height,
                   "%s: shows %ux%u", Case->Name, (UINT)Shown.Width, (UINT)Shown.Height);
    HOST_CHECK_MSG(Position == Case->Position, "%s: slider at %u", Case->Name, Position);
    HOST_CHECK_MSG((Disabled != 0) == (Case->Shown.Width == 0), "%s: %u disabled", Case->Name, Disabled);
    PressOk(Button);
    HOST_CHECK_MSG(Changed == (Case->Changes ? (Button == IDNO ? 2u : 1u) : 0u),
                   "%s: changed %u times", Case->Name, Changed);
    if (Case->Changes)
        HOST_CHECK_MSG(Same(&Last, Button == IDNO ? &Case->Current : &Case->Shown),
                       "%s: ends with %ux%u", Case->Name, (UINT)Last.Width, (UINT)Last.Height);
    if (Button == IDYES)
    {
        PressOk(Button);
        HOST_CHECK_MSG(Changed == 0, "%s: changed again", Case->Name);
    }
    ClosePage();
}

static void AcceptMode(UINT Unused)
{
    (void)Unused;
    ShowAndApply(IDYES);
}

static void RefuseMode(UINT Unused)
{
    (void)Unused;
    ShowAndApply(IDNO);
}

static void RunOutOfMemory(UINT Allocations)
{
    OpenPage(Allocations);
    PressOk(IDYES);
    HOST_CHECK_MSG(Changed == 0 || Case->Changes, "%s: changed after %u allocations", Case->Name, Allocations);
    ClosePage();
}

static void Choose(UINT Unused)
{
    static const struct
    {
        BOOL Depth;
        DWORD Value;
        MODE Result;
    } Steps[] =
    {
        { FALSE, 0, { 640, 480, 32, 60 } },
        { FALSE, 1, { 800, 600, 32, 60 } },
        { TRUE, 16, { 800, 600, 16, 60 } },
        { TRUE, 32, { 800, 600, 32, 60 } },
        { FALSE, 2, { 1024, 768, 16, 60 } },
        { TRUE, 32, { 800, 600, 32, 60 } },
        { FALSE, 2, { 1024, 768, 16, 60 } },
        { TRUE, 8, { 640, 480, 8, 60 } },
        { FALSE, 1, { 800, 600, 16, 60 } },
        { TRUE, 8, { 640, 480, 8, 60 } },
        { FALSE, 2, { 1024, 768, 16, 60 } },
    };
    UINT Index;

    (void)Unused;
    OpenPage(ALWAYS);
    for (Index = 0; Index < _countof(Steps); Index++)
    {
        ChosenDepth = Steps[Index].Depth ? Steps[Index].Value : 0;
        ChosenPosition = Steps[Index].Value;
        if (Steps[Index].Depth)
            SettingsPageProc(PAGE, WM_COMMAND, MAKEWPARAM(IDC_SETTINGS_BPP, CBN_SELCHANGE), 0);
        else
            SettingsPageProc(PAGE, WM_HSCROLL, TB_ENDTRACK, 0);
        HOST_CHECK_MSG(TextIs(&Steps[Index].Result), "step %u: wrong text", Index);
        PressOk(IDYES);
        HOST_CHECK_MSG(Changed == 1 && Same(&Last, &Steps[Index].Result), "step %u: %u changes, %ux%u with %u bits",
                       Index, Changed, (UINT)Last.Width, (UINT)Last.Height, (UINT)Last.Bits);
    }
}

static void Isolated(void (*Test)(UINT), UINT Argument, const char *What)
{
    int Status = 0, Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        unsigned Before = HostCheckFailures;

        Test(Argument);
        fflush(NULL);
        _exit(HostCheckFailures != Before);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(Status == 0, "%s: %s %u: status %#x", Case->Name, What, Argument, Status);
}

int main(void)
{
    static const DISPLAY_CASE Cases[] =
    {
        { "listed mode", 1, { 800, 600, 32, 60 }, 800, 600,
          { { 640, 480, 32, 60 }, { 800, 600, 32, 60 }, { 1024, 768, 32, 60 } }, { 800, 600, 32, 60 }, 1, FALSE },
        { "scaled desktop", 1, { 1920, 1080, 32, 60 }, 1536, 864,
          { { 640, 480, 32, 60 }, { 1280, 720, 32, 60 }, { 1920, 1080, 32, 60 } }, { 1920, 1080, 32, 60 }, 2, FALSE },
        { "scaled to a listed size", 1, { 1920, 1080, 32, 60 }, 1280, 720,
          { { 640, 480, 32, 60 }, { 1280, 720, 32, 60 }, { 1920, 1080, 32, 60 } }, { 1920, 1080, 32, 60 }, 2, FALSE },
        { "mode not listed", 1, { 1366, 768, 32, 60 }, 1366, 768,
          { { 1024, 768, 32, 60 }, { 640, 480, 32, 60 }, { 1280, 720, 32, 60 } }, { 1024, 768, 32, 60 }, 1, TRUE },
        { "mode too small to list", 1, { 320, 200, 32, 60 }, 320, 200,
          { { 320, 200, 32, 60 }, { 800, 600, 32, 60 }, { 640, 480, 32, 60 } }, { 800, 600, 32, 60 }, 1, TRUE },
        { "no usable mode", 1, { 320, 200, 32, 60 }, 320, 200, { { 320, 200, 32, 60 } }, { 0 }, 0, FALSE },
        { "no adapter", 0, { 0 }, 0, 0, { { 0 } }, { 0 }, 0, FALSE },
    };
    static const DISPLAY_CASE Choices =
        { "choices", 1, { 800, 600, 32, 60 }, 800, 600,
          { { 640, 480, 8, 60 }, { 640, 480, 32, 60 }, { 800, 600, 16, 60 }, { 800, 600, 32, 60 }, { 1024, 768, 16, 60 } },
          { 800, 600, 32, 60 }, 1, FALSE };
    UINT Index, Allocations;

    Case = &Choices;
    Isolated(Choose, 0, "steps");
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        Case = &Cases[Index];
        Isolated(AcceptMode, 0, "accept");
        Isolated(RefuseMode, 0, "refuse");
        for (Allocations = 0; Allocations < 12; Allocations++)
            Isolated(RunOutOfMemory, Allocations, "allocations");
    }
    return HOST_CHECK_DONE();
}
