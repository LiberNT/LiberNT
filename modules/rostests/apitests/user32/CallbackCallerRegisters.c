/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which registers of the caller an unwind through a window procedure call finds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifdef _M_AMD64

typedef struct _CALLER_REGISTERS
{
    ULONG64 Rbx, Rbp, Rsi, Rdi, R12, R13, R14, R15;
    M128A Xmm6;
} CALLER_REGISTERS;

typedef BOOL (WINAPI *PDESTROY_WINDOW)(HWND);
typedef BOOL (*PCALL_WITH_REGISTERS)(PDESTROY_WINDOW Function, HWND Window, const CALLER_REGISTERS *Registers);

static const BYTE CallWithRegistersCode[] =
{
    0x55,                               /* push rbp */
    0x53,                               /* push rbx */
    0x56,                               /* push rsi */
    0x57,                               /* push rdi */
    0x41, 0x54,                         /* push r12 */
    0x41, 0x55,                         /* push r13 */
    0x41, 0x56,                         /* push r14 */
    0x41, 0x57,                         /* push r15 */
    0x48, 0x83, 0xEC, 0x38,             /* sub rsp, 38h */
    0x0F, 0x29, 0x74, 0x24, 0x20,       /* movaps [rsp+20h], xmm6 */
    0x48, 0x89, 0xC8,                   /* mov rax, rcx */
    0x48, 0x89, 0xD1,                   /* mov rcx, rdx */
    0x49, 0x8B, 0x18,                   /* mov rbx, [r8] */
    0x49, 0x8B, 0x68, 0x08,             /* mov rbp, [r8+8] */
    0x49, 0x8B, 0x70, 0x10,             /* mov rsi, [r8+10h] */
    0x49, 0x8B, 0x78, 0x18,             /* mov rdi, [r8+18h] */
    0x4D, 0x8B, 0x60, 0x20,             /* mov r12, [r8+20h] */
    0x4D, 0x8B, 0x68, 0x28,             /* mov r13, [r8+28h] */
    0x4D, 0x8B, 0x70, 0x30,             /* mov r14, [r8+30h] */
    0x4D, 0x8B, 0x78, 0x38,             /* mov r15, [r8+38h] */
    0x41, 0x0F, 0x10, 0x70, 0x40,       /* movups xmm6, [r8+40h] */
    0xFF, 0xD0,                         /* call rax */
    0x0F, 0x28, 0x74, 0x24, 0x20,       /* movaps xmm6, [rsp+20h] */
    0x48, 0x83, 0xC4, 0x38,             /* add rsp, 38h */
    0x41, 0x5F,                         /* pop r15 */
    0x41, 0x5E,                         /* pop r14 */
    0x41, 0x5D,                         /* pop r13 */
    0x41, 0x5C,                         /* pop r12 */
    0x5F,                               /* pop rdi */
    0x5E,                               /* pop rsi */
    0x5B,                               /* pop rbx */
    0x5D,                               /* pop rbp */
    0xC3                                /* ret */
};

static const BYTE CallWithRegistersUnwind[] =
{
    1, 21, 11, 0,
    21, 0x68, 2, 0,                     /* save xmm6 at 20h */
    16, 0x62,                           /* allocate 38h */
    12, 0xF0, 10, 0xE0, 8, 0xD0, 6, 0xC0,
    4, 0x70, 3, 0x60, 2, 0x30, 1, 0x50,
    0, 0
};

#define UNWIND_OFFSET 0x100
#define FUNCTION_OFFSET 0x180

static ULONG_PTR CodeStart;
static BOOL Calling;
static ULONG Found;
static CONTEXT CallerContext;

static VOID UnwindToCaller(VOID)
{
    CONTEXT Context;
    ULONG i;

    RtlCaptureContext(&Context);
    for (i = 0; i < 64 && Context.Rip != 0; i++)
    {
        PRUNTIME_FUNCTION Function;
        ULONG64 ImageBase, EstablisherFrame;
        PVOID HandlerData;

        if (Context.Rip >= CodeStart && Context.Rip < CodeStart + sizeof(CallWithRegistersCode))
        {
            CallerContext = Context;
            Found++;
            return;
        }

        Function = RtlLookupFunctionEntry(Context.Rip, &ImageBase, NULL);
        if (Function == NULL)
        {
            Context.Rip = *(ULONG64 *)Context.Rsp;
            Context.Rsp += sizeof(ULONG64);
            continue;
        }
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ImageBase, Context.Rip, Function, &Context,
                         &HandlerData, &EstablisherFrame, NULL);
    }
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Calling && Message == WM_DESTROY)
        UnwindToCaller();
    return DefWindowProcW(Window, Message, wParam, lParam);
}

#endif

START_TEST(CallbackCallerRegisters)
{
#ifdef _M_AMD64
    static const CALLER_REGISTERS Registers =
    {
        0x1111111111111111, 0x2222222222222222, 0x3333333333333333, 0x4444444444444444,
        0x5555555555555555, 0x6666666666666666, 0x7777777777777777, 0x0888888888888888,
        { 0x9999999999999999, 0x0AAAAAAAAAAAAAAA }
    };
    WNDCLASSW Class = { 0 };
    PDESTROY_WINDOW DestroyWindowService;
    PRUNTIME_FUNCTION Function;
    PBYTE Code;
    HWND Window;
    BOOL Result;

    DestroyWindowService = (PDESTROY_WINDOW)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserDestroyWindow");
    ok(DestroyWindowService != NULL, "no NtUserDestroyWindow\n");

    Code = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    ok(Code != NULL, "no memory: %lu\n", GetLastError());
    if (DestroyWindowService == NULL || Code == NULL)
        return;

    CodeStart = (ULONG_PTR)Code;
    memcpy(Code, CallWithRegistersCode, sizeof(CallWithRegistersCode));
    memcpy(Code + UNWIND_OFFSET, CallWithRegistersUnwind, sizeof(CallWithRegistersUnwind));
    Function = (PRUNTIME_FUNCTION)(Code + FUNCTION_OFFSET);
    Function->BeginAddress = 0;
    Function->EndAddress = sizeof(CallWithRegistersCode);
    Function->UnwindData = UNWIND_OFFSET;
    ok(RtlAddFunctionTable(Function, 1, (ULONG64)Code), "no function table\n");

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CallbackCallerRegisters";
    ok(RegisterClassW(&Class), "no class: %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "no window: %lu\n", GetLastError());

    Calling = TRUE;
    Result = ((PCALL_WITH_REGISTERS)Code)(DestroyWindowService, Window, &Registers);
    Calling = FALSE;
    ok(Result, "the window was not destroyed: %lu\n", GetLastError());
    ok(Found == 1, "the caller was found %lu times\n", Found);

    ok(CallerContext.Rbp == Registers.Rbp, "rbp is %I64x\n", CallerContext.Rbp);
    ok(CallerContext.Rbx == 0, "rbx is %I64x\n", CallerContext.Rbx);
    ok(CallerContext.Rsi == 0, "rsi is %I64x\n", CallerContext.Rsi);
    ok(CallerContext.Rdi == 0, "rdi is %I64x\n", CallerContext.Rdi);
    ok(CallerContext.R12 == 0, "r12 is %I64x\n", CallerContext.R12);
    ok(CallerContext.R13 == 0, "r13 is %I64x\n", CallerContext.R13);
    ok(CallerContext.R14 == 0, "r14 is %I64x\n", CallerContext.R14);
    ok(CallerContext.R15 == 0, "r15 is %I64x\n", CallerContext.R15);
    ok(CallerContext.Xmm6.Low == 0 && CallerContext.Xmm6.High == 0, "xmm6 is %I64x %I64x\n",
       CallerContext.Xmm6.High, CallerContext.Xmm6.Low);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    RtlDeleteFunctionTable(Function);
    VirtualFree(Code, 0, MEM_RELEASE);
#else
    skip("The registers checked are the x64 ones\n");
#endif
}
