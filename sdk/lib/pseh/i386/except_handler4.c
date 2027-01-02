/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The handler of functions with __try blocks that MSVC builds for x86 with /GS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* Without this RtlUnwind is an import, which assembler code cannot call by its name */
#define _NTSYSTEM_
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <excpt.h>
#include <intrin.h>
#define NTOS_MODE_USER
#include <ndk/rtltypes.h>

/* The level of code outside every __try block of its function */
#define EH4_OUTSIDE (-2)

/* One __try block. A block without a filter is a __finally, and Handler is what it runs. */
typedef struct _EH4_SCOPE
{
    LONG Enclosing;
    PVOID Filter;
    PVOID Handler;
} EH4_SCOPE;

typedef struct _EH4_SCOPE_TABLE
{
    LONG GsCookieOffset;
    LONG GsCookieXorOffset;
    LONG EhCookieOffset;
    LONG EhCookieXorOffset;
    EH4_SCOPE Scopes[ANYSIZE_ARRAY];
} EH4_SCOPE_TABLE;

/* What the prologue of such a function builds. The code of its blocks runs with ebp at the end of it. */
typedef struct _EH4_FRAME
{
    PEXCEPTION_POINTERS Pointers;
    EXCEPTION_REGISTRATION_RECORD Link;
    uintptr_t EncodedScopeTable;
    LONG Level;
    ULONG SavedEbp;
} EH4_FRAME;

C_ASSERT(FIELD_OFFSET(EH4_SCOPE_TABLE, Scopes) == 16);
C_ASSERT(FIELD_OFFSET(EH4_FRAME, SavedEbp) - FIELD_OFFSET(EH4_FRAME, Link) == 16);

/* The registration that is active while __finally blocks run, to notice an exception that leaves one */
typedef struct _EH4_UNWIND_GUARD
{
    EXCEPTION_REGISTRATION_RECORD Link;
    const uintptr_t *Cookie;
    PEXCEPTION_REGISTRATION_RECORD Unwinding;
    LONG StopLevel;
} EH4_UNWIND_GUARD;

extern uintptr_t __security_cookie;

/* An image without the buffer security code gets some constant in place of the cookie */
#pragma comment(linker, "/alternatename:___security_cookie=__except_handler4")

/* Calls a filter or a __finally block, which find the variables of their function through ebp */
static
__declspec(naked)
LONG
__cdecl
Eh4CallBlock(
    _In_ PVOID Code,
    _In_ PVOID FrameBase)
{
    __asm
    {
        push ebp
        push ebx
        push esi
        push edi
        mov eax, [esp + 20]
        mov ebp, [esp + 24]
        call eax
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

/* Enters an __except block, which starts by loading its own stack pointer */
static
__declspec(naked)
VOID
__cdecl
Eh4EnterHandler(
    _In_ PVOID Code,
    _In_ PVOID FrameBase)
{
    __asm
    {
        mov eax, [esp + 4]
        mov ebp, [esp + 8]
        jmp eax
    }
}

/* RtlUnwind comes back with the other registers of whatever it unwound */
static
__declspec(naked)
VOID
__cdecl
Eh4UnwindTo(
    _In_ PEXCEPTION_REGISTRATION_RECORD Target,
    _In_ PEXCEPTION_RECORD ExceptionRecord)
{
    __asm
    {
        push ebp
        push ebx
        push esi
        push edi
        mov eax, [esp + 20]
        mov ecx, [esp + 24]
        push 0
        push ecx
        push 0
        push eax
        call RtlUnwind
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

static
const EH4_SCOPE *
Eh4Scopes(
    _In_ const EH4_FRAME *Frame,
    _In_ const uintptr_t *Cookie)
{
    return ((const EH4_SCOPE_TABLE *)(Frame->EncodedScopeTable ^ *Cookie))->Scopes;
}

static
EXCEPTION_DISPOSITION
__cdecl
Eh4UnwindCollided(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _In_ PVOID DispatcherContext);

/* Runs the __finally blocks from the one the function is in out to StopLevel */
VOID
__cdecl
_except_handler4_local_unwind(
    _In_ const uintptr_t *Cookie,
    _In_ PEXCEPTION_REGISTRATION_RECORD Registration,
    _In_ LONG StopLevel)
{
    EH4_FRAME *Frame = CONTAINING_RECORD(Registration, EH4_FRAME, Link);
    const EH4_SCOPE *Scopes = Eh4Scopes(Frame, Cookie);
    volatile EH4_UNWIND_GUARD Guard;
    LONG Level;

    Guard.Link.Next = (PEXCEPTION_REGISTRATION_RECORD)__readfsdword(0);
    Guard.Link.Handler = (PEXCEPTION_ROUTINE)Eh4UnwindCollided;
    Guard.Cookie = Cookie;
    Guard.Unwinding = Registration;
    Guard.StopLevel = StopLevel;
    __writefsdword(0, (ULONG)&Guard.Link);

    for (Level = Frame->Level; Level != EH4_OUTSIDE && Level != StopLevel; Level = Frame->Level)
    {
        /* Out of the block first, so that an exception in it does not run it again */
        Frame->Level = Scopes[Level].Enclosing;
        if (Scopes[Level].Filter == NULL)
            Eh4CallBlock(Scopes[Level].Handler, &Frame->SavedEbp);
    }

    __writefsdword(0, (ULONG)Guard.Link.Next);
}

/* A __finally block raised an exception whose unwinding now passes through: do what the first unwind has left */
static
EXCEPTION_DISPOSITION
__cdecl
Eh4UnwindCollided(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _In_ PVOID DispatcherContext)
{
    const EH4_UNWIND_GUARD *Guard = CONTAINING_RECORD(EstablisherFrame, EH4_UNWIND_GUARD, Link);

    UNREFERENCED_PARAMETER(ContextRecord);

    if (!(ExceptionRecord->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND)))
        return ExceptionContinueSearch;

    _except_handler4_local_unwind(Guard->Cookie, Guard->Unwinding, Guard->StopLevel);

    *(PVOID *)DispatcherContext = EstablisherFrame;
    return ExceptionCollidedUnwind;
}

EXCEPTION_DISPOSITION
__cdecl
_except_handler4(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PEXCEPTION_REGISTRATION_RECORD Registration,
    _Inout_ PCONTEXT ContextRecord,
    _In_ PVOID DispatcherContext)
{
    EH4_FRAME *Frame = CONTAINING_RECORD(Registration, EH4_FRAME, Link);
    EXCEPTION_POINTERS Pointers = { ExceptionRecord, ContextRecord };
    const EH4_SCOPE *Scopes;
    LONG Level;

    UNREFERENCED_PARAMETER(DispatcherContext);

    if (ExceptionRecord->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND))
    {
        _except_handler4_local_unwind(&__security_cookie, Registration, EH4_OUTSIDE);
        return ExceptionContinueSearch;
    }

    Scopes = Eh4Scopes(Frame, &__security_cookie);
    Frame->Pointers = &Pointers;

    for (Level = Frame->Level; Level != EH4_OUTSIDE; Level = Scopes[Level].Enclosing)
    {
        const EH4_SCOPE *Scope = &Scopes[Level];
        LONG Answer;

        if (Scope->Filter == NULL)
            continue;

        Answer = Eh4CallBlock(Scope->Filter, &Frame->SavedEbp);
        if (Answer < 0)
            return ExceptionContinueExecution;

        if (Answer > 0)
        {
            Eh4UnwindTo(Registration, ExceptionRecord);
            _except_handler4_local_unwind(&__security_cookie, Registration, Level);
            Frame->Level = Scope->Enclosing;
            Eh4EnterHandler(Scope->Handler, &Frame->SavedEbp);
        }
    }

    return ExceptionContinueSearch;
}
