/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calling the entry point and the thread local storage callbacks of a module
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#if defined(_M_ARM64)
/* TRUE: the entry point is no native code of this process, and Result is what it returned */
static
BOOLEAN
LdrpCallForeignInitRoutine(
    _Inout_ PDLL_INIT_ROUTINE *EntryPoint,
    _In_ PVOID BaseAddress,
    _In_ ULONG Reason,
    _In_ PVOID Context,
    _Out_ PBOOLEAN Result)
{
    ULONG_PTR EntryPointRva = (ULONG_PTR)*EntryPoint - (ULONG_PTR)BaseAddress, NativeEntryPointRva;
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(BaseAddress);
    USHORT Machine;

    *Result = FALSE;
    if (Headers == NULL || Headers->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64 ||
        (ULONG_PTR)*EntryPoint < (ULONG_PTR)BaseAddress || EntryPointRva >= Headers->OptionalHeader.SizeOfImage)
    {
        return FALSE;
    }

    Machine = ChpeGetImageMachine(BaseAddress);
    if (Machine == IMAGE_FILE_MACHINE_ARM64EC && !ChpeRegisterArm64EcImage(BaseAddress))
        return TRUE;

    if (ChpeGetArm64EcRedirection(BaseAddress, EntryPointRva, &NativeEntryPointRva))
    {
        *EntryPoint = (PDLL_INIT_ROUTINE)((ULONG_PTR)BaseAddress + NativeEntryPointRva);
    }
    else if (Machine == IMAGE_FILE_MACHINE_AMD64 ||
             (Machine == IMAGE_FILE_MACHINE_ARM64EC && !RtlIsEcCode((ULONG_PTR)*EntryPoint)))
    {
        *Result = ChpeCallX64DllMain(*EntryPoint, BaseAddress, Reason, Context);
        return TRUE;
    }

    if (!RtlIsEcCode((ULONG_PTR)*EntryPoint))
        return FALSE;
    *Result = (ULONG)ChpeCallArm64Routine((PVOID)*EntryPoint, (ULONG_PTR)BaseAddress, Reason, (ULONG_PTR)Context, 0, 0) != 0;
    return TRUE;
}
#endif

BOOLEAN
NTAPI
LdrpCallInitRoutine(
    _In_ PDLL_INIT_ROUTINE EntryPoint,
    _In_ PVOID BaseAddress,
    _In_ ULONG Reason,
    _In_ PVOID Context)
{
#if defined(_M_ARM64)
    BOOLEAN Result;

    if (LdrpCallForeignInitRoutine(&EntryPoint, BaseAddress, Reason, Context, &Result))
        return Result;
#endif
    return EntryPoint(BaseAddress, Reason, Context);
}

LONG
NTAPI
LdrpDebugExceptionFilter(
    _In_ PEXCEPTION_POINTERS ExceptionPointers)
{
    PEXCEPTION_RECORD Record = ExceptionPointers->ExceptionRecord;

    DPRINT1("LDR: Exception 0x%08lx at %p flags 0x%08lx info %Ix/%Ix\n", Record->ExceptionCode, Record->ExceptionAddress,
            Record->ExceptionFlags, (size_t)(Record->NumberParameters > 0 ? Record->ExceptionInformation[0] : 0),
            (size_t)(Record->NumberParameters > 1 ? Record->ExceptionInformation[1] : 0));
    return EXCEPTION_EXECUTE_HANDLER;
}

/* An exception ends the callbacks of the module and nothing else */
VOID
NTAPI
LdrpCallTlsInitializers(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ ULONG Reason)
{
    PIMAGE_TLS_DIRECTORY Directory;
    PIMAGE_TLS_CALLBACK *Callback;
    ULONG Size;

    Directory = RtlImageDirectoryEntryToData(LdrEntry->DllBase, TRUE, IMAGE_DIRECTORY_ENTRY_TLS, &Size);
    if (Directory == NULL)
        return;

    _SEH2_TRY
    {
        Callback = (PIMAGE_TLS_CALLBACK *)Directory->AddressOfCallBacks;
        while (Callback != NULL && *Callback != NULL)
        {
            if (ShowSnaps)
                DPRINT1("LDR: Calling Tls Callback Imagebase %p Function %p\n", LdrEntry->DllBase, *Callback);
            LdrpCallInitRoutine((PDLL_INIT_ROUTINE)*Callback++, LdrEntry->DllBase, Reason, NULL);
        }
    }
    _SEH2_EXCEPT(LdrpDebugExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        DPRINT1("LDR: Exception during Tls Callback(%u) for %wZ\n", Reason, &LdrEntry->BaseDllName);
    }
    _SEH2_END;
}

/* Completed is FALSE when an exception ended the entry point */
BOOLEAN
NTAPI
LdrpCallProcessCallbacks(
    PLDR_DATA_TABLE_ENTRY Entry,
    ULONG Reason,
    PVOID Context,
    PBOOLEAN Completed)
{
    volatile BOOLEAN Returned = FALSE;
    BOOLEAN Result = TRUE;

    _SEH2_TRY
    {
        if (Entry->TlsIndex)
            LdrpCallTlsInitializers(Entry, Reason);
        if (Entry->EntryPoint != NULL)
            Result = LdrpCallInitRoutine(Entry->EntryPoint, Entry->DllBase, Reason, Context);
        Returned = TRUE;
    }
    _SEH2_EXCEPT(LdrpDebugExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        Result = FALSE;
    }
    _SEH2_END;

    if (Completed != NULL)
        *Completed = Returned;
    return Result;
}
