/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What input for another program and a desktop switch do to the right of a started program to take the foreground
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ForegroundRightInputTest"
#define DESKTOP_NAME L"ForegroundRightInput"
#define TEST_WAIT 20000

#define CREATED_IN_FRONT 1
#define SET_SUCCEEDED 2
#define SET_IN_FRONT 4
#define REPORT_VALID 0x100

typedef enum _STEP
{
    StepEnd,
    StepKey,
    StepButton,
    StepMove,
    StepWheel,
    StepSwitch,
    StepSwitchProcess,
    StepSwitchShown,
    StepUseRight
} STEP;

static const struct
{
    PCSTR Name;
    STEP Steps[3];
    DWORD Expected;
} Cases[] =
{
    { "no input", { StepEnd }, CREATED_IN_FRONT | SET_SUCCEEDED | SET_IN_FRONT },
    { "key", { StepKey }, 0 },
    { "button", { StepButton }, 0 },
    { "move", { StepMove }, CREATED_IN_FRONT | SET_SUCCEEDED | SET_IN_FRONT },
    { "wheel", { StepWheel }, CREATED_IN_FRONT | SET_SUCCEEDED | SET_IN_FRONT },
    { "switch, key", { StepSwitch, StepKey }, CREATED_IN_FRONT | SET_SUCCEEDED | SET_IN_FRONT },
    { "key, switch", { StepKey, StepSwitch }, CREATED_IN_FRONT | SET_SUCCEEDED | SET_IN_FRONT },
    { "switch of another process, key", { StepSwitchProcess, StepKey }, 0 },
    { "key, switch of another process", { StepKey, StepSwitchProcess }, 0 },
    { "switch to the shown desktop, key", { StepSwitchShown, StepKey }, 0 },
    { "used", { StepUseRight }, 0 },
};

static void Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static DWORD RunRole(PCWSTR Role, PCWSTR DesktopName)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 80], Desktop[64] = { 0 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0;

    if (DesktopName != NULL)
        lstrcpynW(Desktop, DesktopName, ARRAYSIZE(Desktop));
    Startup.lpDesktop = (DesktopName != NULL) ? Desktop : NULL;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" ForegroundRightInput %s", Path, Role);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, &Process))
        return 0;
    if (WaitForSingleObject(Process.hProcess, TEST_WAIT) == WAIT_OBJECT_0)
        GetExitCodeProcess(Process.hProcess, &ExitCode);
    else
        TerminateProcess(Process.hProcess, 0);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static BOOL SwitchThereAndBack(PCWSTR RoleThere)
{
    HDESK Shown = OpenInputDesktop(0, FALSE, GENERIC_ALL);
    HDESK Other = CreateDesktopW(DESKTOP_NAME, NULL, NULL, 0, GENERIC_ALL, NULL);
    BOOL Result = Shown != NULL && Other != NULL && SwitchDesktop(Other);

    if (Result && RoleThere != NULL)
        Result = RunRole(RoleThere, DESKTOP_NAME) == REPORT_VALID;
    Result = Result && SwitchDesktop(Shown);
    CloseDesktop(Other);
    CloseDesktop(Shown);
    return Result;
}

/* The window of this process receives the input it sends; it reads the last message of it before it ends */
static DWORD SendRole(STEP Step)
{
    INPUT Input[2] = { { 0 } };
    UINT Count = 1, Last = WM_KEYUP;
    HWND Window;
    MSG Msg;

    SetCursorPos(20, 20);
    Window = CreateWindowExW(WS_EX_TOPMOST, CLASSNAME, NULL, WS_POPUP | WS_VISIBLE, 0, 0, 60, 60, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(Window);
    Drain();
    if (GetForegroundWindow() != Window)
        return 0;
    Input[0].type = Step == StepKey ? INPUT_KEYBOARD : INPUT_MOUSE;
    switch (Step)
    {
        case StepKey:
            Input[0].ki.wVk = VK_F13;
            Input[1] = Input[0];
            Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
            Count = 2;
            break;
        case StepButton:
            Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            Input[1] = Input[0];
            Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            Count = 2;
            Last = WM_LBUTTONUP;
            break;
        case StepMove:
            Input[0].mi.dx = MulDiv(40, 0xFFFF, GetSystemMetrics(SM_CXSCREEN) - 1);
            Input[0].mi.dy = MulDiv(40, 0xFFFF, GetSystemMetrics(SM_CYSCREEN) - 1);
            Input[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
            Last = WM_MOUSEMOVE;
            break;
        default:
            Input[0].mi.mouseData = WHEEL_DELTA;
            Input[0].mi.dwFlags = MOUSEEVENTF_WHEEL;
            Last = WM_MOUSEWHEEL;
            break;
    }
    if (SendInput(Count, Input, sizeof(INPUT)) != Count)
        return 0;
    do
    {
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return 0;
        DispatchMessageW(&Msg);
    } while (Msg.message != Last);
    DestroyWindow(Window);
    return REPORT_VALID;
}

static DWORD TakeForeground(void)
{
    DWORD Report = REPORT_VALID;
    HWND Window;

    Window = CreateWindowExW(0, CLASSNAME, NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 80, 80, 200, 150, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    if (Window == NULL)
        return 0;
    if (GetForegroundWindow() == Window)
        Report |= CREATED_IN_FRONT;
    if (SetForegroundWindow(Window))
        Report |= SET_SUCCEEDED;
    if (GetForegroundWindow() == Window)
        Report |= SET_IN_FRONT;
    DestroyWindow(Window);
    return Report;
}

static DWORD WINAPI TakeForegroundThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return TakeForeground();
}

static BOOL RunStep(STEP Step)
{
    WCHAR Role[16];
    HANDLE Thread;
    HDESK Shown;
    BOOL Result;

    switch (Step)
    {
        case StepEnd:
            return TRUE;
        case StepSwitch:
            return SwitchThereAndBack(NULL);
        case StepSwitchProcess:
            return RunRole(L"switch", NULL) == REPORT_VALID;
        case StepSwitchShown:
            Shown = OpenInputDesktop(0, FALSE, GENERIC_ALL);
            Result = SwitchDesktop(Shown);
            CloseDesktop(Shown);
            return Result;
        case StepUseRight:
            Thread = CreateThread(NULL, 0, TakeForegroundThread, NULL, 0, NULL);
            Result = Thread != NULL && WaitForSingleObject(Thread, TEST_WAIT) == WAIT_OBJECT_0;
            CloseHandle(Thread);
            return Result;
        default:
            wsprintfW(Role, L"send%u", Step);
            return RunRole(Role, NULL) == REPORT_VALID;
    }
}

static DWORD RunCase(UINT Index)
{
    UINT Step;

    for (Step = 0; Step < ARRAYSIZE(Cases[Index].Steps); Step++)
    {
        if (!RunStep(Cases[Index].Steps[Step]))
            return 0;
    }
    return TakeForeground();
}

static void CheckCase(UINT Index, DWORD Expected, PCSTR When)
{
    WCHAR Role[16];
    DWORD Report;

    wsprintfW(Role, L"case%u", Index);
    Report = RunRole(Role, NULL);
    ok(Report == (REPORT_VALID | Expected), "%s, %s: report 0x%lx, expected 0x%lx\n", Cases[Index].Name, When, Report,
       REPORT_VALID | Expected);
}

START_TEST(ForegroundRightInput)
{
    WNDCLASSW Class = { 0 };
    PSTR *Arguments;
    DWORD Report = 0;
    UINT Index;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    RegisterClassW(&Class);

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        if (strcmp(Arguments[2], "switch") == 0)
            Report = SwitchThereAndBack(NULL) ? REPORT_VALID : 0;
        else if (strcmp(Arguments[2], "away") == 0)
            Report = SwitchThereAndBack(L"send1") ? REPORT_VALID : 0;
        else if (strncmp(Arguments[2], "send", 4) == 0)
            Report = SendRole((STEP)atoi(Arguments[2] + 4));
        else if (strncmp(Arguments[2], "case", 4) == 0 && (UINT)atoi(Arguments[2] + 4) < ARRAYSIZE(Cases))
            Report = RunCase(atoi(Arguments[2] + 4));
        ExitProcess(Report);
    }

    ok(RunRole(L"send1", NULL) == REPORT_VALID, "the first key was not sent\n");
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        CheckCase(Index, Cases[Index].Expected, "last input on the shown desktop");

    ok(RunRole(L"away", NULL) == REPORT_VALID, "the key on the other desktop was not sent\n");
    CheckCase(ARRAYSIZE(Cases) - 1, SET_SUCCEEDED | SET_IN_FRONT, "last input on another desktop");
    CheckCase(ARRAYSIZE(Cases) - 1, SET_SUCCEEDED | SET_IN_FRONT, "still no input on the shown desktop");
    ok(RunRole(L"send1", NULL) == REPORT_VALID, "the last key was not sent\n");
    CheckCase(ARRAYSIZE(Cases) - 1, 0, "input on the shown desktop again");
}
