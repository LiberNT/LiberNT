/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a window procedure may return with a nonvolatile register changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifdef _M_AMD64

typedef LRESULT (*PGUARDED_CALL)(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, PVOID Function);

#define TEST_RESULT     0x1234
#define PROC_OFFSET     0x80
#define UNWIND_OFFSET   0x100
#define TABLE_OFFSET    0x180

/* Calls a function and gives the caller its registers back whatever the function did to them */
static const BYTE GuardedCallCode[] =
{
    0x55,                                           /* push rbp */
    0x53,                                           /* push rbx */
    0x56,                                           /* push rsi */
    0x57,                                           /* push rdi */
    0x41, 0x54,                                     /* push r12 */
    0x41, 0x55,                                     /* push r13 */
    0x41, 0x56,                                     /* push r14 */
    0x41, 0x57,                                     /* push r15 */
    0x48, 0x83, 0xEC, 0x28,                         /* sub rsp, 28h */
    0xFF, 0x94, 0x24, 0x90, 0x00, 0x00, 0x00,       /* call [rsp+90h] */
    0x48, 0x83, 0xC4, 0x28,                         /* add rsp, 28h */
    0x41, 0x5F,                                     /* pop r15 */
    0x41, 0x5E,                                     /* pop r14 */
    0x41, 0x5D,                                     /* pop r13 */
    0x41, 0x5C,                                     /* pop r12 */
    0x5F,                                           /* pop rdi */
    0x5E,                                           /* pop rsi */
    0x5B,                                           /* pop rbx */
    0x5D,                                           /* pop rbp */
    0xC3                                            /* ret */
};

static const BYTE GuardedCallUnwind[] =
{
    1, 16, 9, 0,
    16, 0x42,                                       /* allocate 28h */
    12, 0xF0, 10, 0xE0, 8, 0xD0, 6, 0xC0,
    4, 0x70, 3, 0x60, 2, 0x30, 1, 0x50,
    0, 0
};

static const BYTE CallWindowProcCode[] =
{
    0x48, 0x83, 0xEC, 0x28,                         /* sub rsp, 28h */
    0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,             /* mov rax, imm64 */
    0xFF, 0xD0,                                     /* call rax */
    0x48, 0x83, 0xC4, 0x28,                         /* add rsp, 28h */
};
#define TARGET_OFFSET 6

static const struct
{
    const char *Name;
    BYTE Clear[4];
    ULONG Length;
} Registers[] =
{
    { "none", { 0xC3 }, 1 },
    { "rbx", { 0x31, 0xDB, 0xC3 }, 3 },
    { "rbp", { 0x31, 0xED, 0xC3 }, 3 },
    { "rsi", { 0x31, 0xF6, 0xC3 }, 3 },
    { "rdi", { 0x31, 0xFF, 0xC3 }, 3 },
    { "r12", { 0x45, 0x31, 0xE4, 0xC3 }, 4 },
    { "r13", { 0x45, 0x31, 0xED, 0xC3 }, 4 },
    { "r14", { 0x45, 0x31, 0xF6, 0xC3 }, 4 },
    { "r15", { 0x45, 0x31, 0xFF, 0xC3 }, 4 },
};

static const char *const Paths[] = { "SendMessageW", "DispatchMessageW", "UpdateWindow", "SendMessageA" };

static ULONG Received;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;

    switch (Message)
    {
        case WM_APP:
            Received++;
            return TEST_RESULT;

        case WM_PAINT:
            Received++;
            BeginPaint(Window, &Paint);
            EndPaint(Window, &Paint);
            return 0;

        default:
            return DefWindowProcW(Window, Message, wParam, lParam);
    }
}

static VOID
RunChild(ULONG Register, ULONG Path)
{
    WNDCLASSW Class = { 0 };
    PRUNTIME_FUNCTION Function;
    PGUARDED_CALL GuardedCall;
    LRESULT Result, Expected = TEST_RESULT;
    PBYTE Code;
    HWND Window;
    MSG Message;

    Code = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (Code == NULL)
        ExitProcess(2);
    memcpy(Code, GuardedCallCode, sizeof(GuardedCallCode));
    memcpy(Code + UNWIND_OFFSET, GuardedCallUnwind, sizeof(GuardedCallUnwind));
    memcpy(Code + PROC_OFFSET, CallWindowProcCode, sizeof(CallWindowProcCode));
    *(UNALIGNED WNDPROC *)(Code + PROC_OFFSET + TARGET_OFFSET) = WindowProc;
    memcpy(Code + PROC_OFFSET + sizeof(CallWindowProcCode), Registers[Register].Clear, Registers[Register].Length);
    Function = (PRUNTIME_FUNCTION)(Code + TABLE_OFFSET);
    Function->BeginAddress = 0;
    Function->EndAddress = sizeof(GuardedCallCode);
    Function->UnwindData = UNWIND_OFFSET;
    if (!RtlAddFunctionTable(Function, 1, (ULONG64)Code))
        ExitProcess(3);
    GuardedCall = (PGUARDED_CALL)Code;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowProcRegisters";
    if (!RegisterClassW(&Class))
        ExitProcess(4);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100,
                             NULL, NULL, Class.hInstance, NULL);
    if (Window == NULL)
        ExitProcess(5);
    UpdateWindow(Window);
    Received = 0;
    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)(Code + PROC_OFFSET));

    switch (Path)
    {
        case 0:
            Result = GuardedCall(Window, WM_APP, 0, 0, SendMessageW);
            break;

        case 1:
            ZeroMemory(&Message, sizeof(Message));
            Message.hwnd = Window;
            Message.message = WM_APP;
            Result = GuardedCall((HWND)&Message, 0, 0, 0, DispatchMessageW);
            break;

        case 2:
            InvalidateRect(Window, NULL, FALSE);
            Result = GuardedCall(Window, 0, 0, 0, UpdateWindow);
            Expected = TRUE;
            break;

        default:
            Result = GuardedCall(Window, WM_APP, 0, 0, SendMessageA);
            break;
    }

    TerminateProcess(GetCurrentProcess(), Received != 1 ? 6 : Result != Expected ? 7 : 0);
}

#endif

START_TEST(WindowProcRegisters)
{
#ifdef _M_AMD64
    char **Arguments;
    char Command[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONG Register, Path;
    DWORD ExitCode;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        Register = strtoul(Arguments[2], NULL, 10);
        Path = strtoul(Arguments[3], NULL, 10);
        if (Register < _countof(Registers) && Path < _countof(Paths))
            RunChild(Register, Path);
        ExitProcess(1);
    }

    for (Path = 0; Path < _countof(Paths); Path++)
    {
        for (Register = 0; Register < _countof(Registers); Register++)
        {
            sprintf(Command, "\"%s\" WindowProcRegisters %lu %lu", Arguments[0], Register, Path);
            if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
            {
                ok(FALSE, "%s, %s: no process: %lu\n", Paths[Path], Registers[Register].Name, GetLastError());
                continue;
            }
            WaitForSingleObject(Process.hProcess, INFINITE);
            ExitCode = 0xDEAD;
            GetExitCodeProcess(Process.hProcess, &ExitCode);
            ok(ExitCode == 0, "%s, %s changed: the process ended with 0x%lx\n",
               Paths[Path], Registers[Register].Name, ExitCode);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
    }
#else
    skip("The registers checked are the x64 ones\n");
#endif
}
