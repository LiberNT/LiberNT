@ fastcall -arch=i386 ExAcquireFastMutex(ptr) ntoskrnl.ExiAcquireFastMutex
@ fastcall -arch=i386 ExReleaseFastMutex(ptr) ntoskrnl.ExiReleaseFastMutex
@ fastcall -arch=i386 ExTryToAcquireFastMutex(ptr) ntoskrnl.ExiTryToAcquireFastMutex
@ stdcall -arch=win64 ExAcquireFastMutex(ptr) ntoskrnl.ExAcquireFastMutex
@ stdcall -arch=win64 ExReleaseFastMutex(ptr) ntoskrnl.ExReleaseFastMutex
@ stdcall -arch=win64 ExTryToAcquireFastMutex(ptr) ntoskrnl.ExTryToAcquireFastMutex
@ stdcall HalAcquireDisplayOwnership(ptr)
@ stdcall HalAdjustResourceList(ptr)
@ stdcall HalAllProcessorsStarted()
@ stdcall HalAllocateAdapterChannel(ptr ptr long ptr)
@ stdcall HalAllocateCommonBuffer(ptr long ptr long)
@ stdcall HalAllocateCrashDumpRegisters(ptr ptr)
@ stdcall -version=0x0601+ HalAllocateHardwareCounters(ptr long ptr ptr)
@ stdcall -version=0x0601+ HalFreeHardwareCounters(ptr)
@ stdcall -version=0x0601+ HalEnumerateEnvironmentVariablesEx(long ptr ptr)
@ stdcall -version=0x0601+ HalSetEnvironmentVariableEx(ptr ptr ptr long long)
@ stdcall -version=0x0601+ HalQueryEnvironmentVariableInfoEx(long ptr ptr ptr)
@ stdcall -version=0x0601+ HalBugCheckSystem(ptr ptr)
@ stdcall HalAssignSlotResources(ptr ptr ptr ptr long long long ptr)
@ stdcall -arch=i386,win64 HalBeginSystemInterrupt(long long ptr)
@ stdcall HalCalibratePerformanceCounter(ptr long long)
;@ stdcall -arch=x86_64 HalCallBios()
@ fastcall HalClearSoftwareInterrupt(long)
@ stdcall -version=0x0601+ HalDisableInterrupt(ptr)
@ stdcall HalDisableSystemInterrupt(long long)
@ stdcall HalDisplayString(str)
@ stdcall -version=0x0601+ HalEnableInterrupt(ptr)
@ stdcall HalEnableSystemInterrupt(long long long)
@ stdcall -arch=i386,win64 HalEndSystemInterrupt(long long)
@ stdcall HalFlushCommonBuffer(long long long long long)
@ stdcall HalFreeCommonBuffer(ptr long long long ptr long)
@ stdcall HalGetAdapter(ptr ptr)
@ stdcall HalGetBusData(long long long ptr long)
@ stdcall HalGetBusDataByOffset(long long long ptr long long)
@ stdcall -version=0x0601+ HalGetEnvironmentVariableEx(ptr ptr ptr ptr ptr)
@ stdcall -version=0x0601+ HalGetInterruptTargetInformation(ptr)
@ stdcall HalGetEnvironmentVariable(str long str)
@ stdcall HalGetInterruptVector(long long long long ptr ptr)
@ stdcall -version=0x0601+ HalGetVectorInput(long ptr ptr ptr ptr)
@ stdcall -version=0x0601+ HalGetMemoryCachingRequirements(int64 long ptr)
@ stdcall -version=0x0601+ HalGetMessageRoutingInfo(ptr)
@ stdcall -version=0x0601+ HalGetProcessorIdByNtNumber(long ptr)
;@ stdcall -arch=x86_64 HalHandleMcheck()
@ stdcall -arch=i386,x86_64 HalHandleNMI(ptr)
@ stdcall HalInitSystem(long ptr)
@ stdcall -arch=x86_64 HalInitializeBios(long ptr)
@ stdcall HalInitializeProcessor(long ptr)
;@ stdcall -arch=x86_64 HalIsHyperThreadingEnabled()
@ stdcall HalMakeBeep(long)
@ stdcall HalProcessorIdle()
@ stdcall HalQueryDisplayParameters(ptr ptr ptr ptr)
@ stdcall -arch=riscv64,ppc,loongarch64 HalQueryPciMsiSupport(long long ptr ptr ptr ptr ptr)
@ stdcall -arch=i386,x86_64,riscv64,ppc,loongarch64 HalQueryPciRoutedInterrupt(long long long long long ptr)
@ stdcall HalQueryRealTimeClock(ptr)
@ stdcall HalReadDmaCounter(ptr)
@ stdcall HalReportResourceUsage()
@ stdcall -arch=!arm64 HalRequestIpi(long)
@ fastcall HalRequestSoftwareInterrupt(long)
@ stdcall HalReturnToFirmware(long)
@ stdcall -arch=x86_64 HalpRequestIpi(long int64)
@ stdcall -arch=x86_64 HalpSendNMI(long int64)
@ stdcall -arch=x86_64 HalpSendSoftwareInterrupt(long int64 long)
@ stdcall -arch=x86_64 HalSendNMI(int64)
@ stdcall -arch=win64 HalSendSoftwareInterrupt(int64 long)
@ stdcall HalSetBusData(long long long ptr long)
@ stdcall HalSetBusDataByOffset(long long long ptr long long)
@ stdcall HalSetDisplayParameters(long long)
@ stdcall HalSetEnvironmentVariable(str str)
@ stdcall HalSetProfileInterval(long)
@ stdcall HalSetRealTimeClock(ptr)
@ stdcall HalSetTimeIncrement(long)
@ stdcall HalStartNextProcessor(ptr ptr)
@ stdcall HalStartProfileInterrupt(long)
@ stdcall HalStopProfileInterrupt(long)
@ fastcall HalSystemVectorDispatchEntry(long long long)
@ stdcall HalTranslateBusAddress(long long long long ptr ptr)
@ stdcall -version=0x0601+ HalConvertDeviceIdtToIrql(long)
@ stdcall HalpConfigurePciRootBridge(ptr)
@ stdcall HalpAcpiQueryFaults(ptr long ptr)
@ stdcall HalpRegisterPciRouteQuery(ptr)
@ stdcall HalpSetPciRoutingMap(ptr long)
@ stdcall HalpRecordPciMaxGsi(ptr)
@ stdcall HalpSetAcpiInterruptShape(long long long)
@ stdcall -arch=i386,win64 HalpKdReadPciConfig(long long ptr long long)
@ stdcall -arch=win64 HalpGetInterruptTargetInformation(ptr)
@ stdcall HalpGetMessageRoutingInfo(ptr)
@ stdcall -arch=i386,x86_64 IoAssignDriveLetters(ptr str ptr ptr) HalpAssignDriveLetters
@ stdcall IoFlushAdapterBuffers(ptr ptr ptr ptr long long)
@ stdcall IoFreeAdapterChannel(ptr)
@ stdcall IoFreeMapRegisters(ptr ptr long)
@ stdcall IoMapTransfer(ptr ptr ptr ptr ptr long)
@ stdcall -arch=i386,x86_64 IoReadPartitionTable(ptr long long ptr) HalpReadPartitionTable
@ stdcall -arch=i386,x86_64 IoSetPartitionInformation(ptr long long long) HalpSetPartitionInformation
@ stdcall -arch=i386,x86_64 IoWritePartitionTable(ptr long long long ptr) HalpWritePartitionTable
@ extern -constant KdComPortInUse ntoskrnl.KdComPortInUse
@ fastcall -arch=i386 KeAcquireInStackQueuedSpinLock(ptr ptr)
@ fastcall -arch=i386 KeAcquireInStackQueuedSpinLockRaiseToSynch(ptr ptr)
@ fastcall -arch=i386 KeAcquireQueuedSpinLock(ptr)
@ fastcall -arch=i386 KeAcquireQueuedSpinLockRaiseToSynch(ptr)
@ stdcall -arch=i386 KeAcquireSpinLock(ptr ptr)
@ fastcall -arch=i386 KeAcquireSpinLockRaiseToSynch(ptr)
@ stdcall -arch=win64 KeAcquireInStackQueuedSpinLock(ptr ptr) ntoskrnl.KeAcquireInStackQueuedSpinLock
@ stdcall -arch=win64 KeAcquireInStackQueuedSpinLockRaiseToSynch(ptr ptr) ntoskrnl.KeAcquireInStackQueuedSpinLockRaiseToSynch
@ stdcall -arch=win64 KeAcquireQueuedSpinLock(ptr) ntoskrnl.KeAcquireQueuedSpinLock
@ stdcall -arch=win64 KeAcquireQueuedSpinLockRaiseToSynch(ptr) ntoskrnl.KeAcquireQueuedSpinLockRaiseToSynch
@ stdcall -arch=x86_64 KeAcquireSpinLock(ptr ptr)
@ stdcall -arch=win64 KeAcquireSpinLockRaiseToSynch(ptr) ntoskrnl.KeAcquireSpinLockRaiseToSynch
@ stdcall KeFlushWriteBuffer()
@ stdcall -arch=i386 KeGetCurrentIrql()
@ stdcall -arch=x86_64 KeGetCurrentIrql()
@ stdcall -arch=riscv64 KeGetCurrentIrql() ntoskrnl.KeGetCurrentIrql
@ stdcall -arch=i386 KeLowerIrql(long)
@ stdcall -arch=win64 KeLowerIrql(long) ntoskrnl.KeLowerIrql
@ stdcall KeQueryPerformanceCounter(ptr)
@ stdcall -arch=i386 KeRaiseIrql(long ptr)
@ stdcall -arch=x86_64 KeRaiseIrql(long ptr)
@ stdcall -arch=i386 KeRaiseIrqlToDpcLevel()
@ stdcall -arch=win64 KeRaiseIrqlToDpcLevel() ntoskrnl.KeRaiseIrqlToDpcLevel
@ stdcall -arch=i386 KeRaiseIrqlToSynchLevel()
@ stdcall -arch=x86_64 KeRaiseIrqlToSynchLevel()
@ fastcall -arch=i386 KeReleaseInStackQueuedSpinLock(ptr)
@ fastcall -arch=i386 KeReleaseQueuedSpinLock(ptr long)
@ stdcall -arch=i386 KeReleaseSpinLock(ptr long)
@ stdcall -arch=win64 KeReleaseInStackQueuedSpinLock(ptr) ntoskrnl.KeReleaseInStackQueuedSpinLock
@ stdcall -arch=win64 KeReleaseQueuedSpinLock(ptr long) ntoskrnl.KeReleaseQueuedSpinLock
@ stdcall -arch=win64 KeReleaseSpinLock(ptr long) ntoskrnl.KeReleaseSpinLock
@ stdcall KeStallExecutionProcessor(long)
@ fastcall -arch=i386 KeTryToAcquireQueuedSpinLock(long ptr)
@ fastcall -arch=i386 KeTryToAcquireQueuedSpinLockRaiseToSynch(long ptr)
@ stdcall -arch=win64 KeTryToAcquireQueuedSpinLock(long ptr) ntoskrnl.KeTryToAcquireQueuedSpinLock
@ stdcall -arch=win64 KeTryToAcquireQueuedSpinLockRaiseToSynch(long ptr) ntoskrnl.KeTryToAcquireQueuedSpinLockRaiseToSynch
@ fastcall -arch=i386 KfAcquireSpinLock(ptr)
@ fastcall -arch=i386 KfLowerIrql(long)
@ fastcall -arch=i386 KfRaiseIrql(long)
@ fastcall -arch=i386 KfReleaseSpinLock(ptr long)
@ stdcall -arch=x86_64 KfAcquireSpinLock(ptr)
@ stdcall -arch=x86_64 KfLowerIrql(long)
@ stdcall -arch=riscv64 KfLowerIrql(long) ntoskrnl.KfLowerIrql
@ stdcall -arch=win64 KfRaiseIrql(long) ntoskrnl.KfRaiseIrql
@ stdcall -arch=x86_64 KfReleaseSpinLock(ptr long)
@ stdcall READ_PORT_BUFFER_UCHAR(ptr ptr long)
@ stdcall READ_PORT_BUFFER_ULONG(ptr ptr long)
@ stdcall READ_PORT_BUFFER_USHORT(ptr ptr long)
@ stdcall READ_PORT_UCHAR(ptr)
@ stdcall READ_PORT_ULONG(ptr)
@ stdcall READ_PORT_USHORT(ptr)
@ stdcall WRITE_PORT_BUFFER_UCHAR(ptr ptr long)
@ stdcall WRITE_PORT_BUFFER_ULONG(ptr ptr long)
@ stdcall WRITE_PORT_BUFFER_USHORT(ptr ptr long)
@ stdcall WRITE_PORT_UCHAR(ptr long)
@ stdcall WRITE_PORT_ULONG(ptr long)
@ stdcall WRITE_PORT_USHORT(ptr long)
@ stdcall -version=0x0502 -arch=x86_64 x86BiosAllocateBuffer(ptr ptr ptr)
@ stdcall -version=0x0600+ -arch=i386,x86_64 x86BiosAllocateBuffer(ptr ptr ptr)
@ stdcall -version=0x0502 -arch=x86_64 x86BiosCall(long ptr)
@ stdcall -version=0x0600+ -arch=i386,x86_64 x86BiosCall(long ptr)
@ stdcall -version=0x0502 -arch=x86_64 x86BiosFreeBuffer(long long)
@ stdcall -version=0x0600+ -arch=i386,x86_64 x86BiosFreeBuffer(long long)
@ stdcall -version=0x0502 -arch=x86_64 x86BiosReadMemory(long long ptr long)
@ stdcall -version=0x0600+ -arch=i386,x86_64 x86BiosReadMemory(long long ptr long)
@ stdcall -version=0x0502 -arch=x86_64 x86BiosWriteMemory(long long ptr long)
@ stdcall -version=0x0600+ -arch=i386,x86_64 x86BiosWriteMemory(long long ptr long)

; ARM64 HAL exports

; Win11 hal.dll ABI export-table parity (name-set match with Win11 ARM64 hal.dll).
; In Win11 these names are FORWARDERS to ntoskrnl (HAL merged into the kernel
; since Win10). ReactOS ntoskrnl exports none of them, so they are provided as
; local stubs (kernstubs.c; HalDma*CrashDumpRegistersEx in common sysinfo_stubs.c)
; and exported here by bare name. Pure ABI-completeness exports: none are invoked
; on the ARM64 boot path, so they are boot-neutral.
@ stdcall -arch=i386,riscv64,x86_64,loongarch64 HalQueryMaximumProcessorCount()
@ stdcall -arch=i386,riscv64,x86_64,loongarch64 HalIsHyperThreadingEnabled()
@ extern -constant KdHvComPortInUse ntoskrnl.KdHvComPortInUse

; Internal kernel entry points needed by early ARM64 HAL code.


; ReactOS-private kernel/HAL bridge on RISC-V.
@ stdcall -arch=riscv64 HalpRiscvClockInterrupt(ptr)
@ stdcall -arch=riscv64 HalpRiscvProfileInterrupt(ptr)
@ stdcall -arch=riscv64 HalpRiscvSuspendClockTick()
@ stdcall -arch=riscv64 HalpRiscvResumeClockTick()
@ stdcall -arch=riscv64 HalpRiscvQuerySuspendedClockTicks(long)
@ stdcall -arch=riscv64 HalpRiscvClaimPlicInterrupt()
@ stdcall -arch=riscv64 HalpRiscvCompletePlicInterrupt(long)
@ stdcall -arch=riscv64 HalpRiscvQueryProcessorHartId(long ptr)
@ stdcall -arch=riscv64 HalpRiscvAbandonProcessor(long)
@ stdcall -arch=riscv64 HalpRiscvRemoteFence(long ptr long long)
@ stdcall -arch=loongarch64 HalpLa64ClockInterrupt(ptr)
@ stdcall -arch=loongarch64 HalpLa64SuspendClockTick()
@ stdcall -arch=loongarch64 HalpLa64ResumeClockTick()
@ stdcall -arch=loongarch64 HalpLa64ClaimInterrupt()
@ stdcall -arch=loongarch64 HalpLa64CompleteInterrupt(long)
@ stdcall -arch=loongarch64 HalpLa64IpiSend(long)
@ stdcall -arch=loongarch64 HalpLa64IpiAcknowledge()
@ stdcall -arch=loongarch64 HalpLa64QueryProcessorId(long)
@ stdcall -arch=loongarch64 HalpLa64QueryCoreSet(long)
@ stdcall -arch=ppc HalpPpcClockInterrupt(ptr)
@ stdcall -arch=ppc HalpPpcParkClock()
@ stdcall -arch=ppc HalpPpcClaimInterrupt()
@ stdcall -arch=ppc HalpPpcCompleteInterrupt(long)
@ stdcall -arch=ppc HalpPpcDeferExternal()
@ stdcall -arch=ppc HalpPpcRestoreExternal()
@ stub -arch=x86_64 HalAcpiGetTableEx
@ stdcall -arch=i386,x86_64 HalDmaAllocateCrashDumpRegistersEx(ptr long long ptr ptr)
@ stdcall -arch=i386,x86_64 HalDmaFreeCrashDumpRegistersEx(ptr long)
@ stub -arch=x86_64 HalEnumerateProcessors
@ stub -arch=x86_64 HalHandleMcheck
@ stub -arch=x86_64 HalInitializeOnResume
@ stub -arch=x86_64 HalPerformEndOfInterrupt
@ stub -arch=x86_64 HalRegisterDynamicProcessor
@ stub -arch=x86_64 HalRegisterErrataCallbacks
@ stub -arch=x86_64 HalRequestClockInterrupt
@ stub -arch=x86_64 HalRequestDeferredRecoveryServiceInterrupt
@ stub -arch=x86_64 HalRequestIpiSpecifyVector
@ stub -arch=x86_64 HalStartDynamicProcessor
@ stub -arch=x86_64 HalWheaUpdateCmciPolicy
@ stdcall -arch=loongarch64 HalpLa64QuerySuspendedClockTicks(long)
