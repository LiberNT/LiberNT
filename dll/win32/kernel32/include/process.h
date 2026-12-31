/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the units that start a process share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* What ConsoleHandle holds for a process that gets no console or a new one */
#define CONSOLE_HANDLE_DETACHED ((HANDLE)(LONG_PTR)-1)
#define CONSOLE_HANDLE_ALLOC ((HANDLE)(LONG_PTR)-2)
#define CONSOLE_HANDLE_ALLOC_NO_WINDOW ((HANDLE)(LONG_PTR)-3)

/* What kernelbase keeps behind an HPCON */
typedef struct _BASE_PSEUDO_CONSOLE
{
    HANDLE Signal;
    HANDLE Reference;
    HANDLE Process;
} BASE_PSEUDO_CONSOLE, *PBASE_PSEUDO_CONSOLE;

/* The process and thread attributes a caller gave, checked */
typedef struct _BASEP_CREATE_ATTRIBUTES
{
    HANDLE ParentProcess;
    const HANDLE *HandleList;
    SIZE_T HandleListSize;
    const HANDLE *JobList;
    ULONG JobCount;
    ULONGLONG MitigationOptions[3];
    SIZE_T MitigationSize;
    ULONG ChildPolicy;
    BOOLEAN HasChildPolicy;
    ULONG AllPackagesPolicy;
    BOOLEAN HasAllPackagesPolicy;
    ULONG DesktopAppPolicy;
    PS_PROTECTION Protection;
    BOOLEAN HasProtection;
    COMPONENT_FILTER ComponentFilter;
    BOOLEAN HasComponentFilter;
    PSECURITY_CAPABILITIES Capabilities;
    PPROC_THREAD_BNOISOLATION_ATTRIBUTE Isolation;
    HANDLE PseudoConsole;
    HANDLE ConsoleReference;
} BASEP_CREATE_ATTRIBUTES, *PBASEP_CREATE_ATTRIBUTES;

/* The directory of an isolated process and the links in it */
#define BASEP_ISOLATION_OBJECTS 5

BOOL
BasepCaptureCreateAttributes(
    _In_ const STARTUPINFOEXW *StartupInfo,
    _In_ BOOL InheritHandles,
    _Out_ PBASEP_CREATE_ATTRIBUTES Create);

NTSTATUS
BasepCreateIsolationObjects(
    _In_opt_ HANDLE Token,
    _In_ PCWSTR Prefix,
    _Out_writes_(BASEP_ISOLATION_OBJECTS) PHANDLE Handles);

VOID
BasepCloseIsolationObjects(
    _In_reads_(BASEP_ISOLATION_OBJECTS) const HANDLE *Handles,
    _In_ ULONG Count);

VOID
BasepInheritConsole(
    _In_ HANDLE Process,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _In_opt_ HANDLE Console,
    _In_ BOOLEAN StandardHandles,
    _In_ BOOLEAN ConsoleProgram);

NTSTATUS
BasepWriteShimData(
    _In_ HANDLE Process,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size);

NTSTATUS
BasepCheckAppCertDlls(
    _In_ PCWSTR ImagePath);

BOOLEAN
BasepHasExtension(
    _In_ PCUNICODE_STRING Name,
    _In_ PCUNICODE_STRING Extension);

BOOLEAN
BasepIsDosProgramName(
    _In_ PCUNICODE_STRING Name);

NTSTATUS
BasepOpenProgram(
    _In_ PCUNICODE_STRING NtName,
    _Out_ PHANDLE File,
    _Out_ PHANDLE Section);

BOOLEAN
BasepIsProgramImage(
    _In_ const SECTION_IMAGE_INFORMATION *Image);

BOOLEAN
BasepIsWideMachine(
    _In_ USHORT Machine);

BOOLEAN
BasepIsSupportedMachine(
    _In_ USHORT Machine);

/* Finds the program behind an execution alias. Token has the identity of its package */
NTSTATUS
BasepOpenAlias(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE UserToken,
    _Outptr_ PWSTR *Program,
    _Out_ PHANDLE Token);

ULONG
BasepGetDesktopAppPolicy(
    _In_opt_ HANDLE Token,
    _In_ HANDLE ParentProcess,
    _In_ PCWSTR ImagePath,
    _In_ ULONG Policy);

UCHAR
BasepTakePriorityClass(
    _In_ DWORD Flags,
    _Out_ PVOID *Privilege);

BOOL
WINAPI
CreateAppContainerToken(
    _In_opt_ HANDLE Token,
    _In_ PSECURITY_CAPABILITIES Capabilities,
    _Out_ PHANDLE NewToken);
