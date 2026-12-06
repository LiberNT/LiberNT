/*++ NDK Version: 0098

Copyright (c) Alex Ionescu.  All rights reserved.

Header Name:

    potypes.h

Abstract:

    Type definitions for the Power Subystem

Author:

    Alex Ionescu (alexi@tinykrnl.org) - Updated - 27-Feb-2006

--*/

#ifndef _POTYPES_H
#define _POTYPES_H

//
// Dependencies
//
#include <umtypes.h>
#ifndef NTOS_MODE_USER
#include <ntpoapi.h>
#endif

#ifdef NTOS_MODE_USER
//
// Information Structures for NtPowerInformation
// Copied from ddk\ntpoapi.h
//
typedef struct _SYSTEM_POWER_INFORMATION
{
    ULONG MaxIdlenessAllowed;
    ULONG Idleness;
    ULONG TimeRemaining;
    UCHAR CoolingMode;
} SYSTEM_POWER_INFORMATION, *PSYSTEM_POWER_INFORMATION;
#endif

//
// Docking states
//
typedef enum _SYSTEM_DOCK_STATE
{
    SystemDockStateUnknown,
    SystemUndocked,
    SystemDocked
} SYSTEM_DOCK_STATE, *PSYSTEM_DOCK_STATE;

//
// Some useful macros for SYSTEM_POWER_CAPABILITIES,
// similar to the powrprof.dll IsPwr*() functions.
//

/*
 * BOOLEAN WINAPI
 * IsPwrSuspendAllowed(VOID);
 */
#define IS_PWR_SUSPEND_ALLOWED(PowerCaps) \
    ((PowerCaps)->SystemS1 || (PowerCaps)->SystemS2 || (PowerCaps)->SystemS3)

/*
 * BOOLEAN WINAPI
 * IsPwrHibernateAllowed(VOID);
 */
#define IS_PWR_HIBERNATE_ALLOWED(PowerCaps) \
    ((PowerCaps)->SystemS4 && (PowerCaps)->HiberFilePresent)

/*
 * BOOLEAN WINAPI
 * IsPwrShutdownAllowed(VOID);
 */
#define IS_PWR_POWEROFF_ALLOWED(PowerCaps) \
    (!!(PowerCaps)->SystemS5)


#ifndef NTOS_MODE_USER

//
// Processor Power State Data
//
struct _PROCESSOR_POWER_STATE;

typedef
VOID
(FASTCALL *PPROCESSOR_IDLE_FUNCTION)(
    struct _PROCESSOR_POWER_STATE *PState);

//
// Device Notification Structure
//
typedef struct _PO_DEVICE_NOTIFY
{
    LIST_ENTRY Link;
    LIST_ENTRY PowerChildren;
    LIST_ENTRY PowerParents;
    PDEVICE_OBJECT TargetDevice;
    UCHAR OrderLevel;
    PDEVICE_OBJECT DeviceObject;
    PWCHAR DeviceName;
    PWCHAR DriverName;
    ULONG ChildCount;
    ULONG ActiveChild;
    ULONG ParentCount;
    ULONG ActiveParent;
} PO_DEVICE_NOTIFY, *PPO_DEVICE_NOTIFY;

//
// Directed Runtime Idle State of a Device
//
typedef struct _PO_DIRECTED_DRIPS_STATE
{
    LIST_ENTRY QueueLink;
    LIST_ENTRY VisitedQueueLink;
    volatile ULONG Flags;
    ULONG CachedFlags;
    ULONG DeviceUsageCount;
    PVOID Diagnostic;
} PO_DIRECTED_DRIPS_STATE, *PPO_DIRECTED_DRIPS_STATE;

//
// Power IRP Queue
//
typedef struct _PO_IRP_QUEUE
{
    PIRP CurrentIrp;
    PIRP PendingIrpList;
} PO_IRP_QUEUE, *PPO_IRP_QUEUE;

//
// Power IRP Manager
//
typedef struct _PO_IRP_MANAGER
{
    PO_IRP_QUEUE DeviceIrpQueue;
    PO_IRP_QUEUE SystemIrpQueue;
} PO_IRP_MANAGER, *PPO_IRP_MANAGER;

//
// I/O Coalescing
//
typedef PVOID PO_COALESCING_REGISTRATION, *PPO_COALESCING_REGISTRATION;

typedef enum _PO_COALESCING_MSG
{
    REGISTRY_FIRST_DIRTY_WRITE_AFTER_COMMAND_FLUSH,
    PM_COALESCE_ON,
    PM_COALESCE_OFF,
    PM_COMMAND_FLUSH,
    DISK_SPINUP,
    CACHE_FIRST_DIRTY_WRITE_AFTER_COMMAND_FLUSH
} PO_COALESCING_MSG;

typedef
VOID
PO_COALESCING_CALLBACK(
    _In_ PO_COALESCING_MSG Msg,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context);
typedef PO_COALESCING_CALLBACK *PPO_COALESCING_CALLBACK;

//
// Errata Manager
//
typedef enum
{
    STATE_FALSE,
    STATE_UNKNOWN,
    STATE_TRUE
} EM_RULE_STATE, *PEM_RULE_STATE;

typedef struct _EM_ENTRY_DATA
{
    PVOID Data;
    ULONG DataLength;
} EM_ENTRY_DATA, *PEM_ENTRY_DATA;
typedef const EM_ENTRY_DATA *PCEM_ENTRY_DATA;

typedef
EM_RULE_STATE
EM_CALLBACK_ROUTINE(
    _In_reads_opt_(NumberofEntries) EM_ENTRY_DATA **InputEntries,
    _In_ ULONG NumberofEntries,
    _In_reads_opt_(NumberofStrings) LPCSTR *InputStrings,
    _In_ ULONG NumberofStrings,
    _In_reads_opt_(NumberofNumerics) PULONG InputNumerics,
    _In_ ULONG NumberofNumerics,
    _In_opt_ PVOID Context);
typedef EM_CALLBACK_ROUTINE *PEM_CALLBACK_ROUTINE;
typedef PEM_CALLBACK_ROUTINE EM_CALLBACK_FUNC;

typedef
VOID
EM_LAZYENTRY_CALLBACK_ROUTINE(
    _In_ LPCGUID EntryGuid,
    _In_opt_ PVOID Context);
typedef EM_LAZYENTRY_CALLBACK_ROUTINE *PEM_LAZYENTRY_CALLBACK_ROUTINE;
typedef PEM_LAZYENTRY_CALLBACK_ROUTINE EM_LAZYENTRY_CALLBACK;

typedef struct _EM_ENTRY_REGISTRATION
{
    LPCGUID EntryGuid;
    EM_LAZYENTRY_CALLBACK LazyEntryCallback;
    PVOID LazyCallbackContext;
} EM_ENTRY_REGISTRATION, *PEM_ENTRY_REGISTRATION;
typedef const EM_ENTRY_REGISTRATION *PCEM_ENTRY_REGISTRATION;

typedef struct _EM_CALLBACK_REGISTRATION
{
    LPCGUID CallbackGuid;
    EM_CALLBACK_FUNC CallbackFunction;
    PVOID Context;
} EM_CALLBACK_REGISTRATION, *PEM_CALLBACK_REGISTRATION;
typedef const EM_CALLBACK_REGISTRATION *PCEM_CALLBACK_REGISTRATION;

typedef
VOID
EM_RULE_STATE_NOTIFY_ROUTINE(
    _In_ EM_RULE_STATE State,
    _In_ LPCGUID RuleId,
    _In_opt_ PVOID Context);
typedef EM_RULE_STATE_NOTIFY_ROUTINE *PEM_RULE_STATE_NOTIFY_ROUTINE;
typedef PEM_RULE_STATE_NOTIFY_ROUTINE EM_RULE_STATE_NOTIFY;

typedef struct _EM_CLIENT_NOTIFICATION_REGISTRATION
{
    LPCGUID RuleId;
    EM_RULE_STATE_NOTIFY RuleNotifyCallback;
    PVOID Context;
} EM_CLIENT_NOTIFICATION_REGISTRATION, *PEM_CLIENT_NOTIFICATION_REGISTRATION;

#endif // !NTOS_MODE_USER

#endif // _POTYPES_H

#if !defined(NTOS_MODE_USER) && !defined(_PROCESSOR_POWER_STATE_LEGACY_MEMBERS_DEFINED)
#define _PROCESSOR_POWER_STATE_LEGACY_MEMBERS_DEFINED
/* LiberNT idle and throttle state, kept over the Windows processor power management members */
#define PROCESSOR_POWER_STATE_LEGACY_MEMBERS \
    PPROCESSOR_IDLE_FUNCTION IdleFunction; \
    ULONG Idle0KernelTimeLimit; \
    ULONG Idle0LastTime; \
    PVOID IdleHandlers; \
    PVOID IdleState; \
    ULONG IdleHandlersCount; \
    ULONGLONG LastCheck; \
    PROCESSOR_IDLE_TIMES IdleTimes; \
    ULONG IdleTime1; \
    ULONG PromotionCheck; \
    ULONG IdleTime2; \
    UCHAR CurrentThrottle; \
    UCHAR ThermalThrottleLimit; \
    UCHAR CurrentThrottleIndex; \
    UCHAR ThermalThrottleIndex; \
    ULONG LastKernelUserTime; \
    ULONG PerfIdleTime; \
    ULONGLONG DebugDelta; \
    ULONG DebugCount; \
    ULONGLONG TotalIdleStateTime[3]; \
    ULONG TotalIdleTransitions[3]; \
    ULONGLONG PreviousC3StateTime; \
    UCHAR KneeThrottleIndex; \
    UCHAR ThrottleLimitIndex; \
    UCHAR PerfStatesCount; \
    UCHAR ProcessorMinThrottle; \
    UCHAR ProcessorMaxThrottle; \
    UCHAR LastBusyPercentage; \
    UCHAR LastC3Percentage; \
    UCHAR LastAdjustedBusyPercentage; \
    ULONG PromotionCount; \
    ULONG DemotionCount; \
    ULONG ErrorCount; \
    ULONG RetryCount; \
    ULONG Flags; \
    LARGE_INTEGER PerfCounterFrequency; \
    ULONG PerfTickCount; \
    KTIMER PerfTimer; \
    KDPC PerfDpc; \
    PROCESSOR_PERF_STATE *PerfStates; \
    PVOID PerfSetThrottle; \
    ULONG LastC3KernelUserTime; \
    ULONG Spare1[1];
#endif

#if !defined(NTOS_MODE_USER) && defined(PROCESSOR_POWER_STATE_LEGACY_AREA_SIZE) && !defined(_PROCESSOR_POWER_STATE_DEFINED)
#define _PROCESSOR_POWER_STATE_DEFINED
typedef struct _PROCESSOR_POWER_STATE
{
    union
    {
        struct
        {
            PROCESSOR_POWER_STATE_LEGACY_MEMBERS
        };
        UCHAR LegacyStateArea[PROCESSOR_POWER_STATE_LEGACY_AREA_SIZE];
    };
    UCHAR ArchitecturalEfficiencyClass;
    volatile UCHAR PerformanceSchedulingClass;
    volatile UCHAR EfficiencySchedulingClass;
    UCHAR Reserved;
    UCHAR Parked;
    UCHAR SoftParked;
    UCHAR LongPriorQosPeriod;
} PROCESSOR_POWER_STATE, *PPROCESSOR_POWER_STATE;
#endif
