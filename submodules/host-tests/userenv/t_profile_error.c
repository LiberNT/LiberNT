/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The profile error box waits as long as the policy says and keeps its own countdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include "dll/win32/userenv/misc.c"
#include <hostcheck.h>

int fork(void);
int waitpid(int, int *, int);
void _exit(int);

#define KEY_WINLOGON ((HKEY)0x100)
#define KEY_POLICY ((HKEY)0x101)
#define TEXT_LIMIT 4096

typedef struct _STORED
{
    DWORD Type, Size, Number;
} STORED;

typedef struct _WAIT_CASE
{
    const char *Name;
    STORED Policy, Winlogon;
    UINT Wanted;
} WAIT_CASE;

typedef struct _BOX
{
    DLGPROC Proc;
    LONG_PTR User;
    BOOL Timer, Closed, Hidden, LabelHidden;
    WCHAR Countdown[16];
    WCHAR Text[TEXT_LIMIT];
    UINT Length;
} BOX;

HINSTANCE hInstance = (HINSTANCE)0x10;

static const char *Scenario;
static STORED Policy, Winlogon;
static BOX Boxes[3];
static UINT BoxCount;
static void (*Actions[3])(HWND);

static BOX *GetBox(HWND Window)
{
    return &Boxes[(ULONG_PTR)Window - 1];
}

static BOOL IsText(const WCHAR *Text, const char *Wanted)
{
    while (*Wanted != 0 && *Text == (WCHAR)*Wanted)
        Text++, Wanted++;
    return *Wanted == 0 && *Text == 0;
}

static BOOL EndsWith(LPCWSTR Text, const char *Tail)
{
    size_t Length = 0;

    while (Text[Length] != 0)
        Length++;
    return Length >= strlen(Tail) && IsText(Text + Length - strlen(Tail), Tail);
}

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    (void)Format;
    return 0;
}

static HKEY FindKey(HKEY Root, LPCWSTR Name)
{
    HOST_CHECK(Root == HKEY_LOCAL_MACHINE);
    if (EndsWith(Name, "Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"))
        return KEY_WINLOGON;
    return EndsWith(Name, "Software\\Policies\\Microsoft\\Windows\\System") ? KEY_POLICY : NULL;
}

LONG WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Key)
{
    (void)Options;
    (void)Access;
    *Key = FindKey(Root, Name);
    return *Key != NULL ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    (void)Key;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    const STORED *Stored = Key == KEY_POLICY ? &Policy : &Winlogon;
    DWORD Space = *Size;

    (void)Reserved;
    HOST_CHECK(IsText(Name, "ProfileDlgTimeOut"));
    if (Stored->Size == 0)
        return ERROR_FILE_NOT_FOUND;
    if (Type != NULL)
        *Type = Stored->Type;
    *Size = Stored->Size;
    if (Data == NULL)
        return ERROR_SUCCESS;
    if (Space < Stored->Size)
        return ERROR_MORE_DATA;
    memcpy(Data, &Stored->Number, Stored->Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegGetValueW(HKEY Root, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    HKEY Key = FindKey(Root, SubKey);
    DWORD Found = REG_NONE;
    LONG Error;

    HOST_CHECK((Flags & RRF_RT_ANY) == RRF_RT_REG_DWORD);
    if (Key == NULL)
        return ERROR_FILE_NOT_FOUND;
    Error = RegQueryValueExW(Key, Name, NULL, &Found, Data, Size);
    if (Type != NULL)
        *Type = Found;
    return Error == ERROR_SUCCESS && Found != REG_DWORD ? ERROR_UNSUPPORTED_TYPE : Error;
}

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    LONG_PTR Before = GetBox(Window)->User;

    HOST_CHECK(Index == DWLP_USER);
    GetBox(Window)->User = Value;
    return Before;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    HOST_CHECK(Index == DWLP_USER);
    return GetBox(Window)->User;
}

BOOL WINAPI SetForegroundWindow(HWND Window)
{
    (void)Window;
    return TRUE;
}

BOOL WINAPI SetDlgItemTextW(HWND Window, INT Item, LPCWSTR Text)
{
    BOX *Box = GetBox(Window);
    UINT Length = 0;

    if (Item == IDC_TIMEOUT)
    {
        while (Length < _countof(Box->Countdown) - 1 && Text[Length] != 0)
            Box->Countdown[Length] = Text[Length], Length++;
        Box->Countdown[Length] = 0;
        return TRUE;
    }
    HOST_CHECK(Item == IDC_ERRORDESC);
    while (Length < TEXT_LIMIT && Text[Length] != 0)
        Box->Text[Length] = Text[Length], Length++;
    Box->Length = Length;
    if (Length < TEXT_LIMIT)
        Box->Text[Length] = 0;
    return TRUE;
}

BOOL WINAPI SetDlgItemInt(HWND Window, INT Item, UINT Value, BOOL Signed)
{
    WCHAR Text[16];

    (void)Signed;
    StringCchPrintfW(Text, _countof(Text), L"%u", Value);
    return SetDlgItemTextW(Window, Item, Text);
}

HWND WINAPI GetDlgItem(HWND Window, INT Item)
{
    HOST_CHECK(Item == IDC_TIMEOUT || Item == IDC_TIMEOUTSTATIC);
    return (HWND)((ULONG_PTR)Window * 0x10000 + Item);
}

BOOL WINAPI ShowWindow(HWND Control, INT Command)
{
    BOX *Box = GetBox((HWND)((ULONG_PTR)Control / 0x10000));

    HOST_CHECK(Command == SW_HIDE);
    if (((ULONG_PTR)Control & 0xFFFF) == IDC_TIMEOUT)
        Box->Hidden = TRUE;
    else
        Box->LabelHidden = TRUE;
    return TRUE;
}

UINT_PTR WINAPI SetTimer(HWND Window, UINT_PTR Id, UINT Milliseconds, TIMERPROC Proc)
{
    HOST_CHECK(Id != 0 && Milliseconds == 1000 && Proc == NULL);
    GetBox(Window)->Timer = TRUE;
    return Id;
}

BOOL WINAPI KillTimer(HWND Window, UINT_PTR Id)
{
    BOOL Before = GetBox(Window)->Timer;

    HOST_CHECK(Id != 0);
    GetBox(Window)->Timer = FALSE;
    return Before;
}

BOOL WINAPI EndDialog(HWND Window, INT_PTR Result)
{
    (void)Result;
    GetBox(Window)->Closed = TRUE;
    return TRUE;
}

BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    GetBox(Window)->Proc(Window, Message, First, Second);
    return TRUE;
}

static void Command(HWND Window, UINT Id, UINT Code)
{
    GetBox(Window)->Proc(Window, WM_COMMAND, MAKEWPARAM(Id, Code), 0);
}

static UINT Tick(HWND Window, UINT Most)
{
    BOX *Box = GetBox(Window);
    UINT Count = 0;

    while (Count < Most && Box->Timer && !Box->Closed)
    {
        Box->Proc(Window, WM_TIMER, 1, 0);
        Count++;
    }
    return Count;
}

INT_PTR WINAPI DialogBoxParamW(HINSTANCE Instance, LPCWSTR Template, HWND Parent, DLGPROC Proc, LPARAM Parameter)
{
    HWND Window = (HWND)(ULONG_PTR)(BoxCount + 1);
    void (*Action)(HWND) = Actions[BoxCount];
    BOX *Box = &Boxes[BoxCount++];

    HOST_CHECK(Instance == hInstance && Template == MAKEINTRESOURCEW(IDD_ERRORDLG) && Parent == NULL);
    Box->Proc = Proc;
    Proc(Window, WM_INITDIALOG, 0, Parameter);
    if (Action != NULL && !Box->Closed)
        Action(Window);
    HOST_CHECK_MSG(Box->Closed && !Box->Timer, "%s: closed %d, timer %d", Scenario, Box->Closed, Box->Timer);
    return TRUE;
}

static void PressOk(HWND Window)
{
    Command(Window, IDOK, BN_CLICKED);
}

static void PressEscape(HWND Window)
{
    Command(Window, IDCANCEL, 0);
}

static void CountToEnd(HWND Window)
{
    UINT Ticks;

    HOST_CHECK(IsText(GetBox(Window)->Countdown, "3"));
    Tick(Window, 1);
    HOST_CHECK(IsText(GetBox(Window)->Countdown, "2"));
    Tick(Window, 1);
    HOST_CHECK(IsText(GetBox(Window)->Countdown, "1"));
    Ticks = 2 + Tick(Window, 10);
    HOST_CHECK_MSG(Ticks == 3, "a wait of 3 seconds took %u", Ticks);
}

static void LeaveButton(HWND Window)
{
    BOX *Box = GetBox(Window);

    Tick(Window, 1);
    Command(Window, IDOK, BN_KILLFOCUS);
    HOST_CHECK(!Box->Timer && !Box->Closed && Box->Hidden && Box->LabelHidden);
    Box->Proc(Window, WM_TIMER, 1, 0);
    HOST_CHECK(!Box->Closed);
    PressOk(Window);
}

static void OpenSecond(HWND Window)
{
    Tick(Window, 1);
    HOST_CHECK(IsText(GetBox(Window)->Countdown, "4"));
    ReportError(0, L"second");
    Tick(Window, 1);
    HOST_CHECK_MSG(IsText(GetBox(Window)->Countdown, "3"), "the first box shows %c", GetBox(Window)->Countdown[0]);
    PressOk(Window);
}

static void CountTwice(HWND Window)
{
    HOST_CHECK(IsText(GetBox(Window)->Countdown, "5"));
    Tick(Window, 2);
    HOST_CHECK(IsText(GetBox(Window)->Countdown, "3"));
    PressOk(Window);
}

static void TestNoBox(void)
{
    ReportError(PI_NOUI, L"Error: %lu\n", 5ul);
    HOST_CHECK(BoxCount == 0);
}

static void TestText(void)
{
    Actions[0] = PressOk;
    ReportError(0, L"Error: %lu\n", 5ul);
    HOST_CHECK(BoxCount == 1 && IsText(Boxes[0].Text, "Error: 5\n"));
}

static void TestLongText(void)
{
    static WCHAR Long[5001];
    UINT Index;

    for (Index = 0; Index < _countof(Long) - 1; Index++)
        Long[Index] = 'a';
    Actions[0] = PressOk;
    ReportError(0, L"%s", Long);
    HOST_CHECK_MSG(BoxCount == 1 && Boxes[0].Length > 0 && Boxes[0].Length < TEXT_LIMIT, "%u characters without an end",
                   Boxes[0].Length);
}

static void TestCountdown(void)
{
    Policy = (STORED){ REG_DWORD, 4, 3 };
    Actions[0] = CountToEnd;
    ReportError(0, L"first");
    HOST_CHECK(BoxCount == 1);
}

static void TestEscape(void)
{
    Actions[0] = PressEscape;
    ReportError(0, L"first");
    HOST_CHECK(BoxCount == 1);
}

static void TestLeaveButton(void)
{
    Policy = (STORED){ REG_DWORD, 4, 2 };
    Actions[0] = LeaveButton;
    ReportError(0, L"first");
    HOST_CHECK(BoxCount == 1);
}

static void TestTwoBoxes(void)
{
    Policy = (STORED){ REG_DWORD, 4, 5 };
    Actions[0] = OpenSecond;
    Actions[1] = CountTwice;
    ReportError(0, L"first");
    HOST_CHECK(BoxCount == 2 && IsText(Boxes[0].Text, "first") && IsText(Boxes[1].Text, "second"));
}

static const WAIT_CASE *Wait;

static void TestWait(void)
{
    char Wanted[16];

    Policy = Wait->Policy;
    Winlogon = Wait->Winlogon;
    Actions[0] = PressOk;
    ReportError(0, L"first");
    snprintf(Wanted, sizeof(Wanted), "%u", Wait->Wanted);
    HOST_CHECK_MSG(BoxCount == 1 && IsText(Boxes[0].Countdown, Wanted), "%s: not %s", Scenario, Wanted);
}

static void TestNoWait(void)
{
    Policy = (STORED){ REG_DWORD, 4, 0 };
    ReportError(0, L"first");
}

static void Run(const char *Name, void (*Test)(void))
{
    int Status = 0, Child;

    Scenario = Name;
    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        unsigned Before = HostCheckFailures;

        Test();
        fflush(NULL);
        _exit(HostCheckFailures != Before);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(Status == 0, "%s: status %#x", Name, Status);
}

int main(void)
{
    static const WAIT_CASE Waits[] =
    {
        { "nothing set", { 0 }, { 0 }, 30 },
        { "Winlogon value", { 0 }, { REG_DWORD, 4, 10 }, 10 },
        { "policy value", { REG_DWORD, 4, 20 }, { 0 }, 20 },
        { "policy over Winlogon", { REG_DWORD, 4, 20 }, { REG_DWORD, 4, 10 }, 20 },
        { "policy of a wrong type", { REG_SZ, 4, 0x31 }, { REG_DWORD, 4, 10 }, 10 },
        { "both of a wrong type", { REG_BINARY, 4, 7 }, { REG_SZ, 4, 0x31 }, 30 },
        { "policy cut short", { REG_DWORD, 2, 5 }, { REG_DWORD, 4, 10 }, 10 },
        { "policy too long", { REG_DWORD, 4, 601 }, { 0 }, 600 },
        { "largest number", { REG_DWORD, 4, MAXDWORD }, { 0 }, 600 },
    };
    UINT Index;

    Run("no box wanted", TestNoBox);
    Run("text", TestText);
    Run("long text", TestLongText);
    Run("countdown", TestCountdown);
    Run("escape", TestEscape);
    Run("button left", TestLeaveButton);
    Run("two boxes", TestTwoBoxes);
    Run("no wait", TestNoWait);
    for (Index = 0; Index < _countof(Waits); Index++)
    {
        Wait = &Waits[Index];
        Run(Wait->Name, TestWait);
    }
    return HOST_CHECK_DONE();
}
