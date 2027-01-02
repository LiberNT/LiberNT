/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The routine the window manager registers with the kernel, the operations and their blocks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _LIBERNT_WIN32CALLOUT_H
#define _LIBERNT_WIN32CALLOUT_H

#include <wdm.h>

typedef enum _W32_CALLOUT_OPERATION
{
    W32CalloutProcess = 0,
    W32CalloutThread = 1,
    W32CalloutGlobalAtomTable = 2,
    W32CalloutPowerEvent = 3,
    /* TODO: operation 4 was never seen and operation 5, the power setting broadcast, is not sent */
    W32CalloutJob = 6,
    W32CalloutBatchFlush = 7,
    W32CalloutDesktopOpen = 8,
    W32CalloutDesktopOkToClose = 9,
    W32CalloutDesktopClose = 10,
    W32CalloutDesktopDelete = 11,
    W32CalloutWindowStationOkToClose = 12,
    W32CalloutWindowStationClose = 13,
    W32CalloutWindowStationDelete = 14,
    W32CalloutWindowStationParse = 15,
    W32CalloutWindowStationOpen = 16,
    /* TODO: operations 17 to 26 and the raw input manager's delete are not mapped */
    W32CalloutRawInputManagerOpen = 27,
    W32CalloutRawInputManagerOkToClose = 28,
    W32CalloutRawInputManagerClose = 29
} W32_CALLOUT_OPERATION;

#define W32_CALLOUT_FOR_SESSION 0x00000001

typedef struct _W32_CALLOUT_HEADER
{
    ULONG Flags;
    PULONG SessionId;
} W32_CALLOUT_HEADER, *PW32_CALLOUT_HEADER;

#define W32_PROCESS_STARTING 0x00000001
/* FIXME: inferred from the three critical processes of a session, the only ones that carry it */
#define W32_PROCESS_CRITICAL 0x00000002

typedef struct _W32_PROCESS_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PEPROCESS Process;
    ULONG Flags;
} W32_PROCESS_CALLOUT, *PW32_PROCESS_CALLOUT;

#define W32_THREAD_STARTING 0
#define W32_THREAD_ENDING 1

typedef struct _W32_THREAD_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PETHREAD Thread;
    ULONG Event;
} W32_THREAD_CALLOUT, *PW32_THREAD_CALLOUT;

typedef struct _W32_ATOM_TABLE_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PVOID Table;
} W32_ATOM_TABLE_CALLOUT, *PW32_ATOM_TABLE_CALLOUT;

/* An event block names the event in Argument and carries its value in Code */
#define W32_POWER_EVENT 3
#define W32_POWER_EVENT_SHUTDOWN 1
#define W32_POWER_EVENT_SYSTEM_TIME 4
#define W32_POWER_EVENT_DISPLAY_STATE 5

/* FIXME: only the system time event was seen on Windows; this block, which the caller waits for, is private to LiberNT */
#define W32_POWER_TASK 0x100
#define W32_POWER_TASK_LOCK_CONSOLE 1
#define W32_POWER_TASK_SUSPEND_APPS 2
#define W32_POWER_TASK_RESUME_APPS 3
#define W32_POWER_TASK_DISPLAY_OFF 4

/* The value of W32_POWER_EVENT_SHUTDOWN */
#define W32_POWER_SHUTDOWN_RESTART 0x00000001
#define W32_POWER_SHUTDOWN_FORCE 0x00000002

typedef struct _W32_POWER_EVENT_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    ULONG Event;
    ULONG_PTR Code;
    ULONG_PTR Argument;
    /* Set by the window manager of LiberNT; it stays FALSE when the session has none */
    BOOLEAN Taken;
} W32_POWER_EVENT_CALLOUT, *PW32_POWER_EVENT_CALLOUT;

#define W32_JOB_SET_UI_RESTRICTIONS 0
#define W32_JOB_ADD_PROCESS 1
#define W32_JOB_TERMINATE 2

typedef struct _W32_JOB_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PVOID Job;
    ULONG Event;
    PVOID Data;
} W32_JOB_CALLOUT, *PW32_JOB_CALLOUT;

typedef struct _W32_OBJECT_OPEN_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    ULONG Reason;
    PEPROCESS Process;
    PVOID Object;
    ACCESS_MASK Access;
    ULONG Handles;
} W32_OBJECT_OPEN_CALLOUT, *PW32_OBJECT_OPEN_CALLOUT;

typedef struct _W32_OBJECT_OK_TO_CLOSE_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PEPROCESS Process;
    PVOID Object;
    HANDLE Handle;
    KPROCESSOR_MODE Mode;
} W32_OBJECT_OK_TO_CLOSE_CALLOUT, *PW32_OBJECT_OK_TO_CLOSE_CALLOUT;

typedef struct _W32_OBJECT_CLOSE_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PEPROCESS Process;
    PVOID Object;
    ULONG ProcessHandles;
    ULONG SystemHandles;
} W32_OBJECT_CLOSE_CALLOUT, *PW32_OBJECT_CLOSE_CALLOUT;

typedef struct _W32_OBJECT_DELETE_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PVOID Object;
} W32_OBJECT_DELETE_CALLOUT, *PW32_OBJECT_DELETE_CALLOUT;

typedef struct _W32_OBJECT_PARSE_CALLOUT
{
    W32_CALLOUT_HEADER Header;
    PVOID ParseObject;
    PVOID ObjectType;
    PACCESS_STATE AccessState;
    KPROCESSOR_MODE AccessMode;
    ULONG Attributes;
    PUNICODE_STRING CompleteName;
    PUNICODE_STRING RemainingName;
    PVOID Context;
    PSECURITY_QUALITY_OF_SERVICE Qos;
    PVOID *Found;
} W32_OBJECT_PARSE_CALLOUT, *PW32_OBJECT_PARSE_CALLOUT;

C_ASSERT(sizeof(W32_CALLOUT_HEADER) == 2 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_CALLOUT_HEADER, SessionId) == sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_PROCESS_CALLOUT, Process) == 2 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_PROCESS_CALLOUT, Flags) == 3 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_THREAD_CALLOUT, Event) == 3 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_ATOM_TABLE_CALLOUT, Table) == 2 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_POWER_EVENT_CALLOUT, Code) == 3 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_POWER_EVENT_CALLOUT, Argument) == 4 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_JOB_CALLOUT, Event) == 3 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_JOB_CALLOUT, Data) == 4 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_OPEN_CALLOUT, Process) == 3 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_OPEN_CALLOUT, Access) == 5 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_OPEN_CALLOUT, Handles) == 5 * sizeof(PVOID) + sizeof(ULONG));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_OK_TO_CLOSE_CALLOUT, Mode) == 5 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_CLOSE_CALLOUT, ProcessHandles) == 4 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_CLOSE_CALLOUT, SystemHandles) == 4 * sizeof(PVOID) + sizeof(ULONG));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_DELETE_CALLOUT, Object) == 2 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_PARSE_CALLOUT, AccessMode) == 5 * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_PARSE_CALLOUT, Attributes) == 5 * sizeof(PVOID) + sizeof(ULONG));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_PARSE_CALLOUT, CompleteName) ==
         (5 * sizeof(PVOID) + 2 * sizeof(ULONG) + sizeof(PVOID) - 1) / sizeof(PVOID) * sizeof(PVOID));
C_ASSERT(FIELD_OFFSET(W32_OBJECT_PARSE_CALLOUT, Found) ==
         FIELD_OFFSET(W32_OBJECT_PARSE_CALLOUT, CompleteName) + 4 * sizeof(PVOID));

NTKERNELAPI
BOOLEAN
NTAPI
PsEstablishWin32Callouts(
    _In_ PEX_CALLBACK_FUNCTION CalloutRoutine,
    _In_opt_ PVOID CalloutContext);

NTKERNELAPI
DECLSPEC_NORETURN
VOID
NTAPI
PsUnEstablishWin32Callouts(VOID);

#endif /* _LIBERNT_WIN32CALLOUT_H */
