/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     StorAHCI brings its ports up on timer callbacks instead of waiting in the adapter start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define DISABLE_INLINE_REGISTER_ACCESS
#define StorPortReadRegisterUlong StorAhciTestReadRegisterUlong
#define StorPortWriteRegisterUlong StorAhciTestWriteRegisterUlong
#define StorPortStallExecution StorAhciTestStallExecution
#define StorPortNotification StorAhciTestNotification
#define StorPortExtendedFunction StorAhciTestExtendedFunction
#define StorPortGetBusData StorAhciTestGetBusData
#define StorPortGetDeviceBase StorAhciTestGetDeviceBase
#define StorPortGetPhysicalAddress StorAhciTestGetPhysicalAddress
#define StorPortGetScatterGatherList StorAhciTestGetScatterGatherList
#define StorPortGetUncachedExtension StorAhciTestGetUncachedExtension
#define StorPortCompleteRequest StorAhciTestCompleteRequest
#define StorPortInitialize StorAhciTestInitialize
#define DriverEntry StorAhciTestDriverEntry
#include "../../../../drivers/storage/port/storahci/storahci.c"

#define TEST_PORTS 6
#define TEST_PRESENT_PORTS ((1u << 0) | (1u << 5))
#define TEST_NO_COMM_PORTS (1u << 3)
#define TEST_ABAR_SIZE (AHCI_PORT_REGISTERS_OFFSET + TEST_PORTS * AHCI_PORT_REGISTERS_SIZE)
#define TEST_TIMERS AHCI_MAX_PORTS

typedef struct _TEST_PORT_MODEL
{
    ULONG Registers[AHCI_PORT_REGISTERS_SIZE / sizeof(ULONG)];
    ULONG ComResets;
} TEST_PORT_MODEL;

typedef struct _TEST_TIMER
{
    BOOLEAN Allocated;
    BOOLEAN Armed;
    PHW_TIMER_EX Callback;
    PVOID Context;
    ULONGLONG Value;
} TEST_TIMER;

static AHCI_ADAPTER TestAdapter;
static ULONG TestAbar[TEST_ABAR_SIZE / sizeof(ULONG)];
static TEST_PORT_MODEL TestPorts[TEST_PORTS];
static TEST_TIMER TestTimers[TEST_TIMERS];
static PVOID TestDma;
static PHW_PASSIVE_INITIALIZE_ROUTINE TestPassiveRoutine;
static ULONG TestStalled;
static ULONG TestLargestStall;
static LONG TestLockDepth;
static ULONG TestRequestsWhileLocked;
static PSCSI_REQUEST_BLOCK TestCompletedSrb;
static UCHAR TestCompletedStatus;
static ULONG TestEmptyPortsDoneRound;

static
BOOLEAN
TestPortPresent(
    _In_ ULONG Index)
{
    return (TEST_PRESENT_PORTS & (1u << Index)) != 0;
}

static
BOOLEAN
TestPortNoComm(
    _In_ ULONG Index)
{
    return (TEST_NO_COMM_PORTS & (1u << Index)) != 0;
}

static
VOID
TestSetIdentifyString(
    _Out_writes_(Words) PUSHORT Identify,
    _In_ PCSTR String,
    _In_ ULONG Words)
{
    CHAR Padded[ATA_ID_MODEL_WORDS * 2];
    ULONG Length = (ULONG)strlen(String);
    ULONG i;

    ASSERT(Words * 2 <= sizeof(Padded));
    ASSERT(Length <= Words * 2);
    RtlFillMemory(Padded, sizeof(Padded), ' ');
    RtlCopyMemory(Padded, String, Length);
    for (i = 0; i < Words; i++)
        Identify[i] = (USHORT)(((UCHAR)Padded[i * 2] << 8) | (UCHAR)Padded[i * 2 + 1]);
}

static
VOID
TestExecuteCommand(
    _In_ ULONG Index)
{
    PAHCI_PORT Port = &TestAdapter.Ports[Index];
    UCHAR Command = Port->CommandTable->CommandFis[2];

    if (!TestPortPresent(Index) || Command != ATA_CMD_IDENTIFY_DEVICE)
        return;

    RtlZeroMemory(Port->Identify, AHCI_IDENTIFY_SIZE);
    TestSetIdentifyString(&Port->Identify[ATA_ID_SERIAL], "SN0001", ATA_ID_SERIAL_WORDS);
    TestSetIdentifyString(&Port->Identify[ATA_ID_FIRMWARE], "1.0", ATA_ID_FIRMWARE_WORDS);
    TestSetIdentifyString(&Port->Identify[ATA_ID_MODEL], "LIBERNT TEST DISK", ATA_ID_MODEL_WORDS);
    Port->Identify[ATA_ID_CAPABILITIES] = ATA_ID_CAPABILITIES_DMA;
    Port->Identify[ATA_ID_COMMAND_SET_ENABLED_2] = ATA_ID_COMMAND_SET_2_LBA48;
    Port->Identify[ATA_ID_LBA48_SECTORS] = 0x8000;
}

static
ULONG
TestReadRegister(
    _In_ ULONG Offset)
{
    TEST_PORT_MODEL *Model;
    ULONG Index, Register, Value;

    if (Offset < AHCI_PORT_REGISTERS_OFFSET)
    {
        switch (Offset)
        {
            case AHCI_HBA_CAP:
                return (TEST_PORTS - 1) | AHCI_CAP_SSS | AHCI_CAP_SCLO | AHCI_CAP_S64A;
            case AHCI_HBA_PI:
                return (1u << TEST_PORTS) - 1;
            case AHCI_HBA_IS:
            case AHCI_HBA_CAP2:
            case AHCI_HBA_BOHC:
                return 0;
            default:
                return TestAbar[Offset / sizeof(ULONG)];
        }
    }

    Index = (Offset - AHCI_PORT_REGISTERS_OFFSET) / AHCI_PORT_REGISTERS_SIZE;
    Register = (Offset - AHCI_PORT_REGISTERS_OFFSET) % AHCI_PORT_REGISTERS_SIZE;
    Model = &TestPorts[Index];
    switch (Register)
    {
        case AHCI_PX_CMD:
            Value = Model->Registers[Register / sizeof(ULONG)];
            if (Value & AHCI_PX_CMD_ST)
                Value |= AHCI_PX_CMD_CR;
            if (Value & AHCI_PX_CMD_FRE)
                Value |= AHCI_PX_CMD_FR;
            return Value;
        case AHCI_PX_SSTS:
            return TestPortPresent(Index) ? 0x113 : (TestPortNoComm(Index) ? 0x1 : 0);
        case AHCI_PX_TFD:
            return TestPortPresent(Index) ? 0x50 : 0x7F;
        case AHCI_PX_SIG:
            return TestPortPresent(Index) ? AHCI_SIG_ATA : MAXULONG;
        case AHCI_PX_IS:
        case AHCI_PX_SERR:
        case AHCI_PX_CI:
        case AHCI_PX_SACT:
            return 0;
        default:
            return Model->Registers[Register / sizeof(ULONG)];
    }
}

static
VOID
TestWriteRegister(
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    TEST_PORT_MODEL *Model;
    ULONG Index, Register;

    if (Offset < AHCI_PORT_REGISTERS_OFFSET)
    {
        TestAbar[Offset / sizeof(ULONG)] = Value;
        return;
    }

    Index = (Offset - AHCI_PORT_REGISTERS_OFFSET) / AHCI_PORT_REGISTERS_SIZE;
    Register = (Offset - AHCI_PORT_REGISTERS_OFFSET) % AHCI_PORT_REGISTERS_SIZE;
    Model = &TestPorts[Index];
    switch (Register)
    {
        case AHCI_PX_CMD:
            Model->Registers[Register / sizeof(ULONG)] = Value & ~(AHCI_PX_CMD_CR | AHCI_PX_CMD_FR);
            break;
        case AHCI_PX_SCTL:
            if ((Value & AHCI_PX_SCTL_DET_MASK) == AHCI_PX_SCTL_DET_COMRESET)
                Model->ComResets++;
            Model->Registers[Register / sizeof(ULONG)] = Value;
            break;
        case AHCI_PX_CI:
            if (Value & 1)
                TestExecuteCommand(Index);
            break;
        default:
            Model->Registers[Register / sizeof(ULONG)] = Value;
            break;
    }
}

ULONG
NTAPI
StorAhciTestReadRegisterUlong(
    _In_ PVOID HwDeviceExtension,
    _In_ PULONG Register)
{
    ULONG_PTR Offset = (ULONG_PTR)Register - (ULONG_PTR)TestAbar;

    ok_eq_pointer(HwDeviceExtension, &TestAdapter);
    ok(Offset < TEST_ABAR_SIZE, "read outside the ABAR at offset %Iu\n", Offset);
    return Offset < TEST_ABAR_SIZE ? TestReadRegister((ULONG)Offset) : MAXULONG;
}

VOID
NTAPI
StorAhciTestWriteRegisterUlong(
    _In_ PVOID HwDeviceExtension,
    _In_ PULONG Register,
    _In_ ULONG Value)
{
    ULONG_PTR Offset = (ULONG_PTR)Register - (ULONG_PTR)TestAbar;

    ok_eq_pointer(HwDeviceExtension, &TestAdapter);
    ok(Offset < TEST_ABAR_SIZE, "write outside the ABAR at offset %Iu\n", Offset);
    if (Offset < TEST_ABAR_SIZE)
        TestWriteRegister((ULONG)Offset, Value);
}

VOID
NTAPI
StorAhciTestStallExecution(
    _In_ ULONG Delay)
{
    TestStalled += Delay;
    if (Delay > TestLargestStall)
        TestLargestStall = Delay;
}

VOID
StorAhciTestNotification(
    _In_ SCSI_NOTIFICATION_TYPE NotificationType,
    _In_ PVOID HwDeviceExtension,
    ...)
{
    va_list Arguments;

    ok_eq_pointer(HwDeviceExtension, &TestAdapter);
    va_start(Arguments, HwDeviceExtension);
    switch (NotificationType)
    {
        case EnablePassiveInitialization:
        {
            PHW_PASSIVE_INITIALIZE_ROUTINE Routine = va_arg(Arguments, PHW_PASSIVE_INITIALIZE_ROUTINE);
            PLONG Result = va_arg(Arguments, PLONG);

            TestPassiveRoutine = Routine;
            *Result = TRUE;
            break;
        }

        case AcquireSpinLock:
        {
            STOR_SPINLOCK Lock = va_arg(Arguments, STOR_SPINLOCK);
            PVOID Context = va_arg(Arguments, PVOID);
            PSTOR_LOCK_HANDLE Handle = va_arg(Arguments, PSTOR_LOCK_HANDLE);

            UNREFERENCED_PARAMETER(Context);
            ok_eq_int(Lock, InterruptLock);
            ok_eq_long(TestLockDepth, 0);
            TestLockDepth++;
            Handle->Lock = Lock;
            break;
        }

        case ReleaseSpinLock:
        {
            PSTOR_LOCK_HANDLE Handle = va_arg(Arguments, PSTOR_LOCK_HANDLE);

            ok_eq_int(Handle->Lock, InterruptLock);
            ok_eq_long(TestLockDepth, 1);
            TestLockDepth--;
            break;
        }

        case RequestComplete:
            TestCompletedSrb = va_arg(Arguments, PSCSI_REQUEST_BLOCK);
            TestCompletedStatus = TestCompletedSrb->SrbStatus;
            break;

        default:
            break;
    }
    va_end(Arguments);
}

ULONG
StorAhciTestExtendedFunction(
    _In_ STORPORT_FUNCTION_CODE FunctionCode,
    _In_ PVOID HwDeviceExtension,
    ...)
{
    va_list Arguments;
    ULONG Status = STOR_STATUS_NOT_IMPLEMENTED;
    ULONG i;

    ok_eq_pointer(HwDeviceExtension, &TestAdapter);
    va_start(Arguments, HwDeviceExtension);
    switch (FunctionCode)
    {
        case ExtFunctionInitializeTimer:
        {
            PVOID *Handle = va_arg(Arguments, PVOID *);

            *Handle = NULL;
            Status = STOR_STATUS_INSUFFICIENT_RESOURCES;
            for (i = 0; i < TEST_TIMERS; i++)
            {
                if (!TestTimers[i].Allocated)
                {
                    TestTimers[i].Allocated = TRUE;
                    *Handle = &TestTimers[i];
                    Status = STOR_STATUS_SUCCESS;
                    break;
                }
            }
            break;
        }

        case ExtFunctionRequestTimer:
        {
            TEST_TIMER *Timer = va_arg(Arguments, TEST_TIMER *);
            PHW_TIMER_EX Callback = va_arg(Arguments, PHW_TIMER_EX);
            PVOID Context = va_arg(Arguments, PVOID);
            ULONGLONG Value = va_arg(Arguments, ULONGLONG);

            if (TestLockDepth != 0)
                TestRequestsWhileLocked++;
            ok(Timer >= &TestTimers[0] && Timer < &TestTimers[TEST_TIMERS] && Timer->Allocated,
               "request for an unknown timer %p\n", Timer);
            Timer->Callback = Callback;
            Timer->Context = Context;
            Timer->Value = Value;
            Timer->Armed = Value != 0;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        case ExtFunctionFreeTimer:
        {
            TEST_TIMER *Timer = va_arg(Arguments, TEST_TIMER *);

            Timer->Allocated = FALSE;
            Timer->Armed = FALSE;
            Status = STOR_STATUS_SUCCESS;
            break;
        }

        default:
            break;
    }
    va_end(Arguments);
    return Status;
}

ULONG
NTAPI
StorAhciTestGetBusData(
    _In_ PVOID DeviceExtension,
    _In_ ULONG BusDataType,
    _In_ ULONG SystemIoBusNumber,
    _In_ ULONG SlotNumber,
    _Out_ PVOID Buffer,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    UNREFERENCED_PARAMETER(BusDataType);
    UNREFERENCED_PARAMETER(SystemIoBusNumber);
    UNREFERENCED_PARAMETER(SlotNumber);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Length);
    return 0;
}

PVOID
NTAPI
StorAhciTestGetDeviceBase(
    _In_ PVOID HwDeviceExtension,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG SystemIoBusNumber,
    _In_ STOR_PHYSICAL_ADDRESS IoAddress,
    _In_ ULONG NumberOfBytes,
    _In_ BOOLEAN InIoSpace)
{
    UNREFERENCED_PARAMETER(HwDeviceExtension);
    UNREFERENCED_PARAMETER(BusType);
    UNREFERENCED_PARAMETER(SystemIoBusNumber);
    UNREFERENCED_PARAMETER(IoAddress);
    ok(NumberOfBytes >= TEST_ABAR_SIZE, "ABAR mapping of %lu bytes\n", NumberOfBytes);
    ok(!InIoSpace, "ABAR mapped in I/O space\n");
    return TestAbar;
}

STOR_PHYSICAL_ADDRESS
NTAPI
StorAhciTestGetPhysicalAddress(
    _In_ PVOID HwDeviceExtension,
    _In_opt_ PSCSI_REQUEST_BLOCK Srb,
    _In_ PVOID VirtualAddress,
    _Out_ ULONG *Length)
{
    STOR_PHYSICAL_ADDRESS Address;

    UNREFERENCED_PARAMETER(HwDeviceExtension);
    UNREFERENCED_PARAMETER(Srb);
    Address.QuadPart = (LONGLONG)(ULONG_PTR)VirtualAddress;
    *Length = MAXULONG;
    return Address;
}

PSTOR_SCATTER_GATHER_LIST
NTAPI
StorAhciTestGetScatterGatherList(
    _In_ PVOID HwDeviceExtension,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UNREFERENCED_PARAMETER(HwDeviceExtension);
    UNREFERENCED_PARAMETER(Srb);
    return NULL;
}

PVOID
NTAPI
StorAhciTestGetUncachedExtension(
    _In_ PVOID HwDeviceExtension,
    _In_ PPORT_CONFIGURATION_INFORMATION ConfigInfo,
    _In_ ULONG NumberOfBytes)
{
    UNREFERENCED_PARAMETER(HwDeviceExtension);
    UNREFERENCED_PARAMETER(ConfigInfo);
    TestDma = ExAllocatePoolWithTag(NonPagedPool, NumberOfBytes + AHCI_COMMAND_LIST_SIZE, 'tAhS');
    if (TestDma == NULL)
        return NULL;
    return (PVOID)ROUND_UP((ULONG_PTR)TestDma, AHCI_COMMAND_LIST_SIZE);
}

VOID
NTAPI
StorAhciTestCompleteRequest(
    _In_ PVOID HwDeviceExtension,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun,
    _In_ UCHAR SrbStatus)
{
    UNREFERENCED_PARAMETER(HwDeviceExtension);
    UNREFERENCED_PARAMETER(PathId);
    UNREFERENCED_PARAMETER(TargetId);
    UNREFERENCED_PARAMETER(Lun);
    UNREFERENCED_PARAMETER(SrbStatus);
}

ULONG
NTAPI
StorAhciTestInitialize(
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ struct _HW_INITIALIZATION_DATA *HwInitializationData,
    _In_opt_ PVOID HwContext)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(HwInitializationData);
    UNREFERENCED_PARAMETER(HwContext);
    return STATUS_NOT_IMPLEMENTED;
}

static
UCHAR
TestInquiry(
    _In_ UCHAR PathId)
{
    SCSI_REQUEST_BLOCK Srb;
    UCHAR Data[INQUIRYDATABUFFERSIZE];

    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(Data, sizeof(Data));
    Srb.Length = sizeof(Srb);
    Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb.PathId = PathId;
    Srb.CdbLength = 6;
    Srb.Cdb[0] = SCSIOP_INQUIRY;
    Srb.Cdb[4] = sizeof(Data);
    Srb.DataBuffer = Data;
    Srb.DataTransferLength = sizeof(Data);
    Srb.SrbFlags = SRB_FLAGS_DATA_IN;

    TestCompletedSrb = NULL;
    TestCompletedStatus = SRB_STATUS_PENDING;
    ok(AhciHwStartIo(&TestAdapter, &Srb), "HwStartIo refused an INQUIRY for port %u\n", PathId);
    ok(TestCompletedSrb == &Srb, "the INQUIRY for port %u was not completed\n", PathId);
    ok_eq_long(TestLockDepth, 0);
    return SRB_STATUS(TestCompletedStatus);
}

static
ULONG
TestArmedTimers(VOID)
{
    ULONG Count = 0;
    ULONG i;

    for (i = 0; i < TEST_TIMERS; i++)
    {
        if (TestTimers[i].Armed)
            Count++;
    }
    return Count;
}

static
ULONG
TestRunTimers(VOID)
{
    BOOLEAN Due[TEST_TIMERS];
    ULONG Rounds = 0;
    ULONG i;

    while (TestArmedTimers() != 0 && Rounds < 1000)
    {
        Rounds++;
        for (i = 0; i < TEST_TIMERS; i++)
        {
            Due[i] = TestTimers[i].Armed;
            if (Due[i])
                ok_eq_ulonglong(TestTimers[i].Value, 10000ULL);
            TestTimers[i].Armed = FALSE;
        }
        for (i = 0; i < TEST_TIMERS; i++)
        {
            if (!Due[i])
                continue;
            TestLargestStall = 0;
            TestTimers[i].Callback(&TestAdapter, TestTimers[i].Context);
            ok(TestLargestStall <= 1000, "a timer callback stalled %lu microseconds\n", TestLargestStall);
            ok_eq_long(TestLockDepth, 0);
        }
        if (TestEmptyPortsDoneRound == 0)
        {
            BOOLEAN Done = TRUE;

            for (i = 0; i < TEST_PORTS; i++)
            {
                if (!TestPortPresent(i) && !TestPortNoComm(i) && TestAdapter.Ports[i].StartState != AhciStartIdle)
                    Done = FALSE;
            }
            if (Done)
                TestEmptyPortsDoneRound = Rounds;
        }
    }
    return Rounds;
}

static
VOID
TestStartAdapter(VOID)
{
    ULONG Rounds;
    ULONG i;

    /* The adapter start hands the port bring-up to timer callbacks and waits for no link */
    TestStalled = 0;
    ok(AhciHwInitialize(&TestAdapter), "HwInitialize failed\n");
    ok(TestPassiveRoutine != NULL, "HwInitialize did not ask for passive initialization\n");
    if (TestPassiveRoutine != NULL)
        ok(TestPassiveRoutine(&TestAdapter), "the passive initialization failed\n");
    ok_eq_ulong(TestStalled, 0);
    ok_eq_long(TestLockDepth, 0);
    ok_eq_ulong(TestArmedTimers(), TEST_PORTS - 2);
    for (i = 0; i < TEST_PORTS; i++)
        ok_eq_ulong(TestPorts[i].ComResets, 0);

    /* Disks that answer at once are usable, and a port still starting has its requests requeued */
    ok_eq_hex(TestInquiry(0), SRB_STATUS_SUCCESS);
    ok_eq_hex(TestInquiry(5), SRB_STATUS_SUCCESS);
    for (i = 1; i < 5; i++)
        ok_eq_hex(TestInquiry((UCHAR)i), SRB_STATUS_BUSY);

    /* An empty port is given 30 ms without a reset; one whose phy sees a device without talking to it gets a COMRESET and 100 ms more */
    Rounds = TestRunTimers();
    ok_eq_ulong(Rounds, AHCI_START_LINK_TICKS + AHCI_START_RESET_TICKS);
    ok_eq_ulong(TestEmptyPortsDoneRound, AHCI_START_LINK_TICKS);
    ok_eq_ulong(TestArmedTimers(), 0);
    ok_eq_ulong(TestRequestsWhileLocked, 0);
    for (i = 0; i < TEST_PORTS; i++)
    {
        ok_eq_ulong(TestPorts[i].ComResets, TestPortNoComm(i) ? 1 : 0);
        ok_eq_int(TestAdapter.Ports[i].DeviceType, TestPortPresent(i) ? AhciDeviceAta : AhciDeviceNone);
    }
    ok_eq_str(TestAdapter.Ports[0].Model, "LIBERNT TEST DISK");
    ok_eq_ulonglong(TestAdapter.Ports[5].SectorCount, 0x8000ULL);

    ok_eq_hex(TestInquiry(0), SRB_STATUS_SUCCESS);
    for (i = 1; i < 5; i++)
        ok_eq_hex(TestInquiry((UCHAR)i), SRB_STATUS_SELECTION_TIMEOUT);

    /* Interrupts are on for the adapter and for each port that has a device */
    ok(TestAbar[AHCI_HBA_GHC / sizeof(ULONG)] & AHCI_GHC_IE, "adapter interrupts are off\n");
    for (i = 0; i < TEST_PORTS; i++)
        ok_eq_hex(TestPorts[i].Registers[AHCI_PX_IE / sizeof(ULONG)], TestPortPresent(i) ? AHCI_PX_IE_DEFAULT : 0);
}

START_TEST(StorAhciPortStart)
{
    PORT_CONFIGURATION_INFORMATION ConfigInfo;
    ACCESS_RANGE Range;
    BOOLEAN Reserved3;

    RtlZeroMemory(&TestAdapter, sizeof(TestAdapter));
    RtlZeroMemory(TestAbar, sizeof(TestAbar));
    RtlZeroMemory(TestPorts, sizeof(TestPorts));
    RtlZeroMemory(TestTimers, sizeof(TestTimers));
    TestPassiveRoutine = NULL;
    TestLockDepth = 0;
    TestRequestsWhileLocked = 0;
    TestEmptyPortsDoneRound = 0;

    RtlZeroMemory(&ConfigInfo, sizeof(ConfigInfo));
    RtlZeroMemory(&Range, sizeof(Range));
    Range.RangeStart.QuadPart = 0xFEB00000;
    Range.RangeLength = TEST_ABAR_SIZE;
    Range.RangeInMemory = TRUE;
    ConfigInfo.Length = sizeof(ConfigInfo);
    ConfigInfo.AdapterInterfaceType = Internal;
    ConfigInfo.NumberOfAccessRanges = 1;
    ConfigInfo.AccessRanges = (ACCESS_RANGE (*)[])&Range;
    ConfigInfo.Dma64BitAddresses = SCSI_DMA64_SYSTEM_SUPPORTED;

    ok_eq_ulong(AhciHwFindAdapter(&TestAdapter, NULL, NULL, NULL, &ConfigInfo, &Reserved3), SP_RETURN_FOUND);
    ok_eq_hex(TestAdapter.PortsImplemented, (1u << TEST_PORTS) - 1);
    if (TestDma != NULL && TestAdapter.PortsImplemented == (1u << TEST_PORTS) - 1)
        TestStartAdapter();
    else
        skip(FALSE, "The adapter was not found\n");

    if (TestDma != NULL)
    {
        ExFreePoolWithTag(TestDma, 'tAhS');
        TestDma = NULL;
    }
}
