/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Tests for the NtSetInformationProcess API
 * COPYRIGHT:       Copyright 2020 George Bișoc <george.bisoc@reactos.org>
 */

#include "precomp.h"
#include <internal/ps_i.h>

static
void
Test_ProcBasePriorityClass(void)
{
    NTSTATUS Status;
    BOOLEAN WasEnabled;

    /*
     * Assign a priority of HIGH_PRIORITY (see pstypes.h).
     * The function will fail with a status of STATUS_PRIVILEGE_NOT_HELD
     * as the process who executed the caller doesn't have the requested
     * privileges to perform the operation.
    */
    KPRIORITY BasePriority = HIGH_PRIORITY;

    /* Everything is NULL */
    Status = NtSetInformationProcess(NULL,
                                     ProcessBasePriority,
                                     NULL,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* Set the base priority to an invalid process handle */
    Status = NtSetInformationProcess(NULL,
                                     ProcessBasePriority,
                                     &BasePriority,
                                     sizeof(KPRIORITY));
    ok_hex(Status, STATUS_INVALID_HANDLE);

    /* Don't input anything to the caller but the length information is valid */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     NULL,
                                     sizeof(KPRIORITY));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /* Give the base priority input to the caller but length is invalid */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     &BasePriority,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The input buffer is misaligned and length information invalid */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     (PVOID)1,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The input buffer is misaligned */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     (PVOID)1,
                                     sizeof(KPRIORITY));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* The input buffer is misaligned (try with an alignment of 2) */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     (PVOID)2,
                                     sizeof(KPRIORITY));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* Set the base priority but we have lack privileges to do so */
    RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     &BasePriority,
                                     sizeof(KPRIORITY));
    RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, WasEnabled, FALSE, &WasEnabled);
    ok_hex(Status, STATUS_PRIVILEGE_NOT_HELD);

    /*
     * Assign a random priority value this time and
     * set the base priority to the current process.
    */
    BasePriority = 8;
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessBasePriority,
                                     &BasePriority,
                                     sizeof(KPRIORITY));
    ok_hex(Status, STATUS_SUCCESS);
}

static
void
Test_ProcRaisePriorityClass(void)
{
    NTSTATUS Status;

    /* Raise the priority as much as possible */
    ULONG RaisePriority = MAXIMUM_PRIORITY;

    /* Everything is NULL */
    Status = NtSetInformationProcess(NULL,
                                     ProcessRaisePriority,
                                     NULL,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* A invalid handle to process is given */
    Status = NtSetInformationProcess(NULL,
                                     ProcessRaisePriority,
                                     &RaisePriority,
                                     sizeof(ULONG));
    ok_hex(Status, STATUS_INVALID_HANDLE);

    /* The input buffer is misaligned and length information invalid */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessRaisePriority,
                                     (PVOID)1,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* A NULL buffer has been accessed */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessRaisePriority,
                                     NULL,
                                     sizeof(ULONG));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /* The input buffer is misaligned */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessRaisePriority,
                                     (PVOID)1,
                                     sizeof(ULONG));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* The input buffer is misaligned -- try with an alignment size of 2 */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessRaisePriority,
                                     (PVOID)2,
                                     sizeof(ULONG));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* Raise the priority of the given current process */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessRaisePriority,
                                     &RaisePriority,
                                     sizeof(ULONG));
    ok_hex(Status, STATUS_SUCCESS);
}

static
void
Test_ProcForegroundBackgroundClass(void)
{
    NTSTATUS Status;
    PPROCESS_FOREGROUND_BACKGROUND ProcForeground;

    ProcForeground = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(PROCESS_FOREGROUND_BACKGROUND));
    if (ProcForeground == NULL)
    {
        skip("Failed to allocate memory block from heap for PROCESS_FOREGROUND_BACKGROUND!\n");
        return;
    }

    /* As a test, set the foreground of the retrieved current process to FALSE */
    ProcForeground->Foreground = FALSE;

    /* Set everything NULL for the caller */
    Status = NtSetInformationProcess(NULL,
                                     ProcessForegroundInformation,
                                     NULL,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* Give an invalid process handle (but the input buffer and length are correct) */
    Status = NtSetInformationProcess(NULL,
                                     ProcessForegroundInformation,
                                     ProcForeground,
                                     sizeof(PROCESS_FOREGROUND_BACKGROUND));
    ok_hex(Status, STATUS_INVALID_HANDLE);

    /* Give a buffer data to the argument input as NULL */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessForegroundInformation,
                                     NULL,
                                     sizeof(PROCESS_FOREGROUND_BACKGROUND));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /* Set the information process foreground with an incorrect buffer alignment and zero buffer length */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessForegroundInformation,
                                     (PVOID)1,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /*
     * Set the information process foreground with an incorrect buffer alignment but correct size length.
     * The function will return STATUS_ACCESS_VIOLATION as the alignment probe requirement is not performed
     * in this class.
     */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessForegroundInformation,
                                     (PVOID)1,
                                     sizeof(PROCESS_FOREGROUND_BACKGROUND));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /* Set the foreground information to the current given process, we must expect the function should succeed */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessForegroundInformation,
                                     ProcForeground,
                                     sizeof(PROCESS_FOREGROUND_BACKGROUND));
    ok_hex(Status, STATUS_SUCCESS);

    /* Clear all the stuff */
    HeapFree(GetProcessHeap(), 0, ProcForeground);
}

static
void
Test_ProcessWx86InformationClass(void)
{
    NTSTATUS Status;
    BOOLEAN WasEnabled;
    ULONG VdmPower = 1;

    /* Everything is NULL */
    Status = NtSetInformationProcess(NULL,
                                     ProcessWx86Information,
                                     NULL,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* Don't set anything to the process */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessWx86Information,
                                     NULL,
                                     sizeof(VdmPower));
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /* The buffer is misaligned and information length is wrong */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessWx86Information,
                                     (PVOID)1,
                                     0);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The buffer is misaligned */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessWx86Information,
                                     (PVOID)1,
                                     sizeof(VdmPower));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* The buffer is misaligned -- try with an alignment size of 2 */
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessWx86Information,
                                     (PVOID)2,
                                     sizeof(VdmPower));
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* We do not have privileges to set the VDM power */
    RtlAdjustPrivilege(SE_TCB_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    Status = NtSetInformationProcess(NtCurrentProcess(),
                                     ProcessWx86Information,
                                     &VdmPower,
                                     sizeof(VdmPower));
    RtlAdjustPrivilege(SE_TCB_PRIVILEGE, WasEnabled, FALSE, &WasEnabled);
    ok_hex(Status, STATUS_PRIVILEGE_NOT_HELD);
}

static
void
Test_ProcSetAlignmentProbe(void)
{
    ULONG InfoClass;

    /* Iterate over the process info classes and begin the tests */
    for (InfoClass = 0; InfoClass < _countof(PsProcessInfoClass); InfoClass++)
    {
        /* The buffer is misaligned */
        QuerySetProcessValidator(SET,
                                 InfoClass,
                                 (PVOID)(ULONG_PTR)1,
                                 PsProcessInfoClass[InfoClass].RequiredSizeSET,
                                 STATUS_DATATYPE_MISALIGNMENT);

        /* We set an invalid buffer address */
        QuerySetProcessValidator(SET,
                                 InfoClass,
                                 (PVOID)(ULONG_PTR)PsProcessInfoClass[InfoClass].AlignmentSET,
                                 PsProcessInfoClass[InfoClass].RequiredSizeSET,
                                 STATUS_ACCESS_VIOLATION);

        /* The information length is wrong */
        QuerySetProcessValidator(SET,
                                 InfoClass,
                                 (PVOID)(ULONG_PTR)PsProcessInfoClass[InfoClass].AlignmentSET,
                                 PsProcessInfoClass[InfoClass].RequiredSizeSET - 1,
                                 STATUS_INFO_LENGTH_MISMATCH);
    }
}

static
void
Test_ProcessAffinity(void)
{
    PROCESS_BASIC_INFORMATION BasicInfo;
    KAFFINITY Original, Mask;
    NTSTATUS Status;
    ULONG i;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessBasicInformation,
                                       &BasicInfo, sizeof(BasicInfo), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Original = BasicInfo.AffinityMask;
    ok(Original != 0, "Process has an empty affinity mask\n");
    if (!Original)
        return;

    /* Exercise a user-mode system-call return after updating effective thread
     * affinity. Copying KTHREAD's entire GROUP_AFFINITY would overwrite the
     * overlaid ApcStateIndex with PreviousMode and bugcheck on this return. */
    for (i = 0; i < 3; ++i)
    {
        Mask = (i == 1) ? Original & (~Original + 1) : Original;
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessAffinityMask,
                                         &Mask, sizeof(Mask));
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessBasicInformation,
                                           &BasicInfo, sizeof(BasicInfo), NULL);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            ok(BasicInfo.AffinityMask == Mask, "Affinity is %Ix, expected %Ix\n",
               (size_t)BasicInfo.AffinityMask, (size_t)Mask);
    }

    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessAffinityMask,
                                     &Original, sizeof(Original));
    ok_hex(Status, STATUS_SUCCESS);
}

static
void
Test_ProcessAccessRights(void)
{
    static const struct
    {
        PROCESSINFOCLASS Class;
        ACCESS_MASK Needed;
        ACCESS_MASK Withheld;
        BOOLEAN Tcb;
    } Cases[] =
    {
        { ProcessExceptionPort, PROCESS_SUSPEND_RESUME, PROCESS_SUSPEND_RESUME, TRUE },
        { ProcessSessionInformation, PROCESS_SET_INFORMATION | PROCESS_SET_SESSIONID, PROCESS_SET_SESSIONID, TRUE },
        { ProcessSessionInformation, PROCESS_SET_INFORMATION | PROCESS_SET_SESSIONID, PROCESS_SET_INFORMATION, TRUE },
        { ProcessForegroundInformation, PROCESS_SET_LIMITED_INFORMATION, PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION, FALSE },
        { ProcessWorkingSetWatch, PROCESS_SET_INFORMATION, PROCESS_SET_INFORMATION, FALSE },
        { ProcessBasePriority, PROCESS_SET_INFORMATION, PROCESS_SET_INFORMATION, FALSE },
    };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    PROCESS_SESSION_INFORMATION Session;
    PROCESS_FOREGROUND_BACKGROUND Foreground = { FALSE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    KPRIORITY BasePriority = LOW_PRIORITY + 8;
    HANDLE Port = NULL, Process;
    BOOLEAN WasEnabled, HasTcb;
    PVOID Data;
    ULONG Length, i;
    NTSTATUS Status;

    HasTcb = NT_SUCCESS(RtlAdjustPrivilege(SE_TCB_PRIVILEGE, TRUE, FALSE, &WasEnabled));
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = NtCreatePort(&Port, &ObjectAttributes, 0, 256, 0);
    ok_hex(Status, STATUS_SUCCESS);

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    Session.SessionId = NtCurrentPeb()->SessionId;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        if (Cases[i].Tcb && !HasTcb)
        {
            skip("Class %u needs the TCB privilege\n", Cases[i].Class);
            continue;
        }

        Data = NULL;
        Length = 0;
        switch (Cases[i].Class)
        {
            case ProcessExceptionPort: Data = &Port; Length = sizeof(Port); break;
            case ProcessSessionInformation: Data = &Session; Length = sizeof(Session); break;
            case ProcessForegroundInformation: Data = &Foreground; Length = sizeof(Foreground); break;
            case ProcessBasePriority: Data = &BasePriority; Length = sizeof(BasePriority); break;
            default: break;
        }

        Status = NtDuplicateObject(NtCurrentProcess(), ProcessInfo.hProcess, NtCurrentProcess(), &Process,
                                   PROCESS_ALL_ACCESS & ~Cases[i].Withheld, 0, 0);
        ok_hex(Status, STATUS_SUCCESS);
        Status = NtSetInformationProcess(Process, Cases[i].Class, Data, Length);
        ok(Status == STATUS_ACCESS_DENIED, "[%lu] class %u without 0x%lx returned 0x%lx\n",
           i, Cases[i].Class, Cases[i].Withheld, Status);
        NtClose(Process);

        Status = NtDuplicateObject(NtCurrentProcess(), ProcessInfo.hProcess, NtCurrentProcess(), &Process,
                                   Cases[i].Needed, 0, 0);
        ok_hex(Status, STATUS_SUCCESS);
        Status = NtSetInformationProcess(Process, Cases[i].Class, Data, Length);
        ok(Status == STATUS_SUCCESS || Status == STATUS_PORT_ALREADY_SET, "[%lu] class %u with 0x%lx returned 0x%lx\n",
           i, Cases[i].Class, Cases[i].Needed, Status);
        NtClose(Process);
    }

    TerminateProcess(ProcessInfo.hProcess, 0);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    NtClose(Port);
    if (HasTcb)
        RtlAdjustPrivilege(SE_TCB_PRIVILEGE, WasEnabled, FALSE, &WasEnabled);
}

START_TEST(NtSetInformationProcess)
{
    Test_ProcessAccessRights();
    Test_ProcessAffinity();
    Test_ProcForegroundBackgroundClass();
    Test_ProcBasePriorityClass();
    Test_ProcRaisePriorityClass();
    Test_ProcessWx86InformationClass();
    Test_ProcSetAlignmentProbe();
}
