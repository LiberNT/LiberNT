/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and end of processes and threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* ldr/ldrstart.c: BaseThreadInitThunk of kernel32, or NULL in a process without kernel32 */
extern PVOID Kernel32ThreadInitThunkFunction;

/* ldr/ldrprocess.c */
extern PLDR_DATA_TABLE_ENTRY LdrpImageEntry;

/* TRUE: Size bytes at Address lie in the image */
FORCEINLINE
BOOLEAN
LdrpIsRangeInImage(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ ULONG_PTR Address,
    _In_ SIZE_T Size)
{
    ULONG_PTR Offset = Address - (ULONG_PTR)LdrEntry->DllBase;

    return Offset <= LdrEntry->SizeOfImage && Size <= LdrEntry->SizeOfImage - Offset;
}

/* ldr/ldrattach.c */
extern NTSTATUS (WINAPI *Kernel32ProcessInitPostImportFunction)(VOID);

/* ldr/ldrcookie.c */
VOID
LdrpInitSecurityCookie(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry);

/* ldr/ldrcor.c */
extern PVOID LdrpCorImageEntryPoint;

NTSTATUS
LdrpConvertCorImageHeader(
    _In_ PVOID ImageBase);

BOOLEAN
LdrpIsCorImage(
    _In_ PVOID ImageBase,
    _Out_ PBOOLEAN IsILOnly);

NTSTATUS
LdrpLoadCorRuntime(
    _In_ PIMAGE_NT_HEADERS NtHeaders);

/* ldr/ldroptions.c */
NTSTATUS
LdrpInitializeExecutionOptions(
    _In_ PUNICODE_STRING ImagePathName,
    _In_ PPEB Peb,
    _Out_ PHANDLE OptionsKey);

/* ldr/ldrparams.c */
PRTL_USER_PROCESS_PARAMETERS
LdrpCopyProcessParameters(
    _In_ PPEB Peb,
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters);

VOID
LdrpInitializeDefaultPath(
    _In_ PCUNICODE_STRING DllPath);

VOID
LdrpInitializeCurrentDirectory(
    _In_opt_ PCUNICODE_STRING Directory);

/* ldr/ldrshimdata.c */
BOOLEAN
LdrpShimDataNeedsEngine(
    _In_ PVOID ShimData);

/* ldr/ldrthread.c */
VOID
LdrpNotifyModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ ULONG Reason);

/* ldr/ldrwow64.c */
NTSTATUS
LdrpProtectSystemDllInitBlock(VOID);

#ifdef _WIN64
NTSTATUS
LdrpInitializeWow64(VOID);

VOID
LdrpEnterWow64(
    _In_ PCONTEXT Context);
#endif
