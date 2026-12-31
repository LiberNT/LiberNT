/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/except.c
 * PURPOSE:         Exception functions
 * PROGRAMMER:      Ariadne (ariadne@xs4all.nl)
 *                  Modified from WINE [ Onno Hovers, (onno@stack.urc.tue.nl) ]
 * UPDATE HISTORY:
 *                  Created 01/11/98
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <errorrep.h>
#include <strsafe.h>

#define NDEBUG
#include <debug.h>

typedef struct _DEBUGGER_COMMAND
{
    BOOLEAN Automatic;
    WCHAR Command[MAX_PATH];
} DEBUGGER_COMMAND, *PDEBUGGER_COMMAND;

static PVOID BasepTopLevelFilter;

DWORD
WINAPI
GetLastError(VOID)
{
    return NtCurrentTeb()->LastErrorValue;
}

VOID
WINAPI
SetLastError(DWORD dwErrCode)
{
    RtlSetLastWin32Error(dwErrCode);
}

UINT
WINAPI
GetErrorMode(VOID)
{
    ULONG Mode;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessDefaultHardErrorMode, &Mode, sizeof(Mode), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }

    /* The kernel keeps the first bit as "raise critical errors" */
    return Mode ^ SEM_FAILCRITICALERRORS;
}

UINT
WINAPI
SetErrorMode(UINT uMode)
{
    UINT Previous = GetErrorMode();
    ULONG Mode;

    /* Once alignment faults are fixed for a process they stay fixed */
    uMode |= Previous & SEM_NOALIGNMENTFAULTEXCEPT;
    Mode = uMode ^ SEM_FAILCRITICALERRORS;
    NtSetInformationProcess(NtCurrentProcess(), ProcessDefaultHardErrorMode, &Mode, sizeof(Mode));
    return Previous;
}

static LONG
BasepCheckForReadOnlyResource(
    _In_ PVOID Address,
    _In_ ULONG Flags)
{
    MEMORY_BASIC_INFORMATION Basic;
    MEMORY_IMAGE_INFORMATION Image;
    ULONG Size, Protection;
    SIZE_T Length = 1;
    PUCHAR Resources;
    NTSTATUS Status;

    Status = NtQueryVirtualMemory(NtCurrentProcess(), Address, MemoryBasicInformation, &Basic, sizeof(Basic), NULL);
    if (!NT_SUCCESS(Status) || Basic.Protect != PAGE_READONLY)
        return EXCEPTION_CONTINUE_SEARCH;

    if (Basic.Type == MEM_IMAGE)
    {
        Status = NtQueryVirtualMemory(NtCurrentProcess(), Address, MemoryImageInformation, &Image, sizeof(Image), NULL);
        if (!NT_SUCCESS(Status) || Image.ImagePartialMap)
            return EXCEPTION_CONTINUE_SEARCH;
        Resources = RtlImageDirectoryEntryToData(Image.ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_RESOURCE, &Size);
        if (!Resources || (PUCHAR)Address < Resources || (ULONG_PTR)((PUCHAR)Address - Resources) >= Size)
            return EXCEPTION_CONTINUE_SEARCH;
    }
    else if (Basic.Type != MEM_MAPPED || !(Flags & 1))
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    Status = NtProtectVirtualMemory(NtCurrentProcess(), &Address, &Length, PAGE_WRITECOPY, &Protection);
    return NT_SUCCESS(Status) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

LONG
WINAPI
CheckForReadOnlyResource(PEXCEPTION_POINTERS ExceptionInfo, ULONG Flags)
{
    PEXCEPTION_RECORD Record;

    if ((Flags & ~1UL) || !ExceptionInfo || !ExceptionInfo->ExceptionRecord)
        return EXCEPTION_CONTINUE_SEARCH;
    Record = ExceptionInfo->ExceptionRecord;
    if (Record->ExceptionCode != STATUS_ACCESS_VIOLATION || Record->NumberParameters < 2 ||
        Record->ExceptionInformation[0] != EXCEPTION_WRITE_FAULT)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    return BasepCheckForReadOnlyResource((PVOID)Record->ExceptionInformation[1], Flags);
}

LPTOP_LEVEL_EXCEPTION_FILTER
WINAPI
DECLSPEC_HOTPATCH
SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER lpTopLevelExceptionFilter)
{
    PVOID Previous = InterlockedExchangePointer(&BasepTopLevelFilter, RtlEncodePointer(lpTopLevelExceptionFilter));

    /* A filter that was never set was never encoded either */
    return Previous ? RtlDecodePointer(Previous) : NULL;
}

static EFaultRepRetVal
BasepReportFault(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    EFaultRepRetVal Result = frrvErrNoDW;
    pfn_REPORTFAULT ReportFault;
    HMODULE FaultRep;

    if (BaseRunningInServerProcess)
        return Result;

    FaultRep = LoadLibraryW(L"faultrep.dll");
    if (!FaultRep)
        return Result;
    ReportFault = (pfn_REPORTFAULT)GetProcAddress(FaultRep, "ReportFault");
    if (ReportFault)
        Result = ReportFault(ExceptionInfo, 0);
    FreeLibrary(FaultRep);
    return Result;
}

static BOOLEAN
BasepReadDebuggerValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_writes_z_(MAX_PATH) PWSTR Text,
    _Out_ PULONG Number)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Bytes[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + MAX_PATH * sizeof(WCHAR)];
    } Value;
    UNICODE_STRING String;
    ULONG Length;

    RtlInitUnicodeString(&String, Name);
    if (!NT_SUCCESS(NtQueryValueKey(Key, &String, KeyValuePartialInformation, &Value, sizeof(Value), &Length)))
        return FALSE;

    Length = Value.Information.DataLength;
    *Number = 0;
    Text[0] = UNICODE_NULL;
    if (Value.Information.Type == REG_DWORD && Length == sizeof(*Number))
    {
        RtlCopyMemory(Number, Value.Information.Data, sizeof(*Number));
        return TRUE;
    }
    if (Value.Information.Type != REG_SZ || Length < sizeof(WCHAR))
        return FALSE;

    Length = min(Length / sizeof(WCHAR), MAX_PATH - 1);
    RtlCopyMemory(Text, Value.Information.Data, Length * sizeof(WCHAR));
    Text[Length] = UNICODE_NULL;
    *Number = Text[0] == L'1';
    return Text[0] != UNICODE_NULL;
}

static BOOLEAN
BasepQueryDebugger(
    _Out_ PDEBUGGER_COMMAND Debugger)
{
    UNICODE_STRING KeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AeDebug");
    OBJECT_ATTRIBUTES Attributes;
    WCHAR Text[MAX_PATH];
    BOOLEAN Found;
    ULONG Number;
    HANDLE Key;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return FALSE;
    Found = BasepReadDebuggerValue(Key, L"Debugger", Debugger->Command, &Number) && Debugger->Command[0];
    Debugger->Automatic = Found && BasepReadDebuggerValue(Key, L"Auto", Text, &Number) && Number;
    NtClose(Key);
    return Found;
}

/* The box offers the debugger with its Cancel button, unless the debugger does not need to be asked for */
static BOOLEAN
BasepAskForDebugger(
    _In_ PEXCEPTION_RECORD Record)
{
    ULONG_PTR Parameters[4];
    ULONG Response = ResponseOk;
    NTSTATUS Status;

    Parameters[0] = Record->ExceptionCode;
    Parameters[1] = (ULONG_PTR)Record->ExceptionAddress;
    if (Record->ExceptionCode == STATUS_IN_PAGE_ERROR && Record->NumberParameters >= 3)
        Parameters[2] = Record->ExceptionInformation[2];
    else
        Parameters[2] = Record->NumberParameters >= 1 ? Record->ExceptionInformation[0] : 0;
    Parameters[3] = Record->NumberParameters >= 2 ? Record->ExceptionInformation[1] : 0;
    Status = NtRaiseHardError(STATUS_UNHANDLED_EXCEPTION | HARDERROR_OVERRIDE_ERRORMODE, RTL_NUMBER_OF(Parameters), 0,
                              Parameters, OptionOkCancel, &Response);
    return NT_SUCCESS(Status) && Response == ResponseCancel;
}

/* Returns once the debugger is attached, or has ended without attaching */
static BOOLEAN
BasepStartDebugger(
    _In_ PDEBUGGER_COMMAND Debugger)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR CommandLine[2 * MAX_PATH];
    OBJECT_ATTRIBUTES Attributes;
    PROCESS_INFORMATION Process;
    HANDLE Handles[2], Port = NULL;
    NTSTATUS Status;
    BOOL Started;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_INHERIT, NULL, NULL);
    Status = NtCreateEvent(&Handles[0], EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return FALSE;

    /* The command is a format for the process id and the event the debugger signals */
    Started = SUCCEEDED(StringCchPrintfW(CommandLine, RTL_NUMBER_OF(CommandLine), Debugger->Command,
                                         HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess), HandleToUlong(Handles[0])));
    if (Started)
    {
        Startup.lpDesktop = L"Winsta0\\Default";
        Started = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    }
    if (Started)
    {
        NtClose(Process.hThread);
        Handles[1] = Process.hProcess;
        do
            Status = NtWaitForMultipleObjects(RTL_NUMBER_OF(Handles), Handles, WaitAny, TRUE, NULL);
        while (Status == STATUS_USER_APC || Status == STATUS_ALERTED);
        NtClose(Process.hProcess);
        NtQueryInformationProcess(NtCurrentProcess(), ProcessDebugPort, &Port, sizeof(Port), NULL);
    }
    NtClose(Handles[0]);
    return Port != NULL;
}

LONG
WINAPI
UnhandledExceptionFilter(PEXCEPTION_POINTERS ExceptionInfo)
{
    static LONG DebuggerStarted;
    PEXCEPTION_RECORD Record = ExceptionInfo->ExceptionRecord;
    LPTOP_LEVEL_EXCEPTION_FILTER Filter = NULL;
    DEBUGGER_COMMAND Debugger;
    HANDLE DebugPort = NULL;
    NTSTATUS Status;
    LONG Result;

    /* The handling of the first exception decides, not the one inside it */
    if (Record->ExceptionFlags & EXCEPTION_NESTED_CALL)
        return EXCEPTION_CONTINUE_SEARCH;

    if (CheckForReadOnlyResource(ExceptionInfo, 0) == EXCEPTION_CONTINUE_EXECUTION)
        return EXCEPTION_CONTINUE_EXECUTION;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessDebugPort, &DebugPort, sizeof(DebugPort), NULL);
    if (NT_SUCCESS(Status) && DebugPort)
        return EXCEPTION_CONTINUE_SEARCH;

    /* The filter may never return */
    BasepLogUnhandledException(ExceptionInfo);

    if (BasepTopLevelFilter)
        Filter = RtlDecodePointer(BasepTopLevelFilter);
    if (Filter)
    {
        Result = Filter(ExceptionInfo);
        if (Result == EXCEPTION_EXECUTE_HANDLER || Result == EXCEPTION_CONTINUE_EXECUTION)
            return Result;
    }

    /* The process says that a fault ends it without any further word */
    if ((GetErrorMode() & SEM_NOGPFAULTERRORBOX) || (RtlGetThreadErrorMode() & RTL_SEM_NOGPFAULTERRORBOX))
        return EXCEPTION_EXECUTE_HANDLER;

    if (BasepReportFault(ExceptionInfo) == frrvLaunchDebugger)
        return EXCEPTION_CONTINUE_SEARCH;

    /* A server process answers the box itself, so it must not ask for one */
    if (!BaseRunningInServerProcess && BasepQueryDebugger(&Debugger) &&
        (Debugger.Automatic || BasepAskForDebugger(Record)) &&
        !InterlockedExchange(&DebuggerStarted, TRUE) && BasepStartDebugger(&Debugger))
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    BasepRunApplicationRecovery();
    NtTerminateProcess(NtCurrentProcess(), Record->ExceptionCode);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Touches one byte on every page of the range, and its last byte */
static BOOL
BasepIsBadRange(
    _In_opt_ const VOID *Address,
    _In_ UINT_PTR Size,
    _In_ BOOLEAN Write)
{
    volatile CHAR *Current = (volatile CHAR *)Address, *Last;
    CHAR Value;
    BOOL Bad = FALSE;

    if (!Size)
        return FALSE;
    Last = Current + Size - 1;
    if (!Current || Last < Current)
        return TRUE;

    _SEH2_TRY
    {
        for (;;)
        {
            Value = *Current;
            if (Write)
                *Current = Value;
            if (Current == Last)
                break;
            Current = (volatile CHAR *)min(((ULONG_PTR)Current & ~(ULONG_PTR)(PAGE_SIZE - 1)) + PAGE_SIZE, (ULONG_PTR)Last);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Bad = TRUE;
    }
    _SEH2_END;
    return Bad;
}

BOOL
WINAPI
IsBadReadPtr(CONST VOID *lp, UINT_PTR ucb)
{
    return BasepIsBadRange(lp, ucb, FALSE);
}

BOOL
WINAPI
IsBadHugeReadPtr(CONST VOID *lp, UINT_PTR ucb)
{
    return BasepIsBadRange(lp, ucb, FALSE);
}

BOOL
WINAPI
IsBadWritePtr(LPVOID lp, UINT_PTR ucb)
{
    return BasepIsBadRange(lp, ucb, TRUE);
}

BOOL
WINAPI
IsBadHugeWritePtr(LPVOID lp, UINT_PTR ucb)
{
    return BasepIsBadRange(lp, ucb, TRUE);
}

BOOL
WINAPI
IsBadCodePtr(FARPROC lpfn)
{
    return BasepIsBadRange((PVOID)lpfn, 1, FALSE);
}

BOOL
WINAPI
IsBadStringPtrA(LPCSTR lpsz, UINT_PTR ucchMax)
{
    volatile const CHAR *String = lpsz;
    BOOL Bad = FALSE;

    if (!ucchMax)
        return FALSE;
    if (!String)
        return TRUE;
    _SEH2_TRY
    {
        while (ucchMax-- && *String++);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Bad = TRUE;
    }
    _SEH2_END;
    return Bad;
}

BOOL
WINAPI
IsBadStringPtrW(LPCWSTR lpsz, UINT_PTR ucchMax)
{
    volatile const WCHAR *String = lpsz;
    BOOL Bad = FALSE;

    if (!ucchMax)
        return FALSE;
    if (!String)
        return TRUE;
    _SEH2_TRY
    {
        while (ucchMax-- && *String++);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Bad = TRUE;
    }
    _SEH2_END;
    return Bad;
}
