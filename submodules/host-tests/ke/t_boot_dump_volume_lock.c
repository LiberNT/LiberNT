/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The dump file on the boot volume is closed while that volume is locked and armed again afterwards
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kddump.c"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

static UCHAR HeaderPage[DUMP_HEADER64_SIZE], ReadHeader[DUMP_HEADER64_SIZE];
static DEVICE_OBJECT VolumeDevice, StorageDevice;
static DRIVER_OBJECT RootDriver;
static VPB Vpb;
static FILE_OBJECT DumpFile;
static LONG OpenHandles;
static ULONG Opens;
static BOOLEAN OpenFails;
static PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callback;
PDRIVER_OBJECT IopRootDriverObject = &RootDriver;
const GUID GUID_IO_VOLUME_LOCK = { 0x50708874, 0xC9AF, 0x11D1, { 0x8F, 0xEF, 0x00, 0xA0, 0xC9, 0xA0, 0x6D, 0x32 } };
const GUID GUID_IO_VOLUME_LOCK_FAILED = { 0xAE2EED10, 0x0BA8, 0x11D2, { 0x8F, 0xFB, 0x00, 0xA0, 0xC9, 0xA0, 0x6D, 0x32 } };
const GUID GUID_IO_VOLUME_UNLOCK = { 0x9A8C3D68, 0xD0CB, 0x11D1, { 0x8F, 0xEF, 0x00, 0xA0, 0xC9, 0xA0, 0x6D, 0x32 } };
POBJECT_TYPE IoFileObjectType;
PEPROCESS PsInitialSystemProcess;

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }
NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR Name, ULONG Type, PVOID Data, ULONG Length) { return STATUS_SUCCESS; }
BOOLEAN KdpExternalDebugger(VOID) { return FALSE; }
PVOID NTAPI MmAllocateNonCachedMemory(SIZE_T Size) { return Size <= sizeof(ReadHeader) ? ReadHeader : NULL; }
VOID NTAPI MmFreeNonCachedMemory(PVOID Address, SIZE_T Size) { }

NTSTATUS NTAPI ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, PLARGE_INTEGER Size,
                            ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    if (OpenFails)
        return STATUS_ACCESS_DENIED;
    Opens++;
    OpenHandles++;
    *Handle = (HANDLE)(ULONG_PTR)4;
    Io->Information = FILE_OPENED;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK Io, PVOID Buffer, ULONG Length,
                          PLARGE_INTEGER Offset, PULONG Key)
{
    RtlZeroMemory(Buffer, Length);
    Io->Information = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { OpenHandles--; return STATUS_SUCCESS; }

NTSTATUS NTAPI ObDuplicateObject(PEPROCESS SourceProcess, HANDLE Source, PEPROCESS TargetProcess, PHANDLE Target, ACCESS_MASK Access,
                                 ULONG Attributes, ULONG Options, KPROCESSOR_MODE Mode)
{
    OpenHandles++;
    *Target = (HANDLE)(ULONG_PTR)8;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    *Object = &DumpFile;
    ObfReferenceObject(&DumpFile);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    PFILE_STANDARD_INFORMATION Standard = Information;

    HOST_CHECK(Class == FileStandardInformation);
    RtlZeroMemory(Standard, sizeof(*Standard));
    Standard->EndOfFile.QuadPart = Standard->AllocationSize.QuadPart = 64 * 1024 * 1024;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length, FS_INFORMATION_CLASS Class)
{
    PFILE_FS_SIZE_INFORMATION Size = Information;

    HOST_CHECK(Class == FileFsSizeInformation);
    RtlZeroMemory(Size, sizeof(*Size));
    Size->BytesPerSector = 512;
    Size->SectorsPerAllocationUnit = 8;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    OpenHandles++;
    *Handle = (HANDLE)(ULONG_PTR)12;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwClearEvent(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwFsControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK Io, ULONG Code,
                               PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    PRETRIEVAL_POINTERS_BUFFER Retrieval = Output;

    Retrieval->ExtentCount = 1;
    Retrieval->StartingVcn.QuadPart = 0;
    Retrieval->Extents[0].NextVcn.QuadPart = 16384;
    Retrieval->Extents[0].Lcn.QuadPart = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI StorageReady(PVOID Context) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI StorageWrite(PVOID Context, ULONG64 Offset, PHYSICAL_ADDRESS Buffer, ULONG Length) { return STATUS_SUCCESS; }

static IRP StorageIrp;
static ULONG StorageCode;
static PVOID StorageOutput;
static PKEVENT StorageEvent;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                                         BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io)
{
    HOST_CHECK(Device == &StorageDevice);
    StorageCode = Code;
    StorageOutput = Output;
    StorageEvent = Event;
    Io->Status = STATUS_SUCCESS;
    return &StorageIrp;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &StorageDevice && Irp == &StorageIrp);
    if (StorageCode == IOCTL_REACTOS_STORAGE_GET_DUMP_INTERFACE)
    {
        PROS_STORAGE_DUMP_INTERFACE Storage = StorageOutput;

        Storage->Version = ROS_STORAGE_DUMP_INTERFACE_VERSION;
        Storage->Size = sizeof(*Storage);
        Storage->Context = &StorageDevice;
        Storage->BytesPerSector = 512;
        Storage->MaximumTransferLength = 64 * 1024;
        Storage->Prepare = StorageReady;
        Storage->WriteRoutine = StorageWrite;
        Storage->Flush = StorageReady;
    }
    KeSetEvent(StorageEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterPlugPlayNotification(IO_NOTIFICATION_EVENT_CATEGORY Category, ULONG Flags, PVOID Data, PDRIVER_OBJECT Driver,
                                              PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Routine, PVOID Context, PVOID *Entry)
{
    HOST_CHECK(Category == EventCategoryTargetDeviceChange && Data == &DumpFile);
    HOST_CHECK(Callback == NULL);
    Callback = Routine;
    *Entry = &Callback;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING Source, PUNICODE_STRING Target)
{
    *Target = *Source;
    return STATUS_SUCCESS;
}

static void Notify(const GUID *Event)
{
    TARGET_DEVICE_CUSTOM_NOTIFICATION Notification = { 0 };

    Notification.Version = 1;
    Notification.Size = sizeof(Notification);
    Notification.Event = *Event;
    Notification.FileObject = &DumpFile;
    if (Callback)
        HOST_CHECK(Callback(&Notification, NULL) == STATUS_SUCCESS);
}

static void CheckOpen(BOOLEAN Open, const char *When)
{
    HOST_CHECK_MSG(KdpCrashDumpState.Initialized == Open, "the dump target is %s %s", Open ? "not armed" : "armed", When);
    HOST_CHECK_MSG(OpenHandles == (Open ? 2 : 0), "%d handles are open %s", OpenHandles, When);
    HOST_CHECK_MSG(HostObjectReferences == (Open ? 1 : 0), "%d file references are held %s", HostObjectReferences, When);
}

int main(void)
{
    static const UNICODE_STRING Boot = RTL_CONSTANT_STRING(L"\\ArcName\\multi(0)disk(0)rdisk(0)partition(2)");
    pid_t Child;
    int Exit = 0;

    Vpb.RealDevice = &StorageDevice;
    VolumeDevice.Vpb = &Vpb;
    DumpFile.DeviceObject = &VolumeDevice;
    DumpFile.Vpb = &Vpb;
    KdpCrashDumpState.Header = (PDUMP_HEADER64)HeaderPage;
    KdpCrashDumpState.CoreInitialized = TRUE;
    KdpCrashDumpState.DumpType = DUMP_TYPE_SUMMARY;

    HOST_CHECK(KdpInitializeBootPageFileCrashDump(&Boot));
    CheckOpen(TRUE, "after the start");
    HOST_CHECK_MSG(Callback != NULL, "nobody listens for the lock of the boot volume");

    Notify(&GUID_IO_VOLUME_LOCK);
    CheckOpen(FALSE, "while the volume is locked");
    Notify(&GUID_IO_VOLUME_UNLOCK);
    CheckOpen(TRUE, "after the unlock");

    Notify(&GUID_IO_VOLUME_LOCK);
    Notify(&GUID_IO_VOLUME_LOCK_FAILED);
    CheckOpen(TRUE, "after a lock that failed");
    HOST_CHECK(Opens == 3);
    Notify(&GUID_IO_VOLUME_UNLOCK);
    HOST_CHECK(Opens == 3);

    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        OpenFails = TRUE;
        Notify(&GUID_IO_VOLUME_LOCK);
        Notify(&GUID_IO_VOLUME_UNLOCK);
        CheckOpen(FALSE, "after the file could not be opened again");
        OpenFails = FALSE;
        Notify(&GUID_IO_VOLUME_LOCK);
        Notify(&GUID_IO_VOLUME_UNLOCK);
        CheckOpen(FALSE, "after a later lock of the volume");
        _exit(HostCheckFailures != 0);
    }
    HOST_CHECK(Child > 0 && waitpid(Child, &Exit, 0) == Child && WIFEXITED(Exit) && WEXITSTATUS(Exit) == 0);

    Notify(&GUID_IO_VOLUME_LOCK);
    HOST_CHECK(!KdpReleaseCrashDumpFile());
    Notify(&GUID_IO_VOLUME_UNLOCK);
    CheckOpen(FALSE, "after the paging file took over");
    return HOST_CHECK_DONE();
}
