/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test WHEA error sources, device driver error reports, record headers, notification registrations and miscellaneous kernel exports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static ULONG InitializedId;
static LONG Uninitialized;

static
NTSTATUS
NTAPI
TestInitialize(
    _In_ PVOID Context,
    _In_ ULONG ErrorSourceId)
{
    ok(Context == (PVOID)0x1234, "context %p\n", Context);
    InitializedId = ErrorSourceId;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
TestUninitialize(
    _In_ PVOID Context)
{
    ok(Context == (PVOID)0x1234, "context %p\n", Context);
    InterlockedIncrement(&Uninitialized);
}

static
NTSTATUS
NTAPI
TestFailInitialize(
    _In_ PVOID Context,
    _In_ ULONG ErrorSourceId)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(ErrorSourceId);
    return STATUS_DEVICE_NOT_READY;
}

static
BOOLEAN
NTAPI
TestOfflineNotify(
    _In_ PFN_NUMBER Page,
    _In_ BOOLEAN Poisoned,
    _In_ PVOID Context,
    _Out_ PNTSTATUS CallbackStatus)
{
    UNREFERENCED_PARAMETER(Page);
    UNREFERENCED_PARAMETER(Poisoned);
    UNREFERENCED_PARAMETER(Context);
    *CallbackStatus = STATUS_SUCCESS;
    return TRUE;
}

static
NTSTATUS
NTAPI
TestSelHandler(
    _In_ PVOID Context,
    _In_ PIPMI_OS_SEL_RECORD Record)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Record);
    return STATUS_SUCCESS;
}

static
VOID
TestRecordHeader(VOID)
{
    WHEA_ERROR_RECORD_HEADER First, Second;

    ok_eq_hex(WheaInitializeRecordHeader(&First), STATUS_SUCCESS);
    ok_eq_hex(WheaInitializeRecordHeader(&Second), STATUS_SUCCESS);
    ok_eq_hex(First.Signature, (ULONG)WHEA_ERROR_RECORD_SIGNATURE);
    ok_eq_hex(First.SignatureEnd, (ULONG)WHEA_ERROR_RECORD_SIGNATURE_END);
    ok_eq_hex(First.Revision.AsUSHORT, WHEA_ERROR_RECORD_REVISION);
    ok_eq_ulong(First.Length, 0UL);
    ok(Second.RecordId != First.RecordId, "record IDs repeat\n");
    ok(First.Timestamp.Month >= 1 && First.Timestamp.Month <= 12, "month %u\n", (unsigned int)First.Timestamp.Month);
}

static
VOID
TestDeviceDriverSource(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    WHEA_ERROR_SOURCE_CONFIGURATION_DEVICE_DRIVER Config;
    WHEA_DRIVER_BUFFER_SET Set1, Set2, Set3;
    WHEA_ERROR_HANDLE Handle;
    PERROR_SOURCE_INFO Info = NULL;
    ULONG Count = 0, Index;
    BOOLEAN Found = FALSE;
    GUID Section = { 0x11111111, 0x2222, 0x3333, { 4, 4, 4, 4, 4, 4, 4, 4 } };
    UCHAR Data[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    RtlZeroMemory(&Config, sizeof(Config));
    Config.Version = WHEA_DEVICE_DRIVER_CONFIG_V2;
    Config.Initialize = TestInitialize;
    Config.Uninitialize = TestUninitialize;
    Config.MaxSectionDataLength = 16;
    Config.MaxSectionsPerReport = 2;

    Config.Version = 7;
    ok_eq_hex(WheaAddErrorSourceDeviceDriver((PVOID)0x1234, &Config, 1), STATUS_INVALID_PARAMETER_2);
    Config.Version = WHEA_DEVICE_DRIVER_CONFIG_V2;
    Config.Initialize = TestFailInitialize;
    ok_eq_hex(WheaAddErrorSourceDeviceDriver((PVOID)0x1234, &Config, 1), STATUS_DEVICE_NOT_READY);
    Config.Initialize = TestInitialize;

    InitializedId = 0;
    Uninitialized = 0;
    ok_eq_hex(WheaAddErrorSourceDeviceDriver((PVOID)0x1234, &Config, 1), STATUS_SUCCESS);
    ok(InitializedId != 0, "Initialize was not called\n");
    ok_eq_int(WheaErrorSourceGetState(InitializedId), WheaErrSrcStateStarted);

    Handle = WheaCreateHwErrorReportDeviceDriver(InitializedId, DeviceObject);
    ok(Handle != (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID, "no report handle\n");
    if (Handle != (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID)
    {
        ok_eq_hex(WheaAddHwErrorReportSectionDeviceDriver(Handle, 17, &Set1), STATUS_INSUFFICIENT_RESOURCES);
        ok_eq_hex(WheaAddHwErrorReportSectionDeviceDriver(Handle, 16, &Set1), STATUS_SUCCESS);
        ok(Set1.Data != NULL && Set1.DataSize == 16 && Set1.SectionTypeGuid != NULL, "bad buffer set\n");
        ok_eq_hex(WheaAddHwErrorReportSectionDeviceDriver(Handle, 4, &Set2), STATUS_SUCCESS);
        ok_eq_hex(WheaAddHwErrorReportSectionDeviceDriver(Handle, 4, &Set3), STATUS_INSUFFICIENT_RESOURCES);
        ok_eq_hex(WheaHwErrorReportSetSectionNameDeviceDriver(&Set1, WHEA_GENERIC_ENTRY_TEXT_LEN + 1, (PUCHAR)"x"),
                  STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(WheaHwErrorReportSetSectionNameDeviceDriver(&Set1, 4, (PUCHAR)"Test"), STATUS_SUCCESS);
        ok(!strncmp((PCSTR)Set1.SectionFriendlyName, "Tes", 4), "section name after setting it: %.4s\n", Set1.SectionFriendlyName);
        ok_eq_hex(WheaHwErrorReportSetSeverityDeviceDriver(Handle, (WHEA_ERROR_SEVERITY)9), STATUS_SUCCESS);
        ok_eq_hex(WheaHwErrorReportSetSeverityDeviceDriver(Handle, WheaErrSevCorrected), STATUS_SUCCESS);
        ok_eq_hex(WheaHwErrorReportSubmitDeviceDriver(Handle), STATUS_SUCCESS);
    }
    Handle = WheaCreateHwErrorReportDeviceDriver(InitializedId, DeviceObject);
    if (Handle != (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID)
        ok_eq_hex(WheaHwErrorReportAbandonDeviceDriver(Handle), STATUS_SUCCESS);

    ok_eq_hex(WheaReportHwErrorDeviceDriver(InitializedId, DeviceObject, Data, sizeof(Data), &Section,
                                            WheaErrSevRecoverable, "Device"), STATUS_SUCCESS);
    ok_eq_hex(WheaReportHwErrorDeviceDriver(InitializedId, DeviceObject, Data, 64, &Section,
                                            WheaErrSevRecoverable, NULL), STATUS_INSUFFICIENT_RESOURCES);

    ok_eq_hex(WheaGetErrorSourceInfo(WheaErrSrcTypeDeviceDriver, &Count, &Info, 'tsTW'), STATUS_SUCCESS);
    for (Index = 0; Info != NULL && Index < Count; Index++)
    {
        if (Info[Index].ErrorSourceId == InitializedId)
        {
            Found = TRUE;
            ok_eq_ulong(Info[Index].ErrorCount, 2UL);
        }
    }
    ok(Found, "the source is not listed\n");
    if (Info != NULL)
        ExFreePoolWithTag(Info, 'tsTW');

    {
        typedef NTSTATUS (NTAPI *PREPORT_EX)(ULONG, PDEVICE_OBJECT, PUCHAR, ULONG, PUCHAR, ULONG, LPGUID, ULONG, WHEA_ERROR_SEVERITY, LPSTR);
        typedef PWHEA_ERROR_SOURCE_DESCRIPTOR (NTAPI *PGET_SOURCE)(ULONG);
        UNICODE_STRING ReportName = RTL_CONSTANT_STRING(L"WheaReportHwErrorDeviceDriverEx");
        UNICODE_STRING SourceName = RTL_CONSTANT_STRING(L"WheaGetErrorSource");
        PREPORT_EX pReportEx = MmGetSystemRoutineAddress(&ReportName);
        PGET_SOURCE pGetSource = MmGetSystemRoutineAddress(&SourceName);
        PWHEA_ERROR_SOURCE_DESCRIPTOR Descriptor;
        UCHAR Additional[4] = { 9, 8, 7, 6 };

        if (pReportEx)
        {
            ok_eq_hex(pReportEx(InitializedId, DeviceObject, Data, sizeof(Data), NULL, 0, &Section, 0,
                                WheaErrSevCorrected, "DeviceEx"), STATUS_SUCCESS);
            ok_eq_hex(pReportEx(InitializedId, DeviceObject, Data, sizeof(Data), NULL, 0, &Section, 0,
                                WheaErrSevCorrected, NULL), STATUS_SUCCESS);
            ok_eq_hex(pReportEx(InitializedId, DeviceObject, Data, 64, NULL, 0, &Section, 0,
                                WheaErrSevCorrected, NULL), STATUS_INSUFFICIENT_RESOURCES);
            ok_eq_hex(pReportEx(0x7FFFFF00, DeviceObject, Data, sizeof(Data), NULL, 0, &Section, 0,
                                WheaErrSevCorrected, NULL), STATUS_INSUFFICIENT_RESOURCES);
            ok_eq_hex(pReportEx(InitializedId, DeviceObject, Data, sizeof(Data), Additional, sizeof(Additional), &Section, 0,
                                WheaErrSevCorrected, NULL), STATUS_SUCCESS);
        }
        else
        {
            skip(FALSE, "WheaReportHwErrorDeviceDriverEx missing\n");
        }

        {
            typedef NTSTATUS (NTAPI *PREPORT_FATAL)(ULONG, PDEVICE_OBJECT, PUCHAR, ULONG, PUCHAR, ULONG, LPGUID, ULONG, ULONG_PTR, LPSTR, PVOID);
            UNICODE_STRING FatalName = RTL_CONSTANT_STRING(L"WheaReportFatalHwErrorDeviceDriverEx");
            PREPORT_FATAL pReportFatal = MmGetSystemRoutineAddress(&FatalName);

            if (pReportFatal)
                ok_eq_hex(pReportFatal(0x7FFFFF00, DeviceObject, Data, sizeof(Data), NULL, 0, &Section, 0, 0, NULL, NULL), STATUS_INSUFFICIENT_RESOURCES);
            else
                skip(FALSE, "WheaReportFatalHwErrorDeviceDriverEx missing\n");
        }

        if (pGetSource)
        {
            ok_eq_pointer(pGetSource(0x7FFFFF00), NULL);
            Descriptor = pGetSource(InitializedId);
            ok(Descriptor != NULL, "the source has no descriptor\n");
            if (Descriptor != NULL)
            {
                ok_eq_int(Descriptor->Type, WheaErrSrcTypeDeviceDriver);
                ok_eq_ulong(Descriptor->ErrorSourceId, InitializedId);
            }
        }
        else
        {
            skip(FALSE, "WheaGetErrorSource missing\n");
        }
    }

    ok_eq_hex(WheaRemoveErrorSourceDeviceDriver(InitializedId), STATUS_SUCCESS);
    ok_eq_long(Uninitialized, 1L);
    ok_eq_int(WheaErrorSourceGetState(InitializedId), WheaErrSrcStateRemoved);
    ok_eq_hex(WheaRemoveErrorSourceDeviceDriver(InitializedId), STATUS_SUCCESS);
}

static
VOID
TestRegistrations(VOID)
{
    WHEA_ERROR_SOURCE_CONFIGURATION Config;

    RtlZeroMemory(&Config, sizeof(Config));
    ok_eq_hex(WheaConfigureErrorSource(WheaErrSrcTypeMax, &Config), STATUS_INVALID_PARAMETER);
    ok_eq_hex(WheaConfigureErrorSource(WheaErrSrcTypeGeneric, &Config), STATUS_SUCCESS);
    ok_eq_hex(WheaUnconfigureErrorSource(WheaErrSrcTypeGeneric), STATUS_UNSUCCESSFUL);
    ok_eq_hex(WheaUnconfigureErrorSource(WheaErrSrcTypeGeneric), STATUS_UNSUCCESSFUL);

    {
        UNICODE_STRING RegisterName = RTL_CONSTANT_STRING(L"WheaRegisterInUsePageOfflineNotification");
        UNICODE_STRING UnregisterName = RTL_CONSTANT_STRING(L"WheaUnregisterInUsePageOfflineNotification");
        NTSTATUS (NTAPI *Register)(PFN_IN_USE_PAGE_OFFLINE_NOTIFY, PVOID);
        NTSTATUS (NTAPI *Unregister)(PFN_IN_USE_PAGE_OFFLINE_NOTIFY);

        Register = (NTSTATUS (NTAPI *)(PFN_IN_USE_PAGE_OFFLINE_NOTIFY, PVOID))MmGetSystemRoutineAddress(&RegisterName);
        Unregister = (NTSTATUS (NTAPI *)(PFN_IN_USE_PAGE_OFFLINE_NOTIFY))MmGetSystemRoutineAddress(&UnregisterName);
        if (Register != NULL && Unregister != NULL)
        {
            ok_eq_hex(Register(TestOfflineNotify, NULL), STATUS_SUCCESS);
            ok_eq_hex(Register(TestOfflineNotify, NULL), STATUS_OBJECT_NAME_COLLISION);
            ok_eq_hex(Unregister(TestOfflineNotify), STATUS_SUCCESS);
            ok_eq_hex(Unregister(TestOfflineNotify), STATUS_INVALID_PARAMETER);
        }
    }

    ok(!WheaIsLogSelHandlerInitialized(), "a SEL handler is already registered\n");
    ok(WheaHighIrqlLogSelEventHandlerRegister(TestSelHandler, NULL), "registration failed\n");
    ok(WheaIsLogSelHandlerInitialized(), "the SEL handler is not registered\n");
    ok(!WheaHighIrqlLogSelEventHandlerRegister(TestSelHandler, NULL), "a second handler was registered\n");
    WheaHighIrqlLogSelEventHandlerUnregister();
    ok(!WheaIsLogSelHandlerInitialized(), "the SEL handler survived unregistration\n");

    ok(!WheaIsCriticalState(), "the system is in a critical WHEA state\n");
    ok(!WheaSignalHandlerOverride(WheaErrSrcTypeGeneric, 0), "an unregistered override handled the signal\n");
    ok(WheaGetNotifyAllOfflinesPolicy(), "the notify-all-offlines policy is off\n");
}

static
VOID
TestMiscExports(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ReadTimeStampCounter");
    ULONG64 (NTAPI *ReadCounter)(VOID);
    SLIST_HEADER Head;
    SLIST_ENTRY Entries[3];
    HANDLE Transaction = (HANDLE)1;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset = { 0 };
    PVOID Base = NULL;
    SIZE_T Size = 0;
    MEM_EXTENDED_PARAMETER Extended = { 0 };

    ReadCounter = (ULONG64 (NTAPI *)(VOID))MmGetSystemRoutineAddress(&Name);
    if (ReadCounter != NULL)
    {
        ULONG64 First = ReadCounter(), Second = ReadCounter();
        ok(Second >= First, "the counter went backwards\n");
    }

    InitializeSListHead(&Head);
    Entries[0].Next = &Entries[1];
    Entries[1].Next = NULL;
    ok(InterlockedPushListSList(&Head, &Entries[0], &Entries[1], 2) == NULL, "the empty list had a first entry\n");
    ok_eq_uint(QueryDepthSList(&Head), 2);
    ok(InterlockedPopEntrySList(&Head) == &Entries[0], "wrong first entry\n");
    ok(InterlockedPopEntrySList(&Head) == &Entries[1], "wrong second entry\n");
    ok(InterlockedPopEntrySList(&Head) == NULL, "the list is not empty\n");

    ok_eq_hex(ZwCreateRegistryTransaction(&Transaction, TRANSACTION_ALL_ACCESS, NULL, 1), STATUS_INVALID_PARAMETER);
    trace("ZwCreateRegistryTransaction: %lx\n", ZwCreateRegistryTransaction(&Transaction, TRANSACTION_ALL_ACCESS, NULL, 0));
    ok_eq_hex(ZwMapViewOfSectionEx(NULL, ZwCurrentProcess(), &Base, &Offset, &Size, 0, PAGE_READONLY, &Extended, 1),
              STATUS_INVALID_HANDLE);
    ok_eq_hex(NtCopyFileChunk(NULL, NULL, NULL, &IoStatus, 0, &Offset, &Offset, NULL, NULL, 1), STATUS_ACCESS_VIOLATION);
    ok_eq_hex(NtCopyFileChunk(NULL, NULL, NULL, &IoStatus, 0, &Offset, &Offset, NULL, NULL, 0), STATUS_ACCESS_VIOLATION);

    trace("VslDeleteSecureSection(NULL): %lx\n", VslDeleteSecureSection(NULL));
}

/* Ends in the stop it tests, so it only runs when asked for by name */
START_TEST(WheaFatalReport)
{
    typedef NTSTATUS (NTAPI *PREPORT_FATAL)(ULONG, PDEVICE_OBJECT, PUCHAR, ULONG, PUCHAR, ULONG, LPGUID, ULONG, ULONG_PTR, LPSTR, PVOID);
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\LiberNTWheaFatalTest");
    UNICODE_STRING ReportName = RTL_CONSTANT_STRING(L"WheaReportFatalHwErrorDeviceDriverEx");
    PREPORT_FATAL pReportFatal = MmGetSystemRoutineAddress(&ReportName);
    WHEA_ERROR_SOURCE_CONFIGURATION_DEVICE_DRIVER Config;
    GUID Section = { 0x11111111, 0x2222, 0x3333, { 4, 4, 4, 4, 4, 4, 4, 4 } };
    UCHAR Data[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    PDEVICE_OBJECT DeviceObject = NULL;
    NTSTATUS Status;

    if (!pReportFatal)
    {
        skip(FALSE, "WheaReportFatalHwErrorDeviceDriverEx missing\n");
        return;
    }

    Status = IoCreateDevice(KmtDriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    RtlZeroMemory(&Config, sizeof(Config));
    Config.Version = WHEA_DEVICE_DRIVER_CONFIG_V2;
    Config.Initialize = TestInitialize;
    Config.Uninitialize = TestUninitialize;
    Config.MaxSectionDataLength = 16;
    Config.MaxSectionsPerReport = 2;
    InitializedId = 0;
    ok_eq_hex(WheaAddErrorSourceDeviceDriver((PVOID)0x1234, &Config, 1), STATUS_SUCCESS);

    pReportFatal(InitializedId, DeviceObject, Data, sizeof(Data), NULL, 0, &Section, 0, 0, "Fatal", NULL);
    ok(FALSE, "the system went on after a fatal hardware error report\n");
}

START_TEST(WheaApi)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\LiberNTWheaTest");
    PDEVICE_OBJECT DeviceObject = NULL;
    NTSTATUS Status;

    TestRecordHeader();
    Status = IoCreateDevice(KmtDriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        TestDeviceDriverSource(DeviceObject);
        IoDeleteDevice(DeviceObject);
    }
    TestRegistrations();
    TestMiscExports();
}
