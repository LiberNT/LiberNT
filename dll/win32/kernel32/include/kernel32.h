/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations that the sources of kernel32 share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Names that the sources taken from Wine use */
#define ARRAY_SIZE(Array) RTL_NUMBER_OF(Array)
#define _lread(File, Buffer, Size) _hread((HFILE)(File), Buffer, Size)

#define HeapAlloc RtlAllocateHeap
#define HeapReAlloc RtlReAllocateHeap
#define HeapFree RtlFreeHeap

#define DEBUG_CHANNEL(Name) C_ASSERT(sizeof(#Name) > 1)
#define TRACE DPRINT
#define WARN DPRINT1
#define FIXME DPRINT1
#define ERR DPRINT1
#define debugstr_a(Text) (Text)
#define debugstr_w(Text) (Text)
#define debugstr_wn(Text, Length) (Text)
#define debugstr_guid(Guid) (Guid)
#define wine_dbgstr_w(Text) (Text)

#define __TRY _SEH2_TRY
#define __EXCEPT_PAGE_FAULT _SEH2_EXCEPT(_SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : \
                                         EXCEPTION_CONTINUE_SEARCH)
#define __ENDTRY _SEH2_END

#ifndef PAGE_ENCLAVE_UNVALIDATED
#define PAGE_ENCLAVE_UNVALIDATED 0x20000000
#endif

#define PROC_THREAD_ATTRIBUTE_CONSOLE_REFERENCE ProcThreadAttributeValue(10, FALSE, TRUE, FALSE)

/* \\?\Volume{...}\ with its terminating NUL */
#define BASEP_VOLUME_NAME_SIZE 50

/* Longer than any device of a volume the mount manager knows */
#define BASEP_DEVICE_NAME_SIZE 260

typedef struct _BASE_PROC_THREAD_ATTRIBUTE
{
    DWORD_PTR Attribute;
    SIZE_T Size;
    PVOID Value;
} BASE_PROC_THREAD_ATTRIBUTE, *PBASE_PROC_THREAD_ATTRIBUTE;

typedef struct _BASE_PROC_THREAD_ATTRIBUTE_LIST
{
    DWORD Mask;
    DWORD Size;
    DWORD Count;
    DWORD Reserved;
    PBASE_PROC_THREAD_ATTRIBUTE ExtendedFlagsAttribute;
    BASE_PROC_THREAD_ATTRIBUTE Attributes[1];
} BASE_PROC_THREAD_ATTRIBUTE_LIST, *PBASE_PROC_THREAD_ATTRIBUTE_LIST;

typedef DWORD (WINAPI *PPROCESS_START_ROUTINE)(VOID);
typedef DWORD (WINAPI *WaitForInputIdleType)(HANDLE Process, DWORD Milliseconds);

extern PBASE_STATIC_SERVER_DATA BaseStaticServerData;
extern BOOLEAN BaseRunningInServerProcess;
extern UNICODE_STRING BaseWindowsDirectory, BaseWindowsSystemDirectory;
extern LIST_ENTRY BasepAppCertDllsList;
extern RTL_CRITICAL_SECTION gcsAppCert;
extern HMODULE kernel32_handle;
extern WaitForInputIdleType UserWaitForInputIdleRoutine;

/* Strings, errors and object names */
DWORD
WINAPI
BaseSetLastNTError(
    _In_ NTSTATUS Status);

/* The result of a function that reports a failure with FALSE and the last error */
FORCEINLINE
BOOL
BasepStatusResult(
    _In_ NTSTATUS Status)
{
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

FORCEINLINE
BOOL
BasepFailure(
    _In_ DWORD Error)
{
    SetLastError(Error);
    return FALSE;
}

DWORD
BaseTimeZoneId(
    _In_ const TIME_ZONE_INFORMATION *Zone);

BOOL
BaseGetTimeZoneInformationForYear(
    _In_ USHORT wYear,
    _In_opt_ CONST DYNAMIC_TIME_ZONE_INFORMATION *pdtzi,
    _Out_ LPTIME_ZONE_INFORMATION ptzi,
    _In_ BOOL ForConversion);

BOOLEAN
WINAPI
Basep8BitStringToDynamicUnicodeString(
    _Out_ PUNICODE_STRING Name,
    _In_opt_ LPCSTR Text);

PWSTR
FilenameA2W(
    _In_opt_ LPCSTR NameA);

DWORD
FilenameW2A_FitOrFail(
    _Out_writes_(TargetSize) LPSTR Target,
    _In_ INT TargetSize,
    _In_ LPCWSTR Source,
    _In_ INT SourceSize);

PLARGE_INTEGER
WINAPI
BaseFormatTimeOut(
    _Out_ PLARGE_INTEGER Timeout,
    _In_ DWORD Milliseconds);

POBJECT_ATTRIBUTES
WINAPI
BaseFormatObjectAttributes(
    _Out_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PSECURITY_ATTRIBUTES SecurityAttributes);

VOID
WINAPI
BasepAdjustObjectAttributesForPrivateNamespace(
    _Inout_ POBJECT_ATTRIBUTES ObjectAttributes);

NTSTATUS
WINAPI
BaseGetNamedObjectDirectory(
    _Out_ PHANDLE DirectoryHandle);

HANDLE
TranslateStdHandle(
    _In_ HANDLE Handle);

/* Processes */
VOID
WINAPI
InitCommandLines(VOID);

BOOLEAN
WINAPI
ConDllInitialize(
    _In_ ULONG Reason,
    _In_opt_ PWSTR SessionDirectory);

DECLSPEC_NORETURN
VOID
WINAPI
BaseThreadStartupThunk(VOID);

VOID
BasepInheritDllDirectory(VOID);

LPWSTR
WINAPI
BaseComputeProcessDllPath(
    _In_opt_ LPWSTR FullPath,
    _In_opt_ PVOID Environment);

LPWSTR
WINAPI
BaseComputeProcessExePath(
    _In_opt_ LPWSTR FullPath);

NTSTATUS
NTAPI
BasepQueryEnvironmentSizeA(
    _In_ PCSTR Environment,
    _Out_ PSIZE_T EnvironmentSize);

NTSTATUS
NTAPI
BasepQueryEnvironmentSizeW(
    _In_ PCWSTR Environment,
    _Out_ PSIZE_T EnvironmentSize);

NTSTATUS
BasepBuildShimData(
    _In_ HANDLE File,
    _In_ PCWSTR Path,
    _In_opt_ PWSTR Environment,
    _In_ USHORT Machine,
    _Outptr_ PVOID *ShimData,
    _Out_ PULONG ShimDataSize,
    _Outptr_result_maybenull_ PVOID *SxsData,
    _Out_ PULONG SxsDataSize,
    _Out_ PULONG FusionFlags);

VOID
WINAPI
BasepFreeAppCompatData(
    _In_opt_ PVOID ShimData,
    _In_opt_ PVOID SxsData);

NTSTATUS
WINAPI
BasepCheckWinSaferRestrictions(
    _In_opt_ HANDLE UserToken,
    _In_ PWSTR ApplicationName,
    _In_opt_ HANDLE FileHandle,
    _Out_ PBOOLEAN InJob,
    _Out_ PHANDLE NewToken,
    _Out_ PHANDLE JobHandle);

BOOL
BasepIsEmulatedMachine(
    _In_ USHORT Machine);

BOOLEAN
WINAPI
BasepIsValidNumaNode(
    _In_ ULONG Node);

DECLSPEC_NORETURN
NTSYSAPI
VOID
NTAPI
RtlExitUserProcess(
    _In_ NTSTATUS Status);

NTSYSAPI
NTSTATUS
NTAPI
RtlReportSilentProcessExit(
    _In_ HANDLE ProcessHandle,
    _In_ NTSTATUS ExitStatus);

/* Threads and fibers */
NTSTATUS
WINAPI
BasepValidateThreadAttributeList(
    _In_opt_ LPPROC_THREAD_ATTRIBUTE_LIST AttributeList);

NTSTATUS
WINAPI
BasepApplyThreadAttributeList(
    _In_opt_ LPPROC_THREAD_ATTRIBUTE_LIST AttributeList,
    _In_ HANDLE ThreadHandle);

NTSTATUS
WINAPI
BasepNotifyCsrOfThread(
    _In_ HANDLE ThreadHandle,
    _In_ PCLIENT_ID ClientId);

VOID
FASTCALL
BaseThreadInitThunk(
    _In_ DWORD Unknown,
    _In_ LPTHREAD_START_ROUTINE lpStartAddress,
    _In_opt_ LPVOID lpParameter);

DECLSPEC_NORETURN
VOID
WINAPI
BaseThreadStartup(
    _In_ LPTHREAD_START_ROUTINE lpStartAddress,
    _In_opt_ LPVOID lpParameter);

DECLSPEC_NORETURN
VOID
WINAPI
BaseFiberStartup(VOID);

VOID
WINAPI
BasepInitializeFiberContext(
    _Inout_ PFIBER Fiber,
    _In_ LPFIBER_START_ROUTINE Start,
    _In_opt_ PVOID Parameter);

NTSYSAPI
NTSTATUS
NTAPI
RtlCreateUserStack(
    _In_opt_ SIZE_T CommittedStackSize,
    _In_opt_ SIZE_T MaximumStackSize,
    _In_opt_ ULONG ZeroBits,
    _In_ SIZE_T CommitAlignment,
    _In_ SIZE_T ReserveAlignment,
    _Out_ PINITIAL_TEB InitialTeb);

NTSYSAPI
VOID
NTAPI
RtlFreeUserStack(
    _In_ PVOID AllocationBase);

NTSYSAPI
NTSTATUS
NTAPI
RtlWow64SuspendThread(
    _In_ HANDLE ThreadHandle,
    _Out_ PULONG PreviousSuspendCount);

/* Unhandled exceptions */
BOOL
BasepArchUnwindFrame(
    _Inout_ PCONTEXT Context,
    _Out_ PULONG_PTR ReturnAddress);

VOID
BasepLogUnhandledException(
    _In_ PEXCEPTION_POINTERS ExceptionInfo);

VOID
WINAPI
BasepRunApplicationRecovery(VOID);

/* Processes of another machine type */
PVOID
WINAPI
BasepOpenEmulatorWork(
    _In_ HANDLE Process);

VOID
WINAPI
BasepCloseEmulatorWork(
    _In_opt_ PVOID WorkList);

VOID
WINAPI
BasepPostEmulatorWork(
    _In_opt_ PVOID WorkList,
    _In_ ULONG Id,
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG ArgumentCount,
    _In_ ULONG Argument0,
    _In_ ULONG Argument1);

NTSTATUS
WINAPI
BasepSuspendWow64Thread(
    _In_ HANDLE Thread,
    _Out_ PULONG PreviousSuspendCount);

ULONG
WINAPI
BasepNativePointerSize(VOID);

NTSTATUS
WINAPI
BasepReadNativeMemory(
    _In_ HANDLE Process,
    _In_ ULONG64 Address,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size);

NTSTATUS
WINAPI
BasepWriteNativeMemory(
    _In_ HANDLE Process,
    _In_ ULONG64 Address,
    _In_reads_bytes_(Size) const VOID *Buffer,
    _In_ ULONG Size);

/* Volumes */
BOOL
    IsThisARootDirectory(
    _In_opt_ HANDLE VolumeHandle,
    _In_opt_ PUNICODE_STRING NtPathName);

BOOL
BasepVolumeNameOfTarget(
    _In_ PCUNICODE_STRING Device,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size);

PVOID
BasepQueryMountManager(
    _In_ DWORD Code,
    _In_ PVOID Input,
    _In_ DWORD InputSize);

BOOL
BasepCopyVolumeName(
    _In_ PCUNICODE_STRING Link,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size);
