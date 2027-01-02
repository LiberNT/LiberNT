/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the files of the process manager share with each other
 *              and with nothing else
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/*
 * What a thread's stack is reserved at when neither the caller nor the image
 * says. One megabyte is what the linker writes into an image that does not
 * ask for another size.
 */
#define PSP_DEFAULT_STACK_RESERVE 0x100000

#define PSP_DEFAULT_STACK_COMMIT 0x4000

#define PSP_MINIMUM_INITIAL_STACK_RESERVE 0x40000

#define PSP_CREATE_THREAD_FLAGS 0x7F

/* How many attributes one creation may carry */
#define PSP_MAX_ATTRIBUTES 32

/*
 * An attribute's low half names which attribute it is; the high half carries
 * the flags that say whether it belongs to the thread, is read rather than
 * written, and may appear more than once.
 */
#define PSP_ATTRIBUTE_NUMBER_MASK 0x0000FFFF

/* How many jobs a creation may name */
#define PSP_MAX_CREATE_JOBS 16

/* The longest isolation prefix the Win32 BNO isolation attribute can carry */
#define PSP_BNO_PREFIX_CHARS 0x88

/* How many handles may keep the objects of an isolation prefix alive */
#define PSP_MAX_BNO_HANDLES 10

#define PSP_CHILD_PROCESS_RESTRICTED                0x01
#define PSP_CHILD_PROCESS_OVERRIDE                  0x02
#define PSP_CHILD_PROCESS_RESTRICTED_UNLESS_SECURE  0x04

#define PSP_ALL_APPLICATION_PACKAGES_OPT_OUT        0x01

/* What the attribute list told us, once it has been read and checked */
typedef struct _PSP_CREATE_ATTRIBUTES
{
    PUNICODE_STRING ImageName;
    HANDLE ParentProcess;
    HANDLE DebugPort;
    HANDLE Token;
    PCLIENT_ID ClientId;
    PVOID *TebAddress;
    PSECTION_IMAGE_INFORMATION ImageInfo;
    SIZE_T MemoryReserve;
    ULONG PriorityClass;
    ULONG ErrorMode;
    ULONG ComponentFilter;
    ULONG Win32kFilter;
    ULONG ChildProcessPolicy;
    ULONG AllApplicationPackagesPolicy;
    ULONG DesktopAppPolicy;
    ULONGLONG MitigationOptions[2];
    ULONGLONG MitigationAuditOptions;
    ULONGLONG OptionalXStateFeatures;
    USHORT MachineType;
    USHORT PreferredNode;
    PROCESSOR_NUMBER IdealProcessor;
    GROUP_AFFINITY GroupAffinity;
    PS_PROTECTION Protection;
    const HANDLE *HandleList;
    SIZE_T HandleCount;
    const HANDLE *JobList;
    ULONG JobCount;
    BOOLEAN HasProtection;
    BOOLEAN HasGroupAffinity;
    BOOLEAN HasIdealProcessor;
    BOOLEAN HasPreferredNode;
    BOOLEAN Chpe;
    BOOLEAN DuplicateStandardHandles;
    BOOLEAN KernelMadeStack;
    BOOLEAN HasBnoIsolation;
    UNICODE_STRING BnoPrefix;
    ULONG BnoHandleCount;
    HANDLE BnoHandles[PSP_MAX_BNO_HANDLES];
    UNICODE_STRING CapturedImageName;
} PSP_CREATE_ATTRIBUTES, *PPSP_CREATE_ATTRIBUTES;

typedef struct _PSP_CREATOR_ACCESS
{
    ACCESS_STATE State;
    AUX_ACCESS_DATA AuxData;
    ULONG HandleAttributes;
    KPROCESSOR_MODE AccessMode;
} PSP_CREATOR_ACCESS, *PPSP_CREATOR_ACCESS;

NTSTATUS
NTAPI
PspInsertNewObject(
    _In_ PVOID Object,
    _In_ POBJECT_TYPE ObjectType,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PPSP_CREATOR_ACCESS Access);

NTSTATUS
NTAPI
PspOpenNewObject(
    _In_ PVOID Object,
    _In_ POBJECT_TYPE ObjectType,
    _Inout_ PPSP_CREATOR_ACCESS Access,
    _Out_ PHANDLE Handle);

NTSTATUS
NTAPI
PspCreateImageProcess(
    _Outptr_ PEPROCESS *NewProcess,
    _Out_ PPSP_CREATOR_ACCESS Access,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ParentProcess,
    _In_ ULONG Flags,
    _In_ PVOID Section,
    _In_ PFILE_OBJECT ImageFile,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ const HANDLE *HandleList,
    _In_ SIZE_T HandleCount,
    _In_ ULONGLONG MitigationOptions);

typedef NTSTATUS (NTAPI *PPSP_LOOKUP_BY_ID)(
    _In_ PCLIENT_ID ClientId,
    _Out_ PVOID *Object);

NTSTATUS
NTAPI
PspOpenObjectByIdOrName(
    _Out_ PHANDLE ObjectHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PCLIENT_ID ClientId,
    _In_ POBJECT_TYPE ObjectType,
    _In_ ACCESS_MASK AllAccess,
    _In_ PPSP_LOOKUP_BY_ID Lookup);

NTSTATUS
NTAPI
PspCreateOpenAccessState(
    _Out_ PACCESS_STATE AccessState,
    _Out_ PAUX_ACCESS_DATA AuxData,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_TYPE ObjectType,
    _In_ ACCESS_MASK AllAccess,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspCaptureAttributes(
    _In_opt_ PPS_ATTRIBUTE_LIST AttributeList,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PPSP_CREATE_ATTRIBUTES Attributes);

NTSTATUS
NTAPI
PspCheckThreadAttributes(
    _In_ PEPROCESS Process,
    _In_ const PSP_CREATE_ATTRIBUTES *Attributes,
    _Out_ PGROUP_AFFINITY Affinity);

VOID
NTAPI
PspAcquireJobLimits(VOID);

VOID
NTAPI
PspReleaseJobLimits(VOID);

KAFFINITY
NTAPI
PspQueryJobGroupAffinity(
    _In_ PEPROCESS Process,
    _In_ USHORT Group);

BOOLEAN
NTAPI
PspIsProcessAffinityAllowed(
    _In_ PEPROCESS Process,
    _In_ USHORT Group,
    _In_ KAFFINITY Affinity);

VOID
NTAPI
PspUpdatePebAffinity(
    _In_ PEPROCESS Process);

VOID
NTAPI
PspSetProcessAffinity(
    _In_ PEPROCESS Process,
    _In_ KAFFINITY Affinity);

VOID
NTAPI
PspApplyThreadAttributes(
    _In_ PETHREAD Thread,
    _In_ const PSP_CREATE_ATTRIBUTES *Attributes);

/* The identifier table: one table, both kinds of object */

NTSTATUS
NTAPI
PspInsertCid(
    _In_ PVOID Object,
    _Out_ PHANDLE Cid);

VOID
NTAPI
PspRemoveCid(
    _In_ HANDLE Cid);

/* Object types */

extern GENERIC_MAPPING PspProcessMapping;
extern GENERIC_MAPPING PspThreadMapping;

NTSTATUS
NTAPI
PspProcessOpen(
    _In_ OB_OPEN_REASON Reason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID ObjectBody,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount);

VOID
NTAPI
PspProcessClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID ObjectBody,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount);

NTSTATUS
NTAPI
PspThreadOpen(
    _In_ OB_OPEN_REASON Reason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID ObjectBody,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount);

/* Initialization */

CODE_SEG("INIT")
BOOLEAN
NTAPI
PspInitPhase0(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

CODE_SEG("INIT")
BOOLEAN
NTAPI
PspInitPhase1(VOID);

CODE_SEG("INIT")
NTSTATUS
NTAPI
PspInitializeSystemDll(VOID);

CODE_SEG("INIT")
VOID
NTAPI
PsInitializeQuotaSystem(VOID);

extern HANDLE PspInitialSystemProcessHandle;

VOID
NTAPI
PsSetProcessFaultInformation(
    _Inout_ PEPROCESS Process,
    _In_ PVOID FaultInformation);

/* Scheduling parameters a process is given at creation */

extern UCHAR PspForegroundQuantum[3];
extern const UCHAR PspFixedQuantums[6];
extern const UCHAR PspVariableQuantums[6];
extern const KPRIORITY PspPriorityTable[PROCESS_PRIORITY_CLASS_ABOVE_NORMAL + 1];

NTSTATUS
NTAPI
PspSetProcessPriorityClass(
    _In_ PEPROCESS Process,
    _In_ UCHAR PriorityClass);

/* Creation */

NTSTATUS
NTAPI
PspAllocateProcess(
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_opt_ PEPROCESS Parent,
    _In_opt_ PVOID Section,
    _In_opt_ PFILE_OBJECT ImageFile,
    _In_opt_ PACCESS_TOKEN Token,
    _In_ ULONG Flags,
    _In_ ULONGLONG MitigationOptions,
    _Outptr_ PEPROCESS *NewProcess);

NTSTATUS
NTAPI
PspInsertProcess(
    _In_ PEPROCESS Process);

/* Termination */

NTSTATUS
NTAPI
PspTerminateProcess(
    _In_ PEPROCESS Process,
    _In_ NTSTATUS ExitStatus);

VOID
NTAPI
PspExitNormalApc(
    _In_ PVOID NormalContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2);

VOID
NTAPI
PspExitApcRundown(
    _In_ PKAPC Apc);

VOID
NTAPI
PspCatchCriticalBreak(
    _In_ PCSTR Message,
    _In_ PVOID Object,
    _In_ BOOLEAN IsThread,
    _In_ PCSTR ImageName,
    _In_ NTSTATUS ExitStatus);

VOID
NTAPI
PspUserThreadStartup(
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_ PVOID StartContext);

LONG
NTAPI
PspUnhandledExceptionInSystemThread(
    _In_ PEXCEPTION_POINTERS Pointers);

/* State control */

VOID
NTAPI
PspQueueApcSpecialApc(
    _In_ PKAPC Apc,
    _Inout_ PKNORMAL_ROUTINE *NormalRoutine,
    _Inout_ PVOID *NormalContext,
    _Inout_ PVOID *SystemArgument1,
    _Inout_ PVOID *SystemArgument2);

/* Security */

NTSTATUS
NTAPI
PspAssignPrimaryToken(
    _In_ PEPROCESS Process,
    _In_opt_ HANDLE TokenHandle,
    _In_opt_ PACCESS_TOKEN Token);

VOID
NTAPI
PspWriteTebImpersonationInfo(
    _In_ PETHREAD Thread,
    _In_ PEPROCESS Process);

/* Quotas */

NTSTATUS
NTAPI
PspChargeProcessQuotaSpecifiedPool(
    _In_ PEPROCESS Process,
    _In_ ULONG PoolIndex,
    _In_ SIZE_T Amount);

VOID
NTAPI
PspReturnProcessQuotaSpecifiedPool(
    _In_ PEPROCESS Process,
    _In_ ULONG PoolIndex,
    _In_ SIZE_T Amount);

VOID
NTAPI
PspReturnExcessQuotas(
    _In_ PEPROCESS Process);

VOID
NTAPI
PspReturnQuotasOnDestroy(
    _In_ PEPROCESS Process);

NTSTATUS
NTAPI
PspQueryQuotaLimits(
    _In_ PEPROCESS Process,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength);

/* Information classes, which the query and the set side both describe */

/*
 * How one class of one direction checks its arguments before the handle is
 * looked at. A class left out of a table takes any length and checks it in
 * its handler.
 */
typedef enum _PSP_INFORMATION_RULE
{
    PspInformationAnyLength = 0,
    PspInformationExactLength,
    PspInformationMinimumLength,
    PspInformationMultipleLength,
    PspInformationWrongDirection,
    PspInformationNotImplemented
} PSP_INFORMATION_RULE;

/* The handler writes the caller's buffer under its own guard, so the buffer is not touched beforehand */
#define PSP_INFORMATION_GUARDED_WRITE 0x01

typedef struct _PSP_INFORMATION_CLASS
{
    UCHAR Rule;
    UCHAR Alignment;
    UCHAR Flags;
    USHORT Size;
    USHORT AlternateSize;
} PSP_INFORMATION_CLASS, *PPSP_INFORMATION_CLASS;

#define PSP_INFO_EXACT(Size) \
    { PspInformationExactLength, 0, 0, (USHORT)(Size), 0 }
#define PSP_INFO_EXACT_OR(Size, Alternate) \
    { PspInformationExactLength, 0, 0, (USHORT)(Size), (USHORT)(Alternate) }
#define PSP_INFO_EXACT_ALIGNED(Size, Alignment) \
    { PspInformationExactLength, (UCHAR)(Alignment), 0, (USHORT)(Size), 0 }
#define PSP_INFO_MINIMUM(Size) \
    { PspInformationMinimumLength, 0, 0, (USHORT)(Size), 0 }
#define PSP_INFO_MINIMUM_ALIGNED(Size, Alignment) \
    { PspInformationMinimumLength, (UCHAR)(Alignment), 0, (USHORT)(Size), 0 }
#define PSP_INFO_MULTIPLE(Size) \
    { PspInformationMultipleLength, 0, 0, (USHORT)(Size), 0 }
#define PSP_INFO_ALIGNED(Alignment) \
    { PspInformationAnyLength, (UCHAR)(Alignment), 0, 0, 0 }
#define PSP_INFO_GUARDED(Rule, Size) \
    { (Rule), 0, PSP_INFORMATION_GUARDED_WRITE, (USHORT)(Size), 0 }
#define PSP_INFO_WRONG_DIRECTION \
    { PspInformationWrongDirection, 0, 0, 0, 0 }
#define PSP_INFO_NOT_IMPLEMENTED \
    { PspInformationNotImplemented, 0, 0, 0, 0 }

NTSTATUS
NTAPI
PspCheckInformationClass(
    _In_ const PSP_INFORMATION_CLASS *Class,
    _In_reads_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_opt_ PULONG ReturnLength,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspProbeInformationForWrite(
    _In_ const PSP_INFORMATION_CLASS *Class,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspQueryWorkingSetWatch(
    _In_ PEPROCESS Process,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength,
    _In_ BOOLEAN Extended);

NTSTATUS
NTAPI
PspSetWorkingSetWatch(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Enable);

NTSTATUS
NTAPI
PspQueryHandleTracing(
    _In_ PEPROCESS Process,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength);

NTSTATUS
NTAPI
PspSetHandleTracing(
    _In_ PEPROCESS Process,
    _In_reads_bytes_(Length) PVOID Information,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspQueryProcessCpuSets(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Allowed,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength);

NTSTATUS
NTAPI
PspSetProcessCpuSets(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Allowed,
    _In_reads_bytes_(Length) PVOID Information,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspQueryThreadCpuSets(
    _In_ PETHREAD Thread,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength);

NTSTATUS
NTAPI
PspSetThreadCpuSets(
    _In_ PETHREAD Thread,
    _In_reads_bytes_(Length) PVOID Information,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
PspSetTokenVirtualization(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Enable);

NTSTATUS
NTAPI
PspSetWorkOnBehalfTicket(
    _In_ PETHREAD Thread,
    _In_ PRTL_WORK_ON_BEHALF_TICKET_EX Ticket);

/* Disk accounting */

extern BOOLEAN PspDiskCountersEnabled;

/* Jobs */

NTSTATUS
NTAPI
PspAddProcessToJobLimits(
    _In_ PEPROCESS Process,
    _In_ PEJOB Job,
    _In_ ULONG Limits);

NTSTATUS
NTAPI
PspTerminateJobObject(
    _In_ PEJOB Job,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ NTSTATUS ExitStatus);

/* WoW64 */

NTSTATUS
NTAPI
PspMapWow64SystemDll(
    _In_ PEPROCESS Process,
    _Out_ PULONG RtlUserThreadStart);

NTSTATUS
NTAPI
PspCreateWow64CpuArea(
    _In_ HANDLE ProcessHandle,
    _Inout_ PINITIAL_TEB InitialTeb,
    _In_ ULONG Eip,
    _In_ ULONG Eax,
    _In_ ULONG Ebx,
    _In_ ULONG Esp);

/* The object behind a handle, referenced, when the handle has the access */
FORCEINLINE
NTSTATUS
PspReferenceThreadHandle(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_ KPROCESSOR_MODE AccessMode,
    _Outptr_ PETHREAD *Thread)
{
    return ObReferenceObjectByHandle(Handle, Access, PsThreadType, AccessMode, (PVOID *)Thread, NULL);
}

/* The same for a process */
FORCEINLINE
NTSTATUS
PspReferenceProcessHandle(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_ KPROCESSOR_MODE AccessMode,
    _Outptr_ PEPROCESS *Process)
{
    return ObReferenceObjectByHandle(Handle, Access, PsProcessType, AccessMode, (PVOID *)Process, NULL);
}

/* The same for a job */
FORCEINLINE
NTSTATUS
PspReferenceJobHandle(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_ KPROCESSOR_MODE AccessMode,
    _Outptr_ PEJOB *Job)
{
    return ObReferenceObjectByHandle(Handle, Access, PsJobType, AccessMode, (PVOID *)Job, NULL);
}
