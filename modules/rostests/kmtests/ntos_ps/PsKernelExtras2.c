/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Process thread count, signature level, components, container identifiers, command line and placed system threads
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct { GUID ContainerId; ULONG Flags; } TEST_CONTAINER_ID_INFO;

typedef ULONG (NTAPI *PTHREAD_COUNT)(PEPROCESS);
typedef UCHAR (NTAPI *PSIGNATURE_LEVEL)(PEPROCESS, PUCHAR);
typedef BOOLEAN (NTAPI *PCOMPONENT_ENABLED)(ULONG);
typedef NTSTATUS (NTAPI *PCONTAINER_ID)(ULONG, PETHREAD, TEST_CONTAINER_ID_INFO *);
typedef NTSTATUS (NTAPI *PCOMMAND_LINE)(PEPROCESS, PVOID, ULONG, KPROCESSOR_MODE, PULONG);
typedef NTSTATUS (NTAPI *PCREATE_THREAD_EX)(PHANDLE, ULONG, POBJECT_ATTRIBUTES, HANDLE, PCLIENT_ID, PKSTART_ROUTINE, PVOID, PGROUP_AFFINITY, PULONG);

static KEVENT Started;
static ULONG StartedOn;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
NTAPI
PlacedThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    StartedOn = KeGetCurrentProcessorNumberEx(NULL);
    KeSetEvent(&Started, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(PsKernelExtras2)
{
    PTHREAD_COUNT pThreadCount = Routine(L"PsGetProcessActiveThreadCount");
    PSIGNATURE_LEVEL pSignatureLevel = Routine(L"PsGetProcessSignatureLevel");
    PCOMPONENT_ENABLED pComponentEnabled = Routine(L"PsIsComponentEnabled");
    PCONTAINER_ID pContainerId = Routine(L"PsGetEffectiveContainerId");
    PCOMMAND_LINE pCommandLine = Routine(L"PsQueryProcessCommandLine");
    PCREATE_THREAD_EX pCreateThreadEx = Routine(L"PsCreateSystemThreadEx");
    TEST_CONTAINER_ID_INFO Info;
    UCHAR Level, Section;
    NTSTATUS Status;

    if (pThreadCount)
    {
        ok(pThreadCount(PsGetCurrentProcess()) >= 1, "the current process has no thread\n");
        ok(pThreadCount(PsInitialSystemProcess) > 1, "the system process has %lu thread(s)\n", pThreadCount(PsInitialSystemProcess));
    }
    else
    {
        skip(FALSE, "PsGetProcessActiveThreadCount missing\n");
    }

    if (pSignatureLevel)
    {
        Section = 0xA5;
        Level = pSignatureLevel(PsInitialSystemProcess, &Section);
        trace("system process signature level %u, section %u\n", Level, Section);
        ok(Section != 0xA5, "the system section signature level was not written\n");
        ok_eq_uint(pSignatureLevel(PsInitialSystemProcess, NULL), Level);

        Section = 0xA5;
        Level = pSignatureLevel(PsGetCurrentProcess(), &Section);
        ok(Section != 0xA5, "the current section signature level was not written\n");
        ok_eq_uint(pSignatureLevel(PsGetCurrentProcess(), NULL), Level);
    }
    else
    {
        skip(FALSE, "PsGetProcessSignatureLevel missing\n");
    }

    if (pComponentEnabled)
    {
        ok_eq_bool(pComponentEnabled(0), TRUE);
        ok_eq_bool(pComponentEnabled(1), TRUE);
        ok_eq_bool(pComponentEnabled(0xFFFFFFFF), TRUE);
    }
    else
    {
        skip(FALSE, "PsIsComponentEnabled missing\n");
    }

    if (pContainerId)
    {
        static const GUID Zero;

        ok_eq_hex(pContainerId(5, PsGetCurrentThread(), &Info), STATUS_INVALID_PARAMETER_1);
        ok_eq_hex(pContainerId(0, NULL, &Info), STATUS_INVALID_PARAMETER_2);

        RtlFillMemory(&Info, sizeof(Info), 0xA5);
        ok_eq_hex(pContainerId(0, PsGetCurrentThread(), &Info), STATUS_SUCCESS);
        ok(RtlEqualMemory(&Info.ContainerId, &Zero, sizeof(GUID)), "a container was named\n");
        ok_eq_hex(Info.Flags, 0UL);

        RtlFillMemory(&Info, sizeof(Info), 0xA5);
        ok_eq_hex(pContainerId(4, PsGetCurrentThread(), &Info), STATUS_SUCCESS);
        ok_eq_hex(Info.Flags, 0UL);
    }
    else
    {
        skip(FALSE, "PsGetEffectiveContainerId missing\n");
    }

    if (pCommandLine)
    {
        struct { UNICODE_STRING String; WCHAR Text[512]; } Buffer;
        ULONG Length = 0;

        Status = pCommandLine(PsInitialSystemProcess, &Buffer, sizeof(Buffer), KernelMode, &Length);
        ok_eq_hex(Status, STATUS_NOT_FOUND);

        Length = 0;
        Status = pCommandLine(PsGetCurrentProcess(), &Buffer, sizeof(Buffer), KernelMode, &Length);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Buffer.String.Length != 0, "the command line is empty\n");
            ok_eq_pointer(Buffer.String.Buffer, Buffer.Text);
            ok_eq_ulong(Length, (ULONG)sizeof(UNICODE_STRING) + Buffer.String.MaximumLength);
        }

        Length = 0;
        Status = pCommandLine(PsGetCurrentProcess(), &Buffer, sizeof(UNICODE_STRING), KernelMode, &Length);
        ok_eq_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
        ok(Length > sizeof(UNICODE_STRING), "length %lu\n", Length);
    }
    else
    {
        skip(FALSE, "PsQueryProcessCommandLine missing\n");
    }

    if (pCreateThreadEx)
    {
        OBJECT_ATTRIBUTES ObjectAttributes;
        GROUP_AFFINITY Affinity;
        ULONG Ideal = 0;
        HANDLE Handle = NULL;

        InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
        KeInitializeEvent(&Started, NotificationEvent, FALSE);
        RtlZeroMemory(&Affinity, sizeof(Affinity));
        Affinity.Mask = 1;
        StartedOn = MAXULONG;

        Status = pCreateThreadEx(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, PlacedThread, NULL, &Affinity, &Ideal);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
            ok_eq_ulong(StartedOn, 0UL);
            ZwWaitForSingleObject(Handle, FALSE, NULL);
            ZwClose(Handle);
        }

        KeClearEvent(&Started);
        Status = pCreateThreadEx(&Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, PlacedThread, NULL, NULL, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
            ZwWaitForSingleObject(Handle, FALSE, NULL);
            ZwClose(Handle);
        }
    }
    else
    {
        skip(FALSE, "PsCreateSystemThreadEx missing\n");
    }
}
