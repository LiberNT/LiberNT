/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Module names of any length, and the search for the file a name stands for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A name of any length a string can have, always null-terminated. A short one needs no allocation. */
typedef struct _LDRP_NAME_BUFFER
{
    UNICODE_STRING Name;
    WCHAR Inline[128];
} LDRP_NAME_BUFFER, *PLDRP_NAME_BUFFER;

/* ldr/dllname.c: lengths are in bytes, without the terminating null */
VOID
LdrpInitializeNameBuffer(
    _Out_ PLDRP_NAME_BUFFER Buffer);

VOID
LdrpFreeNameBuffer(
    _Inout_ PLDRP_NAME_BUFFER Buffer);

NTSTATUS
LdrpReserveName(
    _Inout_ PLDRP_NAME_BUFFER Buffer,
    _In_ SIZE_T Length);

NTSTATUS
LdrpAppendName(
    _Inout_ PLDRP_NAME_BUFFER Buffer,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ SIZE_T Length);

NTSTATUS
LdrpGetFullDllPath(
    _In_z_ PCWSTR Path,
    _Inout_ PLDRP_NAME_BUFFER FullPath);

NTSTATUS
LdrpGetNativeName(
    _In_ PCUNICODE_STRING FullPath,
    _Inout_ PLDRP_NAME_BUFFER NativeName);

NTSTATUS
LdrpQueryDllFile(
    _In_ PCUNICODE_STRING FullPath);

/* ldr/ldrname.c */
BOOLEAN
LdrpHasSeparator(
    _In_ PCUNICODE_STRING Name);

NTSTATUS
LdrpCompleteDllName(
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER Complete);

NTSTATUS
LdrpRedirectDllName(
    _In_ PUNICODE_STRING DllName,
    _Out_ PUNICODE_STRING Redirection,
    _Outptr_ PUNICODE_STRING *Target,
    _Out_ PBOOLEAN Redirected,
    _Out_ PBOOLEAN ApiSetRedirected);

NTSTATUS
LdrpDllStatusFromFileStatus(
    _In_ NTSTATUS Status);

NTSTATUS
LdrpResolveDllPath(
    _In_z_ PCWSTR Path,
    _Inout_ PLDRP_NAME_BUFFER FullPath);

NTSTATUS
LdrpSearchDll(
    _Inout_ PCWSTR *SearchPath,
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER FullPath);

NTSTATUS
LdrpOpenKnownDll(
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER FullPath,
    _Out_ PHANDLE SectionHandle);

/* ldr/ldrentry.c */
VOID
LdrpSaveModuleLoadPath(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_z_ PCWSTR DllPath);
