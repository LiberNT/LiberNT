/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver starts, fails at every step without leaving anything behind, and unloads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/sacdrv.h"
#include <hostrt.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static int FormatCharacter(PWCHAR Buffer, const WCHAR *Format, ...)
{
    Buffer[0] = UNICODE_NULL;
    return 0;
}

#define _swprintf FormatCharacter
#include "drivers/sac/driver/conmgr.c"
#include "drivers/sac/driver/data.c"
#include "drivers/sac/driver/device.c"
#include "drivers/sac/driver/dispatch.c"
#include "drivers/sac/driver/init.c"

#define THREAD_HANDLE ((HANDLE)(ULONG_PTR)0x80000010)
#define EVENT_HANDLE ((HANDLE)(ULONG_PTR)0x80000020)
#define FAILURE STATUS_DISK_CORRUPT_ERROR

typedef enum
{
    NoStep,
    TerminalQueryStep,
    DeviceStep,
    LinkStep,
    MemoryStep,
    MessageStep,
    ChannelManagerStep,
    EventStep,
    BlueScreenStep,
    TerminalStep,
    SecurityStep,
    ThreadStep,
    PriorityStep,
    NameStep,
    DescriptionStep,
    CreateChannelStep,
    FindChannelStep,
    DisplayStep,
} STEP;

static DRIVER_OBJECT Driver;
static STEP FailingStep;
static ULONG Allocations, FailAllocation;
static LONG Blocks, Links, MemoryLists, Tables, Handles, Notifications, Channels;
static BOOLEAN TerminalEnabled, TimerRunning, DpcsFlushed, MachineInformationExists;

static NTSTATUS PermissionStatus, PolicyStatus, MachineStatus;
static BOOLEAN Allowed;
static ULONG Policies, Sent, Consumed;

static ACCESS_MASK Access;
static PSID AllowedSid;
static ULONG Descriptors;

PCHAR SerialPortBuffer, Utf8ConversionBuffer;
ULONG Utf8ConversionBufferSize = 0x1000;
LONG SerialPortConsumerIndex, SerialPortProducerIndex;

/* Every case has a process of its own */
static int CountPipe[2];

static VOID FinishCase(VOID)
{
    unsigned int Counts[2] = {HostChecks, HostCheckFailures};

    fflush(NULL);
    _exit(write(CountPipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
}

static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(CountPipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        FinishCase();
    }
    close(CountPipe[1]);
    waitpid(Child, &Status, 0);
    if (read(CountPipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(CountPipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

/* Waits: the worker may wait as long as it likes, the thread that loads and unloads the driver may not */
static pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static pthread_t Loader, Worker;
static BOOLEAN WorkerRunning;
static ULONG WorkerWaits;

static VOID Block(PCSTR What)
{
    struct timespec Until;

    if (!pthread_equal(pthread_self(), Loader))
    {
        pthread_cond_wait(&Changed, &Lock);
        return;
    }
    clock_gettime(CLOCK_REALTIME, &Until);
    Until.tv_sec++;
    if (pthread_cond_timedwait(&Changed, &Lock, &Until) == ETIMEDOUT)
    {
        HOST_CHECK_MSG(FALSE, "waits forever for %s", What);
        FinishCase();
    }
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Timeout)
        HostFail("a wait with a timeout");
    pthread_mutex_lock(&Lock);
    if (!pthread_equal(pthread_self(), Loader))
    {
        WorkerWaits++;
        pthread_cond_broadcast(&Changed);
    }
    while (Header->SignalState <= 0)
        Block("an event");
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    pthread_mutex_unlock(&Lock);
    return STATUS_SUCCESS;
}

LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    LONG Old;

    pthread_mutex_lock(&Lock);
    Old = Event->Header.SignalState;
    Event->Header.SignalState = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Lock);
    return Old;
}

LONG KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    pthread_mutex_lock(&Lock);
    Mutex->Header.SignalState++;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Lock);
    return 0;
}

typedef struct
{
    PKSTART_ROUTINE Routine;
    PVOID Context;
} START;

static void *RunThread(void *Argument)
{
    START Start = *(START *)Argument;

    free(Argument);
    Start.Routine(Start.Context);
    pthread_mutex_lock(&Lock);
    WorkerRunning = FALSE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Lock);
    return NULL;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, HANDLE ProcessHandle,
                                    PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    START *Start = malloc(sizeof(*Start));

    if (FailingStep == ThreadStep)
        return FAILURE;
    *Start = (START){StartRoutine, StartContext};
    WorkerRunning = TRUE;
    *ThreadHandle = THREAD_HANDLE;
    Handles++;
    HOST_CHECK(!pthread_create(&Worker, NULL, RunThread, Start));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Handle == THREAD_HANDLE && !Alertable && !Timeout);
    pthread_mutex_lock(&Lock);
    while (WorkerRunning)
        Block("the worker thread");
    pthread_mutex_unlock(&Lock);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationThread(HANDLE ThreadHandle, THREADINFOCLASS Class, PVOID Information, ULONG Length)
{
    HOST_CHECK(ThreadHandle == THREAD_HANDLE && Class == ThreadPriority && Length == sizeof(KPRIORITY));
    HOST_CHECK(*(KPRIORITY *)Information == HIGH_PRIORITY);
    return FailingStep == PriorityStep ? FAILURE : STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationThread(HANDLE ThreadHandle, THREADINFOCLASS Class, PVOID Information, ULONG Length)
{
    return ZwSetInformationThread(ThreadHandle, Class, Information, Length);
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == THREAD_HANDLE || Handle == EVENT_HANDLE);
    Handles--;
    return STATUS_SUCCESS;
}

BOOLEAN KeSetTimerEx(PKTIMER Timer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc)
{
    HOST_CHECK(DueTime.QuadPart < 0 && Period > 0 && Dpc && Dpc->DeferredRoutine == TimerDpcRoutine);
    TimerRunning = TRUE;
    DpcsFlushed = FALSE;
    return FALSE;
}

BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    TimerRunning = FALSE;
    return TRUE;
}

VOID KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(!TimerRunning);
    DpcsFlushed = TRUE;
}

/* Memory */
PVOID NTAPI MyAllocatePool(SIZE_T PoolSize, ULONG Tag, PCHAR File, ULONG Line)
{
    HOST_CHECK(MemoryLists == 1);
    if (++Allocations == FailAllocation)
        return NULL;
    Blocks++;
    return calloc(1, PoolSize);
}

VOID NTAPI MyFreePool(PVOID *Block)
{
    HOST_CHECK(*Block && MemoryLists == 1);
    Blocks--;
    free(*Block);
    *Block = NULL;
}

BOOLEAN NTAPI InitializeMemoryManagement(VOID)
{
    if (FailingStep == MemoryStep)
        return FALSE;
    MemoryLists++;
    return TRUE;
}

VOID NTAPI FreeMemoryManagement(VOID)
{
    if (MemoryLists)
        MemoryLists--;
}

/* The kernel */
NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    HOST_CHECK(SymbolicLinkName->Length == 15 * sizeof(WCHAR) && !memcmp(SymbolicLinkName->Buffer, L"\\DosDevices\\SAC", 30));
    HOST_CHECK(DeviceName->Length == 11 * sizeof(WCHAR) && !memcmp(DeviceName->Buffer, L"\\Device\\SAC", 22));
    if (FailingStep == LinkStep)
        return FAILURE;
    Links++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    HOST_CHECK_MSG(Links == 1, "a link is deleted that the driver does not have");
    Links--;
    return STATUS_SUCCESS;
}

PKEVENT NTAPI IoCreateSynchronizationEvent(PUNICODE_STRING EventName, PHANDLE EventHandle)
{
    static KEVENT Event;

    HOST_CHECK(EventName->Length == 9 * sizeof(WCHAR) && !memcmp(EventName->Buffer, L"\\SACEvent", 18));
    if (FailingStep == EventStep)
        return NULL;
    *EventHandle = EVENT_HANDLE;
    Handles++;
    return &Event;
}

NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT DeviceObject)
{
    Notifications++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoUnregisterShutdownNotification(PDEVICE_OBJECT DeviceObject)
{
    Notifications--;
}

PEPROCESS NTAPI IoGetCurrentProcess(VOID)
{
    return (PEPROCESS)0x1000;
}

static struct
{
    SID Sid;
} SystemSid = {{SID_REVISION, 1, SECURITY_NT_AUTHORITY, {SECURITY_LOCAL_SYSTEM_RID}}};
static SE_EXPORTS Exports = {.SeLocalSystemSid = &SystemSid.Sid};
PSE_EXPORTS SeExports = &Exports;

ULONG NTAPI RtlLengthSid(PSID Sid)
{
    return FIELD_OFFSET(SID, SubAuthority) + ((SID *)Sid)->SubAuthorityCount * sizeof(ULONG);
}

NTSTATUS NTAPI RtlCreateAcl(PACL Acl, ULONG AclLength, ULONG AclRevision)
{
    *Acl = (ACL){.AclRevision = (UCHAR)AclRevision, .AclSize = (USHORT)AclLength};
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlAddAccessAllowedAce(PACL Acl, ULONG AceRevision, ACCESS_MASK AccessMask, PSID Sid)
{
    PACCESS_ALLOWED_ACE Ace = (PACCESS_ALLOWED_ACE)(Acl + 1);
    ULONG Size = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Sid);

    if (Acl->AceCount || sizeof(*Acl) + Size > Acl->AclSize)
        return STATUS_ALLOTTED_SPACE_EXCEEDED;
    Ace->Header = (ACE_HEADER){.AceType = ACCESS_ALLOWED_ACE_TYPE, .AceSize = (USHORT)Size};
    Ace->Mask = AccessMask;
    memcpy(&Ace->SidStart, Sid, RtlLengthSid(Sid));
    Acl->AceCount = 1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlCreateSecurityDescriptor(PSECURITY_DESCRIPTOR SecurityDescriptor, ULONG Revision)
{
    memset(SecurityDescriptor, 0, sizeof(SECURITY_DESCRIPTOR));
    ((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Revision = (UCHAR)Revision;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlSetDaclSecurityDescriptor(PSECURITY_DESCRIPTOR SecurityDescriptor, BOOLEAN DaclPresent, PACL Dacl, BOOLEAN DaclDefaulted)
{
    ((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Control = DaclPresent ? SE_DACL_PRESENT : 0;
    ((PISECURITY_DESCRIPTOR)SecurityDescriptor)->Dacl = Dacl;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObSetSecurityObjectByPointer(PVOID Object, SECURITY_INFORMATION SecurityInformation, PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    PISECURITY_DESCRIPTOR Descriptor = SecurityDescriptor;
    static UCHAR Sid[64];
    PACCESS_ALLOWED_ACE Ace;

    HOST_CHECK(((PDEVICE_OBJECT)Object)->Type == IO_TYPE_DEVICE && SecurityInformation == DACL_SECURITY_INFORMATION);
    HOST_CHECK((Descriptor->Control & SE_DACL_PRESENT) && Descriptor->Dacl->AceCount == 1);
    if (FailingStep == SecurityStep)
        return FAILURE;
    Ace = (PACCESS_ALLOWED_ACE)(Descriptor->Dacl + 1);
    Access = Ace->Mask;
    AllowedSid = memcpy(Sid, &Ace->SidStart, RtlLengthSid(&Ace->SidStart));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObGetObjectSecurity(PVOID Object, PSECURITY_DESCRIPTOR *SecurityDescriptor, PBOOLEAN MemoryAllocated)
{
    if (FailingStep == SecurityStep)
        return FAILURE;
    Descriptors++;
    *MemoryAllocated = FALSE;
    return STATUS_SUCCESS;
}

VOID NTAPI ObReleaseObjectSecurity(PSECURITY_DESCRIPTOR SecurityDescriptor, BOOLEAN MemoryAllocated)
{
    Descriptors--;
}

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Request, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer, PSIZE_T OutputBufferSize)
{
    switch (Request)
    {
        case HeadlessCmdQueryInformation:
            if (FailingStep == TerminalQueryStep)
                return FAILURE;
            memset(OutputBuffer, 0, sizeof(HEADLESS_RSP_QUERY_INFO));
            ((PHEADLESS_RSP_QUERY_INFO)OutputBuffer)->PortType = HeadlessSerialPort;
            ((PHEADLESS_RSP_QUERY_INFO)OutputBuffer)->Serial.TerminalAttached = TRUE;
            break;
        case HeadlessCmdEnableTerminal:
            HOST_CHECK(InputBufferSize == sizeof(BOOLEAN));
            if (*(PBOOLEAN)InputBuffer && FailingStep == TerminalStep)
                return FAILURE;
            TerminalEnabled = *(PBOOLEAN)InputBuffer;
            break;
        case HeadlessCmdClearDisplay:
            break;
        default:
            HOST_CHECK_MSG(FALSE, "request %u to the terminal", Request);
            break;
    }
    return STATUS_SUCCESS;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, ULONG DeviceType,
                        ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Device;

    HOST_CHECK(DeviceName->Length == 11 * sizeof(WCHAR) && !memcmp(DeviceName->Buffer, L"\\Device\\SAC", 22));
    HOST_CHECK(!Exclusive && DeviceCharacteristics == FILE_DEVICE_SECURE_OPEN);
    if (FailingStep == DeviceStep)
        return FAILURE;
    Device = calloc(1, sizeof(*Device) + DeviceExtensionSize);
    Device->Type = IO_TYPE_DEVICE;
    Device->DeviceExtension = Device + 1;
    DriverObject->DeviceObject = *DeviceObject = Device;
    return STATUS_SUCCESS;
}

VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(Driver.DeviceObject == DeviceObject);
    Driver.DeviceObject = NULL;
    free(DeviceObject);
}

/* The other files of the driver */
NTSTATUS NTAPI PreloadGlobalMessageTable(PVOID ImageBase)
{
    HOST_CHECK(ImageBase == (PVOID)0x7000);
    if (FailingStep == MessageStep)
        return FAILURE;
    Tables++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI TearDownGlobalMessageTable(VOID)
{
    if (Tables)
        Tables--;
    return STATUS_SUCCESS;
}

PWCHAR NTAPI GetMessage(ULONG MessageIndex)
{
    static WCHAR Empty[1];

    HOST_CHECK(Tables == 1);
    if ((FailingStep == NameStep && MessageIndex == SAC_CHANNEL_NAME) ||
        (FailingStep == DescriptionStep && MessageIndex == SAC_CHANNEL_DESCRIPTION))
        return NULL;
    return Empty;
}

NTSTATUS NTAPI GetCommandConsoleLaunchingPermission(PBOOLEAN Permission)
{
    *Permission = Allowed;
    return PermissionStatus;
}

NTSTATUS NTAPI ImposeSacCmdServiceStartTypePolicy(VOID)
{
    Policies++;
    return PolicyStatus;
}

VOID NTAPI InitializeCmdEventInfo(VOID)
{
}

VOID NTAPI InitializeMachineInformation(VOID)
{
    MachineInformationExists = TRUE;
}

VOID NTAPI FreeMachineInformation(VOID)
{
    MachineInformationExists = FALSE;
}

NTSTATUS NTAPI RegisterBlueScreenMachineInformation(VOID)
{
    return FailingStep == BlueScreenStep ? FAILURE : STATUS_SUCCESS;
}

NTSTATUS NTAPI TranslateMachineInformationXML(PWCHAR *Buffer, PWCHAR ExtraData)
{
    if (!NT_SUCCESS(MachineStatus))
        return MachineStatus;
    *Buffer = SacAllocatePool(16, GLOBAL_BLOCK_TAG);
    if (!*Buffer)
        return STATUS_NO_MEMORY;
    (*Buffer)[0] = L'm';
    (*Buffer)[1] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI UTF8EncodeAndSend(PWCHAR String)
{
    HOST_CHECK(String[0] == (Sent ? L'm' : L'<'));
    Sent++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SerialBufferGetChar(PCHAR Char)
{
    __atomic_add_fetch(&Consumed, 1, __ATOMIC_SEQ_CST);
    return STATUS_NO_DATA_DETECTED;
}

static SAC_CHANNEL Console;

NTSTATUS NTAPI ChanMgrInitialize(VOID)
{
    return FailingStep == ChannelManagerStep ? FAILURE : STATUS_SUCCESS;
}

NTSTATUS NTAPI ChanMgrShutdown(VOID)
{
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI ChanMgrCreateChannel(PSAC_CHANNEL *Channel, PSAC_CHANNEL_ATTRIBUTES Attributes)
{
    if (FailingStep == CreateChannelStep)
        return FAILURE;
    Channels++;
    *Channel = &Console;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChanMgrGetByHandle(SAC_CHANNEL_ID ChannelId, PSAC_CHANNEL *TargetChannel)
{
    if (FailingStep == FindChannelStep)
        return FAILURE;
    *TargetChannel = &Console;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelClose(PSAC_CHANNEL Channel)
{
    Channels--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChanMgrReleaseChannel(PSAC_CHANNEL Channel)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelOWrite(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelOFlush(PSAC_CHANNEL Channel)
{
    return FailingStep == DisplayStep ? FAILURE : STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelHasRedrawEvent(PSAC_CHANNEL Channel, PBOOLEAN Present)
{
    *Present = FALSE;
    return STATUS_SUCCESS;
}

/* The cases */
static NTSTATUS Load(VOID)
{
    static UNICODE_STRING Path;

    Loader = pthread_self();
    Driver.DriverStart = (PVOID)0x7000;
    HostIrql = PASSIVE_LEVEL;
    return DriverEntry(&Driver, &Path);
}

static VOID CheckNothingLeft(PCSTR When)
{
    pthread_mutex_lock(&Lock);
    HOST_CHECK_MSG(!WorkerRunning, "%s: the worker thread still runs", When);
    pthread_mutex_unlock(&Lock);
    HOST_CHECK_MSG(!Links, "%s: %d links are left", When, Links);
    HOST_CHECK_MSG(!Blocks, "%s: %d blocks are left", When, Blocks);
    HOST_CHECK_MSG(!MemoryLists, "%s: the memory list is left", When);
    HOST_CHECK_MSG(!Tables, "%s: the messages are left", When);
    HOST_CHECK_MSG(!Handles, "%s: %d handles are left", When, Handles);
    HOST_CHECK_MSG(!Channels, "%s: %d channels are left", When, Channels);
    HOST_CHECK_MSG(!Notifications && !Descriptors, "%s: %d notifications are left", When, Notifications);
    HOST_CHECK_MSG(!TimerRunning, "%s: the timer still runs", When);
    HOST_CHECK_MSG(!MachineInformationExists, "%s: the machine information is left", When);
    HOST_CHECK_MSG(!Driver.DeviceObject, "%s: the device is left", When);
    HOST_CHECK_MSG(HostIrql == PASSIVE_LEVEL, "%s: IRQL %u", When, (unsigned)HostIrql);
}

static VOID Reset(VOID)
{
    FailingStep = NoStep;
    PermissionStatus = PolicyStatus = MachineStatus = STATUS_SUCCESS;
    Allowed = TRUE;
    Allocations = FailAllocation = Policies = Sent = 0;
}

static VOID TestStart(VOID)
{
    PSAC_DEVICE_EXTENSION Extension;

    Reset();
    HOST_CHECK(Load() == STATUS_SUCCESS && Driver.DeviceObject);
    Extension = Driver.DeviceObject->DeviceExtension;
    HOST_CHECK(Extension->Initialized && Extension->DeviceObject == Driver.DeviceObject);
    HOST_CHECK(Driver.DeviceObject->Flags & DO_DIRECT_IO);
    HOST_CHECK(Driver.DeviceObject->StackSize == 16);
    HOST_CHECK(Extension->PriorityBoost == IO_SERIAL_INCREMENT && Extension->Process == (PEPROCESS)0x1000);
    HOST_CHECK(Links == 1 && Tables == 1 && Handles == 2 && Channels == 1 && Notifications == 1 && MemoryLists == 1);
    HOST_CHECK(TerminalEnabled && TimerRunning && WorkerRunning && MachineInformationExists);
    HOST_CHECK_MSG(Sent == 2, "%u parts of the machine information", Sent);
    HOST_CHECK(SerialPortBuffer && Utf8ConversionBuffer && CurrentChannel == &Console);
}

/* A second start or stop changes nothing */
static VOID TestRepeated(VOID)
{
    UNICODE_STRING Path = {0};
    PDEVICE_OBJECT Device;

    TestStart();
    Device = Driver.DeviceObject;
    HOST_CHECK(InitializeGlobalData(&Path, &Driver) && InitializeDeviceData(Device));
    HOST_CHECK(Links == 1 && Tables == 1 && Handles == 2 && Channels == 1 && Notifications == 1 && MemoryLists == 1);
    HOST_CHECK(Sent == 2 && Policies == 1);
    FreeDeviceData(Device);
    FreeDeviceData(Device);
    FreeGlobalData();
    FreeGlobalData();
    IoDeleteDevice(Device);
    CheckNothingLeft("repeated");
}

static VOID CheckNotStarted(STEP Step, NTSTATUS Expected)
{
    Reset();
    FailingStep = Step;
    HOST_CHECK(Load() == Expected);
    CheckNothingLeft("not started");
}

static VOID TestNoConsole(VOID)
{
    CheckNotStarted(TerminalQueryStep, STATUS_PLUGPLAY_NO_DEVICE);
}

static VOID TestNoDevice(VOID)
{
    CheckNotStarted(DeviceStep, FAILURE);
}

static VOID TestUnload(VOID)
{
    TestStart();
    Driver.DriverUnload(&Driver);
    HOST_CHECK_MSG(DpcsFlushed, "the timer routine may still run after the unload");
    CheckNothingLeft("unload");
}

static VOID TestLoadAgain(VOID)
{
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        Reset();
        HOST_CHECK(Load() == STATUS_SUCCESS);
        Driver.DriverUnload(&Driver);
        CheckNothingLeft("again");
    }
}

/* What is typed wakes the worker, also when the unload follows at once */
static VOID TestWorker(VOID)
{
    PSAC_DEVICE_EXTENSION Extension;
    ULONG i;

    Reset();
    HOST_CHECK(Load() == STATUS_SUCCESS);
    Extension = Driver.DeviceObject->DeviceExtension;
    for (i = 0; i < 100; i++)
    {
        ULONG Waits;

        pthread_mutex_lock(&Lock);
        Waits = WorkerWaits;
        pthread_mutex_unlock(&Lock);
        KeSetEvent(&Extension->Event, 0, FALSE);
        pthread_mutex_lock(&Lock);
        while (WorkerWaits == Waits || Extension->Event.Header.SignalState)
            Block("the worker to look at the console");
        pthread_mutex_unlock(&Lock);
    }
    HOST_CHECK(__atomic_load_n(&Consumed, __ATOMIC_SEQ_CST) >= 99);
    KeSetEvent(&Extension->Event, 0, FALSE);
    Driver.DriverUnload(&Driver);
    CheckNothingLeft("unload while the worker is busy");
}

/* The start type of the service is set when command consoles are allowed, and only then */
static VOID CheckPolicy(NTSTATUS Status, BOOLEAN Permission, NTSTATUS Policy, ULONG Expected)
{
    Reset();
    PermissionStatus = Status;
    Allowed = Permission;
    PolicyStatus = Policy;
    HOST_CHECK(Load() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Policies == Expected, "permission %u, status %#x: the start type is set %u times", Permission, (unsigned)Status,
                   Policies);
    HOST_CHECK(CommandConsoleLaunchingEnabled == Permission);
}

static VOID TestAllowed(VOID)
{
    CheckPolicy(STATUS_SUCCESS, TRUE, STATUS_SUCCESS, 1);
}

static VOID TestNotAllowed(VOID)
{
    CheckPolicy(STATUS_SUCCESS, FALSE, STATUS_SUCCESS, 0);
}

static VOID TestPermissionNotRead(VOID)
{
    CheckPolicy(STATUS_ACCESS_DENIED, TRUE, STATUS_SUCCESS, 0);
}

static VOID TestPolicyFails(VOID)
{
    CheckPolicy(STATUS_SUCCESS, TRUE, STATUS_OBJECT_NAME_NOT_FOUND, 1);
}

static VOID TestAccess(VOID)
{
    Reset();
    HOST_CHECK(Load() == STATUS_SUCCESS);
    HOST_CHECK_MSG(AllowedSid && !memcmp(AllowedSid, &SystemSid, RtlLengthSid(&SystemSid)), "the device is open to others");
    HOST_CHECK_MSG(Access == (GENERIC_READ | GENERIC_WRITE) || Access == (FILE_GENERIC_READ | FILE_GENERIC_WRITE), "access %#x",
                   (unsigned)Access);
}

static VOID CheckFailure(PCSTR Name, STEP Step, ULONG Allocation)
{
    NTSTATUS Status;

    Reset();
    FailingStep = Step;
    FailAllocation = Allocation;
    Status = Load();
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "%s: %#x", Name, (unsigned)Status);
    HOST_CHECK_MSG(!TerminalEnabled, "%s: the terminal is still on", Name);
    CheckNothingLeft(Name);
}

#define FAILURE_CASE(Function, Step) static VOID Function(VOID) { CheckFailure(#Step, Step, 0); }
FAILURE_CASE(TestNoLink, LinkStep)
FAILURE_CASE(TestNoMemoryList, MemoryStep)
FAILURE_CASE(TestNoMessages, MessageStep)
FAILURE_CASE(TestNoChannelManager, ChannelManagerStep)
FAILURE_CASE(TestNoEvent, EventStep)
FAILURE_CASE(TestNoBlueScreen, BlueScreenStep)
FAILURE_CASE(TestNoTerminal, TerminalStep)
FAILURE_CASE(TestNoSecurity, SecurityStep)
FAILURE_CASE(TestNoThread, ThreadStep)
FAILURE_CASE(TestNoPriority, PriorityStep)
FAILURE_CASE(TestNoChannelName, NameStep)
FAILURE_CASE(TestNoChannelDescription, DescriptionStep)
FAILURE_CASE(TestNoChannel, CreateChannelStep)
FAILURE_CASE(TestChannelNotFound, FindChannelStep)
FAILURE_CASE(TestNotDisplayed, DisplayStep)

static VOID TestNoFirstBuffer(VOID)
{
    CheckFailure("first buffer", NoStep, 1);
}

static VOID TestNoSecondBuffer(VOID)
{
    CheckFailure("second buffer", NoStep, 2);
}

static VOID TestNoAccessList(VOID)
{
    CheckFailure("access list", NoStep, 3);
}

/* The driver starts without the machine information */
static VOID TestNoMachineInformation(VOID)
{
    Reset();
    MachineStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(Load() == STATUS_SUCCESS && !Sent);
}

int main(void)
{
    RUN_CASE(TestStart);
    RUN_CASE(TestRepeated);
    RUN_CASE(TestNoConsole);
    RUN_CASE(TestNoDevice);
    RUN_CASE(TestUnload);
    RUN_CASE(TestLoadAgain);
    RUN_CASE(TestWorker);
    RUN_CASE(TestAllowed);
    RUN_CASE(TestNotAllowed);
    RUN_CASE(TestPermissionNotRead);
    RUN_CASE(TestPolicyFails);
    RUN_CASE(TestAccess);
    RUN_CASE(TestNoLink);
    RUN_CASE(TestNoMemoryList);
    RUN_CASE(TestNoMessages);
    RUN_CASE(TestNoFirstBuffer);
    RUN_CASE(TestNoSecondBuffer);
    RUN_CASE(TestNoChannelManager);
    RUN_CASE(TestNoEvent);
    RUN_CASE(TestNoBlueScreen);
    RUN_CASE(TestNoTerminal);
    RUN_CASE(TestNoSecurity);
    RUN_CASE(TestNoThread);
    RUN_CASE(TestNoPriority);
    RUN_CASE(TestNoAccessList);
    RUN_CASE(TestNoChannelName);
    RUN_CASE(TestNoChannelDescription);
    RUN_CASE(TestNoChannel);
    RUN_CASE(TestChannelNotFound);
    RUN_CASE(TestNotDisplayed);
    RUN_CASE(TestNoMachineInformation);
    return HOST_CHECK_DONE();
}
