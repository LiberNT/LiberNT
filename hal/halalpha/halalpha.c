#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/halfuncs.h>
#include <reactos/alpha/boot.h>

#define TSUNAMI_PCI0_IO_BASE 0xfffffd01fc000000ULL
#define COM1_BASE 0x3f8u

static volatile UCHAR *HalpIoPort(ULONG_PTR Port)
{
    return (volatile UCHAR *)(TSUNAMI_PCI0_IO_BASE + Port);
}

static VOID HalpComPutChar(UCHAR Ch)
{
    ULONG Spin;
    for (Spin = 0; Spin < 0x10000u; ++Spin)
    {
        if (*HalpIoPort(COM1_BASE + 5) & 0x20u)
            break;
    }
    *HalpIoPort(COM1_BASE) = Ch;
    __asm__ __volatile__("mb" ::: "memory");
}

UCHAR NTAPI READ_PORT_UCHAR(PUCHAR Port)
{
    UCHAR Value = *HalpIoPort((ULONG_PTR)Port);
    __asm__ __volatile__("mb" ::: "memory");
    return Value;
}

USHORT NTAPI READ_PORT_USHORT(PUSHORT Port)
{
    USHORT Value = *(volatile USHORT *)HalpIoPort((ULONG_PTR)Port);
    __asm__ __volatile__("mb" ::: "memory");
    return Value;
}

ULONG NTAPI READ_PORT_ULONG(PULONG Port)
{
    ULONG Value = *(volatile ULONG *)HalpIoPort((ULONG_PTR)Port);
    __asm__ __volatile__("mb" ::: "memory");
    return Value;
}

VOID NTAPI READ_PORT_BUFFER_UCHAR(PUCHAR Port, PUCHAR Buffer, ULONG Count)
{
    while (Count--) *Buffer++ = READ_PORT_UCHAR(Port);
}

VOID NTAPI READ_PORT_BUFFER_USHORT(PUSHORT Port, PUSHORT Buffer, ULONG Count)
{
    while (Count--) *Buffer++ = READ_PORT_USHORT(Port);
}

VOID NTAPI READ_PORT_BUFFER_ULONG(PULONG Port, PULONG Buffer, ULONG Count)
{
    while (Count--) *Buffer++ = READ_PORT_ULONG(Port);
}

VOID NTAPI WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    *HalpIoPort((ULONG_PTR)Port) = Value;
    __asm__ __volatile__("mb" ::: "memory");
}

VOID NTAPI WRITE_PORT_USHORT(PUSHORT Port, USHORT Value)
{
    *(volatile USHORT *)HalpIoPort((ULONG_PTR)Port) = Value;
    __asm__ __volatile__("mb" ::: "memory");
}

VOID NTAPI WRITE_PORT_ULONG(PULONG Port, ULONG Value)
{
    *(volatile ULONG *)HalpIoPort((ULONG_PTR)Port) = Value;
    __asm__ __volatile__("mb" ::: "memory");
}

VOID NTAPI WRITE_PORT_BUFFER_UCHAR(PUCHAR Port, PUCHAR Buffer, ULONG Count)
{
    while (Count--) WRITE_PORT_UCHAR(Port, *Buffer++);
}

VOID NTAPI WRITE_PORT_BUFFER_USHORT(PUSHORT Port, PUSHORT Buffer, ULONG Count)
{
    while (Count--) WRITE_PORT_USHORT(Port, *Buffer++);
}

VOID NTAPI WRITE_PORT_BUFFER_ULONG(PULONG Port, PULONG Buffer, ULONG Count)
{
    while (Count--) WRITE_PORT_ULONG(Port, *Buffer++);
}

VOID NTAPI KeFlushWriteBuffer(VOID)
{
    __asm__ __volatile__("mb" ::: "memory");
}

static volatile unsigned __int64 HalpQpcTotal = 1;
static volatile ULONG HalpCpu0LastRpcc = 0;
static volatile ULONG HalpCpu0RpccInit = 0;

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Value;
    unsigned __int64 Total;
    register unsigned __int64 Cpu __asm__("$0");
    __asm__ __volatile__("call_pal 0x3c" : "=r"(Cpu));
    if (Cpu == 0)
    {
        unsigned __int64 Cycles;
        ULONG Now32, Prev32, Delta;
        __asm__ __volatile__("rpcc %0" : "=r"(Cycles));
        Now32 = (ULONG)(Cycles & 0xffffffffULL);
        if (!__atomic_exchange_n(&HalpCpu0RpccInit, 1, __ATOMIC_ACQ_REL))
        {
            __atomic_store_n(&HalpCpu0LastRpcc, Now32, __ATOMIC_RELEASE);
            Total = __atomic_load_n(&HalpQpcTotal, __ATOMIC_ACQUIRE);
        }
        else
        {
            Prev32 = __atomic_exchange_n(&HalpCpu0LastRpcc, Now32, __ATOMIC_ACQ_REL);
            Delta = Now32 - Prev32;
            if (Delta == 0)
                Delta = 1;
            else if (Delta > 0x40000000u)
                Delta = 1;
            Total = __atomic_add_fetch(&HalpQpcTotal, (unsigned __int64)Delta, __ATOMIC_ACQ_REL);
        }
    }
    else
    {
        Total = __atomic_add_fetch(&HalpQpcTotal, 1ULL, __ATOMIC_ACQ_REL);
    }
    Value.QuadPart = (LONGLONG)Total;
    if (PerformanceFrequency)
        PerformanceFrequency->QuadPart = 667000000LL;
    return Value;
}

VOID NTAPI KeStallExecutionProcessor(ULONG MicroSeconds)
{
    volatile ULONG Count = MicroSeconds * 64u;
    while (Count--)
        __asm__ __volatile__("" ::: "memory");
}

VOID NTAPI HalDisplayString(PCCH String)
{
    if (!String) return;
    while (*String)
    {
        if (*String == '\n')
            HalpComPutChar('\r');
        HalpComPutChar((UCHAR)*String++);
    }
}

static ULONG64 HalpHwrpbVa = 0;
static ULONG HalpProcessorCount = 1;
static ULONG HalpNextCpu = 1;

static ULONG64 HalpRead64(ULONG64 Addr)
{
    return *(volatile ULONG64 *)(ULONG_PTR)Addr;
}

static VOID HalpWrite64(ULONG64 Addr, ULONG64 Val)
{
    *(volatile ULONG64 *)(ULONG_PTR)Addr = Val;
}

#define TYPHOON_PCI_MEM_PA    0x0000080000000000ULL
#define TYPHOON_PCI_MEM_KSEG  0xfffffd0000000000ULL
#define TYPHOON_PCHIP0_KSEG   0xfffffd0180000000ULL
#define TYPHOON_CCHIP0_KSEG   0xfffffd01a0000000ULL
#define TYPHOON_PCI_IO_KSEG   0xfffffd01fc000000ULL
#define TYPHOON_PCI_CONF_KSEG 0xfffffd01fe000000ULL
#define TYPHOON_CCHIP_DIM0    0x0200ULL
#define TYPHOON_CCHIP_DIR0    0x0280ULL
#define TYPHOON_PCHIP_WSBA0   0x0000ULL
#define TYPHOON_PCHIP_WSM0    0x0100ULL
#define TYPHOON_PCHIP_TBA0    0x0200ULL
#define TYPHOON_ISA_CASCADE   55u

static ULONG64 HalpDim0Mask = 0;

static UCHAR HalpReadIo8(ULONG Port)
{
    volatile UCHAR *IoBase = (volatile UCHAR *)(ULONG_PTR)TYPHOON_PCI_IO_KSEG;
    __asm__ __volatile__("mb" ::: "memory");
    return IoBase[Port];
}

static VOID HalpWriteIo8(ULONG Port, UCHAR Val)
{
    volatile UCHAR *IoBase = (volatile UCHAR *)(ULONG_PTR)TYPHOON_PCI_IO_KSEG;
    IoBase[Port] = Val;
    __asm__ __volatile__("mb" ::: "memory");
}

static UCHAR HalpReadCmos(UCHAR Reg)
{
    HalpWriteIo8(0x70, Reg);
    return HalpReadIo8(0x71);
}

static VOID HalpWriteCmos(UCHAR Reg, UCHAR Val)
{
    HalpWriteIo8(0x70, Reg);
    HalpWriteIo8(0x71, Val);
}

static VOID HalpEnableRtcClock(VOID)
{
    UCHAR RegB;
    HalpWriteCmos(0x0A, 0x2A);
    RegB = HalpReadCmos(0x0B);
    HalpWriteCmos(0x0B, (UCHAR)(RegB | 0x40));
    (void)HalpReadCmos(0x0C);
}

static VOID HalpInitTyphoon(VOID)
{
    /* Direct-mapped 2 GB DMA window: PCI 0x80000000..0xffffffff -> RAM PA 0x0..0x7fffffff */
    HalpWrite64(TYPHOON_PCHIP0_KSEG + TYPHOON_PCHIP_WSBA0, 0x80000001ULL);
    HalpWrite64(TYPHOON_PCHIP0_KSEG + TYPHOON_PCHIP_WSM0,  0x7ff00000ULL);
    HalpWrite64(TYPHOON_PCHIP0_KSEG + TYPHOON_PCHIP_TBA0,  0x00000000ULL);
    /* Mask all device IRQs on CPU 0 until drivers enable them */
    HalpDim0Mask = 0;
    HalpWrite64(TYPHOON_CCHIP0_KSEG + TYPHOON_CCHIP_DIM0, HalpDim0Mask);
    __asm__ __volatile__("mb" ::: "memory");
}

BOOLEAN NTAPI HalInitSystem(ULONG BootPhase, PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (BootPhase == 0 && LoaderBlock && LoaderBlock->u.Alpha.BootInfoVa)
    {
        const AlphaBootInfo *BootInfo = (const AlphaBootInfo *)(ULONG_PTR)LoaderBlock->u.Alpha.BootInfoVa;
        if (BootInfo->HwrpbVa)
            HalpHwrpbVa = BootInfo->HwrpbVa;
        if (BootInfo->ProcessorCount >= 1 && BootInfo->ProcessorCount <= 64)
            HalpProcessorCount = (ULONG)BootInfo->ProcessorCount;
        HalpNextCpu = 1;
        HalpInitTyphoon();
    }
    else if (BootPhase == 1)
    {
        HalpEnableRtcClock();
    }
    return TRUE;
}

VOID NTAPI HalInitializeProcessor(ULONG ProcessorNumber, PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    UNREFERENCED_PARAMETER(LoaderBlock);
}

BOOLEAN NTAPI HalAllProcessorsStarted(VOID)
{
    return TRUE;
}

VOID NTAPI HalReportResourceUsage(VOID)
{
}

VOID NTAPI HalReturnToFirmware(FIRMWARE_REENTRY Action)
{
    UNREFERENCED_PARAMETER(Action);
    for (;;)
        __asm__ __volatile__("call_pal 0" ::: "memory");
}

VOID NTAPI HalProcessorIdle(VOID)
{
    __asm__ __volatile__("mb" ::: "memory");
}

static UCHAR HalpBcdToBin(UCHAR Val)
{
    return (UCHAR)(((Val >> 4) * 10) + (Val & 0x0F));
}

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS TimeFields)
{
    UCHAR Sec, Min, Hour, Day, Month, Year, StatB;
    ULONG Spin;
    USHORT FullYear;

    if (!TimeFields) return FALSE;
    for (Spin = 0; Spin < 100000; ++Spin)
    {
        if ((HalpReadCmos(0x0A) & 0x80) == 0)
            break;
    }
    Sec = HalpReadCmos(0x00);
    Min = HalpReadCmos(0x02);
    Hour = HalpReadCmos(0x04);
    Day = HalpReadCmos(0x07);
    Month = HalpReadCmos(0x08);
    Year = HalpReadCmos(0x09);
    StatB = HalpReadCmos(0x0B);
    if ((StatB & 0x04) == 0)
    {
        Sec = HalpBcdToBin(Sec);
        Min = HalpBcdToBin(Min);
        Hour = HalpBcdToBin(Hour & 0x7F) | (Hour & 0x80);
        Day = HalpBcdToBin(Day);
        Month = HalpBcdToBin(Month);
        Year = HalpBcdToBin(Year);
    }
    if ((StatB & 0x02) == 0 && (Hour & 0x80))
    {
        Hour = (UCHAR)(((Hour & 0x7F) + 12) % 24);
    }
    FullYear = (Year < 80) ? (USHORT)(2000 + Year) : (USHORT)(1900 + Year);
    if (FullYear >= 2020 && FullYear <= 2099 &&
        Month >= 1 && Month <= 12 &&
        Day >= 1 && Day <= 31 &&
        Hour < 24 && Min < 60 && Sec < 60)
    {
        TimeFields->Year = FullYear;
        TimeFields->Month = Month;
        TimeFields->Day = Day;
        TimeFields->Hour = Hour;
        TimeFields->Minute = Min;
        TimeFields->Second = Sec;
        TimeFields->Milliseconds = 0;
        TimeFields->Weekday = 0;
        return TRUE;
    }
    TimeFields->Year = 2026;
    TimeFields->Month = 12;
    TimeFields->Day = 15;
    TimeFields->Hour = 12;
    TimeFields->Minute = 0;
    TimeFields->Second = 0;
    TimeFields->Milliseconds = 0;
    TimeFields->Weekday = 2;
    return TRUE;
}

BOOLEAN NTAPI HalSetRealTimeClock(PTIME_FIELDS TimeFields)
{
    UNREFERENCED_PARAMETER(TimeFields);
    return TRUE;
}

ULONG NTAPI HalSetTimeIncrement(ULONG Increment)
{
    return Increment ? Increment : 10000u;
}

NTSTATUS NTAPI HalpAcpiQueryFaults(PVOID Buffer, ULONG BufferLength, PULONG ReturnedLength)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(BufferLength);
    if (ReturnedLength) *ReturnedLength = 0;
    return STATUS_SUCCESS;
}

VOID NTAPI HalAcquireDisplayOwnership(PHAL_RESET_DISPLAY_PARAMETERS ResetDisplayParameters)
{
    UNREFERENCED_PARAMETER(ResetDisplayParameters);
}

VOID NTAPI HalQueryDisplayParameters(PULONG DispSizeX, PULONG DispSizeY, PULONG CursorPosX, PULONG CursorPosY)
{
    if (DispSizeX) *DispSizeX = 80;
    if (DispSizeY) *DispSizeY = 25;
    if (CursorPosX) *CursorPosX = 0;
    if (CursorPosY) *CursorPosY = 0;
}

VOID NTAPI HalSetDisplayParameters(ULONG CursorPositionX, ULONG CursorPositionY)
{
    UNREFERENCED_PARAMETER(CursorPositionX);
    UNREFERENCED_PARAMETER(CursorPositionY);
}

VOID FASTCALL HalRequestSoftwareInterrupt(KIRQL Request)
{
    UNREFERENCED_PARAMETER(Request);
}

VOID FASTCALL HalClearSoftwareInterrupt(KIRQL Request)
{
    UNREFERENCED_PARAMETER(Request);
}

VOID NTAPI HalSendSoftwareInterrupt(KAFFINITY TargetSet, KIRQL Irql)
{
    UNREFERENCED_PARAMETER(TargetSet);
    UNREFERENCED_PARAMETER(Irql);
}

VOID NTAPI HalRequestIpi(KAFFINITY TargetSet)
{
    ULONG Cpu;
    __asm__ __volatile__("mb" ::: "memory");
    for (Cpu = 0; Cpu < 64; ++Cpu)
    {
        if (TargetSet & (1ULL << Cpu))
        {
            register ULONG64 Target __asm__("$16") = Cpu;
            __asm__ __volatile__("call_pal 0x0d" : "+r"(Target) : : "memory");
        }
    }
}

BOOLEAN NTAPI HalBeginSystemInterrupt(KIRQL Irql, ULONG Vector, PKIRQL OldIrql)
{
    UNREFERENCED_PARAMETER(Irql);
    if (OldIrql) *OldIrql = 0;
    if (Vector == 1)
    {
        (void)HalpReadCmos(0x0C);
        return TRUE;
    }
    if (Vector >= 0x800)
    {
        ULONG Irq = (Vector - 0x800) >> 4;
        if (Irq < 16)
        {
            if (Irq >= 8)
                HalpWriteIo8(0xA0, 0x20);
            HalpWriteIo8(0x20, 0x20);
        }
        return TRUE;
    }
    return TRUE;
}

VOID NTAPI HalEndSystemInterrupt(KIRQL Irql, PKTRAP_FRAME TrapFrame)
{
    UNREFERENCED_PARAMETER(Irql);
    UNREFERENCED_PARAMETER(TrapFrame);
}

BOOLEAN NTAPI HalEnableSystemInterrupt(ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode)
{
    ULONG Irq;
    UNREFERENCED_PARAMETER(Irql);
    UNREFERENCED_PARAMETER(InterruptMode);
    Irq = (Vector >= 0x800) ? ((Vector - 0x800) >> 4) : Vector;
    if (Irq >= 80)
        return FALSE;
    if (Irq < 16)
    {
        UCHAR Mask;
        if (Irq < 8)
        {
            Mask = HalpReadIo8(0x21);
            HalpWriteIo8(0x21, (UCHAR)(Mask & ~(1u << Irq)));
        }
        else
        {
            Mask = HalpReadIo8(0xA1);
            HalpWriteIo8(0xA1, (UCHAR)(Mask & ~(1u << (Irq - 8))));
            Mask = HalpReadIo8(0x21);
            HalpWriteIo8(0x21, (UCHAR)(Mask & ~(1u << 2)));
        }
        HalpDim0Mask |= (1ULL << TYPHOON_ISA_CASCADE);
    }
    else
    {
        HalpDim0Mask |= (1ULL << (Irq - 16));
    }
    HalpWrite64(TYPHOON_CCHIP0_KSEG + TYPHOON_CCHIP_DIM0, HalpDim0Mask);
    __asm__ __volatile__("mb" ::: "memory");
    return TRUE;
}

VOID NTAPI HalDisableSystemInterrupt(ULONG Vector, KIRQL Irql)
{
    ULONG Irq;
    UNREFERENCED_PARAMETER(Irql);
    Irq = (Vector >= 0x800) ? ((Vector - 0x800) >> 4) : Vector;
    if (Irq >= 80)
        return;
    if (Irq < 16)
    {
        UCHAR Mask;
        if (Irq < 8)
        {
            Mask = HalpReadIo8(0x21);
            HalpWriteIo8(0x21, (UCHAR)(Mask | (1u << Irq)));
        }
        else
        {
            Mask = HalpReadIo8(0xA1);
            HalpWriteIo8(0xA1, (UCHAR)(Mask | (1u << (Irq - 8))));
        }
    }
    else
    {
        HalpDim0Mask &= ~(1ULL << (Irq - 16));
        HalpWrite64(TYPHOON_CCHIP0_KSEG + TYPHOON_CCHIP_DIM0, HalpDim0Mask);
        __asm__ __volatile__("mb" ::: "memory");
    }
}

BOOLEAN NTAPI HalMakeBeep(ULONG Frequency)
{
    UNREFERENCED_PARAMETER(Frequency);
    return FALSE;
}

ARC_STATUS NTAPI HalGetEnvironmentVariable(PCH Variable, USHORT Length, PCH Buffer)
{
    UNREFERENCED_PARAMETER(Variable);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Buffer);
    return ENOENT;
}

ARC_STATUS NTAPI HalSetEnvironmentVariable(PCH Name, PCH Value)
{
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Value);
    return EACCES;
}

NTSTATUS NTAPI HalGetEnvironmentVariableEx(PWSTR VariableName, LPCGUID VendorGuid, PVOID Value, PULONG ValueLength, PULONG Attributes)
{
    UNREFERENCED_PARAMETER(VariableName); UNREFERENCED_PARAMETER(VendorGuid);
    UNREFERENCED_PARAMETER(Value); UNREFERENCED_PARAMETER(ValueLength); UNREFERENCED_PARAMETER(Attributes);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI HalSetEnvironmentVariableEx(PWSTR VariableName, LPCGUID VendorGuid, PVOID Value, ULONG ValueLength, ULONG Attributes)
{
    UNREFERENCED_PARAMETER(VariableName); UNREFERENCED_PARAMETER(VendorGuid);
    UNREFERENCED_PARAMETER(Value); UNREFERENCED_PARAMETER(ValueLength); UNREFERENCED_PARAMETER(Attributes);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI HalEnumerateEnvironmentVariablesEx(ULONG InformationClass, PVOID Buffer, PULONG BufferLength)
{
    UNREFERENCED_PARAMETER(InformationClass); UNREFERENCED_PARAMETER(Buffer); UNREFERENCED_PARAMETER(BufferLength);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI HalQueryEnvironmentVariableInfoEx(ULONG Attributes, PULONGLONG MaximumVariableStorageSize, PULONGLONG RemainingVariableStorageSize, PULONGLONG MaximumVariableSize)
{
    UNREFERENCED_PARAMETER(Attributes); UNREFERENCED_PARAMETER(MaximumVariableStorageSize);
    UNREFERENCED_PARAMETER(RemainingVariableStorageSize); UNREFERENCED_PARAMETER(MaximumVariableSize);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI HalAdjustResourceList(PIO_RESOURCE_REQUIREMENTS_LIST *ResourceList)
{
    UNREFERENCED_PARAMETER(ResourceList);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI HalAllocateAdapterChannel(PADAPTER_OBJECT AdapterObject, PWAIT_CONTEXT_BLOCK Wcb, ULONG NumberOfMapRegisters, PDRIVER_CONTROL ExecutionRoutine)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Wcb);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters); UNREFERENCED_PARAMETER(ExecutionRoutine);
    return STATUS_NOT_SUPPORTED;
}

PVOID NTAPI HalAllocateCommonBuffer(PADAPTER_OBJECT AdapterObject, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress, BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress); UNREFERENCED_PARAMETER(CacheEnabled);
    return NULL;
}

PVOID NTAPI HalAllocateCrashDumpRegisters(PADAPTER_OBJECT AdapterObject, PULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(NumberOfMapRegisters);
    return NULL;
}

NTSTATUS NTAPI HalAllocateHardwareCounters(PGROUP_AFFINITY GroupAffinity, ULONG GroupCount, PPHYSICAL_COUNTER_RESOURCE_LIST ResourceList, PHANDLE CounterSetHandle)
{
    UNREFERENCED_PARAMETER(GroupAffinity); UNREFERENCED_PARAMETER(GroupCount);
    UNREFERENCED_PARAMETER(ResourceList); UNREFERENCED_PARAMETER(CounterSetHandle);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI HalFreeHardwareCounters(HANDLE CounterSetHandle)
{
    UNREFERENCED_PARAMETER(CounterSetHandle);
    return STATUS_NOT_SUPPORTED;
}

VOID NTAPI HalBugCheckSystem(struct _WHEA_ERROR_SOURCE_DESCRIPTOR *ErrorSource, struct _WHEA_ERROR_RECORD *ErrorRecord)
{
    UNREFERENCED_PARAMETER(ErrorSource); UNREFERENCED_PARAMETER(ErrorRecord);
}

NTSTATUS NTAPI HalAssignSlotResources(PUNICODE_STRING RegistryPath, PUNICODE_STRING DriverClassName, PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT DeviceObject, INTERFACE_TYPE BusType, ULONG BusNumber, ULONG SlotNumber, PCM_RESOURCE_LIST *AllocatedResources)
{
    UNREFERENCED_PARAMETER(RegistryPath); UNREFERENCED_PARAMETER(DriverClassName);
    UNREFERENCED_PARAMETER(DriverObject); UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(BusType); UNREFERENCED_PARAMETER(BusNumber); UNREFERENCED_PARAMETER(SlotNumber);
    if (AllocatedResources) *AllocatedResources = NULL;
    return STATUS_NOT_SUPPORTED;
}

VOID NTAPI HalCalibratePerformanceCounter(volatile PLONG Count, ULONGLONG NewCount)
{
    UNREFERENCED_PARAMETER(Count); UNREFERENCED_PARAMETER(NewCount);
}

NTSTATUS NTAPI HalDisableInterrupt(PVOID Parameter) { UNREFERENCED_PARAMETER(Parameter); return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI HalEnableInterrupt(PVOID Parameter) { UNREFERENCED_PARAMETER(Parameter); return STATUS_NOT_SUPPORTED; }
BOOLEAN NTAPI HalFlushCommonBuffer(PADAPTER_OBJECT AdapterObject, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress, BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress); UNREFERENCED_PARAMETER(VirtualAddress); UNREFERENCED_PARAMETER(CacheEnabled);
    return TRUE;
}
VOID NTAPI HalFreeCommonBuffer(PADAPTER_OBJECT AdapterObject, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress, BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress); UNREFERENCED_PARAMETER(VirtualAddress); UNREFERENCED_PARAMETER(CacheEnabled);
}
PADAPTER_OBJECT NTAPI HalGetAdapter(PDEVICE_DESCRIPTION DeviceDescription, PULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(DeviceDescription); UNREFERENCED_PARAMETER(NumberOfMapRegisters);
    return NULL;
}
static ULONG64 HalpPciConfigAddr(ULONG BusNumber, ULONG SlotNumber)
{
    PCI_SLOT_NUMBER Slot;
    Slot.u.AsULONG = SlotNumber;
    if (BusNumber != 0 || Slot.u.bits.DeviceNumber >= 32 || Slot.u.bits.FunctionNumber >= 8)
        return 0;
    return TYPHOON_PCI_CONF_KSEG |
           ((ULONG64)BusNumber << 16) |
           ((ULONG64)Slot.u.bits.DeviceNumber << 11) |
           ((ULONG64)Slot.u.bits.FunctionNumber << 8);
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ULONG64 Base;
    PUCHAR Dst = (PUCHAR)Buffer;
    ULONG Done = 0;
    USHORT Vendor;
    if (BusDataType != PCIConfiguration || !Buffer || Offset >= 256 || Length == 0)
        return 0;
    Base = HalpPciConfigAddr(BusNumber, SlotNumber);
    if (!Base)
        return 0;
    if (Offset + Length > 256)
        Length = 256 - Offset;
    __asm__ __volatile__("mb" ::: "memory");
    Vendor = *(volatile USHORT *)(ULONG_PTR)Base;
    if (Vendor == 0xffff)
    {
        if (Offset == 0 && Length >= 2)
        {
            Dst[0] = 0xff;
            Dst[1] = 0xff;
            return 2;
        }
        return 0;
    }
    while (Done < Length)
    {
        ULONG Cur = Offset + Done;
        ULONG Rem = Length - Done;
        if ((Cur & 3) == 0 && Rem >= 4)
        {
            ULONG V = *(volatile ULONG *)(ULONG_PTR)(Base + Cur);
            Dst[Done + 0] = (UCHAR)(V & 0xff);
            Dst[Done + 1] = (UCHAR)((V >> 8) & 0xff);
            Dst[Done + 2] = (UCHAR)((V >> 16) & 0xff);
            Dst[Done + 3] = (UCHAR)((V >> 24) & 0xff);
            Done += 4;
        }
        else if ((Cur & 1) == 0 && Rem >= 2)
        {
            USHORT V = *(volatile USHORT *)(ULONG_PTR)(Base + Cur);
            Dst[Done + 0] = (UCHAR)(V & 0xff);
            Dst[Done + 1] = (UCHAR)((V >> 8) & 0xff);
            Done += 2;
        }
        else
        {
            Dst[Done] = *(volatile UCHAR *)(ULONG_PTR)(Base + Cur);
            Done += 1;
        }
    }
    __asm__ __volatile__("mb" ::: "memory");
    return Done;
}
ULONG NTAPI HalGetBusData(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Length)
{
    return HalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}
ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ULONG64 Base;
    const UCHAR *Src = (const UCHAR *)Buffer;
    ULONG Done = 0;
    if (BusDataType != PCIConfiguration || !Buffer || Offset >= 256 || Length == 0)
        return 0;
    Base = HalpPciConfigAddr(BusNumber, SlotNumber);
    if (!Base)
        return 0;
    if (Offset + Length > 256)
        Length = 256 - Offset;
    while (Done < Length)
    {
        ULONG Cur = Offset + Done;
        ULONG Rem = Length - Done;
        if ((Cur & 3) == 0 && Rem >= 4)
        {
            ULONG V = (ULONG)Src[Done] |
                      ((ULONG)Src[Done + 1] << 8) |
                      ((ULONG)Src[Done + 2] << 16) |
                      ((ULONG)Src[Done + 3] << 24);
            *(volatile ULONG *)(ULONG_PTR)(Base + Cur) = V;
            Done += 4;
        }
        else if ((Cur & 1) == 0 && Rem >= 2)
        {
            USHORT V = (USHORT)Src[Done] | ((USHORT)Src[Done + 1] << 8);
            *(volatile USHORT *)(ULONG_PTR)(Base + Cur) = V;
            Done += 2;
        }
        else
        {
            *(volatile UCHAR *)(ULONG_PTR)(Base + Cur) = Src[Done];
            Done += 1;
        }
    }
    __asm__ __volatile__("mb" ::: "memory");
    return Done;
}
ULONG NTAPI HalSetBusData(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Length)
{
    return HalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}
NTSTATUS NTAPI HalGetInterruptTargetInformation(struct _HAL_INTERRUPT_TARGET_INFORMATION *TargetInformation) { UNREFERENCED_PARAMETER(TargetInformation); return STATUS_NOT_SUPPORTED; }
ULONG NTAPI HalGetInterruptVector(INTERFACE_TYPE InterfaceType, ULONG BusNumber, ULONG BusInterruptLevel, ULONG BusInterruptVector, PKIRQL Irql, PKAFFINITY Affinity)
{
    ULONG Irq;
    UNREFERENCED_PARAMETER(BusNumber);
    Irq = BusInterruptLevel ? BusInterruptLevel : BusInterruptVector;
    if (Irq >= 64)
        return 0;
    if (InterfaceType == PCIBus)
        Irq += 16;
    if (Irql) *Irql = 4;
    if (Affinity) *Affinity = 1;
    return 0x800 + (Irq << 4);
}
NTSTATUS NTAPI HalGetVectorInput(ULONG Vector, PVOID Input1, PVOID Input2, PVOID Input3, PVOID Input4)
{
    UNREFERENCED_PARAMETER(Vector); UNREFERENCED_PARAMETER(Input1); UNREFERENCED_PARAMETER(Input2);
    UNREFERENCED_PARAMETER(Input3); UNREFERENCED_PARAMETER(Input4);
    return STATUS_NOT_SUPPORTED;
}
NTSTATUS NTAPI HalGetMemoryCachingRequirements(PHYSICAL_ADDRESS BaseAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE *Requirements)
{
    UNREFERENCED_PARAMETER(BaseAddress); UNREFERENCED_PARAMETER(NumberOfBytes); UNREFERENCED_PARAMETER(Requirements);
    return STATUS_NOT_SUPPORTED;
}
NTSTATUS NTAPI HalGetMessageRoutingInfo(struct _HAL_MESSAGE_ROUTING_INFO *RoutingInfo) { UNREFERENCED_PARAMETER(RoutingInfo); return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI HalGetProcessorIdByNtNumber(ULONG NtNumber, PULONG ProcessorId)
{
    if (ProcessorId) *ProcessorId = NtNumber;
    return STATUS_SUCCESS;
}
ULONG NTAPI HalReadDmaCounter(PADAPTER_OBJECT AdapterObject) { UNREFERENCED_PARAMETER(AdapterObject); return 0; }
ULONG_PTR NTAPI HalSetProfileInterval(ULONG_PTR Interval) { return Interval; }
BOOLEAN NTAPI HalStartNextProcessor(PLOADER_PARAMETER_BLOCK LoaderBlock, PKPROCESSOR_STATE ProcessorState)
{
    ULONG Cpu;
    ULONG64 Hwrpb, SlotSize, SlotOff, PerCpu, RootPfn, Sum, Off, Flags;
    UNREFERENCED_PARAMETER(LoaderBlock);
    if (!ProcessorState || !HalpHwrpbVa)
        return FALSE;
    Cpu = HalpNextCpu;
    if (Cpu >= HalpProcessorCount || Cpu >= 64)
        return FALSE;

    Hwrpb = HalpHwrpbVa;
    HalpWrite64(Hwrpb + 256, ProcessorState->ContextFrame.Fir);
    HalpWrite64(Hwrpb + 264, ProcessorState->ContextFrame.IntT12 ? ProcessorState->ContextFrame.IntT12 : ProcessorState->ContextFrame.Fir);
    Sum = 0;
    for (Off = 0; Off < 288; Off += 8)
        Sum += HalpRead64(Hwrpb + Off);
    HalpWrite64(Hwrpb + 288, Sum);

    SlotSize = HalpRead64(Hwrpb + 152);
    SlotOff = HalpRead64(Hwrpb + 160);
    PerCpu = Hwrpb + SlotOff + (ULONG64)Cpu * SlotSize;
    for (Off = 0; Off < 64; Off += 8)
        HalpWrite64(PerCpu + Off, 0);

    RootPfn = (*(volatile ULONG64 *)(ULONG_PTR)0xfffffffffffffff8ULL) >> 32;
    HalpWrite64(PerCpu + 0, ProcessorState->ContextFrame.IntSp);
    HalpWrite64(PerCpu + 16, RootPfn);
    HalpWrite64(PerCpu + 40, 1);

    Flags = HalpRead64(PerCpu + 128);
    Flags = (Flags | 0x22ULL) & ~1ULL;
    HalpWrite64(PerCpu + 128, Flags);

    HalpWrite64(PerCpu + 296, 7);
    HalpWrite64(PerCpu + 304, 0x000a0d5452415453ULL);
    __asm__ __volatile__("mb" ::: "memory");
    HalpWrite64(Hwrpb + 296, 1ULL << Cpu);
    __asm__ __volatile__("mb" ::: "memory");

    HalpNextCpu = Cpu + 1;
    return TRUE;
}
VOID NTAPI HalStartProfileInterrupt(KPROFILE_SOURCE ProfileSource) { UNREFERENCED_PARAMETER(ProfileSource); }
VOID NTAPI HalStopProfileInterrupt(KPROFILE_SOURCE ProfileSource) { UNREFERENCED_PARAMETER(ProfileSource); }
BOOLEAN FASTCALL HalSystemVectorDispatchEntry(ULONG Vector, PKINTERRUPT_ROUTINE **FlatDispatch, PKINTERRUPT_ROUTINE *NoConnection)
{
    UNREFERENCED_PARAMETER(Vector); UNREFERENCED_PARAMETER(FlatDispatch); UNREFERENCED_PARAMETER(NoConnection);
    return FALSE;
}
BOOLEAN NTAPI HalTranslateBusAddress(INTERFACE_TYPE InterfaceType, ULONG BusNumber, PHYSICAL_ADDRESS BusAddress, PULONG AddressSpace, PPHYSICAL_ADDRESS TranslatedAddress)
{
    ULONG Space = AddressSpace ? *AddressSpace : 0;
    UNREFERENCED_PARAMETER(BusNumber);
    if (!TranslatedAddress)
        return FALSE;
    if (InterfaceType == PCIBus || InterfaceType == Isa)
    {
        if (Space == 1)
        {
            TranslatedAddress->QuadPart = (LONGLONG)(TYPHOON_PCI_IO_KSEG + ((ULONG64)BusAddress.QuadPart & 0x1ffffffULL));
            if (AddressSpace) *AddressSpace = 0;
            return TRUE;
        }
        TranslatedAddress->QuadPart = (LONGLONG)(TYPHOON_PCI_MEM_PA + ((ULONG64)BusAddress.QuadPart & 0xffffffffULL));
        return TRUE;
    }
    *TranslatedAddress = BusAddress;
    return TRUE;
}
KIRQL NTAPI HalConvertDeviceIdtToIrql(ULONG Vector) { UNREFERENCED_PARAMETER(Vector); return 4; }
NTSTATUS NTAPI HalpConfigurePciRootBridge(PVOID Context) { UNREFERENCED_PARAMETER(Context); return STATUS_NOT_SUPPORTED; }
VOID NTAPI HalpRegisterPciRouteQuery(PVOID Context) { UNREFERENCED_PARAMETER(Context); }
VOID NTAPI HalpSetPciRoutingMap(PVOID Map, ULONG Count) { UNREFERENCED_PARAMETER(Map); UNREFERENCED_PARAMETER(Count); }
VOID NTAPI HalpRecordPciMaxGsi(PVOID Context) { UNREFERENCED_PARAMETER(Context); }
VOID NTAPI HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR TriggerMode)
{
    UNREFERENCED_PARAMETER(Gsi);
    UNREFERENCED_PARAMETER(Polarity);
    UNREFERENCED_PARAMETER(TriggerMode);
}
ULONG NTAPI HalpKdReadPciConfig(ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalGetBusDataByOffset(PCIConfiguration, Bus, Slot, Buffer, Offset, Length);
}
NTSTATUS NTAPI HalpGetInterruptTargetInformation(PVOID TargetInformation) { UNREFERENCED_PARAMETER(TargetInformation); return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI HalpGetMessageRoutingInfo(PVOID RoutingInfo) { UNREFERENCED_PARAMETER(RoutingInfo); return STATUS_NOT_SUPPORTED; }
BOOLEAN NTAPI IoFlushAdapterBuffers(PADAPTER_OBJECT AdapterObject, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Mdl); UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(CurrentVa); UNREFERENCED_PARAMETER(Length); UNREFERENCED_PARAMETER(WriteToDevice);
    return TRUE;
}
VOID NTAPI IoFreeAdapterChannel(PADAPTER_OBJECT AdapterObject) { UNREFERENCED_PARAMETER(AdapterObject); }
VOID NTAPI IoFreeMapRegisters(PADAPTER_OBJECT AdapterObject, PVOID MapRegisterBase, ULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(MapRegisterBase); UNREFERENCED_PARAMETER(NumberOfMapRegisters);
}
PHYSICAL_ADDRESS NTAPI IoMapTransfer(PADAPTER_OBJECT AdapterObject, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, PULONG Length, BOOLEAN WriteToDevice)
{
    PHYSICAL_ADDRESS Zero = {{0}};
    UNREFERENCED_PARAMETER(AdapterObject); UNREFERENCED_PARAMETER(Mdl); UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(CurrentVa); UNREFERENCED_PARAMETER(Length); UNREFERENCED_PARAMETER(WriteToDevice);
    return Zero;
}
