/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite process/thread notify registration API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static volatile LONG ProcessNotifications;
static volatile LONG ProcessNotificationsEx;
static volatile LONG ThreadNotifications;
static volatile LONG ImageNotifications;
static PVOID volatile ImageMapThread;
static LONG ImageMapNotifications;
static PVOID ImageMapBase;
static HANDLE ImageMapProcess;

static
VOID
NTAPI
ProcessNotify(
    _In_ HANDLE ParentId,
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ParentId);
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(Create);
    InterlockedIncrement(&ProcessNotifications);
}

#if (NTDDI_VERSION >= NTDDI_WIN10_RS2)
static
VOID
NTAPI
ProcessNotifyEx(
    _Inout_ PEPROCESS Process,
    _In_ HANDLE ProcessId,
    _Inout_opt_ PPS_CREATE_NOTIFY_INFO CreateInfo)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(CreateInfo);
    InterlockedIncrement(&ProcessNotificationsEx);
}

static
VOID
TestCreateProcessNotifyEx2(VOID)
{
    NTSTATUS Status;

    Status = PsSetCreateProcessNotifyRoutineEx2((PSCREATEPROCESSNOTIFYTYPE)1, ProcessNotifyEx, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, NULL, FALSE);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, NULL, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx(NULL, FALSE);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);

    Status = PsSetCreateProcessNotifyRoutineEx(NULL, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, ProcessNotifyEx, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsSetCreateProcessNotifyRoutineEx(ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutine((PCREATE_PROCESS_NOTIFY_ROUTINE)(PVOID)ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx(ProcessNotifyEx, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsSetCreateProcessNotifyRoutineEx2(PsCreateProcessNotifySubsystems, ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsSetCreateProcessNotifyRoutineEx(ProcessNotifyEx, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static
VOID
TestCreateThreadNotifyEx(VOID)
{
    NTSTATUS Status;

    Status = PsSetCreateThreadNotifyRoutineEx((PSCREATETHREADNOTIFYTYPE)2, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = PsSetCreateThreadNotifyRoutineEx(PsCreateThreadNotifyNonSystem, NULL);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);

    Status = PsSetCreateThreadNotifyRoutineEx(PsCreateThreadNotifySubsystems, NULL);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
}
#endif

static
VOID
NTAPI
ThreadNotify(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(ThreadId);
    UNREFERENCED_PARAMETER(Create);
    InterlockedIncrement(&ThreadNotifications);
}

static
VOID
NTAPI
ImageNotify(
    _In_opt_ PUNICODE_STRING FullImageName,
    _In_ HANDLE ProcessId,
    _In_ PIMAGE_INFO ImageInfo)
{
    UNREFERENCED_PARAMETER(FullImageName);
    InterlockedIncrement(&ImageNotifications);

    if (InterlockedCompareExchangePointer(&ImageMapThread, NULL, NULL) == PsGetCurrentThread())
    {
        ImageMapNotifications++;
        ImageMapBase = ImageInfo->ImageBase;
        ImageMapProcess = ProcessId;
    }
}

static
VOID
CheckImageMapNotification(
    _In_ HANDLE File,
    _In_ ULONG Attributes,
    _In_ LONG ExpectedCount)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Section;
    PVOID Base = NULL;
    SIZE_T Size = 0;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&Section, SECTION_MAP_READ,
                             &ObjectAttributes, NULL, PAGE_READONLY, Attributes, File);
    ok(NT_SUCCESS(Status), "ZwCreateSection returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    ImageMapNotifications = 0;
    ImageMapBase = NULL;
    ImageMapProcess = NULL;
    InterlockedExchangePointer(&ImageMapThread, PsGetCurrentThread());
    Status = ZwMapViewOfSection(Section, ZwCurrentProcess(), &Base, 0, 0, NULL,
                                &Size, ViewUnmap, 0, PAGE_READONLY);
    InterlockedExchangePointer(&ImageMapThread, NULL);
    ZwClose(Section);

    ok(NT_SUCCESS(Status), "ZwMapViewOfSection returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    ok_eq_long(ImageMapNotifications, ExpectedCount);
    if (ExpectedCount && ImageMapNotifications)
    {
        ok_eq_pointer(ImageMapBase, Base);
        ok_eq_pointer(ImageMapProcess, PsGetCurrentProcessId());
    }
    Status = ZwUnmapViewOfSection(ZwCurrentProcess(), Base);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static
VOID
TestImageMapNotifications(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\ntdll.dll");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE,
                               NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | FILE_EXECUTE | SYNCHRONIZE, &Attributes,
                        &IoStatus, FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    CheckImageMapNotification(File, SEC_IMAGE | SEC_NOCACHE, 0);
    CheckImageMapNotification(File, SEC_IMAGE, 1);
    ZwClose(File);
}

static KEVENT NotifyThreadDone;

static
VOID
NTAPI
NotifyTestThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    KeSetEvent(&NotifyThreadDone, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(PsNotifyKM)
{
    NTSTATUS Status;
    HANDLE ThreadHandle;
    PVOID Thread;
    LARGE_INTEGER Timeout;

    ProcessNotifications = 0;
    ProcessNotificationsEx = 0;
    ThreadNotifications = 0;
    ImageNotifications = 0;

#if (NTDDI_VERSION >= NTDDI_WIN10_RS2)
    TestCreateProcessNotifyEx2();
    TestCreateThreadNotifyEx();
#endif

    Status = PsSetCreateProcessNotifyRoutine(ProcessNotify, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsSetCreateThreadNotifyRoutine(ThreadNotify);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsSetLoadImageNotifyRoutine(ImageNotify);
    ok_eq_hex(Status, STATUS_SUCCESS);

    if (NT_SUCCESS(Status))
        TestImageMapNotifications();

    KeInitializeEvent(&NotifyThreadDone, NotificationEvent, FALSE);
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, NotifyTestThread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(ThreadHandle, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, &Thread, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObCloseHandle(ThreadHandle, KernelMode);

        Timeout.QuadPart = -10 * 1000 * 1000 * 10;
        Status = KeWaitForSingleObject(&NotifyThreadDone, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
            ok_eq_hex(Status, STATUS_SUCCESS);
        }
        ObDereferenceObject(Thread);

        ok(ThreadNotifications >= 2, "thread notifications %ld\n", ThreadNotifications);
    }

    Status = PsSetCreateProcessNotifyRoutine(ProcessNotify, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsRemoveCreateThreadNotifyRoutine(ThreadNotify);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsRemoveLoadImageNotifyRoutine(ImageNotify);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = PsRemoveCreateThreadNotifyRoutine(ThreadNotify);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);

    Status = PsRemoveLoadImageNotifyRoutine(ImageNotify);
    ok_eq_hex(Status, STATUS_PROCEDURE_NOT_FOUND);
}
