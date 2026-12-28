/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measure the priority at which a blocked thread resumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winsock2.h>
#include <winuser.h>
#include <ndk/ntndk.h>

typedef enum
{
    Event, BoostEvent, Pulse, Semaphore, Mutant, Timer, Keyed, Address, AlertId,
    Critical, Srw, Condition, Apc, Alert, Packet, SyncFile, AsyncFile, PipeRead,
    PipeWrite, Request, Reply, Datagram, ProcessEnd, ThreadEnd, Resume,
    NewThread, NewProcess, Posted, Sent, Replied, Returned, Twice, Decay, KindCount
} WAKE_KIND;

static const char * const Names[] =
{
    "event", "boost", "pulse", "semaphore", "mutant", "timer", "keyed", "address", "alert-id",
    "critical", "srw", "condition", "apc", "alert", "packet", "sync-file", "async-file", "pipe-read",
    "pipe-write", "request", "reply", "datagram", "process-end", "thread-end", "resume",
    "new-thread", "new-process", "posted", "sent", "replied", "returned", "twice", "decay"
};
C_ASSERT(ARRAYSIZE(Names) == KindCount);

typedef struct
{
    WAKE_KIND Kind;
    HANDLE Started, Object, Peer, EventHandle;
    DWORD ThreadId, ProcessId;
    LONG AddressValue;
    CRITICAL_SECTION Section;
    SRWLOCK Lock;
    CONDITION_VARIABLE Variable;
    HWND Window;
    SOCKET Socket;
    struct sockaddr_in Endpoint;
    HANDLE Port, Server, Client;
    WCHAR Directory[MAX_PATH], File[MAX_PATH];
    BOOL OwnDirectory;
    UNICODE_STRING Name;
    ALPC_PORT_ATTRIBUTES Attributes;
    LONG Priority, First, Base, Sender, Next;
    ULONG Reason;
} WAKE;

static LONG
CurrentPriority(void)
{
    THREAD_BASIC_INFORMATION Info;

    if (!NT_SUCCESS(NtQueryInformationThread(NtCurrentThread(), ThreadBasicInformation, &Info, sizeof(Info), NULL)))
        return -1;
    return Info.Priority;
}

static PSYSTEM_PROCESS_INFORMATION
QueryProcess(DWORD ProcessId, PVOID *Storage, ULONG *Size)
{
    PSYSTEM_PROCESS_INFORMATION Process;
    NTSTATUS Status;

    for (;;)
    {
        if (!*Storage)
            *Storage = HeapAlloc(GetProcessHeap(), 0, *Size);
        if (!*Storage)
            return NULL;
        Status = NtQuerySystemInformation(SystemProcessInformation, *Storage, *Size, NULL);
        if (NT_SUCCESS(Status))
            break;
        HeapFree(GetProcessHeap(), 0, *Storage);
        *Storage = NULL;
        if (Status != STATUS_INFO_LENGTH_MISMATCH || *Size > MAXULONG / 2)
            return NULL;
        *Size *= 2;
    }
    Process = *Storage;
    while (Process->UniqueProcessId != UlongToHandle(ProcessId) && Process->NextEntryOffset)
        Process = (PSYSTEM_PROCESS_INFORMATION)((BYTE *)Process + Process->NextEntryOffset);
    if (Process->UniqueProcessId != UlongToHandle(ProcessId))
        return NULL;
    return Process;
}

static BOOL
Blocked(WAKE *Test, HANDLE Thread)
{
    ULONG Index, Size = 0x40000;
    PVOID Buffer = NULL;
    PSYSTEM_PROCESS_INFORMATION Process;
    PSYSTEM_THREAD_INFORMATION Entry;
    DWORD Code;
    BOOL Found = FALSE;

    while (GetExitCodeThread(Thread, &Code) && Code == STILL_ACTIVE)
    {
        Process = QueryProcess(Test->ProcessId, &Buffer, &Size);
        if (!Process)
            break;
        Entry = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
        for (Index = 0; Index < Process->NumberOfThreads; ++Index)
        {
            if (Entry[Index].ClientId.UniqueThread != UlongToHandle(Test->ThreadId))
                continue;
            if (Entry[Index].ThreadState == Waiting)
            {
                Test->Reason = Entry[Index].WaitReason;
                Test->Base = Entry[Index].BasePriority;
                Found = Test->Kind != Resume || Test->Reason == Suspended || Test->Reason == WrSuspended;
            }
            break;
        }
        if (Found)
            break;
        SwitchToThread();
    }
    if (Buffer)
        HeapFree(GetProcessHeap(), 0, Buffer);
    return Found;
}

typedef struct
{
    HANDLE Started, Wake;
    volatile LONG Returned;
    PROCESSOR_NUMBER Cpu;
    LONG Priority;
    DWORD Id;
    ULONG State;
    volatile LONG *Stop;
} OCCUPANT;

typedef struct
{
    WAKE Wait;
    OCCUPANT Busy[3];
    ULONG Count;
    PROCESSOR_NUMBER Cpu;
    LONG Priority;
    LONG SenderReturned;
} PLACEMENT;

static DWORD WINAPI
Occupy(PVOID Parameter)
{
    OCCUPANT *Busy = Parameter;

    GetCurrentProcessorNumberEx(&Busy->Cpu);
    Busy->Priority = CurrentPriority();
    SetEvent(Busy->Started);
    if (Busy->Wake)
    {
        SetEvent(Busy->Wake);
        InterlockedExchange(&Busy->Returned, 1);
    }
    while (!ReadAcquire(Busy->Stop))
        YieldProcessor();
    return 0;
}

static DWORD WINAPI
PlaceWaiter(PVOID Parameter)
{
    PLACEMENT *Test = Parameter;
    PVOID Buffer = NULL;
    PSYSTEM_PROCESS_INFORMATION Process;
    PSYSTEM_THREAD_INFORMATION Entry;
    ULONG Index, Cpu, Size = 0x40000;

    SetEvent(Test->Wait.Started);
    if (WaitForSingleObject(Test->Wait.Object, INFINITE) != WAIT_OBJECT_0)
        return 1;
    GetCurrentProcessorNumberEx(&Test->Cpu);
    Test->SenderReturned = ReadAcquire(&Test->Busy[1].Returned);
    Test->Priority = CurrentPriority();
    Process = QueryProcess(Test->Wait.ProcessId, &Buffer, &Size);
    if (!Process)
    {
        if (Buffer)
            HeapFree(GetProcessHeap(), 0, Buffer);
        return 2;
    }
    Entry = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
    for (Index = 0; Index < Process->NumberOfThreads; ++Index)
    {
        for (Cpu = 0; Cpu < Test->Count; ++Cpu)
        {
            if (Entry[Index].ClientId.UniqueThread == UlongToHandle(Test->Busy[Cpu].Id))
                Test->Busy[Cpu].State = Entry[Index].ThreadState;
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return 0;
}

static void
CheckPlacement(ULONG Count)
{
    static const int Levels[] = {THREAD_PRIORITY_HIGHEST, THREAD_PRIORITY_NORMAL, THREAD_PRIORITY_ABOVE_NORMAL};
    PLACEMENT Test = {0};
    HANDLE Thread = NULL, Workers[3] = {0};
    DWORD_PTR Original, Mask = Count == 2 ? 0xC : 0xE;
    PROCESSOR_NUMBER Ideal;
    ULONG Index;
    DWORD Code;
    volatile LONG Stop = 0;
    BOOL Started;

    Original = SetThreadAffinityMask(GetCurrentThread(), 1);
    if (!Original || (Original & 15) != 15)
    {
        if (Original)
            SetThreadAffinityMask(GetCurrentThread(), Original);
        skip("Wake placement needs processors 0 through 3\n");
        return;
    }
    Test.Count = Count;
    Test.Wait.ProcessId = GetCurrentProcessId();
    Test.Wait.Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    Test.Wait.Object = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Test.Wait.Started && Test.Wait.Object)
        Thread = CreateThread(NULL, 0, PlaceWaiter, &Test, CREATE_SUSPENDED, &Test.Wait.ThreadId);
    Started = Thread && SetThreadAffinityMask(Thread, 8) &&
              SetThreadPriorityBoost(Thread, TRUE) && SetThreadPriority(Thread, THREAD_PRIORITY_HIGHEST) &&
              ResumeThread(Thread) == 1 && WaitForSingleObject(Test.Wait.Started, INFINITE) == WAIT_OBJECT_0 &&
              Blocked(&Test.Wait, Thread) && SetThreadAffinityMask(Thread, Mask) &&
              SetThreadIdealProcessor(Thread, 3) != MAXDWORD && GetThreadIdealProcessorEx(Thread, &Ideal) &&
              Ideal.Group == 0 && Ideal.Number == 3;
    for (Index = 0; Started && Index < Count; ++Index)
    {
        OCCUPANT *Busy = &Test.Busy[Index];
        DWORD Cpu = 3 - Index;

        if (Count == 2 && Cpu == 2)
            Busy->Wake = Test.Wait.Object;
        Busy->Stop = &Stop;
        Busy->Started = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (Busy->Started)
            Workers[Index] = CreateThread(NULL, 0, Occupy, Busy, CREATE_SUSPENDED, &Busy->Id);
        Started = Workers[Index] && SetThreadAffinityMask(Workers[Index], 1u << Cpu) &&
                  SetThreadPriorityBoost(Workers[Index], TRUE) && SetThreadPriority(Workers[Index], Levels[Index]) &&
                  ResumeThread(Workers[Index]) == 1 && WaitForSingleObject(Busy->Started, INFINITE) == WAIT_OBJECT_0;
        if (Started)
        {
            ok(Busy->Cpu.Group == 0 && Busy->Cpu.Number == Cpu, "Occupant on %u:%u expected %lu\n",
               Busy->Cpu.Group, Busy->Cpu.Number, Cpu);
            ok(Busy->Priority == 8 + Levels[Index], "Occupant %lu priority %ld\n", Cpu, Busy->Priority);
        }
    }
    ok(Started, "Cannot set up placement, error %lu\n", GetLastError());
    if (Thread)
    {
        if (!Started)
            ResumeThread(Thread);
        if (!Started || Count == 3)
            SetEvent(Test.Wait.Object);
        WaitForSingleObject(Thread, INFINITE);
        if (Started)
        {
            ok(GetExitCodeThread(Thread, &Code) && !Code, "Placement thread failed\n");
            ok(Test.Wait.Base == 10 && Test.Priority == 10, "Base %ld, woke at %ld\n", Test.Wait.Base, Test.Priority);
            ok(Test.Cpu.Group == 0 && Test.Cpu.Number == 2, "%lu busy, ran on %u:%u\n", Count, Test.Cpu.Group, Test.Cpu.Number);
            if (Count == 2)
                ok(!Test.SenderReturned, "Priority 8 sender returned before priority 10 waiter ran\n");
            for (Index = 0; Index < Count; ++Index)
            {
                ULONG State = Test.Busy[Index].State;

                ok(State == Ready || (Index != 1 && (State == Running || State == Standby)),
                   "%lu busy, occupant on CPU %lu in state %lu\n", Count, 3 - Index, State);
            }
        }
        CloseHandle(Thread);
    }
    InterlockedExchange(&Stop, 1);
    for (Index = 0; Index < Count; ++Index)
    {
        if (Workers[Index])
        {
            if (!Started)
                ResumeThread(Workers[Index]);
            WaitForSingleObject(Workers[Index], INFINITE);
            CloseHandle(Workers[Index]);
        }
        if (Test.Busy[Index].Started)
            CloseHandle(Test.Busy[Index].Started);
    }
    if (Test.Wait.Object)
        CloseHandle(Test.Wait.Object);
    if (Test.Wait.Started)
        CloseHandle(Test.Wait.Started);
    SetThreadAffinityMask(GetCurrentThread(), Original);
}

static DWORD WINAPI
ConnectClient(PVOID Parameter)
{
    WAKE *Test = Parameter;
    PORT_MESSAGE Message = {0};
    SIZE_T Size = sizeof(Message);

    Message.u1.s1.TotalLength = sizeof(Message);
    return NtAlpcConnectPort(&Test->Client, &Test->Name, NULL, &Test->Attributes, ALPC_SYNC_CONNECTION,
                             NULL, &Message, &Size, NULL, NULL, NULL);
}

static void
PortSettings(WAKE *Test, WCHAR Name[96], DWORD Owner)
{
    StringCchPrintfW(Name, 96, L"\\RPC Control\\WakePriority%lu", Owner);
    RtlInitUnicodeString(&Test->Name, Name);
    Test->Attributes.SecurityQos.Length = sizeof(SECURITY_QUALITY_OF_SERVICE);
    Test->Attributes.SecurityQos.ImpersonationLevel = SecurityImpersonation;
    Test->Attributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Test->Attributes.MaxMessageLength = 0x1000;
}

static DWORD
RemoteClient(DWORD Owner, BOOL Disabled)
{
    WAKE Test = {0};
    WCHAR Name[96];
    PORT_MESSAGE RequestMessage = {0}, Response;
    SIZE_T Size = sizeof(Response);
    LONG Initial, Resumed;
    NTSTATUS Status;

    BOOL Configured;

    PortSettings(&Test, Name, Owner);
    Configured = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL) &&
                 SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL) &&
                 SetThreadPriorityBoost(GetCurrentThread(), Disabled) && CurrentPriority() == 8;
    Status = ConnectClient(&Test);
    Initial = CurrentPriority();
    if (!NT_SUCCESS(Status))
        return Status;
    Configured = Configured && SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL) &&
                 SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL) && CurrentPriority() == 8;
    RequestMessage.u1.s1.TotalLength = sizeof(RequestMessage);
    Status = NtAlpcSendWaitReceivePort(Test.Client, ALPC_MSGFLG_SYNC_REQUEST, &RequestMessage, NULL, &Response, &Size, NULL, NULL);
    Resumed = CurrentPriority();
    NtClose(Test.Client);
    if (!Configured)
        return MAXDWORD;
    return NT_SUCCESS(Status) ? (Initial << 8) | Resumed : (DWORD)Status;
}

static void
RemoteServer(BOOL Combined, BOOL Disabled)
{
    WAKE Test = {0};
    WCHAR Name[96], Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Info;
    OBJECT_ATTRIBUTES Attributes;
    PORT_MESSAGE Message, Next;
    LARGE_INTEGER NoWait = {0};
    SIZE_T Size = sizeof(Message);
    DWORD Code = MAXDWORD;
    NTSTATUS Status;

    PortSettings(&Test, Name, GetCurrentProcessId());
    Test.Attributes.Flags = ALPC_PORFLG_ALLOW_LPC_REQUESTS | ALPC_PORFLG_ALLOW_IMPERSONATION;
    InitializeObjectAttributes(&Attributes, &Test.Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtAlpcCreatePort(&Test.Port, &Attributes, &Test.Attributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" WakePriority remote %lu %d", Path, GetCurrentProcessId(), Disabled);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, NORMAL_PRIORITY_CLASS, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcess failed %lu\n", GetLastError());
        NtClose(Test.Port);
        return;
    }
    Test.ThreadId = Info.dwThreadId;
    Test.ProcessId = Info.dwProcessId;
    ok(SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL), "Cannot set server priority\n");
    Status = NtAlpcSendWaitReceivePort(Test.Port, 0, NULL, NULL, &Message, &Size, NULL, NULL);
    if (NT_SUCCESS(Status) && !Blocked(&Test, Info.hThread))
        Status = STATUS_UNSUCCESSFUL;
    if (NT_SUCCESS(Status))
        Status = NtAlpcAcceptConnectPort(&Test.Server, Test.Port, 0, NULL, NULL, NULL, &Message, NULL, TRUE);
    if (NT_SUCCESS(Status) && Test.Server)
    {
        Size = sizeof(Message);
        Status = NtAlpcSendWaitReceivePort(Test.Port, 0, NULL, NULL, &Message, &Size, NULL, NULL);
        if (NT_SUCCESS(Status) && !Blocked(&Test, Info.hThread))
            Status = STATUS_UNSUCCESSFUL;
        if (NT_SUCCESS(Status) && Combined)
        {
            Size = sizeof(Next);
            Status = NtAlpcSendWaitReceivePort(Test.Server, ALPC_MSGFLG_REPLY_MESSAGE, &Message, NULL, &Next, &Size, NULL, &NoWait);
        }
        else if (NT_SUCCESS(Status))
            Status = NtAlpcSendWaitReceivePort(Test.Server, ALPC_MSGFLG_REPLY_MESSAGE, &Message, NULL, NULL, NULL, NULL, NULL);
    }
    ok_hex(Status, Combined ? STATUS_TIMEOUT : STATUS_SUCCESS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    if (!NT_SUCCESS(Status))
        NtAlpcDisconnectPort(Test.Port, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    ok((Code >> 8) == (Disabled ? 8 : 9), "ALPC disabled %d connect %lu\n", Disabled, Code >> 8);
    ok((Code & 255) == (Combined ? (Disabled ? 8 : 9) : 15),
       "ALPC disabled %d combined %d reply %lu\n", Disabled, Combined, Code & 255);
    if (Test.Server)
        NtClose(Test.Server);
    NtClose(Test.Port);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static BOOL
ConnectPort(WAKE *Test)
{
    WCHAR Name[96];
    OBJECT_ATTRIBUTES Attributes;
    PORT_MESSAGE Message;
    SIZE_T Size = sizeof(Message);
    HANDLE Thread;
    NTSTATUS Status;
    DWORD Code;

    PortSettings(Test, Name, GetCurrentProcessId());
    InitializeObjectAttributes(&Attributes, &Test->Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtAlpcCreatePort(&Test->Port, &Attributes, &Test->Attributes)))
        return FALSE;
    Thread = CreateThread(NULL, 0, ConnectClient, Test, 0, &Test->ThreadId);
    if (!Thread)
        return FALSE;
    Status = STATUS_UNSUCCESSFUL;
    if (Blocked(Test, Thread))
        Status = NtAlpcSendWaitReceivePort(Test->Port, 0, NULL, NULL, &Message, &Size, NULL, NULL);
    if (NT_SUCCESS(Status))
        Status = NtAlpcAcceptConnectPort(&Test->Server, Test->Port, 0, NULL, NULL, NULL, &Message, NULL, TRUE);
    if (!NT_SUCCESS(Status))
        NtAlpcDisconnectPort(Test->Port, 0);
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Code);
    CloseHandle(Thread);
    return NT_SUCCESS(Status) && Code == STATUS_SUCCESS;
}

static VOID CALLBACK
UserApc(ULONG_PTR Context)
{
    WAKE *Test = (WAKE *)Context;
    Test->Priority = CurrentPriority();
}

static LRESULT CALLBACK
MessageProc(HWND Window, UINT Message, WPARAM Word, LPARAM Param)
{
    if (Message == WM_APP)
    {
        WAKE *Test = (WAKE *)Param;
        if (Test->Kind == Sent)
        {
            Test->Priority = CurrentPriority();
            PostQuitMessage(0);
        }
        else if (Test->Kind == Replied)
            ReplyMessage(1);
        return 1;
    }
    return DefWindowProcW(Window, Message, Word, Param);
}

static HWND
NewWindow(void)
{
    return CreateWindowExW(0, L"WakePriority", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI
FirstInstruction(PVOID Parameter)
{
    WAKE *Test = Parameter;

    Test->Priority = CurrentPriority();
    return 0;
}

static DWORD WINAPI
Waiter(PVOID Parameter)
{
    WAKE *Test = Parameter;
    LONG Compare = 0;
    DWORD Bytes;
    ULONG_PTR Key;
    OVERLAPPED Overlap = {0}, *PacketInfo;
    PORT_MESSAGE Out = {0}, In;
    SIZE_T Size = sizeof(In);
    MSG Message;
    BOOL Success = TRUE;
    CHAR Data[8192] = {0};

    if (Test->Kind == Posted || Test->Kind == Sent)
    {
        Test->Window = NewWindow();
        if (!Test->Window)
            return 1;
    }
    if (Test->Kind == Condition)
        AcquireSRWLockExclusive(&Test->Lock);
    Out.u1.s1.TotalLength = sizeof(Out);
    Overlap.hEvent = Test->EventHandle;
    SetEvent(Test->Started);
    switch (Test->Kind)
    {
        case Keyed:
            Success = NtWaitForKeyedEvent(Test->Object, Test, FALSE, NULL) == STATUS_SUCCESS;
            break;
        case Address:
            Success = RtlWaitOnAddress(&Test->AddressValue, &Compare, sizeof(Compare), NULL) == STATUS_SUCCESS;
            break;
        case AlertId:
            Success = NtWaitForAlertByThreadId(Test, NULL) == STATUS_ALERTED;
            break;
        case Critical:
            EnterCriticalSection(&Test->Section);
            break;
        case Srw:
            AcquireSRWLockExclusive(&Test->Lock);
            break;
        case Condition:
            Success = SleepConditionVariableSRW(&Test->Variable, &Test->Lock, INFINITE, 0);
            break;
        case Apc:
            return WaitForSingleObjectEx(Test->Object, INFINITE, TRUE) != WAIT_IO_COMPLETION;
        case Alert:
            Success = NtWaitForSingleObject(Test->Object, TRUE, NULL) == STATUS_ALERTED;
            break;
        case Packet:
            Success = GetQueuedCompletionStatus(Test->Object, &Bytes, &Key, &PacketInfo, INFINITE);
            break;
        case SyncFile:
        case AsyncFile:
            Success = ReadDirectoryChangesW(Test->Object, Data, sizeof(Data), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME,
                                            &Bytes, Test->Kind == AsyncFile ? &Overlap : NULL, NULL);
            if (Success && Test->Kind == AsyncFile)
                Success = GetOverlappedResult(Test->Object, &Overlap, &Bytes, TRUE);
            break;
        case PipeRead:
            Success = ReadFile(Test->Object, Data, 1, &Bytes, NULL) && Bytes == 1 && Data[0] == 'X';
            break;
        case PipeWrite:
            Success = WriteFile(Test->Object, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data);
            break;
        case Request:
            Success = NtAlpcSendWaitReceivePort(Test->Port, 0, NULL, NULL, &In, &Size, NULL, NULL) == STATUS_SUCCESS;
            break;
        case Reply:
            Success = NtAlpcSendWaitReceivePort(Test->Client, ALPC_MSGFLG_SYNC_REQUEST, &Out, NULL, &In, &Size, NULL, NULL) == STATUS_SUCCESS;
            break;
        case Twice:
            if (WaitForSingleObject(Test->Object, INFINITE) != WAIT_OBJECT_0)
                return 1;
            Test->First = CurrentPriority();
            SetEvent(Test->Started);
            Success = NtWaitForSingleObject(Test->Object, TRUE, NULL) == STATUS_ALERTED;
            break;
        case Datagram:
            Success = recv(Test->Socket, Data, 1, 0) == 1 && Data[0] == 'X';
            break;
        case Resume:
            Success = NtSuspendThread(NtCurrentThread(), NULL) == STATUS_SUCCESS;
            break;
        case Posted:
        case Sent:
            Success = GetMessageW(&Message, NULL, WM_APP, WM_APP) == (Test->Kind == Posted);
            break;
        case Replied:
        case Returned:
            Success = SendMessageW(Test->Window, WM_APP, 0, (LPARAM)Test) == 1;
            break;
        case Decay:
            Success = NtWaitForSingleObject(Test->Object, TRUE, NULL) == STATUS_ALERTED;
            Test->First = CurrentPriority();
            ResumeThread(Test->Peer);
            Test->AddressValue = NtYieldExecution();
            break;
        default:
            Success = WaitForSingleObject(Test->Object, INFINITE) == WAIT_OBJECT_0;
            break;
    }
    if (Test->Kind != Sent)
        Test->Priority = CurrentPriority();
    if (Test->Kind == Reply || Test->Kind == Request || Test->Kind == BoostEvent)
    {
        ResumeThread(Test->Peer);
        Test->AddressValue = NtYieldExecution();
        Test->Next = CurrentPriority();
    }
    if (Test->Kind == Posted || Test->Kind == Sent)
        DestroyWindow(Test->Window);
    if (Test->Kind == Mutant && Success)
        ReleaseMutex(Test->Object);
    if (Test->Kind == Critical)
        LeaveCriticalSection(&Test->Section);
    if (Test->Kind == Srw || Test->Kind == Condition)
        ReleaseSRWLockExclusive(&Test->Lock);
    return !Success;
}

static DWORD WINAPI
Finish(PVOID Parameter)
{
    return 0;
}

static BOOL
Configure(HANDLE Process, HANDLE Thread, LONG Base, ULONG Mode)
{
    if (Mode == 2 && !SetProcessPriorityBoost(Process, TRUE))
        return FALSE;
    if (Mode == 1 && !SetThreadPriorityBoost(Thread, TRUE))
        return FALSE;
    return SetThreadPriority(Thread, Base == 1 ? THREAD_PRIORITY_IDLE :
                                    Base == 15 ? THREAD_PRIORITY_TIME_CRITICAL : THREAD_PRIORITY_NORMAL);
}

static BOOL
Child(WAKE *Test, LONG Base, ULONG Mode)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Info;

    if (!GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)))
        return FALSE;
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" WakePriority child", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, CREATE_SUSPENDED | (Base == 24 ? REALTIME_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS), NULL, NULL, &Startup, &Info))
        return FALSE;
    Test->Object = Info.hProcess;
    Test->Peer = Info.hThread;
    return Configure(Info.hProcess, Info.hThread, Base, Mode);
}

static BOOL
Prepare(WAKE *Test, LONG Base, ULONG Mode)
{
    WCHAR Directory[MAX_PATH], Name[MAX_PATH];
    int Length = sizeof(Test->Endpoint);

    switch (Test->Kind)
    {
        case Semaphore:
            Test->Object = CreateSemaphoreW(NULL, 0, 1, NULL);
            break;
        case Mutant:
            Test->Object = CreateMutexW(NULL, TRUE, NULL);
            break;
        case Timer:
            Test->Object = CreateWaitableTimerW(NULL, FALSE, NULL);
            break;
        case Keyed:
            return NT_SUCCESS(NtCreateKeyedEvent(&Test->Object, KEYEDEVENT_ALL_ACCESS, NULL, 0));
        case Critical:
            InitializeCriticalSection(&Test->Section);
            EnterCriticalSection(&Test->Section);
            return TRUE;
        case Srw:
            AcquireSRWLockExclusive(&Test->Lock);
            return TRUE;
        case Packet:
            Test->Object = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
            break;
        case SyncFile:
        case AsyncFile:
            if (!GetTempPathW(ARRAYSIZE(Directory), Directory))
                return FALSE;
            if (FAILED(StringCchPrintfW(Test->Directory, ARRAYSIZE(Test->Directory), L"%sWake%lu", Directory, GetCurrentProcessId())) ||
                FAILED(StringCchPrintfW(Test->File, ARRAYSIZE(Test->File), L"%s\\signal", Test->Directory)) ||
                !CreateDirectoryW(Test->Directory, NULL))
                return FALSE;
            Test->OwnDirectory = TRUE;
            Test->Object = CreateFileW(Test->Directory, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (Test->Kind == AsyncFile ? FILE_FLAG_OVERLAPPED : 0), NULL);
            Test->EventHandle = CreateEventW(NULL, TRUE, FALSE, NULL);
            return Test->Object != INVALID_HANDLE_VALUE && Test->EventHandle;
        case PipeRead:
        case PipeWrite:
            StringCchPrintfW(Name, ARRAYSIZE(Name), L"\\\\.\\pipe\\WakePriority%lu", GetCurrentProcessId());
            Test->Object = CreateNamedPipeW(Name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 16, 16, 0, NULL);
            if (Test->Object == INVALID_HANDLE_VALUE)
                return FALSE;
            Test->Peer = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            return Test->Peer != INVALID_HANDLE_VALUE;
        case Request:
        case Reply:
            Test->Peer = CreateThread(NULL, 0, Finish, NULL, CREATE_SUSPENDED, NULL);
            return Test->Peer && SetThreadAffinityMask(Test->Peer, 1) &&
                   SetThreadPriority(Test->Peer, THREAD_PRIORITY_IDLE) && ConnectPort(Test);
        case Datagram:
            Test->Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            Test->Endpoint.sin_family = AF_INET;
            Test->Endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            return Test->Socket != INVALID_SOCKET &&
                   !bind(Test->Socket, (struct sockaddr *)&Test->Endpoint, Length) &&
                   !getsockname(Test->Socket, (struct sockaddr *)&Test->Endpoint, &Length);
        case ProcessEnd:
        case NewProcess:
            return Child(Test, Base, Mode);
        case ThreadEnd:
            Test->Object = CreateThread(NULL, 0, Finish, NULL, CREATE_SUSPENDED, NULL);
            break;
        case Replied:
        case Returned:
            Test->Window = NewWindow();
            return Test->Window != NULL;
        case BoostEvent:
        case Decay:
            Test->Peer = CreateThread(NULL, 0, Finish, NULL, CREATE_SUSPENDED, NULL);
            if (!Test->Peer || !SetThreadAffinityMask(Test->Peer, 1) || !SetThreadPriority(Test->Peer, THREAD_PRIORITY_IDLE))
                return FALSE;
            Test->Object = CreateEventW(NULL, FALSE, FALSE, NULL);
            break;
        default:
            Test->Object = CreateEventW(NULL, FALSE, FALSE, NULL);
            break;
    }
    return Test->Object != NULL;
}

static BOOL
WakeWaiter(WAKE *Test, HANDLE Thread)
{
    LARGE_INTEGER Due = {0};
    CHAR Data[8192];
    DWORD Bytes;
    PORT_MESSAGE Message = {0};
    SIZE_T Size = sizeof(Message);
    MSG Msg;

    Test->Sender = CurrentPriority();
    switch (Test->Kind)
    {
        case BoostEvent:
            return NT_SUCCESS(NtSetEventBoostPriority(Test->Object));
        case Pulse:
            return PulseEvent(Test->Object);
        case Semaphore:
            return ReleaseSemaphore(Test->Object, 1, NULL);
        case Mutant:
            return ReleaseMutex(Test->Object);
        case Timer:
            return SetWaitableTimer(Test->Object, &Due, 0, NULL, NULL, FALSE);
        case Keyed:
            return NT_SUCCESS(NtReleaseKeyedEvent(Test->Object, Test, FALSE, NULL));
        case Address:
            InterlockedExchange(&Test->AddressValue, 1);
            RtlWakeAddressSingle(&Test->AddressValue);
            return TRUE;
        case AlertId:
            return NT_SUCCESS(NtAlertThreadByThreadId(UlongToHandle(Test->ThreadId)));
        case Critical:
            LeaveCriticalSection(&Test->Section);
            return TRUE;
        case Srw:
            ReleaseSRWLockExclusive(&Test->Lock);
            return TRUE;
        case Condition:
            AcquireSRWLockExclusive(&Test->Lock);
            ReleaseSRWLockExclusive(&Test->Lock);
            WakeConditionVariable(&Test->Variable);
            return TRUE;
        case Apc:
            return QueueUserAPC(UserApc, Thread, (ULONG_PTR)Test) != 0;
        case Alert:
        case Decay:
            return NT_SUCCESS(NtAlertThread(Thread));
        case Packet:
            return PostQueuedCompletionStatus(Test->Object, 1, 2, NULL);
        case SyncFile:
        case AsyncFile:
            Test->Peer = CreateFileW(Test->File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
            return Test->Peer != INVALID_HANDLE_VALUE;
        case PipeRead:
            return WriteFile(Test->Peer, "X", 1, &Bytes, NULL) && Bytes == 1;
        case PipeWrite:
            return ReadFile(Test->Peer, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data);
        case Request:
            Message.u1.s1.TotalLength = sizeof(Message);
            return NT_SUCCESS(NtAlpcSendWaitReceivePort(Test->Client, 0, &Message, NULL, NULL, NULL, NULL, NULL));
        case Reply:
            if (!NT_SUCCESS(NtAlpcSendWaitReceivePort(Test->Port, 0, NULL, NULL, &Message, &Size, NULL, NULL)))
                return FALSE;
            Test->Sender = CurrentPriority();
            return NT_SUCCESS(NtAlpcSendWaitReceivePort(Test->Server, ALPC_MSGFLG_REPLY_MESSAGE, &Message, NULL, NULL, NULL, NULL, NULL));
        case Datagram:
            return sendto(Test->Socket, "X", 1, 0, (struct sockaddr *)&Test->Endpoint, sizeof(Test->Endpoint)) == 1;
        case ProcessEnd:
            return ResumeThread(Test->Peer) == 1;
        case ThreadEnd:
            return ResumeThread(Test->Object) == 1;
        case Resume:
            return ResumeThread(Thread) == 1;
        case Posted:
            return PostMessageW(Test->Window, WM_APP, 0, 0);
        case Sent:
            return SendMessageW(Test->Window, WM_APP, 0, (LPARAM)Test) == 1;
        case Replied:
        case Returned:
            PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
            return TRUE;
        case Twice:
            return SetEvent(Test->Object) && WaitForSingleObject(Test->Started, INFINITE) == WAIT_OBJECT_0 &&
                   Blocked(Test, Thread) && NT_SUCCESS(NtAlertThread(Thread));
        default:
            return SetEvent(Test->Object);
    }
}

static BOOL
CheckTurn(WAKE_KIND Kind)
{
    return Kind == Decay || Kind == Reply || Kind == Request || Kind == BoostEvent;
}

static void
CheckPriority(WAKE *Test, LONG Base, ULONG Mode)
{
    WAKE_KIND Kind = Test->Kind;
    LONG Expected = Base;
    LONG Increment = 0;

    if ((Kind == Posted || Kind == NewProcess) && !Mode && Base < 15)
    {
        trace("%s base %ld observed %ld\n", Names[Kind], Base, Test->Priority);
        return;
    }
    if (Base < 15)
    {
        switch (Kind)
        {
            case BoostEvent:
                if (!Mode)
                    Expected = max(Base, min(13, Test->Sender + 1));
                break;
            case Request:
            case Reply:
                Expected = max(Base + !Mode, min(15, Test->Sender));
                break;
            case Alert:
            case PipeRead:
            case PipeWrite:
            case Datagram:
            case Posted:
            case Sent:
            case Replied:
            case Returned:
            case Twice:
            case Decay:
                Increment = 2;
                break;
            case Timer:
            case Apc:
            case Packet:
            case ProcessEnd:
            case ThreadEnd:
            case Resume:
            case NewThread:
                break;
            default:
                Increment = 1;
                break;
        }
        if (!Mode)
            Expected += Increment;
    }
    if (Kind == Twice || Kind == Decay)
    {
        LONG First = Base + ((Mode || Base >= 15) ? 0 : (Kind == Twice ? 1 : 2));

        ok(Test->First == First, "%s first priority %ld expected %ld\n", Names[Kind], Test->First, First);
    }
    if (CheckTurn(Kind))
    {
        if (Test->AddressValue == STATUS_NO_YIELD_PERFORMED)
        {
            skip("%s no peer took the turn\n", Names[Kind]);
            if (Kind == Decay)
                return;
        }
        else
        {
            ok_hex(Test->AddressValue, STATUS_SUCCESS);
            if (Kind == Decay)
                Expected = max(Expected - 1, Base);
            else
                ok(Test->Next == Base, "%s after yield %ld expected %ld\n", Names[Kind], Test->Next, Base);
        }
    }
    ok(Test->Priority == Expected, "%s base %ld mode %lu sender %ld got %ld expected %ld\n",
       Names[Kind], Base, Mode, Test->Sender, Test->Priority, Expected);
}

static void
RunCase(WAKE_KIND Kind, LONG Base, ULONG Mode, int Sender)
{
    WAKE Test = {0};
    HANDLE Thread, Handles[2];
    DWORD Code = MAXDWORD;
    BOOL Ready, Success;
    ULONG Index;
    LONG Level = Sender;
    HANDLE Cleanup[7];

    Test.Kind = Kind;
    Test.ProcessId = GetCurrentProcessId();
    Test.Socket = INVALID_SOCKET;
    Test.Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    Test.Priority = -1;
    Ready = Test.Started && Prepare(&Test, Base, Mode);
    if (!Ready)
    {
        skip("%s setup failed %lu\n", Names[Kind], GetLastError());
    }
    else if (Kind == NewProcess)
    {
        ResumeThread(Test.Peer);
        WaitForSingleObject(Test.Object, INFINITE);
        GetExitCodeProcess(Test.Object, &Code);
        Test.Priority = Code;
    }
    else
    {
        Thread = CreateThread(NULL, 0, Kind == NewThread ? FirstInstruction : Waiter, &Test, CREATE_SUSPENDED, &Test.ThreadId);
        Success = Thread && Configure(GetCurrentProcess(), Thread, Base, Mode);
        if (Success && CheckTurn(Kind))
            Success = SetThreadAffinityMask(Thread, 1) != 0;
        if (!Success || ResumeThread(Thread) != 1)
        {
            ok(FALSE, "start %s base %ld failed %lu\n", Names[Kind], Base, GetLastError());
            ExitProcess(1);
        }
        Handles[0] = Test.Started;
        Handles[1] = Thread;
        if (Kind != NewThread)
        {
            Ready = WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0 && Blocked(&Test, Thread);
            if (!Ready)
                skip("%s did not block\n", Names[Kind]);
            else if (!(Sender == 24 ? NT_SUCCESS(NtSetInformationThread(NtCurrentThread(), ThreadPriority, &Level, sizeof(Level))) :
                       SetThreadPriority(GetCurrentThread(), Sender)) || !WakeWaiter(&Test, Thread))
            {
                ok(FALSE, "wake %s failed %lu\n", Names[Kind], GetLastError());
                ExitProcess(1);
            }
        }
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Code);
        CloseHandle(Thread);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        if (Ready)
            ok(Code == 0, "%s returned %lu\n", Names[Kind], Code);
    }
    if (Ready)
    {
        if (Kind != NewThread && Kind != NewProcess)
            ok(Test.Base == Base, "%s base %ld requested %ld\n", Names[Kind], Test.Base, Base);
        if (Kind == BoostEvent && Sender == 24 && Mode)
            ok(Test.Sender == 24, "Disabled mode %lu sender %ld expected 24\n", Mode, Test.Sender);
        CheckPriority(&Test, Base, Mode);
    }
    if (Test.Peer && (CheckTurn(Kind) || Kind == ProcessEnd || Kind == NewProcess))
    {
        if (!Ready)
            ResumeThread(Test.Peer);
        WaitForSingleObject(Test.Peer, INFINITE);
    }
    if (Kind == ThreadEnd && Test.Object && !Ready)
    {
        ResumeThread(Test.Object);
        WaitForSingleObject(Test.Object, INFINITE);
    }
    if ((Kind == Replied || Kind == Returned) && Test.Window)
        DestroyWindow(Test.Window);
    if (Kind == Critical && Test.Started)
        DeleteCriticalSection(&Test.Section);
    if (Test.Socket != INVALID_SOCKET)
        closesocket(Test.Socket);
    Cleanup[0] = Test.Started;
    Cleanup[1] = Test.EventHandle;
    Cleanup[2] = Test.Peer;
    Cleanup[3] = Test.Object;
    Cleanup[4] = Test.Client;
    Cleanup[5] = Test.Server;
    Cleanup[6] = Test.Port;
    for (Index = 0; Index < ARRAYSIZE(Cleanup); ++Index)
        if (Cleanup[Index] && Cleanup[Index] != INVALID_HANDLE_VALUE)
            CloseHandle(Cleanup[Index]);
    if (Test.OwnDirectory)
        RemoveDirectoryW(Test.Directory);
}

START_TEST(WakePriority)
{
    static const LONG Bases[] = {8, 1, 15, 24};
    ULONG Index, Mode, Kind;
    char **Arguments;
    LONG Start = CurrentPriority();
    int Count = winetest_get_mainargs(&Arguments);
    DWORD OriginalClass = GetPriorityClass(GetCurrentProcess());
    BOOLEAN Enabled = FALSE, Privileged;
    BOOL Disabled = FALSE, Sockets, OriginalBoost = FALSE;
    int OriginalPriority = GetThreadPriority(GetCurrentThread());
    WNDCLASSW Class = {0};
    WSADATA Data;

    if (Count >= 5 && !strcmp(Arguments[2], "remote"))
        ExitProcess(RemoteClient(strtoul(Arguments[3], NULL, 10), atoi(Arguments[4])));
    if (Count >= 3 && !strcmp(Arguments[2], "child"))
        ExitProcess(Start);
    Privileged = NT_SUCCESS(RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, TRUE, FALSE, &Enabled));
    GetProcessPriorityBoost(GetCurrentProcess(), &Disabled);
    GetThreadPriorityBoost(GetCurrentThread(), &OriginalBoost);
    Class.lpfnWndProc = MessageProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WakePriority";
    RegisterClassW(&Class);
    Sockets = WSAStartup(MAKEWORD(2, 2), &Data) == 0;
    if (Count < 3 || !strcmp(Arguments[2], "all") || !strcmp(Arguments[2], "placement"))
    {
        if (SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS))
        {
            CheckPlacement(2);
            CheckPlacement(3);
        }
        else
            skip("Cannot establish normal priority class\n");
    }
    RemoteServer(FALSE, FALSE);
    RemoteServer(FALSE, TRUE);
    RemoteServer(TRUE, FALSE);
    RemoteServer(TRUE, TRUE);
    for (Index = 0; Index < ARRAYSIZE(Bases); ++Index)
    {
        if (!SetPriorityClass(GetCurrentProcess(), Bases[Index] == 24 ? REALTIME_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS) ||
            (Bases[Index] == 24 && GetPriorityClass(GetCurrentProcess()) != REALTIME_PRIORITY_CLASS))
        {
            skip("Cannot establish priority class for %ld\n", Bases[Index]);
            continue;
        }
        for (Mode = 0; Mode < 3; ++Mode)
        {
            ok(SetProcessPriorityBoost(GetCurrentProcess(), Mode == 2), "SetProcessPriorityBoost failed %lu\n", GetLastError());
            ok(SetThreadPriorityBoost(GetCurrentThread(), TRUE), "SetThreadPriorityBoost failed %lu\n", GetLastError());
            for (Kind = 0; Kind < KindCount; ++Kind)
            {
                if (Count >= 3 && strcmp(Arguments[2], Names[Kind]) != 0 && strcmp(Arguments[2], "all") != 0)
                    continue;
                RunCase(Kind, Bases[Index], Mode, THREAD_PRIORITY_NORMAL);
                if ((Kind == BoostEvent || Kind == Request || Kind == Reply) && Bases[Index] <= 8)
                {
                    RunCase(Kind, Bases[Index], Mode, THREAD_PRIORITY_LOWEST);
                    RunCase(Kind, Bases[Index], Mode, THREAD_PRIORITY_HIGHEST);
                    RunCase(Kind, Bases[Index], Mode, THREAD_PRIORITY_TIME_CRITICAL);
                    if (Privileged)
                        RunCase(Kind, Bases[Index], Mode, 24);
                    else if (Kind == BoostEvent && Mode)
                        skip("Disabled event handoff from priority 24 requires increase base priority privilege\n");
                }
            }
        }
    }
    SetPriorityClass(GetCurrentProcess(), OriginalClass);
    if (Sockets)
        WSACleanup();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    SetProcessPriorityBoost(GetCurrentProcess(), Disabled);
    SetThreadPriorityBoost(GetCurrentThread(), OriginalBoost);
    SetThreadPriority(GetCurrentThread(), OriginalPriority);
    if (Privileged)
        RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, Enabled, FALSE, &Enabled);
}
