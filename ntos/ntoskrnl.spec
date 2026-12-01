@ stdcall CcCanIWrite(ptr long long long)
@ stdcall CcCoherencyFlushAndPurgeCache(ptr ptr long ptr long)
@ stdcall CcCopyRead(ptr ptr long long ptr ptr)
@ stdcall -version=0x602+ CcCopyReadEx(ptr ptr long long ptr ptr ptr)
@ stdcall CcCopyWrite(ptr ptr long long ptr)
@ stdcall -version=0x602+ CcCopyWriteEx(ptr ptr long long ptr ptr)
@ stdcall CcCopyWriteWontFlush(ptr ptr long)
@ stdcall CcDeferWrite(ptr ptr ptr ptr long long)
@ stdcall CcFastCopyRead(ptr long long long ptr ptr)
@ stdcall CcFastCopyWrite(ptr long long ptr)
@ extern CcFastMdlReadWait
@ extern CcFastReadNotPossible
@ extern CcFastReadWait
@ stdcall CcFlushCache(ptr ptr long ptr)
@ stdcall CcGetDirtyPages(ptr ptr ptr ptr)
@ stdcall CcGetFileObjectFromBcb(ptr)
@ stdcall CcGetFileObjectFromSectionPtrs(ptr)
@ stdcall CcGetFileObjectFromSectionPtrsRef(ptr)
@ stdcall CcGetFlushedValidData(ptr long)
@ stdcall CcGetLsnForFileObject(ptr ptr)
@ stdcall CcInitializeCacheMap(ptr ptr long ptr ptr)
@ stdcall CcIsThereDirtyData(ptr)
@ stdcall CcMapData(ptr ptr long long ptr ptr)
@ stdcall CcMdlRead(ptr ptr long ptr ptr)
@ stdcall CcMdlReadComplete(ptr ptr)
@ stdcall CcMdlWriteAbort(ptr ptr)
@ stdcall CcMdlWriteComplete(ptr ptr ptr)
@ stdcall CcPinMappedData(ptr ptr long long ptr)
@ stdcall CcPinRead(ptr ptr long long ptr ptr)
@ stdcall CcPrepareMdlWrite(ptr ptr long ptr ptr)
@ stdcall CcPreparePinWrite(ptr ptr long long long ptr ptr)
@ stdcall CcPurgeCacheSection(ptr ptr long long)
@ stdcall CcRemapBcb(ptr)
@ stdcall CcRepinBcb(ptr)
@ stdcall CcScheduleReadAhead(ptr ptr long)
@ stdcall CcSetAdditionalCacheAttributes(ptr long long)
@ stdcall -version=0x602+ CcSetAdditionalCacheAttributesEx(ptr long)
@ stdcall CcSetBcbOwnerPointer(ptr ptr)
@ stdcall CcSetDirtyPageThreshold(ptr long)
@ stdcall CcSetDirtyPinnedData(ptr ptr)
@ stdcall CcSetFileSizes(ptr ptr)
@ stdcall CcSetLogHandleForFile(ptr ptr ptr)
@ stdcall CcSetReadAheadGranularity(ptr long)
@ stdcall CcUninitializeCacheMap(ptr ptr ptr)
@ stdcall CcUnpinData(ptr)
@ stdcall CcUnpinDataForThread(ptr ptr)
@ stdcall CcUnpinRepinnedBcb(ptr long ptr)
@ stdcall CcWaitForCurrentLazyWriterActivity()
@ stdcall CcZeroData(ptr ptr ptr long)
@ stdcall CmRegisterCallback(ptr ptr ptr)
@ stdcall CmUnRegisterCallback(long long)
@ stdcall DbgBreakPoint()
@ stdcall DbgBreakPointWithStatus(long)
@ stdcall DbgCommandString(ptr ptr)
@ stdcall DbgLoadImageSymbols(ptr ptr long)
@ varargs DbgPrint(str)
@ varargs DbgPrintEx(long long str)
@ varargs DbgPrintReturnControlC(str)
@ stdcall DbgPrompt(str ptr long)
@ stdcall DbgQueryDebugFilterState(long long)
@ stdcall DbgSetDebugFilterState(long long long)
@ stdcall -arch=win64,ppc ExAcquireFastMutex(ptr)
@ fastcall ExAcquireFastMutexUnsafe(ptr)
@ stdcall ExAcquireResourceExclusiveLite(ptr long)
@ stdcall ExAcquireResourceSharedLite(ptr long)
@ fastcall ExAcquireRundownProtection(ptr) ExfAcquireRundownProtection
@ fastcall ExAcquireRundownProtectionCacheAware(ptr) ExfAcquireRundownProtectionCacheAware
@ fastcall ExAcquireRundownProtectionCacheAwareEx(ptr long) ExfAcquireRundownProtectionCacheAwareEx
@ fastcall ExAcquireRundownProtectionEx(ptr long) ExfAcquireRundownProtectionEx
@ stdcall ExAcquireSharedStarveExclusive(ptr long)
@ stdcall ExAcquireSharedWaitForExclusive(ptr long)
@ stdcall ExAllocateCacheAwareRundownProtection(long long)
@ stdcall ExAllocateFromPagedLookasideList(ptr) ExiAllocateFromPagedLookasideList
@ stdcall ExAllocatePool(long long)
@ stdcall ExAllocatePoolWithQuota(long long)
@ stdcall ExAllocatePoolWithQuotaTag(long long long)
@ stdcall ExAllocatePoolWithTag(long long long)
@ stdcall ExAllocatePoolWithTagPriority(long long long long)
@ stdcall ExAcquireWin32RegistryRundown(ptr)
@ stdcall ExAdmitWin32ObjectUse(ptr ptr)
@ stdcall ExBindWin32Record(ptr ptr)
@ stdcall ExCheckWin32ObjectHolder(ptr ptr)
@ stdcall ExCheckWin32StationGate(ptr ptr)
@ stdcall ExDereferenceWin32Registry(ptr)
@ stdcall ExClearWin32Resource(ptr long)
@ stdcall ExConsumeWin32CreatorOpen(ptr)
@ stdcall ExConvertExclusiveToSharedLite(ptr)
@ stdcall ExCreateCallback(ptr ptr long long)
@ stdcall ExDeleteLookasideListEx(ptr)
@ stdcall ExDeleteNPagedLookasideList(ptr)
@ stdcall ExDeletePagedLookasideList(ptr)
@ stdcall ExDeleteResourceLite(ptr)
@ extern ExDesktopObjectType
@ stdcall ExDisableResourceBoostLite(ptr)
@ fastcall ExEnterCriticalRegionAndAcquireFastMutexUnsafe(ptr)
@ stdcall ExEnterCriticalRegionAndAcquireResourceExclusive(ptr)
@ stdcall ExEnterCriticalRegionAndAcquireResourceShared(ptr)
@ stdcall ExEnterCriticalRegionAndAcquireSharedWaitForExclusive(ptr)
@ stdcall ExEnumHandleTable(ptr ptr ptr ptr)
@ extern ExEventObjectType
@ stdcall ExExtendZone(ptr ptr long)
@ stdcall ExFlushLookasideListEx(ptr)
@ stdcall ExFreeCacheAwareRundownProtection(ptr)
@ stdcall EtwRegister(ptr ptr ptr ptr)
@ stdcall EtwUnregister(int64)
@ stdcall EtwWrite(int64 ptr ptr long ptr)
@ stdcall ExFreePool(ptr)
@ stdcall ExFreePoolWithTag(ptr long)
@ stdcall ExFreeToPagedLookasideList(ptr ptr) ExiFreeToPagedLookasideList
@ stdcall ExGetCurrentProcessorCounts(ptr ptr ptr)
@ stdcall ExGetCurrentProcessorCpuUsage(ptr)
@ stdcall ExGetExclusiveWaiterCount(ptr)
@ stdcall ExGetPreviousMode()
@ stdcall ExGetSharedWaiterCount(ptr)
@ stdcall ExInitializeLookasideListEx(ptr ptr ptr long long long long long)
@ stdcall ExInitializeNPagedLookasideList(ptr ptr ptr long long long long)
@ stdcall ExInitializePagedLookasideList(ptr ptr ptr long long long long)
@ stdcall ExInitializeResourceLite(ptr)
@ fastcall ExInitializeRundownProtection(ptr) ExfInitializeRundownProtection
@ stdcall ExInitializeRundownProtectionCacheAware(ptr long)
@ stdcall ExInitializeZone(ptr long ptr long)
@ stdcall ExInterlockedAddLargeInteger(ptr long long ptr)
@ fastcall -arch=i386 ExInterlockedAddLargeStatistic(ptr long)
@ stdcall ExInterlockedAddUlong(ptr long ptr)
@ fastcall -arch=i386 ExInterlockedCompareExchange64(ptr ptr ptr ptr)
@ stdcall -arch=i386 ExInterlockedDecrementLong(ptr ptr)
@ stdcall -arch=i386 ExInterlockedExchangeUlong(ptr long ptr)
@ stdcall ExInterlockedExtendZone(ptr ptr long ptr)
@ fastcall -arch=i386 ExInterlockedFlushSList(ptr)
@ stdcall -arch=i386 ExInterlockedIncrementLong(ptr ptr)
@ stdcall ExInterlockedInsertHeadList(ptr ptr ptr)
@ stdcall ExInterlockedInsertTailList(ptr ptr ptr)
@ stdcall ExInterlockedPopEntryList(ptr ptr)
@ fastcall -arch=i386 ExInterlockedPopEntrySList(ptr ptr)
@ stdcall ExInterlockedPushEntryList(ptr ptr ptr)
@ fastcall -arch=i386 ExInterlockedPushEntrySList(ptr ptr ptr)
@ stdcall ExInterlockedRemoveHeadList(ptr ptr)
@ stdcall ExIsProcessorFeaturePresent(long)
@ stdcall ExIsResourceAcquiredExclusiveLite(ptr)
@ stdcall ExIsResourceAcquiredSharedLite(ptr)
@ stdcall ExLocalTimeToSystemTime(ptr ptr)
@ stdcall ExCompleteWin32Retirement(ptr)
@ stdcall ExFindWin32HolderHandle(ptr ptr ptr ptr)
@ stdcall ExIsWin32ObjectForeign(ptr ptr)
@ stdcall ExIsWin32ObjectParticipating(ptr)
@ stdcall ExIsWin32RetirementEnabled()
@ stdcall ExMarkWin32Resource(ptr long)
@ stdcall ExNotifyCallback(ptr ptr ptr)
@ stdcall ExPrepareWin32Record(ptr long ptr)
@ stdcall ExPrepareWin32SessionRecord(long ptr ptr)
@ stdcall -arch=!i386 ExQueryDepthSList(ptr) RtlQueryDepthSList
@ stdcall ExQueryPoolBlockSize(ptr ptr)
@ stdcall ExQueryWin32ObjectLife(ptr)
@ stdcall ExQueryWin32Resources(ptr)
@ stdcall ExReferenceCurrentWin32Registry(ptr)
@ stdcall ExReferenceWin32StationBodies(ptr long ptr ptr)
@ stdcall ExReleaseWin32ObjectRundown(ptr)
@ stdcall ExQueryWin32StationGate(ptr)
@ stdcall ExQueueWorkItem(ptr long)
@ stdcall ExRaiseAccessViolation()
@ stdcall ExRaiseDatatypeMisalignment()
@ stdcall ExRaiseException(ptr) RtlRaiseException
@ stdcall ExRaiseHardError(long long long ptr long ptr)
@ stdcall ExRaiseStatus(long) RtlRaiseStatus
@ fastcall ExReInitializeRundownProtection(ptr) ExfReInitializeRundownProtection
@ fastcall ExReInitializeRundownProtectionCacheAware(ptr) ExfReInitializeRundownProtectionCacheAware
@ stdcall ExRegisterCallback(ptr ptr ptr)
@ stdcall ExReinitializeResourceLite(ptr)
@ stdcall -arch=win64,ppc ExReleaseFastMutex(ptr)
@ fastcall ExReleaseFastMutexUnsafe(ptr)
@ fastcall ExReleaseFastMutexUnsafeAndLeaveCriticalRegion(ptr)
@ stdcall ExReleasePreparedWin32Record(ptr)
@ fastcall ExReleaseResourceAndLeaveCriticalRegion(ptr)
@ stdcall ExReleaseResourceForThreadLite(ptr long)
@ fastcall ExReleaseResourceLite(ptr)
@ fastcall ExReleaseRundownProtection(ptr) ExfReleaseRundownProtection
@ fastcall ExReleaseRundownProtectionCacheAware(ptr) ExfReleaseRundownProtectionCacheAware
@ fastcall ExReleaseRundownProtectionCacheAwareEx(ptr long) ExfReleaseRundownProtectionCacheAwareEx
@ fastcall ExReleaseRundownProtectionEx(ptr long) ExfReleaseRundownProtectionEx
@ stdcall ExReleaseWin32Pin(ptr)
@ fastcall ExRundownCompleted(ptr) ExfRundownCompleted
@ fastcall ExRundownCompletedCacheAware(ptr) ExfRundownCompletedCacheAware
@ extern ExSemaphoreObjectType
@ stdcall ExSetResourceOwnerPointer(ptr ptr)
@ stdcall ExSetTimerResolution(long long)
@ stdcall ExSetWin32ObjectLife(ptr long)
@ stdcall ExSetWin32RegistryCsr(ptr long)
@ stdcall ExSetWin32StationGate(ptr long)
@ stdcall ExSizeOfRundownProtectionCacheAware()
@ stdcall ExSystemExceptionFilter()
@ stdcall ExSystemTimeToLocalTime(ptr ptr)
@ stdcall -arch=win64,ppc ExTryToAcquireFastMutex(ptr)
@ stdcall ExUnregisterCallback(ptr)
@ stdcall ExUuidCreate(ptr)
@ stdcall ExVerifySuite(long)
@ fastcall ExWaitForRundownProtectionRelease(ptr) ExfWaitForRundownProtectionRelease
@ fastcall ExWaitForRundownProtectionReleaseCacheAware(ptr) ExfWaitForRundownProtectionReleaseCacheAware
@ extern ExWindowStationObjectType
@ fastcall ExfAcquirePushLockExclusive(ptr)
@ fastcall ExfAcquirePushLockShared(ptr)
@ fastcall -arch=i386 ExfInterlockedAddUlong(ptr long ptr)
@ fastcall -arch=i386 ExfInterlockedCompareExchange64(ptr ptr ptr)
@ fastcall -arch=i386 ExfInterlockedInsertHeadList(ptr ptr ptr)
@ fastcall -arch=i386 ExfInterlockedInsertTailList(ptr ptr ptr)
@ fastcall -arch=i386 ExfInterlockedPopEntryList(ptr ptr)
@ fastcall -arch=i386 ExfInterlockedPushEntryList(ptr ptr ptr)
@ fastcall -arch=i386 ExfInterlockedRemoveHeadList(ptr ptr)
@ fastcall ExfReleasePushLock(ptr)
@ fastcall ExfReleasePushLockExclusive(ptr)
@ fastcall ExfReleasePushLockShared(ptr)
@ fastcall ExfTryToWakePushLock(ptr)
@ fastcall ExfUnblockPushLock(ptr ptr)
@ stdcall -arch=!i386 ExpInterlockedFlushSList(ptr) RtlInterlockedFlushSList
@ stdcall -arch=!i386 ExpInterlockedPopEntrySList(ptr) RtlInterlockedPopEntrySList
@ stdcall -arch=!i386 ExpInterlockedPushEntrySList(ptr ptr) RtlInterlockedPushEntrySList
@ fastcall -arch=i386 Exfi386InterlockedDecrementLong(ptr)
@ fastcall -arch=i386 Exfi386InterlockedExchangeUlong(ptr long)
@ fastcall -arch=i386 Exfi386InterlockedIncrementLong(ptr)
@ stdcall -arch=i386 Exi386InterlockedDecrementLong(ptr)
@ stdcall -arch=i386 Exi386InterlockedExchangeUlong(ptr long)
@ stdcall -arch=i386 Exi386InterlockedIncrementLong(ptr)
@ fastcall -arch=i386 ExiAcquireFastMutex(ptr) ExAcquireFastMutex
@ fastcall -arch=i386 ExiReleaseFastMutex(ptr) ExReleaseFastMutex
@ fastcall -arch=i386 ExiTryToAcquireFastMutex(ptr) ExTryToAcquireFastMutex
@ stdcall FsRtlAcquireFileExclusive(ptr)
@ stdcall FsRtlAddBaseMcbEntry(ptr long long long long long long)
@ stdcall FsRtlAddLargeMcbEntry(ptr long long long long long long)
@ stdcall FsRtlAddMcbEntry(ptr long long long)
@ stdcall FsRtlAddToTunnelCache(ptr long long ptr ptr long long ptr)
@ stdcall FsRtlAllocateFileLock(ptr ptr)
@ stdcall FsRtlAllocatePool(long long)
@ stdcall FsRtlAllocatePoolWithQuota(long long)
@ stdcall FsRtlAllocatePoolWithQuotaTag(long long long)
@ stdcall FsRtlAllocatePoolWithTag(long long long)
@ stdcall FsRtlAllocateResource()
@ stdcall FsRtlAreNamesEqual(ptr ptr long wstr)
@ stdcall FsRtlAreThereCurrentOrInProgressFileLocks(ptr)
@ stdcall -version=0x602+ FsRtlAreThereWaitingFileLocks(ptr)
@ stdcall FsRtlAreVolumeStartupApplicationsComplete()
@ stdcall FsRtlBalanceReads(ptr)
@ stdcall -version=0x602+ FsRtlCheckLockForOplockRequest(ptr ptr)
@ stdcall FsRtlCheckLockForReadAccess(ptr ptr)
@ stdcall FsRtlCheckLockForWriteAccess(ptr ptr)
@ stdcall FsRtlCheckOplock(ptr ptr ptr ptr ptr)
@ stdcall FsRtlCheckOplockEx(ptr ptr long ptr ptr ptr)
@ stdcall FsRtlCopyRead(ptr ptr long long long ptr ptr ptr)
@ stdcall FsRtlCopyWrite(ptr ptr long long long ptr ptr ptr)
@ stdcall FsRtlCurrentOplockH(ptr)
@ stdcall FsRtlCreateSectionForDataScan(ptr ptr ptr ptr long ptr ptr long long long)
@ stdcall FsRtlCurrentBatchOplock(ptr)
@ stdcall FsRtlDeleteKeyFromTunnelCache(ptr long long)
@ stdcall FsRtlDeleteTunnelCache(ptr)
@ stdcall FsRtlDeregisterUncProvider(ptr)
@ stdcall -version=0x602+ FsRtlDismountComplete(ptr long)
@ stdcall FsRtlDissectDbcs(long ptr ptr ptr)
@ stdcall FsRtlDissectName(long ptr ptr ptr)
@ stdcall FsRtlDoesDbcsContainWildCards(ptr)
@ stdcall FsRtlDoesNameContainWildCards(ptr)
@ stdcall FsRtlFastCheckLockForRead(ptr ptr ptr long ptr ptr)
@ stdcall FsRtlFastCheckLockForWrite(ptr ptr ptr long ptr ptr)
@ stdcall FsRtlFastUnlockAll(ptr ptr ptr ptr)
@ stdcall FsRtlFastUnlockAllByKey(ptr ptr ptr long ptr)
@ stdcall FsRtlFastUnlockSingle(ptr ptr ptr ptr ptr long ptr long)
@ stdcall FsRtlFindInTunnelCache(ptr long long ptr ptr ptr ptr ptr)
@ stdcall FsRtlFreeFileLock(ptr)
@ stdcall FsRtlGetEcpListFromIrp(ptr ptr)
@ stdcall FsRtlGetFileSize(ptr ptr)
@ stdcall FsRtlGetNextBaseMcbEntry(ptr long ptr ptr ptr)
@ stdcall FsRtlGetNextExtraCreateParameter(ptr ptr ptr ptr ptr)
@ stdcall FsRtlGetNextFileLock(ptr long)
@ stdcall FsRtlGetNextLargeMcbEntry(ptr long ptr ptr ptr)
@ stdcall -version=0x602+ FsRtlGetSectorSizeInformation(ptr ptr)
@ stdcall FsRtlGetNextMcbEntry(ptr long ptr ptr ptr)
@ stdcall FsRtlIncrementCcFastReadNoWait()
@ stdcall FsRtlIncrementCcFastReadNotPossible()
@ stdcall -version=0x602+ FsRtlUpdateDiskCounters(int64 int64)
@ stdcall FsRtlIncrementCcFastReadResourceMiss()
@ stdcall FsRtlIncrementCcFastReadWait()
@ stdcall FsRtlInitializeBaseMcb(ptr ptr)
@ stdcall FsRtlInitializeFileLock(ptr ptr ptr)
@ stdcall FsRtlInitializeLargeMcb(ptr long)
@ stdcall FsRtlInitializeMcb(ptr long)
@ stdcall FsRtlInitializeOplock(ptr)
@ stdcall FsRtlInitializeTunnelCache(ptr)
@ stdcall FsRtlInsertPerFileObjectContext(ptr ptr)
@ stdcall FsRtlInsertPerStreamContext(ptr ptr)
@ stdcall FsRtlIsDbcsInExpression(ptr ptr)
@ stdcall FsRtlIsFatDbcsLegal(long ptr long long long)
@ stdcall FsRtlIsHpfsDbcsLegal(long ptr long long long)
@ stdcall FsRtlIsNameInExpression(ptr ptr long wstr)
@ stdcall FsRtlIsNtstatusExpected(long)
@ stdcall FsRtlIsPagingFile(ptr)
@ stdcall FsRtlIsTotalDeviceFailure(ptr)
@ extern FsRtlLegalAnsiCharacterArray
@ stdcall FsRtlLookupBaseMcbEntry(ptr long long ptr ptr ptr ptr ptr)
@ stdcall FsRtlLookupLargeMcbEntry(ptr long long ptr ptr ptr ptr ptr)
@ stdcall FsRtlLookupLastBaseMcbEntry(ptr ptr ptr)
@ stdcall FsRtlLookupLastBaseMcbEntryAndIndex(ptr ptr ptr ptr)
@ stdcall FsRtlLookupLastLargeMcbEntry(ptr ptr ptr)
@ stdcall FsRtlLookupLastLargeMcbEntryAndIndex(ptr ptr ptr ptr)
@ stdcall FsRtlLookupLastMcbEntry(ptr ptr ptr)
@ stdcall FsRtlLookupMcbEntry(ptr long ptr ptr ptr)
@ stdcall FsRtlLookupPerFileObjectContext(ptr ptr ptr)
@ stdcall FsRtlLookupPerStreamContextInternal(ptr ptr ptr)
@ stdcall FsRtlMdlRead(ptr ptr long long ptr ptr)
@ stdcall FsRtlMdlReadComplete(ptr ptr)
@ stdcall FsRtlMdlReadCompleteDev(ptr ptr ptr)
@ stdcall FsRtlMdlReadDev(ptr ptr long long ptr ptr ptr)
@ stdcall FsRtlMdlWriteComplete(ptr ptr ptr)
@ stdcall FsRtlMdlWriteCompleteDev(ptr ptr ptr ptr)
@ stdcall FsRtlNormalizeNtstatus(long long)
@ stdcall FsRtlNotifyChangeDirectory(ptr ptr ptr ptr long long ptr)
@ stdcall FsRtlNotifyCleanup(ptr ptr ptr)
@ stdcall FsRtlNotifyFilterChangeDirectory(ptr ptr ptr ptr long long long ptr ptr ptr ptr)
@ stdcall FsRtlNotifyFilterReportChange(ptr ptr ptr long ptr ptr long long ptr ptr)
@ stdcall FsRtlNotifyFullChangeDirectory(ptr ptr ptr ptr long long long ptr ptr ptr)
@ stdcall FsRtlNotifyFullReportChange(ptr ptr ptr long ptr ptr long long ptr)
@ stdcall FsRtlNotifyInitializeSync(ptr)
@ stdcall FsRtlNotifyReportChange(ptr ptr ptr ptr long)
@ stdcall FsRtlNotifyUninitializeSync(ptr)
@ stdcall FsRtlNotifyVolumeEvent(ptr long)
@ stdcall FsRtlNumberOfRunsInBaseMcb(ptr)
@ stdcall FsRtlOplockBreakH(ptr ptr long ptr ptr ptr)
@ stdcall FsRtlOplockIsSharedRequest(ptr)
@ stdcall FsRtlNumberOfRunsInLargeMcb(ptr)
@ stdcall FsRtlNumberOfRunsInMcb(ptr)
@ stdcall FsRtlOplockFsctrl(ptr ptr long)
@ stdcall FsRtlOplockIsFastIoPossible(ptr)
@ stdcall FsRtlPostPagingFileStackOverflow(ptr ptr ptr)
@ stdcall FsRtlPostStackOverflow(ptr ptr ptr)
@ stdcall FsRtlPrepareMdlWrite(ptr ptr long long ptr ptr)
@ stdcall FsRtlPrepareMdlWriteDev(ptr ptr long long ptr ptr ptr)
@ stdcall FsRtlPrivateLock(ptr ptr ptr ptr ptr long long long ptr ptr ptr long)
@ stdcall FsRtlProcessFileLock(ptr ptr ptr)
@ stdcall FsRtlRegisterFileSystemFilterCallbacks(ptr ptr)
@ stdcall FsRtlRegisterUncProvider(ptr ptr long)
@ stdcall FsRtlReleaseFile(ptr)
@ stdcall FsRtlRemoveDotsFromPath(ptr long ptr)
@ stdcall FsRtlValidateReparsePointBuffer(long ptr)
@ stdcall FsRtlRemoveBaseMcbEntry(ptr long long long long)
@ stdcall FsRtlRemoveLargeMcbEntry(ptr long long long long)
@ stdcall FsRtlRemoveMcbEntry(ptr long long)
@ stdcall FsRtlRemovePerFileObjectContext(ptr ptr ptr)
@ stdcall FsRtlRemovePerStreamContext(ptr ptr ptr)
@ stdcall FsRtlResetBaseMcb(ptr)
@ stdcall FsRtlResetLargeMcb(ptr long)
@ stdcall FsRtlSplitBaseMcb(ptr long long long long)
@ stdcall FsRtlSplitLargeMcb(ptr long long long long)
@ stdcall FsRtlSyncVolumes(long long long)
@ stdcall FsRtlTeardownPerStreamContexts(ptr)
@ stdcall FsRtlTruncateBaseMcb(ptr long long)
@ stdcall FsRtlTruncateLargeMcb(ptr long long)
@ stdcall FsRtlTruncateMcb(ptr long)
@ stdcall FsRtlUninitializeBaseMcb(ptr)
@ stdcall FsRtlUninitializeFileLock(ptr)
@ stdcall FsRtlUninitializeLargeMcb(ptr)
@ stdcall FsRtlUninitializeMcb(ptr)
@ stdcall FsRtlUninitializeOplock(ptr)
@ extern HalDispatchTable
@ fastcall HalExamineMBR(ptr long long ptr)
@ extern HalPrivateDispatchTable
@ stdcall HeadlessDispatch(long ptr long ptr ptr)
@ stdcall InbvAcquireDisplayOwnership()
@ stdcall InbvCheckDisplayOwnership()
@ stdcall InbvDisplayString(str)
@ stdcall InbvEnableBootDriver(long)
@ stdcall InbvEnableDisplayString(long)
@ stdcall InbvGetGopFrameBufferInfo(ptr)
@ stdcall InbvGetGopFrameBufferTransform(ptr)
@ stdcall InbvHasValidGopFrameBuffer()
@ stdcall InbvInstallDisplayStringFilter(ptr)
@ stdcall InbvIsBootDriverInstalled()
@ stdcall InbvNotifyDisplayOwnershipLost(ptr)
@ stdcall InbvQueryDisplayInfo(ptr)
@ stdcall InbvResetDisplay()
@ stdcall InbvSetScrollRegion(long long long long)
@ stdcall InbvSetTextColor(long)
@ stdcall InbvSolidColorFill(long long long long long)
@ extern -constant InitSafeBootMode
@ fastcall -arch=i386 InterlockedCompareExchange(ptr long long) @InterlockedCompareExchange@12
@ fastcall -arch=arm,arm64 InterlockedCompareExchange(ptr long long)
@ fastcall -arch=i386 InterlockedDecrement(ptr) @InterlockedDecrement@4
@ fastcall -arch=arm,arm64 InterlockedDecrement(ptr)
@ fastcall -arch=i386 InterlockedExchange(ptr long) @InterlockedExchange@8
@ fastcall -arch=arm,arm64 InterlockedExchange(ptr long)
@ fastcall -arch=i386 InterlockedExchangeAdd(ptr long) @InterlockedExchangeAdd@8
@ fastcall -arch=arm,arm64 InterlockedExchangeAdd(ptr long)
@ fastcall -arch=i386 InterlockedIncrement(ptr) @InterlockedIncrement@4
@ fastcall -arch=arm,arm64 InterlockedIncrement(ptr)
@ fastcall -arch=i386 InterlockedPopEntrySList(ptr)
@ fastcall -arch=i386 InterlockedPushEntrySList(ptr ptr)
@ stdcall -arch=arm InterlockedPopEntrySList(ptr) RtlInterlockedPopEntrySList
@ stdcall -arch=arm InterlockedPushEntrySList(ptr ptr) RtlInterlockedPushEntrySList
@ stdcall -arch=win64 InitializeSListHead(ptr) RtlInitializeSListHead
@ stdcall IoAcquireCancelSpinLock(ptr)
@ stdcall IoAcquireRemoveLockEx(ptr ptr str long long)
@ stdcall IoAcquireVpbSpinLock(ptr)
@ extern IoAdapterObjectType
@ stdcall IoAllocateAdapterChannel(ptr ptr long ptr ptr) IopAllocateAdapterChannel
@ stdcall IoAllocateController(ptr ptr ptr ptr)
@ stdcall IoAllocateDriverObjectExtension(ptr ptr long ptr)
@ stdcall IoAllocateErrorLogEntry(ptr long)
@ stdcall IoAllocateIrp(long long)
@ stdcall IoAllocateMdl(ptr long long long ptr)
@ stdcall IoAllocateWorkItem(ptr)
@ fastcall IoAssignDriveLetters(ptr ptr ptr ptr)
@ stdcall IoAssignResources(ptr ptr ptr ptr ptr ptr)
@ stdcall IoAttachDevice(ptr ptr ptr)
@ stdcall IoAttachDeviceByPointer(ptr ptr)
@ stdcall IoAttachDeviceToDeviceStack(ptr ptr)
@ stdcall IoAttachDeviceToDeviceStackSafe(ptr ptr ptr)
@ stdcall IoBuildAsynchronousFsdRequest(long ptr ptr long ptr ptr)
@ stdcall IoBuildDeviceIoControlRequest(long ptr ptr long ptr long long ptr ptr)
@ stdcall IoBuildPartialMdl(ptr ptr ptr long)
@ stdcall IoBuildSynchronousFsdRequest(long ptr ptr long ptr ptr ptr)
@ stdcall IoCallDriver(ptr ptr)
@ stdcall IoCancelFileOpen(ptr ptr)
@ stdcall IoCancelIrp(ptr)
@ stdcall IoCheckDesiredAccess(ptr long)
@ stdcall IoCheckEaBufferValidity(ptr long ptr)
@ stdcall IoCheckFunctionAccess(long long long long ptr ptr)
@ stdcall IoCheckQuerySetFileInformation(long long long)
@ stdcall IoCheckQuerySetVolumeInformation(long long long)
@ stdcall IoCheckQuotaBufferValidity(ptr long ptr)
@ stdcall IoCheckShareAccess(long long ptr ptr long)
@ stdcall IoCompleteRequest(ptr long)
@ stdcall IoConnectInterrupt(ptr ptr ptr ptr long long long long long long long)
@ stdcall IoConnectInterruptEx(ptr)
@ stdcall IoCreateController(long)
@ stdcall IoCreateDevice(ptr long ptr long long long ptr)
@ stdcall IoCreateDeviceSecure(ptr long ptr long long long ptr ptr ptr)
@ stdcall IoCreateDisk(ptr ptr)
@ stdcall IoCreateDriver(ptr ptr)
@ stdcall IoCreateFile(ptr long ptr ptr ptr long long long long ptr long long ptr long)
@ stdcall IoCreateFileSpecifyDeviceObjectHint(ptr long ptr ptr ptr long long long long ptr long long ptr long ptr)
@ stdcall IoCreateNotificationEvent(ptr ptr)
@ stdcall IoCreateStreamFileObject(ptr ptr)
@ stdcall IoCreateStreamFileObjectEx(ptr ptr ptr)
@ stdcall IoCreateStreamFileObjectLite(ptr ptr)
@ stdcall IoCreateSymbolicLink(ptr ptr)
@ stdcall IoCreateSynchronizationEvent(ptr ptr)
@ stdcall IoCreateUnprotectedSymbolicLink(ptr ptr)
@ stdcall IoCsqInitialize(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall IoCsqInitializeEx(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall IoCsqInsertIrp(ptr ptr ptr)
@ stdcall IoCsqInsertIrpEx(ptr ptr ptr ptr)
@ stdcall IoCsqRemoveIrp(ptr ptr)
@ stdcall IoCsqRemoveNextIrp(ptr ptr)
@ stdcall IoDeleteController(ptr)
@ stdcall IoDeleteDevice(ptr)
@ stdcall IoDeleteDriver(ptr)
@ stdcall IoDeleteSymbolicLink(ptr)
@ stdcall IoDetachDevice(ptr)
@ extern IoDeviceHandlerObjectSize
@ extern IoDeviceHandlerObjectType
@ extern IoDeviceObjectType
@ stdcall IoDisconnectInterrupt(ptr)
@ stdcall IoDisconnectInterruptEx(ptr)
@ extern IoDriverObjectType
@ stdcall IoEnqueueIrp(ptr)
@ stdcall IoEnumerateDeviceObjectList(ptr ptr long ptr)
@ stdcall IoEnumerateRegisteredFiltersList(ptr long ptr)
@ stdcall IoFastQueryNetworkAttributes(ptr long long ptr ptr)
@ extern IoFileObjectType
@ stdcall IoForwardAndCatchIrp(ptr ptr) IoForwardIrpSynchronously
@ stdcall IoForwardIrpSynchronously(ptr ptr)
@ stdcall IoFreeController(ptr)
@ stdcall IoFreeErrorLogEntry(ptr)
@ stdcall IoFreeIrp(ptr)
@ stdcall IoFreeMdl(ptr)
@ stdcall IoFreeWorkItem(ptr)
@ stdcall IoGetAttachedDevice(ptr)
@ stdcall IoGetAttachedDeviceReference(ptr)
@ stdcall IoGetBaseFileSystemDeviceObject(ptr)
@ stdcall IoGetBootDiskInformation(ptr long)
@ stdcall IoGetConfigurationInformation()
@ stdcall IoGetCurrentProcess()
@ stdcall IoGetDeviceAttachmentBaseRef(ptr)
@ stdcall IoGetDeviceInterfaceAlias(ptr ptr ptr)
@ stdcall IoGetDeviceInterfaces(ptr ptr long ptr)
@ stdcall IoGetDeviceObjectPointer(ptr long ptr ptr)
@ stdcall IoGetDeviceProperty(ptr long long ptr ptr)
@ stdcall IoGetDeviceToVerify(ptr)
@ stdcall IoGetDiskDeviceObject(ptr ptr)
@ stdcall IoGetDmaAdapter(ptr ptr ptr)
@ stdcall IoGetDriverObjectExtension(ptr ptr)
@ stdcall IoGetFileObjectGenericMapping()
@ stdcall IoGetInitialStack()
@ stdcall IoGetIoPriorityHint(ptr)
@ stdcall IoGetIrpExtraCreateParameter(ptr ptr)
@ stdcall IoGetLowerDeviceObject(ptr)
@ fastcall IoGetPagingIoPriority(ptr)
@ stdcall IoGetRelatedDeviceObject(ptr)
@ stdcall IoGetRequestorProcess(ptr)
@ stdcall IoGetRequestorProcessId(ptr)
@ stdcall IoGetRequestorSessionId(ptr ptr)
@ stdcall IoGetStackLimits(ptr ptr)
@ stdcall IoGetTopLevelIrp()
@ stdcall IoInitializeIrp(ptr long long)
@ stdcall IoInitializeRemoveLockEx(ptr long long long long)
@ stdcall IoInitializeTimer(ptr ptr ptr)
@ stdcall IoInvalidateDeviceRelations(ptr long)
@ stdcall IoInvalidateDeviceState(ptr)
@ stdcall -arch=win64 IoIs32bitProcess(ptr)
@ stdcall IoIsFileOriginRemote(ptr)
@ stdcall IoIsOperationSynchronous(ptr)
@ stdcall IoIsSystemThread(ptr)
@ stdcall IoIsValidNameGraftingBuffer(ptr ptr)
@ stdcall IoIsWdmVersionAvailable(long long)
@ stdcall IoMakeAssociatedIrp(ptr long)
@ stdcall IoOpenDeviceInterfaceRegistryKey(ptr long ptr)
@ stdcall IoOpenDeviceRegistryKey(ptr long long ptr)
@ stdcall IoPageRead(ptr ptr ptr ptr ptr)
@ stdcall IoPnPDeliverServicePowerNotification(long long long long)
@ stdcall IoPnPDeliverServicePowerSetting(long long ptr long)
@ stdcall IoQueryDeviceDescription(ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall IoQueryFileDosDeviceName(ptr ptr)
@ stdcall IoQueryFileInformation(ptr long long ptr ptr)
@ stdcall IoQueryVolumeInformation(ptr long long ptr ptr)
@ stdcall IoQueueThreadIrp(ptr)
@ stdcall IoQueueWorkItem(ptr ptr long ptr)
@ stdcall IoQueueWorkItemEx(ptr ptr long ptr)
@ stdcall IoRaiseHardError(ptr ptr ptr)
@ stdcall IoRaiseInformationalHardError(long ptr ptr)
@ stdcall IoReadDiskSignature(ptr long ptr)
@ extern IoReadOperationCount
@ fastcall IoReadPartitionTable(ptr long long ptr)
@ stdcall IoReadPartitionTableEx(ptr ptr)
@ extern IoReadTransferCount
@ stdcall IoRegisterBootDriverReinitialization(ptr ptr ptr)
@ stdcall IoRegisterDeviceInterface(ptr ptr ptr ptr)
@ stdcall IoRegisterDriverReinitialization(ptr ptr ptr)
@ stdcall IoRegisterFileSystem(ptr)
@ stdcall IoRegisterFsRegistrationChange(ptr ptr)
@ stdcall IoRegisterLastChanceShutdownNotification(ptr)
@ stdcall IoRegisterPlugPlayNotification(long long ptr ptr ptr ptr ptr)
@ stdcall IoRegisterShutdownNotification(ptr)
@ stdcall IoReleaseCancelSpinLock(long)
@ stdcall IoReleaseRemoveLockAndWaitEx(ptr ptr long)
@ stdcall IoReleaseRemoveLockEx(ptr ptr long)
@ stdcall IoReleaseVpbSpinLock(long)
@ stdcall IoRemoveShareAccess(ptr ptr)
@ stdcall IoReportDetectedDevice(ptr long long long ptr ptr long ptr)
@ stdcall IoReportHalResourceUsage(ptr ptr ptr long)
@ stdcall IoReportResourceForDetection(ptr ptr long ptr ptr long ptr)
@ stdcall IoReportResourceUsage(ptr ptr ptr long ptr ptr long long ptr)
@ stdcall IoReportTargetDeviceChange(ptr ptr)
@ stdcall IoReportTargetDeviceChangeAsynchronous(ptr ptr ptr ptr)
@ stdcall IoRequestDeviceEject(ptr)
@ stdcall -version=0x600+ IoRetrievePriorityInfo(ptr ptr ptr ptr)
@ stdcall IoReuseIrp(ptr long)
@ stdcall IoGetDevicePropertyData(ptr ptr long long long ptr ptr ptr)
@ stdcall IoSetCompletionRoutineEx(ptr ptr ptr ptr long long long)
@ stdcall IoSetDeviceInterfacePropertyData(ptr ptr long long long long ptr)
@ stdcall IoSetDeviceInterfaceState(ptr long)
@ stdcall IoSetDevicePropertyData(ptr ptr long long long long ptr)
@ stdcall IoSetDeviceToVerify(ptr ptr)
@ stdcall IoSetFileOrigin(ptr long)
@ stdcall IoSetHardErrorOrVerifyDevice(ptr ptr)
@ stdcall IoSetInformation(ptr ptr long ptr)
@ stdcall IoSetMasterIrpStatus(ptr long)
@ stdcall IoSetIoCompletion(ptr ptr ptr long ptr long)
@ fastcall IoSetPartitionInformation(ptr long long long)
@ stdcall IoSetPartitionInformationEx(ptr long ptr)
@ stdcall IoSetShareAccess(long long ptr ptr)
@ stdcall IoSetStartIoAttributes(ptr long long)
@ stdcall IoSetSystemPartition(ptr)
@ stdcall IoSetThreadHardErrorMode(long)
@ stdcall IoSetTopLevelIrp(ptr)
@ stdcall IoStartNextPacket(ptr long)
@ stdcall IoStartNextPacketByKey(ptr long long)
@ stdcall IoStartPacket(ptr ptr ptr ptr)
@ stdcall IoStartTimer(ptr)
@ extern IoStatisticsLock
@ stdcall IoStopTimer(ptr)
@ stdcall -version=0x602+ IoSynchronousCallDriver(ptr ptr)
@ stdcall IoSynchronousInvalidateDeviceRelations(ptr long)
@ stdcall IoSynchronousPageWrite(ptr ptr ptr ptr ptr)
@ stdcall IoThreadToProcess(ptr)
@ stdcall IoTranslateBusAddress(long long long long ptr ptr)
@ stdcall IoUnregisterFileSystem(ptr)
@ stdcall IoUnregisterFsRegistrationChange(ptr ptr)
@ stdcall IoUnregisterPlugPlayNotification(ptr)
@ stdcall IoUnregisterShutdownNotification(ptr)
@ stdcall IoUpdateShareAccess(ptr ptr)
@ stdcall IoValidateDeviceIoControlAccess(ptr long)
@ stdcall IoVerifyPartitionTable(ptr long)
@ stdcall IoVerifyVolume(ptr long)
@ stdcall IoVolumeDeviceToDosName(ptr ptr)
@ stdcall -version=0x602+ IoVolumeDeviceToGuid(ptr ptr)
@ stdcall -version=0x602+ IoVolumeDeviceToGuidPath(ptr ptr)
@ stdcall IoWMIAllocateInstanceIds(ptr long ptr)
@ stdcall IoWMIDeviceObjectToInstanceName(ptr ptr ptr)
@ stdcall -arch=win64 IoWMIDeviceObjectToProviderId(ptr)
@ stdcall IoWMIExecuteMethod(ptr ptr long long ptr ptr)
@ stdcall IoWMIHandleToInstanceName(ptr ptr ptr)
@ stdcall IoWMIOpenBlock(ptr long ptr)
@ stdcall IoWMIQueryAllData(ptr ptr ptr)
@ stdcall IoWMIQueryAllDataMultiple(ptr long ptr ptr)
@ stdcall IoWMIQuerySingleInstance(ptr ptr ptr ptr)
@ stdcall IoWMIQuerySingleInstanceMultiple(ptr ptr long ptr ptr)
@ stdcall IoWMIRegistrationControl(ptr long)
@ stdcall IoWMISetNotificationCallback(ptr ptr ptr)
@ stdcall IoWMISetSingleInstance(ptr ptr long long ptr)
@ stdcall IoWMISetSingleItem(ptr ptr long long long ptr)
@ stdcall IoWMISuggestInstanceName(ptr ptr long ptr)
@ stdcall IoWMIWriteEvent(ptr)
@ stdcall IoWriteErrorLogEntry(ptr)
@ extern IoWriteOperationCount
@ fastcall IoWritePartitionTable(ptr long long long ptr)
@ stdcall IoWritePartitionTableEx(ptr ptr)
@ extern IoWriteTransferCount
@ fastcall IofCallDriver(ptr ptr)
@ fastcall IofCompleteRequest(ptr long)
@ stdcall KdChangeOption(long long ptr long ptr ptr)
@ extern KdDebuggerEnabled
@ extern KdDebuggerNotPresent
@ stdcall KdDisableDebugger()
@ stdcall KdEnableDebugger()
@ extern KdEnteredDebugger
@ stdcall KdPollBreakIn()
@ stdcall KdPowerTransition(long)
@ stdcall KdRefreshDebuggerNotPresent()
@ stdcall KdSystemDebugControl(long ptr long ptr long ptr long)
@ stdcall -arch=i386 Ke386CallBios(long ptr)
@ stdcall -arch=i386 Ke386IoSetAccessProcess(ptr long)
@ stdcall -arch=i386 Ke386QueryIoAccessMap(long ptr)
@ stdcall -arch=i386 Ke386SetIoAccessMap(long ptr)
@ fastcall KeAcquireGuardedMutex(ptr)
@ fastcall KeAcquireGuardedMutexUnsafe(ptr)
@ cdecl -arch=win64,ppc KeAcquireInStackQueuedSpinLock(ptr ptr)
@ fastcall KeAcquireInStackQueuedSpinLockAtDpcLevel(ptr ptr)
@ fastcall KeAcquireInStackQueuedSpinLockForDpc(ptr ptr)
@ cdecl -arch=win64,ppc KeAcquireInStackQueuedSpinLockRaiseToSynch(ptr ptr)
@ stdcall KeAcquireInterruptSpinLock(ptr)
@ cdecl -arch=win64,ppc KeAcquireQueuedSpinLock(long)
@ cdecl -arch=win64,ppc KeAcquireQueuedSpinLockRaiseToSynch(long)
@ stdcall KeAcquireSpinLockAtDpcLevel(ptr)
@ fastcall KeAcquireSpinLockForDpc(ptr)
@ stdcall -arch=win64,ppc,arm KeAcquireSpinLockRaiseToDpc(ptr)
@ stdcall -arch=win64,ppc KeAcquireSpinLockRaiseToSynch(ptr)
@ stdcall KeAddSystemServiceTable(ptr ptr long ptr long)
@ stdcall KeAreAllApcsDisabled()
@ stdcall KeAreApcsDisabled()
@ stdcall KeAttachProcess(ptr)
@ stdcall KeBugCheck(long)
@ stdcall KeBugCheckEx(long ptr ptr ptr ptr)
@ stdcall KeCancelTimer(ptr)
@ stdcall KeCapturePersistentThreadState(ptr long long long long long ptr)
@ stdcall KeClearEvent(ptr)
@ stdcall KeConnectInterrupt(ptr)
@ stdcall KeDelayExecutionThread(long long ptr)
@ stdcall KeDeregisterBugCheckCallback(ptr)
@ stdcall KeDeregisterBugCheckReasonCallback(ptr)
@ stdcall KeDeregisterNmiCallback(ptr)
@ stdcall KeDetachProcess()
@ stdcall KeDisconnectInterrupt(ptr)
@ stdcall KeEnterCriticalRegion() _KeEnterCriticalRegion
@ stdcall KeEnterGuardedRegion() _KeEnterGuardedRegion
@ stdcall KeEnterKernelDebugger()
@ stdcall KeExpandKernelStackAndCallout(ptr ptr long)
@ stdcall -version=0x601+ KeExpandKernelStackAndCalloutEx(ptr ptr long long ptr)
@ stdcall KeFindConfigurationEntry(ptr long long ptr)
@ stdcall KeFindConfigurationNextEntry(ptr long long ptr ptr)
@ stdcall KeFlushEntireTb(long long)
@ stdcall -arch=!i386 KeFlushIoBuffers(ptr long long)
@ stdcall -arch=riscv64 KeFlushIoRectangle(ptr ptr long long long long)
@ stdcall KeFlushQueuedDpcs()
@ stdcall KeGenericCallDpc(ptr ptr)
@ stdcall KeGetCurrentNodeNumber()
@ stdcall KeGetCurrentProcessorNumberEx(ptr)
@ stdcall -arch=ppc KeGetCurrentProcessorNumber()
@ stdcall KeGetCurrentThread()
@ stdcall KeGetPreviousMode()
@ stdcall KeGetRecommendedSharedDataAlignment()
@ stdcall -arch=i386 KeI386AbiosCall(long ptr ptr long)
@ stdcall -arch=i386 KeI386AllocateGdtSelectors(ptr long)
@ stdcall -arch=i386 KeI386Call16BitCStyleFunction(long long ptr long)
@ stdcall -arch=i386 KeI386Call16BitFunction(ptr)
@ stdcall -arch=i386 KeI386FlatToGdtSelector(long long long)
@ stdcall -arch=i386 KeI386GetLid(long long long ptr ptr)
@ extern -arch=i386 KeI386MachineType
@ stdcall -arch=i386 KeI386ReleaseGdtSelectors(ptr long)
@ stdcall -arch=i386 KeI386ReleaseLid(long ptr)
@ stdcall -arch=i386 KeI386SetGdtSelector(long ptr)
@ stdcall KeInitializeApc(ptr ptr long ptr ptr ptr long ptr)
@ stdcall KeInitializeCrashDumpHeader(long long ptr long ptr)
@ stdcall KeInitializeDeviceQueue(ptr)
@ stdcall KeInitializeDpc(ptr ptr ptr)
@ stdcall KeInitializeEvent(ptr long long)
@ fastcall KeInitializeGuardedMutex(ptr)
@ stdcall KeInitializeInterrupt(ptr ptr ptr ptr long long long long long long long)
@ stdcall KeInitializeMutant(ptr long)
@ stdcall KeInitializeMutex(ptr long)
@ stdcall KeInitializeQueue(ptr long)
@ stdcall KeInitializeSemaphore(ptr long long)
@ stdcall KeInitializeSpinLock(ptr) _KeInitializeSpinLock
@ stdcall KeInitializeThreadedDpc(ptr ptr ptr)
@ stdcall KeInitializeTimer(ptr)
@ stdcall KeInitializeTimerEx(ptr long)
@ stdcall KeInsertByKeyDeviceQueue(ptr ptr long)
@ stdcall KeInsertDeviceQueue(ptr ptr)
@ stdcall KeInsertHeadQueue(ptr ptr)
@ stdcall KeInsertQueue(ptr ptr)
@ stdcall KeInsertQueueApc(ptr ptr ptr long)
@ stdcall KeInsertQueueDpc(ptr ptr ptr)
@ stdcall KeInvalidateAllCaches()
@ stdcall KeIpiGenericCall(ptr ptr)
@ stdcall KeIsAttachedProcess()
@ stdcall KeIsExecutingDpc()
@ stdcall KeIsWaitListEmpty(ptr)
;@ cdecl -arch=x86_64,arm64 KeLastBranchMSR()
@ stdcall KeLeaveCriticalRegion() _KeLeaveCriticalRegion
@ stdcall KeLeaveGuardedRegion() _KeLeaveGuardedRegion
@ extern KeLoaderBlock
@ cdecl -arch=win64 -private KeLowerIrql(long) KxLowerIrql
@ extern KeNumberProcessors
@ stdcall -arch=i386,arm,arm64 KeProfileInterrupt(ptr)
@ stdcall KeProfileInterruptWithSource(ptr long)
@ stdcall KePulseEvent(ptr long long)
@ stdcall KeQueryActiveProcessorCount(ptr)
@ stdcall KeQueryActiveProcessors()
@ stdcall KeQueryActiveProcessorCountEx(long)
@ stdcall KeQueryMaximumProcessorCount()
@ stdcall KeQueryMaximumProcessorCountEx(long)
@ stdcall KeQueryHighestNodeNumber()
@ stdcall -arch=win32,riscv64 KeQueryInterruptTime()
@ stdcall KeQueryInterruptTimePrecise(ptr)
;@ cdecl -arch=x86_64,arm64 KeQueryMultiThreadProcessorSet
;@ cdecl -arch=x86_64,arm64 KeQueryPrcbAddress
@ stdcall KeQueryPriorityThread(ptr)
@ stdcall KeQueryRuntimeThread(ptr ptr)
@ stdcall -arch=x86_64,riscv64 KeQueryPerformanceCounter(ptr) hal.KeQueryPerformanceCounter
@ stdcall -arch=win32,riscv64 KeQuerySystemTime(ptr)
@ stdcall -version=0x602+ KeQuerySystemTimePrecise(ptr)
@ stdcall -arch=win32,riscv64 KeQueryTickCount(ptr)
@ stdcall KeQueryTimeIncrement()
@ cdecl -arch=win64 KeRaiseIrqlToDpcLevel() KxRaiseIrqlToDpcLevel
@ stdcall -arch=ppc KeRaiseIrqlToDpcLevel()
@ stdcall KeRaiseUserException(long)
@ stdcall KeReadStateEvent(ptr)
@ stdcall KeReadStateMutant(ptr)
@ stdcall KeReadStateMutex(ptr) KeReadStateMutant
@ stdcall KeReadStateQueue(ptr)
@ stdcall KeReadStateSemaphore(ptr)
@ stdcall KeReadStateTimer(ptr)
@ stdcall KeRegisterBugCheckCallback(ptr ptr ptr long ptr)
@ stdcall KeRegisterBugCheckReasonCallback(ptr ptr ptr ptr)
@ stdcall KeRegisterNmiCallback(ptr ptr)
@ fastcall KeReleaseGuardedMutex(ptr)
@ fastcall KeReleaseGuardedMutexUnsafe(ptr)
@ cdecl -arch=win64,ppc KeReleaseInStackQueuedSpinLock(ptr)
@ fastcall KeReleaseInStackQueuedSpinLockForDpc(ptr)
@ fastcall KeReleaseInStackQueuedSpinLockFromDpcLevel(ptr)
@ stdcall KeReleaseInterruptSpinLock(ptr long)
@ stdcall KeReleaseMutant(ptr long long long)
@ stdcall KeReleaseMutex(ptr long)
@ cdecl -arch=win64,ppc KeReleaseQueuedSpinLock(long long)
@ stdcall KeReleaseSemaphore(ptr long long long)
@ stdcall -arch=win64,ppc KeReleaseSpinLock(ptr long)
@ fastcall KeReleaseSpinLockForDpc(ptr long)
@ stdcall KeReleaseSpinLockFromDpcLevel(ptr)
@ stdcall KeRemoveByKeyDeviceQueue(ptr long)
@ stdcall KeRemoveByKeyDeviceQueueIfBusy(ptr long)
@ stdcall KeRemoveDeviceQueue(ptr)
@ stdcall KeRemoveEntryDeviceQueue(ptr ptr)
@ stdcall KeRemoveQueue(ptr long ptr)
@ stdcall KeRemoveQueueDpc(ptr)
@ stdcall KeRemoveSystemServiceTable(long)
@ stdcall KeResetEvent(ptr)
@ stdcall -arch=i386,ppc KeRestoreFloatingPointState(ptr)
@ stdcall -arch=arm KeRestoreFloatingPointState(ptr) KiArmRestoreFloatingPointState
@ stdcall -arch=win64 KeRestoreFloatingPointState(ptr) KxRestoreFloatingPointState
@ stdcall KeRevertToUserAffinityThread()
@ stdcall KeRundownQueue(ptr)
@ stdcall -arch=i386,ppc KeSaveFloatingPointState(ptr)
@ stdcall -arch=arm KeSaveFloatingPointState(ptr) KiArmSaveFloatingPointState
@ stdcall -arch=win64 KeSaveFloatingPointState(ptr) KxSaveFloatingPointState
@ cdecl KeSaveStateForHibernate(ptr)
@ extern KeServiceDescriptorTable
@ stdcall KeSetAffinityThread(ptr long)
@ stdcall KeSetBasePriorityThread(ptr long)
@ stdcall KeSetDmaIoCoherency(long)
@ stdcall KeSetEvent(ptr long long)
@ stdcall KeSetEventBoostPriority(ptr ptr)
@ stdcall KeSetIdealProcessorThread(ptr long)
@ stdcall KeSetImportanceDpc(ptr long)
@ stdcall KeSetKernelStackSwapEnable(long)
@ stdcall KeSetPriorityThread(ptr long)
@ stdcall KeSetProfileIrql(long)
@ stdcall KeSetSystemAffinityThread(long)
@ stdcall KeSetCoalescableTimer(ptr int64 long long ptr)
@ stdcall -arch=win32 KeRevertToUserAffinityThreadEx(long)
@ stdcall -arch=win64 KeRevertToUserAffinityThreadEx(int64)
@ stdcall -arch=win32 KeSetSystemAffinityThreadEx(long)
@ stdcall -arch=win64 KeSetSystemAffinityThreadEx(int64)
@ stdcall KeSetTargetProcessorDpc(ptr long)
@ stdcall KeSetTimeIncrement(long long)
@ stdcall KeSetTimer(ptr long long ptr)
@ stdcall KeSetTimerEx(ptr long long long ptr)
@ stdcall KeSignalCallDpcDone(ptr)
@ stdcall KeSignalCallDpcSynchronize(ptr)
@ stdcall KeStackAttachProcess(ptr ptr)
@ stdcall -arch=x86_64,riscv64 KeStallExecutionProcessor(long) hal.KeStallExecutionProcessor
@ stdcall KeSynchronizeExecution(ptr ptr ptr)
@ stdcall KeTerminateThread(long)
@ fastcall KeTestSpinLock(ptr)
@ extern -arch=win32,riscv64 KeTickCount
@ fastcall KeTryToAcquireGuardedMutex(ptr)
@ cdecl -arch=win64,ppc KeTryToAcquireQueuedSpinLock(long long)
@ cdecl -arch=win64,ppc KeTryToAcquireQueuedSpinLockRaiseToSynch(long long)
@ fastcall KeTryToAcquireSpinLockAtDpcLevel(ptr)
@ stdcall KeUnstackDetachProcess(ptr)
@ stdcall KeUpdateRunTime(ptr long)
@ fastcall KeUpdateSystemTime(ptr long long)
@ stdcall KeUserModeCallback(long ptr long ptr ptr)
@ stdcall KeWaitForMultipleObjects(long ptr long long long long ptr ptr)
@ stdcall KeWaitForMutexObject(ptr long long long ptr) KeWaitForSingleObject
@ stdcall KeWaitForSingleObject(ptr long long long ptr)
@ fastcall -arch=i386,arm,arm64 KefAcquireSpinLockAtDpcLevel(ptr)
@ fastcall -arch=i386,arm,arm64 KefReleaseSpinLockFromDpcLevel(ptr)
@ stdcall -arch=i386 Kei386EoiHelper()
@ cdecl -arch=win64 KfRaiseIrql(long) KxRaiseIrql
@ cdecl -arch=ppc KfRaiseIrql(long)
@ fastcall -arch=i386 KiEoiHelper(ptr) #ReactOS-Specific
@ fastcall -arch=i386,arm,arm64 KiAcquireSpinLock(ptr)
@ extern KiBugCheckData
@ stdcall KiCheckForKernelApcDelivery()
@ fastcall -arch=i386 KiCheckForSListAddress(ptr)
@ stdcall -arch=i386 KiCoprocessorError()
;@ cdecl -arch=x86_64,arm64 KiCpuId()
@ stdcall -arch=i386,arm,arm64 KiDeliverApc(long ptr ptr)
@ stdcall -arch=i386 KiDispatchInterrupt()
@ extern -arch=i386,arm,arm64 KiEnableTimerWatchdog
@ stdcall -arch=i386,arm,arm64 KiIpiServiceRoutine(ptr ptr)
@ fastcall -arch=i386,arm,arm64 KiReleaseSpinLock(ptr)
@ stdcall -arch=riscv64 KiRiscvClearSoftwareInterrupt(long)
@ stdcall -arch=riscv64 KiRiscvFlushDmaRange(int64 ptr long)
@ stdcall -arch=riscv64 KiRiscvIsPhysicalCached(int64)
@ stdcall -arch=riscv64 KiRiscvQueryCacheBlockSize()
@ stdcall -arch=riscv64 KiRiscvQueryFeatureFlags()
@ stdcall -arch=riscv64 KiRiscvRequestSoftwareInterrupt(long)
@ stdcall -arch=riscv64 KiRiscvSendSoftwareInterrupt(ptr long)
@ stdcall -arch=riscv64 KiRiscvSetInterruptEnabled(ptr long)
@ stdcall -arch=riscv64 KiRiscvUnimplemented(ptr)
@ stdcall -arch=ppc KiPpcClearSoftwareInterrupt(long)
@ stdcall -arch=ppc KiPpcRequestSoftwareInterrupt(long)
@ stdcall -arch=ppc KiPpcUnimplemented(ptr)
@ cdecl -arch=i386,arm,arm64 KiUnexpectedInterrupt()
@ stdcall -arch=i386 Kii386SpinOnSpinLock(ptr long)
@ stdcall LdrAccessResource(ptr ptr ptr ptr)
@ stdcall LdrEnumResources(ptr ptr long ptr ptr)
@ stdcall LdrFindResourceDirectory_U(ptr ptr long ptr)
@ stdcall LdrFindResource_U(ptr ptr long ptr)
@ stdcall LdrResFindResource(ptr long long long ptr ptr ptr ptr long)
@ stdcall LdrResFindResourceDirectory(ptr long long ptr ptr ptr long ptr)
@ extern LpcPortObjectType
@ stdcall LpcReplyWaitReplyPort(ptr long ptr)
@ stdcall LpcRequestPort(ptr ptr)
@ stdcall LpcRequestWaitReplyPort(ptr ptr ptr)
@ stdcall LpcRequestWaitReplyPortEx(ptr ptr ptr)
@ stdcall LpcSendWaitReceivePort(ptr long ptr ptr ptr ptr)
@ stdcall LsaCallAuthenticationPackage(long long ptr long ptr ptr ptr)
@ stdcall LsaDeregisterLogonProcess(long)
@ stdcall LsaFreeReturnBuffer(ptr)
@ stdcall LsaLogonUser(long ptr long long ptr long ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall LsaLookupAuthenticationPackage(long ptr ptr)
@ stdcall LsaRegisterLogonProcess(ptr ptr ptr)
@ extern Mm64BitPhysicalAddress
@ stdcall MmAddPhysicalMemory(ptr ptr)
@ stdcall MmAddVerifierThunks(ptr long)
@ stdcall MmAdjustWorkingSetSize(long long long long)
@ stdcall MmAdvanceMdl(ptr long)
@ stdcall MmAllocateContiguousMemory(long long long)
@ stdcall MmAllocateContiguousMemorySpecifyCache(long long long long long long long long)
@ stdcall MmAllocateMappingAddress(long long)
@ stdcall MmAllocateNonCachedMemory(long)
@ stdcall MmAllocatePagesForMdl(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall MmAllocatePagesForMdlEx(long long long long long long long long long)
@ stdcall MmBuildMdlForNonPagedPool(ptr)
@ stdcall MmCanFileBeTruncated(ptr ptr)
@ stdcall MmCommitSessionMappedView(ptr ptr)
@ stdcall MmCreateMdl(ptr ptr long)
@ stdcall MmCreateMirror()
@ stdcall MmCreateSection(ptr long ptr ptr long long ptr ptr)
@ stdcall MmDisableModifiedWriteOfSection(long)
@ stdcall MmDoesFileHaveUserWritableReferences(ptr)
@ stdcall MmFlushImageSection(ptr long)
@ stdcall MmForceSectionClosed(ptr long)
@ stdcall MmFreeContiguousMemory(ptr)
@ stdcall MmFreeContiguousMemorySpecifyCache(ptr long long)
@ stdcall MmFreeMappingAddress(ptr long)
@ stdcall MmFreeNonCachedMemory(ptr long)
@ stdcall MmFreePagesFromMdl(ptr)
@ stdcall MmGetPhysicalAddress(ptr)
@ stdcall MmGetPhysicalMemoryRanges()
@ stdcall MmGetSystemRoutineAddress(ptr)
@ stdcall MmGetVirtualForPhysical(long long)
@ stdcall MmGrowKernelStack(ptr)
@ extern MmHighestUserAddress
@ stdcall MmIsAddressValid(ptr)
@ stdcall MmIsDriverVerifying(ptr)
@ stdcall MmIsIoSpaceActive(long long ptr)
@ stdcall MmIsNonPagedSystemAddressValid(ptr)
@ stdcall MmIsRecursiveIoFault()
@ stdcall MmIsThisAnNtAsSystem()
@ stdcall MmIsVerifierEnabled(ptr)
@ stdcall MmLockPagableDataSection(ptr) MmLockPageableDataSection
@ stdcall MmLockPagableImageSection(ptr) MmLockPageableDataSection
@ stdcall MmLockPagableSectionByHandle(ptr) MmLockPageableSectionByHandle
@ stdcall MmMapIoSpace(long long long long)
@ stdcall MmMapLockedPages(ptr long)
@ stdcall MmMapLockedPagesSpecifyCache(ptr long long ptr long long)
@ stdcall MmMapLockedPagesWithReservedMapping(ptr long ptr long)
@ stdcall MmMapMemoryDumpMdl(ptr)
@ stdcall MmMapUserAddressesToPage(ptr long ptr)
@ stdcall MmMapVideoDisplay(long long long long)
@ stdcall MmMapViewInSessionSpace(ptr ptr ptr)
@ stdcall MmMapViewInSystemSpace(ptr ptr ptr)
@ stdcall MmMapViewOfSection(ptr ptr ptr long long ptr ptr long long long)
@ stdcall MmMarkPhysicalMemoryAsBad(ptr ptr)
@ stdcall MmMarkPhysicalMemoryAsGood(ptr ptr)
@ stdcall MmPageEntireDriver(ptr)
@ stdcall MmPrefetchPages(long ptr)
@ stdcall MmProbeAndLockPages(ptr long long)
@ stdcall MmProbeAndLockProcessPages(ptr ptr long long)
@ stdcall MmProbeAndLockSelectedPages(ptr ptr long long)
@ stdcall MmProtectMdlSystemAddress(ptr long)
@ stdcall MmQuerySystemSize()
@ stdcall MmRemovePhysicalMemory(ptr ptr)
@ stdcall MmResetDriverPaging(ptr)
@ extern MmSectionObjectType
@ stdcall MmSecureVirtualMemory(ptr long long)
@ stdcall MmSetAddressRangeModified(ptr long)
@ stdcall MmSetBankedSection(long long long long long long)
@ stdcall MmSizeOfMdl(ptr long)
@ extern MmSystemRangeStart
@ stdcall MmTrimAllSystemPagableMemory(long) MmTrimAllSystemPageableMemory
@ stdcall MmUnlockPagableImageSection(ptr) MmUnlockPageableImageSection
@ stdcall MmUnlockPages(ptr)
@ stdcall MmUnmapIoSpace(ptr long)
@ stdcall MmUnmapLockedPages(ptr ptr)
@ stdcall MmUnmapReservedMapping(ptr long ptr)
@ stdcall MmUnmapVideoDisplay(ptr long)
@ stdcall MmUnmapViewInSessionSpace(ptr)
@ stdcall MmUnmapViewInSystemSpace(ptr)
@ stdcall MmUnmapViewOfSection(ptr ptr)
@ stdcall MmUnsecureVirtualMemory(ptr)
@ extern MmUserProbeAddress
@ extern MmWriteableSharedUserData
@ extern NlsAnsiCodePage
@ extern NlsLeadByteInfo
@ extern NlsMbCodePageTag
@ extern NlsMbOemCodePageTag
@ extern NlsOemCodePage
@ extern NlsOemLeadByteInfo
@ stdcall NtAddAtom(wstr long ptr)
@ stdcall NtAdjustPrivilegesToken(ptr long ptr long ptr ptr)
@ stdcall -version=0xA00+ NtAlertMultipleThreadByThreadId(ptr long ptr ptr)
@ stdcall NtAllocateLocallyUniqueId(ptr)
@ stdcall -version=0x600+ NtAllocateReserveObject(ptr ptr long)
@ stdcall NtAllocateUuids(ptr ptr ptr ptr)
@ stdcall NtAllocateVirtualMemory(ptr ptr long ptr long long)
@ extern NtBuildNumber
@ stdcall NtClose(ptr)
@ stdcall -version=0x600+ NtCompareObjects(ptr ptr)
@ stdcall NtConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall -version=0xA00+ NtContinueEx(ptr ptr)
@ stdcall -version=0xA00+ NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(long ptr ptr ptr)
@ stdcall NtCreateEvent(ptr long ptr long long)
@ stdcall NtCreateFile(ptr long ptr ptr ptr long long long long ptr long)
@ stdcall NtCreateSection(ptr long ptr ptr long long ptr)
@ stdcall NtDeleteAtom(ptr)
@ stdcall NtDeleteFile(ptr)
@ stdcall NtDeviceIoControlFile(ptr ptr ptr ptr ptr long ptr long ptr long)
@ stdcall NtDuplicateObject(ptr ptr ptr ptr long long long)
@ stdcall NtDuplicateToken(ptr long ptr long long ptr)
@ stdcall NtFindAtom(wstr long ptr)
@ stdcall NtFreeVirtualMemory(ptr ptr ptr long)
@ stdcall NtFsControlFile(ptr ptr ptr ptr ptr long ptr long ptr long)
@ extern NtGlobalFlag
@ stdcall NtLockFile(ptr ptr ptr ptr ptr ptr ptr long long long)
@ stdcall NtMakePermanentObject(ptr)
@ stdcall NtMapViewOfSection(ptr ptr ptr long long ptr ptr long long long)
@ stdcall NtNotifyChangeDirectoryFile(ptr ptr ptr ptr ptr ptr long long long)
@ stdcall NtOpenFile(ptr long ptr ptr long long)
@ stdcall NtOpenProcess(ptr long ptr ptr)
@ stdcall NtOpenProcessToken(ptr long ptr)
@ stdcall NtOpenProcessTokenEx(ptr long long ptr)
@ stdcall NtOpenThread(ptr long ptr ptr)
@ stdcall NtOpenThreadToken(ptr long long ptr)
@ stdcall NtOpenThreadTokenEx(ptr long long long ptr)
@ stdcall -version=0x601+ NtQueueApcThreadEx(long long ptr long long long)
@ stdcall -version=0xA00+ NtQueueApcThreadEx2(long long long ptr long long long)
@ stdcall NtQueryDirectoryFile(ptr ptr ptr ptr ptr ptr long long long ptr long)
@ stdcall NtQueryEaFile(ptr ptr ptr long long ptr long ptr long)
@ stdcall NtQueryInformationAtom(long long ptr long ptr)
@ stdcall NtQueryInformationFile(ptr ptr ptr long long)
@ stdcall NtQueryInformationProcess(ptr long ptr long ptr)
@ stdcall NtQueryInformationThread(ptr long ptr long ptr)
@ stdcall NtQueryInformationToken(ptr long ptr long ptr)
@ stdcall NtQueryQuotaInformationFile(ptr ptr ptr long long ptr long ptr long)
@ stdcall NtQuerySecurityObject(ptr long ptr long ptr)
@ stdcall NtQuerySystemInformation(long ptr long ptr)
@ stdcall NtQueryVolumeInformationFile(ptr ptr ptr long long)
@ stdcall NtReadFile(ptr ptr ptr ptr ptr ptr long ptr ptr)
@ stdcall NtRequestPort(ptr ptr)
@ stdcall NtRequestWaitReplyPort(ptr ptr ptr)
@ stdcall NtSetEaFile(ptr ptr ptr long)
@ stdcall NtSetEvent(ptr ptr)
@ stdcall NtSetInformationFile(ptr ptr ptr long long)
@ stdcall NtSetInformationProcess(ptr long ptr long)
@ stdcall NtSetInformationThread(ptr long ptr long)
@ stdcall -version=0x600+ NtSetIoCompletionEx(ptr ptr long long long long)
@ stdcall NtSetQuotaInformationFile(ptr ptr ptr long)
@ stdcall NtSetSecurityObject(ptr long ptr)
@ stdcall NtSetVolumeInformationFile(ptr ptr ptr long long)
@ stdcall NtShutdownSystem(long)
@ stdcall NtTraceEvent(ptr long long ptr)
@ stdcall NtUnlockFile(ptr ptr ptr ptr long)
@ stdcall NtVdmControl(long ptr)
@ stdcall NtWaitForSingleObject(ptr long ptr)
@ stdcall NtWriteFile(ptr ptr ptr ptr ptr ptr long ptr ptr)
@ stdcall ObAssignSecurity(ptr ptr ptr ptr)
@ stdcall ObCheckCreateObjectAccess(ptr long ptr ptr long long ptr)
@ stdcall ObCheckObjectAccess(ptr ptr long long ptr)
@ stdcall ObCloseHandle(ptr long)
@ stdcall ObCreateObject(long ptr ptr long ptr long long long ptr)
@ stdcall ObCreateObjectType(ptr ptr ptr ptr)
@ stdcall ObCreateObjectTypeEx(ptr ptr ptr ptr ptr)
@ stdcall ObDeleteCapturedInsertInfo(ptr)
@ stdcall ObDereferenceObject(ptr)
@ stdcall ObDereferenceSecurityDescriptor(ptr long)
@ stdcall ObFindHandleForObject(ptr ptr ptr ptr ptr)
@ stdcall ObGetObjectSecurity(ptr ptr ptr)
@ stdcall ObGetObjectType(ptr)
@ stdcall ObInsertObject(ptr ptr long long ptr ptr)
@ stdcall ObLogSecurityDescriptor(ptr ptr long)
@ stdcall ObMakeTemporaryObject(ptr)
@ stdcall ObOpenObjectByName(ptr ptr long ptr long ptr ptr)
@ stdcall ObOpenObjectByPointer(ptr long ptr long ptr long ptr)
@ stdcall ObQueryNameInfo(ptr)
@ extern -dbg ObpTestFailHandleInsertThread
@ stdcall ObQueryNameString(ptr ptr long ptr)
@ stdcall ObQueryObjectAuditingByHandle(ptr ptr)
@ stdcall ObReferenceObjectByHandle(ptr long ptr long ptr ptr)
@ stdcall ObReferenceObjectByName(ptr long ptr long ptr long ptr ptr)
@ stdcall ObReferenceObjectByPointer(ptr long ptr long)
@ stdcall ObReferenceSecurityDescriptor(ptr long)
@ stdcall ObReleaseObjectSecurity(ptr long)
@ stdcall ObSetHandleAttributes(ptr ptr long)
@ stdcall ObSetSecurityDescriptorInfo(ptr ptr ptr ptr long ptr)
@ stdcall ObSetSecurityObjectByPointer(ptr long ptr)
@ fastcall ObfDereferenceObject(ptr)
@ fastcall ObfReferenceObject(ptr)
@ stdcall PfxFindPrefix(ptr ptr)
@ stdcall PfxInitialize(ptr)
@ stdcall PfxInsertPrefix(ptr ptr ptr)
@ stdcall PfxRemovePrefix(ptr ptr)
@ stdcall PoCallDriver(ptr ptr)
@ stdcall PoCancelDeviceNotify(ptr)
@ stdcall -version=0xA00+ PoCreateThermalRequest(ptr ptr ptr ptr long)
@ stdcall -version=0xA00+ PoDeleteThermalRequest(ptr)
@ stdcall -version=0x602+ PoFxActivateComponent(ptr long long)
@ stdcall -version=0x602+ PoFxAddComponentRelation(ptr long ptr ptr)
@ stdcall -version=0x602+ PoFxCompleteDevicePowerNotRequired(ptr)
@ stdcall -version=0x602+ PoFxCompleteDirectedPowerDown(ptr)
@ stdcall -version=0x602+ PoFxCompleteIdleCondition(ptr long)
@ stdcall -version=0x602+ PoFxCompleteIdleState(ptr long)
@ stdcall -version=0x602+ PoFxIdleComponent(ptr long long)
@ stdcall -version=0x602+ -arch=win32 PoFxPowerControl(ptr ptr ptr long ptr long ptr)
@ stdcall -version=0x602+ -arch=win64 PoFxPowerControl(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall -version=0x602+ PoFxRegisterDevice(ptr ptr ptr)
@ stdcall -version=0x602+ PoFxRemoveComponentRelation(ptr long ptr ptr)
@ stdcall -version=0x602+ PoFxReportDevicePoweredOn(ptr)
@ stdcall -version=0x602+ PoFxSetComponentLatency(ptr long int64)
@ stdcall -version=0x602+ PoFxSetComponentResidency(ptr long int64)
@ stdcall -version=0x602+ PoFxSetDeviceIdleTimeout(ptr int64)
@ stdcall -version=0x602+ PoFxStartDevicePowerManagement(ptr)
@ stdcall -version=0x602+ PoFxUnregisterDevice(ptr)
@ stdcall PoGetSystemWake(ptr)
@ stdcall -version=0xA00+ PoGetThermalRequestSupport(ptr long)
@ stdcall PoQueryWatchdogTime(ptr ptr)
@ stdcall PoQueueShutdownWorkItem(ptr)
@ stdcall PoRegisterDeviceForIdleDetection(ptr long long long)
@ stdcall PoRegisterDeviceNotify(ptr long long long ptr ptr)
@ stdcall PoRegisterPowerSettingCallback(ptr ptr ptr ptr ptr)
@ stdcall PoRegisterSystemState(ptr long)
@ stdcall PoRequestPowerIrp(ptr long long ptr ptr ptr)
@ stdcall PoRequestShutdownEvent(ptr)
@ stdcall PoSetHiberRange(ptr long ptr long long)
@ stdcall PoSetPowerState(ptr long long)
@ stdcall PoSetSystemState(long)
@ stdcall PoSetProcessorAggregatorParking(long ptr)
@ stdcall PoSetSystemWake(ptr)
@ stdcall -version=0xA00+ PoSetThermalActiveCooling(ptr long)
@ stdcall -version=0xA00+ PoSetThermalPassiveCooling(ptr long)
@ stdcall PoShutdownBugCheck(long long ptr ptr ptr ptr)
@ stdcall PoStartNextPowerIrp(ptr)
@ stdcall PoUnregisterPowerSettingCallback(ptr)
@ stdcall PoUnregisterSystemState(ptr)
@ stdcall ProbeForRead(ptr long long)
@ stdcall ProbeForWrite(ptr long long)
@ stdcall PsAssignImpersonationToken(ptr ptr)
@ stdcall PsChargePoolQuota(ptr long long)
@ stdcall PsChargeProcessNonPagedPoolQuota(ptr long)
@ stdcall PsChargeProcessPagedPoolQuota(ptr long)
@ stdcall PsChargeProcessPoolQuota(ptr long long)
@ stdcall PsCreateSystemProcess(ptr long ptr)
@ stdcall PsCreateSystemThread(ptr long ptr ptr ptr ptr ptr)
@ stdcall PsDereferenceImpersonationToken(ptr) PsDereferencePrimaryToken
@ stdcall PsDereferencePrimaryToken(ptr)
@ stdcall PsDisableImpersonation(ptr ptr)
@ stdcall PsEstablishWin32Callouts(ptr)
@ stdcall PsGetContextThread(ptr ptr long)
@ stdcall PsGetCurrentProcess() IoGetCurrentProcess
@ stdcall PsGetCurrentProcessId()
@ stdcall PsGetCurrentProcessSessionId()
@ stdcall PsGetCurrentProcessWin32Process()
@ stdcall -arch=win64 PsGetCurrentProcessWow64Process()
@ stdcall PsGetCurrentThread() KeGetCurrentThread
@ stdcall PsGetCurrentThreadId()
@ stdcall PsGetCurrentThreadPreviousMode()
@ stdcall PsGetCurrentThreadProcess()
@ stdcall PsGetCurrentThreadProcessId()
@ stdcall PsGetCurrentThreadStackBase()
@ stdcall PsGetCurrentThreadStackLimit()
@ stdcall PsGetCurrentThreadTeb()
@ stdcall PsGetCurrentThreadWin32Thread()
@ stdcall PsGetCurrentThreadWin32ThreadAndEnterCriticalRegion(ptr)
@ stdcall PsGetJobLock(ptr)
@ stdcall PsGetJobSessionId(ptr)
@ stdcall PsGetJobUIRestrictionsClass(ptr)
@ stdcall PsGetProcessCreateTimeQuadPart(ptr)
@ stdcall PsGetProcessDebugPort(ptr)
@ stdcall PsGetProcessExitProcessCalled(ptr)
@ stdcall PsGetProcessExitStatus(ptr)
@ stdcall PsGetProcessExitTime()
@ stdcall PsGetProcessId(ptr)
@ stdcall PsGetProcessImageFileName(ptr)
@ stdcall PsGetProcessInheritedFromUniqueProcessId(ptr)
@ stdcall PsGetProcessJob(ptr)
@ stdcall PsGetProcessPeb(ptr)
@ stdcall -arch=win64 PsGetProcessPeb32(ptr)
@ stdcall PsGetProcessPriorityClass(ptr)
@ stdcall PsGetProcessSectionBaseAddress(ptr)
@ stdcall PsGetProcessSecurityPort(ptr)
@ stdcall PsGetProcessSessionId(ptr)
@ stdcall PsGetProcessSessionIdEx(ptr)
@ stdcall PsGetProcessWin32Process(ptr)
@ stdcall PsGetProcessMitigationPolicyFlags(ptr long)
@ stdcall PsGetProcessWin32WindowStation(ptr)
@ stdcall -arch=win64 PsGetProcessWow64Process(ptr)
@ stdcall PsGetThreadFreezeCount(ptr)
@ stdcall PsGetThreadHardErrorsAreDisabled(ptr)
@ stdcall PsGetThreadId(ptr)
@ stdcall PsGetThreadProcess(ptr)
@ stdcall PsGetThreadProcessId(ptr)
@ stdcall PsGetThreadSessionId(ptr)
@ stdcall PsGetThreadTeb(ptr)
@ stdcall PsGetThreadWin32Thread(ptr)
@ stdcall PsGetVersion(ptr ptr ptr ptr)
@ stdcall PsImpersonateClient(ptr ptr long long long)
@ extern PsInitialSystemProcess
@ stdcall PsIsProcessBeingDebugged(ptr)
@ stdcall PsIsSystemProcess(ptr)
@ stdcall -version=0x602+ PsIsDiskCountersEnabled()
@ stdcall -version=0x602+ PsUpdateDiskCounters(ptr int64 int64 long long long)
@ stdcall PsIsSystemThread(ptr)
@ stdcall PsIsThreadImpersonating(ptr)
@ stdcall PsIsThreadTerminating(ptr)
@ extern PsJobType
@ stdcall PsLookupProcessByProcessId(ptr ptr)
@ stdcall PsLookupProcessThreadByCid(ptr ptr ptr)
@ stdcall PsLookupThreadByThreadId(ptr ptr)
@ extern PsProcessType
@ stdcall PsReferenceImpersonationToken(ptr ptr ptr ptr)
@ stdcall PsReferencePrimaryToken(ptr)
@ stdcall PsRemoveCreateThreadNotifyRoutine(ptr)
@ stdcall PsRemoveLoadImageNotifyRoutine(ptr)
@ stdcall PsRestoreImpersonation(ptr ptr)
@ stdcall PsReturnPoolQuota(ptr long long)
@ stdcall PsReturnProcessNonPagedPoolQuota(ptr long)
@ stdcall PsReturnProcessPagedPoolQuota(ptr long)
@ stdcall PsRevertThreadToSelf(ptr)
@ stdcall PsRevertToSelf()
@ stdcall PsSetContextThread(ptr ptr long)
@ stdcall PsSetCreateProcessNotifyRoutine(ptr long)
@ stdcall PsSetCreateProcessNotifyRoutineEx(ptr long)
@ stdcall PsSetCreateThreadNotifyRoutine(ptr)
@ stdcall PsSetJobUIRestrictionsClass(ptr long)
@ stdcall PsSetLegoNotifyRoutine(ptr)
@ stdcall PsSetLoadImageNotifyRoutine(ptr)
@ stdcall PsSetProcessPriorityByClass(ptr ptr)
@ stdcall PsSetProcessPriorityClass(ptr long)
@ stdcall PsSetProcessSecurityPort(ptr ptr)
@ stdcall PsSetProcessWin32Process(ptr ptr ptr)
@ stdcall PsSetProcessWindowStation(ptr ptr)
@ stdcall PsSetThreadHardErrorsAreDisabled(ptr long)
@ stdcall PsSetThreadWin32Thread(ptr ptr ptr)
@ stdcall PsTerminateSystemThread(long)
@ extern PsThreadType
@ stdcall PsWrapApcWow64Thread(ptr ptr)
@ stdcall -arch=win32 READ_REGISTER_BUFFER_UCHAR(ptr ptr long)
@ stdcall -arch=win32 READ_REGISTER_BUFFER_ULONG(ptr ptr long)
@ stdcall -arch=win32 READ_REGISTER_BUFFER_USHORT(ptr ptr long)
@ stdcall -arch=win32 READ_REGISTER_UCHAR(ptr)
@ stdcall -arch=win32 READ_REGISTER_ULONG(ptr)
@ stdcall -arch=win32 READ_REGISTER_USHORT(ptr)
@ stdcall RtlAbsoluteToSelfRelativeSD(ptr ptr ptr)
@ stdcall RtlAddAccessAllowedAce(ptr long long ptr)
@ stdcall RtlAddAccessAllowedAceEx(ptr long long long ptr)
@ stdcall RtlAddAce(ptr long long ptr long)
@ stdcall RtlAddAtomToAtomTable(ptr wstr ptr)
@ stdcall RtlAddRange(ptr long long long long long long ptr ptr)
@ stdcall RtlAllocateHeap(ptr long long)
@ stdcall RtlAnsiCharToUnicodeChar(ptr)
@ stdcall RtlAnsiStringToUnicodeSize(ptr) RtlxAnsiStringToUnicodeSize
@ stdcall RtlAnsiStringToUnicodeString(ptr ptr long)
@ stdcall RtlAppendAsciizToString(ptr str)
@ stdcall RtlAppendStringToString(ptr ptr)
@ stdcall RtlAppendUnicodeStringToString(ptr ptr)
@ stdcall RtlAppendUnicodeToString(ptr wstr)
@ stdcall RtlAreAllAccessesGranted(long long)
@ stdcall RtlAreAnyAccessesGranted(long long)
@ stdcall RtlAreBitsClear(ptr long long)
@ stdcall RtlAreBitsSet(ptr long long)
@ stdcall RtlAssert(str str long str)
@ stdcall RtlCaptureContext(ptr)
@ stdcall RtlCaptureStackBackTrace(long long ptr ptr)
@ stdcall RtlCharToInteger(str long ptr)
@ stdcall RtlCheckRegistryKey(long wstr)
@ stdcall RtlClearAllBits(ptr)
@ stdcall RtlClearBit(ptr long)
@ stdcall RtlClearBits(ptr long long)
@ stdcall RtlCompareMemory(ptr ptr long)
@ stdcall RtlCompareMemoryUlong(ptr long long)
@ stdcall RtlCompareString(ptr ptr long)
@ stdcall RtlCompareUnicodeString(ptr ptr long)
@ stdcall RtlCompressBuffer(long ptr long ptr long long ptr ptr)
@ stdcall RtlCompressChunks(ptr long ptr long ptr long ptr)
@ stdcall RtlConvertLongToLargeInteger(long)
@ stdcall RtlConvertSidToUnicodeString(ptr ptr long)
@ stdcall RtlConvertUlongToLargeInteger(long)
@ stdcall RtlCopyLuid(ptr ptr)
@ stdcall -arch=win64 RtlCopyMemory(ptr ptr int64) memmove
@ stdcall -arch=win64 RtlCopyMemoryNonTemporal(ptr ptr int64) memmove
@ stdcall RtlCopyRangeList(ptr ptr)
@ stdcall RtlCopySid(long ptr ptr)
@ stdcall RtlCopyString(ptr ptr)
@ stdcall RtlComputeCrc32(long ptr long)
@ stdcall RtlContractHashTable(ptr)
@ stdcall RtlCopyUnicodeString(ptr ptr)
@ stdcall RtlCreateAcl(ptr long long)
@ stdcall RtlCreateAtomTable(long ptr)
@ stdcall RtlCreateHashTable(ptr long long)
@ stdcall RtlCreateHeap(long ptr long long ptr ptr)
@ stdcall RtlCreateRegistryKey(long wstr)
@ stdcall RtlCreateSecurityDescriptor(ptr long)
@ stdcall RtlCreateSystemVolumeInformationFolder(ptr)
@ stdcall RtlCreateUnicodeString(ptr wstr)
@ stdcall RtlCustomCPToUnicodeN(ptr wstr long ptr ptr long)
@ stdcall RtlDecompressBuffer(long ptr long ptr long ptr)
@ stdcall RtlDecompressChunks(ptr long ptr long ptr long ptr)
@ stdcall RtlDecompressFragment(long ptr long ptr long long ptr ptr)
@ stdcall RtlDelete(ptr)
@ stdcall RtlDeleteAce(ptr long)
@ stdcall RtlDeleteAtomFromAtomTable(ptr ptr)
@ stdcall RtlDeleteHashTable(ptr)
@ stdcall RtlDeleteElementGenericTable(ptr ptr)
@ stdcall RtlDeleteElementGenericTableAvl(ptr ptr)
@ stdcall RtlDeleteNoSplay(ptr ptr)
@ stdcall RtlDeleteOwnersRanges(ptr ptr)
@ stdcall RtlDeleteRange(ptr long long long long ptr)
@ stdcall RtlDeleteRegistryValue(long wstr wstr)
@ stdcall RtlDescribeChunk(long ptr ptr ptr ptr)
@ stdcall RtlDestroyAtomTable(ptr)
@ stdcall RtlDestroyHeap(ptr)
@ stdcall RtlDowncaseUnicodeString(ptr ptr long)
@ stdcall RtlEmptyAtomTable(ptr long)
@ stdcall RtlEndEnumerationHashTable(ptr ptr)
@ stdcall RtlEndWeakEnumerationHashTable(ptr ptr)
@ stdcall -arch=win32 RtlEnlargedIntegerMultiply(long long)
@ stdcall -arch=win32 RtlEnlargedUnsignedDivide(long long long ptr)
@ stdcall -arch=win32 RtlEnlargedUnsignedMultiply(long long)
@ stdcall RtlEnumerateEntryHashTable(ptr ptr)
@ stdcall RtlEnumerateGenericTable(ptr long)
@ stdcall RtlEnumerateGenericTableAvl(ptr long)
@ stdcall RtlEnumerateGenericTableLikeADirectory(ptr ptr ptr long ptr ptr ptr)
@ stdcall RtlEnumerateGenericTableWithoutSplaying(ptr ptr)
@ stdcall RtlEnumerateGenericTableWithoutSplayingAvl(ptr ptr)
@ stdcall RtlEqualLuid(ptr ptr)
@ stdcall RtlExpandHashTable(ptr)
@ stdcall RtlEqualSid(ptr ptr)
@ stdcall RtlEqualString(ptr ptr long)
@ stdcall RtlEqualUnicodeString(ptr ptr long)
@ stdcall -arch=win32 RtlExtendedIntegerMultiply(long long long)
@ stdcall -arch=win32 RtlExtendedLargeIntegerDivide(long long long ptr)
@ stdcall -arch=win32 RtlExtendedMagicDivide(long long long long long)
@ stdcall RtlFillMemory(ptr long long)
@ stdcall -arch=!x86_64 RtlFillMemoryUlong(ptr long long)
@ stdcall -arch=arm64,riscv64 RtlFillMemoryUlonglong(ptr long int64)
@ stdcall RtlFindClearBits(ptr long long)
@ stdcall RtlFindClearBitsAndSet(ptr long long)
@ stdcall RtlFindClearRuns(ptr ptr long long)
@ stdcall RtlFindFirstRunClear(ptr ptr)
@ stdcall RtlFindLastBackwardRunClear(ptr long ptr)
@ stdcall RtlFindLeastSignificantBit(long long)
@ stdcall RtlFindLongestRunClear(ptr ptr)
@ stdcall RtlFindMessage(ptr long long long ptr)
@ stdcall RtlFindMostSignificantBit(long long)
@ stdcall RtlFindNextForwardRunClear(ptr long ptr)
@ stdcall RtlFindRange(ptr long long long long long long long long ptr ptr ptr)
@ stdcall RtlFindSetBits(ptr long long)
@ stdcall RtlFindSetBitsAndClear(ptr long long)
@ stdcall RtlFindUnicodePrefix(ptr ptr long)
@ stdcall RtlFormatCurrentUserKeyPath(ptr)
@ stdcall RtlFreeAnsiString(ptr)
@ stdcall RtlFreeHeap(ptr long ptr)
@ stdcall RtlFreeOemString(ptr)
@ stdcall RtlFreeRangeList(ptr)
@ stdcall RtlFreeUnicodeString(ptr)
@ stdcall RtlGUIDFromString(ptr ptr)
@ stdcall RtlGenerate8dot3Name(ptr long ptr ptr)
@ stdcall RtlGetAce(ptr long ptr)
@ stdcall RtlGetCallersAddress(ptr ptr)
@ stdcall RtlGetCompressionWorkSpaceSize(long ptr ptr)
@ stdcall RtlGetDaclSecurityDescriptor(ptr ptr ptr ptr)
@ stdcall RtlGetDefaultCodePage(ptr ptr)
@ stdcall RtlGetElementGenericTable(ptr long)
@ stdcall RtlGetElementGenericTableAvl(ptr long)
@ stdcall RtlGetFirstRange(ptr ptr ptr)
@ stdcall RtlGetGroupSecurityDescriptor(ptr ptr ptr)
@ stdcall RtlGetNextEntryHashTable(ptr ptr)
@ stdcall RtlGetNextRange(ptr ptr long)
@ stdcall RtlGetNtGlobalFlags()
@ stdcall RtlGetOwnerSecurityDescriptor(ptr ptr ptr)
@ stdcall RtlGetSaclSecurityDescriptor(ptr ptr ptr ptr)
@ stdcall RtlGetSetBootStatusData(ptr long long ptr long long)
@ stdcall RtlGetVersion(ptr)
@ stdcall RtlHashUnicodeString(ptr long long ptr)
@ stdcall RtlImageDirectoryEntryToData(ptr long long ptr)
@ stdcall RtlImageNtHeader(ptr)
@ stdcall RtlInitAnsiString(ptr str)
@ stdcall RtlInitAnsiStringEx(ptr str)
@ stdcall RtlInitCodePageTable(ptr ptr)
@ stdcall RtlInitString(ptr str)
@ stdcall RtlInitEnumerationHashTable(ptr ptr)
@ stdcall RtlInitUnicodeString(ptr wstr)
@ stdcall RtlInitWeakEnumerationHashTable(ptr ptr)
@ stdcall RtlInitUnicodeStringEx(ptr wstr)
@ stdcall RtlInitializeBitMap(ptr ptr long)
@ stdcall RtlInitializeGenericTable(ptr ptr ptr ptr ptr)
@ stdcall RtlInitializeGenericTableAvl(ptr ptr ptr ptr ptr)
@ stdcall RtlInitializeRangeList(ptr)
@ stdcall RtlInitializeSid(ptr ptr long)
@ stdcall RtlInitializeUnicodePrefix(ptr)
@ stdcall RtlInsertElementGenericTable(ptr ptr long ptr)
@ stdcall RtlInsertEntryHashTable(ptr ptr long ptr)
@ stdcall RtlInsertElementGenericTableAvl(ptr ptr long ptr)
@ stdcall RtlInsertElementGenericTableFull(ptr ptr long ptr ptr long)
@ stdcall RtlInsertElementGenericTableFullAvl(ptr ptr long ptr ptr ptr)
@ stdcall RtlInsertUnicodePrefix(ptr ptr ptr)
@ stdcall RtlInt64ToUnicodeString(long long long ptr)
@ stdcall RtlIntegerToChar(long long long ptr)
@ stdcall RtlIntegerToUnicode(long long long ptr)
@ stdcall RtlIntegerToUnicodeString(long long ptr)
@ stdcall RtlInvertRangeList(ptr ptr)
@ stdcall RtlIpv4AddressToStringA(ptr ptr)
@ stdcall RtlIpv4AddressToStringExA(ptr long ptr ptr)
@ stdcall RtlIpv4AddressToStringExW(ptr long ptr ptr)
@ stdcall RtlIpv4AddressToStringW(ptr ptr)
@ stdcall RtlIpv4StringToAddressA(str long ptr ptr)
@ stdcall RtlIpv4StringToAddressExA(str long ptr ptr)
@ stdcall RtlIpv4StringToAddressExW(wstr long ptr ptr)
@ stdcall RtlIpv4StringToAddressW(wstr long ptr ptr)
@ stdcall RtlIpv6AddressToStringA(ptr ptr)
@ stdcall RtlIpv6AddressToStringExA(ptr long long ptr ptr)
@ stdcall RtlIpv6AddressToStringExW(ptr long long ptr ptr)
@ stdcall RtlIpv6AddressToStringW(ptr ptr)
@ stdcall RtlIpv6StringToAddressA(str ptr ptr)
@ stdcall RtlIpv6StringToAddressExA(str ptr ptr ptr)
@ stdcall RtlIpv6StringToAddressExW(wstr ptr ptr ptr)
@ stdcall RtlIpv6StringToAddressW(wstr ptr ptr)
@ stdcall RtlIsGenericTableEmpty(ptr)
@ stdcall RtlIsGenericTableEmptyAvl(ptr)
@ stdcall RtlIsNameLegalDOS8Dot3(ptr ptr ptr)
@ stdcall RtlIsRangeAvailable(ptr long long long long long long ptr ptr ptr)
@ stdcall RtlIsValidOemCharacter(ptr)
@ stdcall -arch=win32 RtlLargeIntegerAdd(long long long long)
@ stdcall -arch=win32 RtlLargeIntegerArithmeticShift(long long long)
@ stdcall -arch=win32 RtlLargeIntegerDivide(long long long long ptr)
@ stdcall -arch=win32 RtlLargeIntegerNegate(long long)
@ stdcall -arch=win32 RtlLargeIntegerShiftLeft(long long long)
@ stdcall -arch=win32 RtlLargeIntegerShiftRight(long long long)
@ stdcall -arch=win32 RtlLargeIntegerSubtract(long long long long)
@ stdcall RtlLengthRequiredSid(long)
@ stdcall RtlLengthSecurityDescriptor(ptr)
@ stdcall RtlLengthSid(ptr)
@ stdcall RtlLockBootStatusData(ptr)
@ stdcall RtlLookupAtomInAtomTable(ptr wstr ptr)
@ stdcall RtlLookupElementGenericTable(ptr ptr)
@ stdcall RtlLookupEntryHashTable(ptr long ptr)
@ stdcall RtlLookupElementGenericTableAvl(ptr ptr)
@ stdcall RtlLookupElementGenericTableFull(ptr ptr ptr ptr)
@ stdcall RtlLookupElementGenericTableFullAvl(ptr ptr ptr ptr)
@ cdecl -arch=win64,ppc RtlLookupFunctionEntry(double ptr ptr)
@ stdcall RtlMapGenericMask(ptr ptr)
@ stdcall RtlMapSecurityErrorToNtStatus(long)
@ stdcall RtlMergeRangeLists(ptr ptr ptr long)
@ stdcall RtlMoveMemory(ptr ptr long)
@ stdcall RtlMultiByteToUnicodeN(ptr long ptr str long)
@ stdcall RtlMultiByteToUnicodeSize(ptr str long)
@ stdcall RtlNextUnicodePrefix(ptr long)
@ stdcall RtlNtStatusToDosError(long)
@ stdcall RtlNtStatusToDosErrorNoTeb(long)
@ stdcall RtlNumberGenericTableElements(ptr)
@ stdcall RtlNumberGenericTableElementsAvl(ptr)
@ stdcall RtlNumberOfClearBits(ptr)
@ stdcall RtlNumberOfSetBits(ptr)
@ stdcall RtlOemStringToCountedUnicodeString(ptr ptr long)
@ stdcall RtlOemStringToUnicodeSize(ptr) RtlxOemStringToUnicodeSize
@ stdcall RtlOemStringToUnicodeString(ptr ptr long)
@ stdcall RtlOemToUnicodeN(wstr long ptr ptr long)
@ cdecl -arch=win64 RtlPcToFileHeader(ptr ptr)
@ stdcall RtlPinAtomInAtomTable(ptr ptr)
@ fastcall RtlPrefetchMemoryNonTemporal(ptr long)
@ stdcall RtlPrefixString(ptr ptr long)
@ stdcall RtlPrefixUnicodeString(ptr ptr long)
@ stdcall RtlQueryAtomInAtomTable(ptr long ptr ptr ptr ptr)
@ stdcall RtlQueryRegistryValues(long wstr ptr ptr ptr)
@ stdcall RtlQueryTimeZoneInformation(ptr)
@ stdcall RtlRaiseException(ptr)
@ stdcall RtlRandom(ptr)
@ stdcall RtlRandomEx(ptr)
@ stdcall RtlRealPredecessor(ptr)
@ stdcall RtlRealSuccessor(ptr)
@ stdcall RtlRemoveEntryHashTable(ptr ptr ptr)
@ stdcall RtlRemoveUnicodePrefix(ptr ptr)
@ stdcall RtlReserveChunk(long ptr ptr ptr long)
@ cdecl -arch=win64 RtlRestoreContext(ptr ptr)
@ stdcall RtlSecondsSince1970ToTime(long ptr)
@ stdcall RtlSecondsSince1980ToTime(long ptr)
@ stdcall RtlSelfRelativeToAbsoluteSD(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall RtlSelfRelativeToAbsoluteSD2(ptr long)
@ stdcall RtlSetAllBits(ptr)
@ stdcall RtlSetBit(ptr long)
@ stdcall RtlSetBits(ptr long long)
@ stdcall RtlSetDaclSecurityDescriptor(ptr long ptr long)
@ stdcall RtlSetGroupSecurityDescriptor(ptr ptr long)
@ stdcall RtlSetOwnerSecurityDescriptor(ptr ptr long)
@ stdcall RtlSetSaclSecurityDescriptor(ptr long ptr long)
@ stdcall RtlSetTimeZoneInformation(ptr)
@ stdcall RtlSizeHeap(ptr long ptr)
@ stdcall RtlSplay(ptr)
@ stdcall RtlStringFromGUID(ptr ptr)
@ stdcall RtlSubAuthorityCountSid(ptr)
@ stdcall RtlSubAuthoritySid(ptr long)
@ stdcall RtlSubtreePredecessor(ptr)
@ stdcall RtlSubtreeSuccessor(ptr)
@ stdcall RtlTestBit(ptr long)
@ stdcall RtlTimeFieldsToTime(ptr ptr)
@ stdcall RtlTimeToElapsedTimeFields(ptr ptr)
@ stdcall RtlTimeToSecondsSince1970(ptr ptr)
@ stdcall RtlTimeToSecondsSince1980(ptr ptr)
@ stdcall RtlTimeToTimeFields(ptr ptr)
@ stdcall RtlTraceDatabaseAdd(ptr long ptr ptr)
@ stdcall RtlTraceDatabaseCreate(long ptr long long ptr)
@ stdcall RtlTraceDatabaseDestroy(ptr)
@ stdcall RtlTraceDatabaseEnumerate(ptr ptr ptr)
@ stdcall RtlTraceDatabaseFind(ptr long ptr ptr)
@ stdcall RtlTraceDatabaseLock(ptr)
@ stdcall RtlTraceDatabaseUnlock(ptr)
@ stdcall RtlTraceDatabaseValidate(ptr)
@ fastcall -arch=i386,arm,arm64 RtlUlongByteSwap(long)
@ fastcall -arch=i386,arm,arm64 RtlUlonglongByteSwap(long long)
@ stdcall RtlUnicodeStringToAnsiSize(ptr) RtlxUnicodeStringToAnsiSize
@ stdcall RtlUnicodeStringToAnsiString(ptr ptr long)
@ stdcall RtlUnicodeStringToCountedOemString(ptr ptr long)
@ stdcall RtlUnicodeStringToInteger(ptr long ptr)
@ stdcall RtlUnicodeStringToOemSize(ptr) RtlxUnicodeStringToOemSize
@ stdcall RtlUnicodeStringToOemString(ptr ptr long)
@ stdcall RtlUnicodeToCustomCPN(ptr ptr long ptr wstr long)
@ stdcall RtlUnicodeToMultiByteN(ptr long ptr wstr long)
@ stdcall RtlUnicodeToMultiByteSize(ptr wstr long)
@ stdcall RtlUnicodeToOemN(ptr long ptr wstr long)
@ stdcall RtlUnicodeToUTF8N(ptr long ptr wstr long)
@ stdcall RtlUnlockBootStatusData(ptr)
@ stdcall RtlUnwind(ptr ptr ptr ptr)
@ stdcall -arch=arm,win64 RtlUnwindEx(ptr ptr ptr ptr ptr ptr)
@ stdcall RtlUpcaseUnicodeChar(long)
@ stdcall RtlUpcaseUnicodeString(ptr ptr long)
@ stdcall RtlUpcaseUnicodeStringToAnsiString(ptr ptr long)
@ stdcall RtlUpcaseUnicodeStringToCountedOemString(ptr ptr long)
@ stdcall RtlUpcaseUnicodeStringToOemString(ptr ptr long)
@ stdcall RtlUpcaseUnicodeToCustomCPN(ptr ptr long ptr wstr long)
@ stdcall RtlUpcaseUnicodeToMultiByteN(ptr long ptr wstr long)
@ stdcall RtlUpcaseUnicodeToOemN(ptr long ptr wstr long)
@ stdcall RtlUpperChar(long)
@ stdcall RtlUpperString(ptr ptr)
@ fastcall -arch=i386,arm,arm64 RtlUshortByteSwap(long)
@ stdcall RtlValidRelativeSecurityDescriptor(ptr long long)
@ stdcall RtlValidSecurityDescriptor(ptr)
@ stdcall RtlValidSid(ptr)
@ stdcall RtlVerifyVersionInfo(ptr long long long)
@ stdcall -arch=!i386 RtlVirtualUnwind(long int64 int64 ptr ptr ptr ptr ptr)
@ stdcall RtlVolumeDeviceToDosName(ptr ptr) IoVolumeDeviceToDosName
@ stdcall RtlWalkFrameChain(ptr long long)
@ stdcall RtlWeaklyEnumerateEntryHashTable(ptr ptr)
@ stdcall RtlWriteRegistryValue(long wstr wstr long ptr long)
@ stdcall RtlZeroHeap(ptr long)
@ stdcall RtlZeroMemory(ptr long)
@ stdcall RtlxAnsiStringToUnicodeSize(ptr)
@ stdcall RtlxOemStringToUnicodeSize(ptr)
@ stdcall RtlxUnicodeStringToAnsiSize(ptr)
@ stdcall RtlxUnicodeStringToOemSize(ptr)
@ stdcall SeAccessCheck(ptr ptr ptr long long ptr ptr long ptr ptr)
@ stdcall SeAppendPrivileges(ptr ptr)
@ stdcall SeAssignSecurity(ptr ptr ptr long ptr ptr ptr)
@ stdcall SeAssignSecurityEx(ptr ptr ptr ptr long long ptr ptr ptr)
@ stdcall SeAuditHardLinkCreation(ptr ptr long)
@ stdcall SeAuditingFileEvents(long ptr)
@ stdcall SeAuditingFileEventsWithContext(long ptr ptr)
@ stdcall SeAuditingFileOrGlobalEvents(long ptr ptr)
@ stdcall SeAuditingHardLinkEvents(long ptr)
@ stdcall SeAuditingHardLinkEventsWithContext(long ptr ptr)
@ stdcall SeCaptureSecurityDescriptor(ptr long long long ptr)
@ stdcall SeCaptureSubjectContext(ptr)
@ stdcall SeCloseObjectAuditAlarm(ptr ptr long)
@ stdcall SeCreateAccessState(ptr ptr long ptr)
@ stdcall SeCreateClientSecurity(ptr ptr long ptr)
@ stdcall SeCreateClientSecurityFromSubjectContext(ptr ptr long ptr)
@ stdcall SeDeassignSecurity(ptr)
@ stdcall SeDeleteAccessState(ptr)
@ stdcall SeDeleteObjectAuditAlarm(ptr ptr)
@ extern SeExports
@ stdcall SeFilterToken(ptr long ptr ptr ptr ptr)
@ stdcall SeFreePrivileges(ptr)
@ stdcall SeImpersonateClient(ptr ptr)
@ stdcall SeImpersonateClientEx(ptr ptr)
@ stdcall SeLockSubjectContext(ptr)
@ stdcall SeMarkLogonSessionForTerminationNotification(ptr)
@ stdcall SeOpenObjectAuditAlarm(ptr ptr ptr ptr ptr long long long ptr)
@ stdcall SeOpenObjectForDeleteAuditAlarm(ptr ptr ptr ptr ptr long long long ptr)
@ stdcall SePrivilegeCheck(ptr ptr long)
@ stdcall SePrivilegeObjectAuditAlarm(ptr ptr long ptr long long)
@ extern SePublicDefaultDacl
@ stdcall SeQueryAuthenticationIdToken(ptr ptr)
@ stdcall SeQueryInformationToken(ptr long ptr)
@ stdcall SeQuerySecurityDescriptorInfo(ptr ptr ptr ptr)
@ stdcall SeQuerySessionIdToken(ptr ptr)
@ stdcall SeRegisterLogonSessionTerminatedRoutine(ptr)
@ stdcall SeReleaseSecurityDescriptor(ptr long long)
@ stdcall SeReleaseSubjectContext(ptr)
@ stdcall SeReportSecurityEvent(long ptr ptr ptr)
@ stdcall SeSetAccessStateGenericMapping(ptr ptr)
@ stdcall SeSetAuditParameter(ptr long long ptr)
@ stdcall SeSetSecurityDescriptorInfo(ptr ptr ptr ptr long ptr)
@ stdcall SeSetSecurityDescriptorInfoEx(ptr ptr ptr ptr long long ptr)
@ stdcall SeSinglePrivilegeCheck(long long long)
@ extern SeSystemDefaultDacl
@ stdcall SeTokenImpersonationLevel(ptr)
@ stdcall SeTokenIsAdmin(ptr)
@ stdcall SeTokenIsRestricted(ptr)
@ extern SeTokenObjectType
@ stdcall SeTokenType(ptr)
@ stdcall SeUnlockSubjectContext(ptr)
@ stdcall SeUnregisterLogonSessionTerminatedRoutine(ptr)
@ stdcall SeValidSecurityDescriptor(long ptr)
@ stdcall VerSetConditionMask(long long long long)
@ cdecl VfFailDeviceNode(ptr long long long ptr ptr ptr)
@ cdecl VfFailDriver(long long long ptr ptr ptr)
@ cdecl VfFailSystemBIOS(long long long ptr ptr ptr)
@ stdcall VfIsVerificationEnabled(long ptr)
@ stdcall -arch=win32 WRITE_REGISTER_BUFFER_UCHAR(ptr ptr long)
@ stdcall -arch=win32 WRITE_REGISTER_BUFFER_ULONG(ptr ptr long)
@ stdcall -arch=win32 WRITE_REGISTER_BUFFER_USHORT(ptr ptr long)
@ stdcall -arch=win32 WRITE_REGISTER_UCHAR(ptr long)
@ stdcall -arch=win32 WRITE_REGISTER_ULONG(ptr long)
@ stdcall -arch=win32 WRITE_REGISTER_USHORT(ptr long)
@ stdcall WmiFlushTrace(ptr)
@ fastcall WmiGetClock(long ptr)
@ stdcall WmiQueryTrace(ptr)
@ stdcall WmiQueryTraceInformation(long ptr long ptr ptr)
@ stdcall WmiStartTrace(ptr)
@ stdcall WmiStopTrace(ptr)
@ fastcall WmiTraceFastEvent(ptr)
@ varargs WmiTraceMessage(int64 long ptr long)
@ stdcall WmiTraceMessageVa(int64 long ptr long ptr)
@ stdcall WmiUpdateTrace(ptr)
@ stdcall XIPDispatch(long ptr long)
@ stdcall ZwAccessCheckAndAuditAlarm(ptr ptr ptr ptr ptr long ptr long ptr ptr ptr)
@ stdcall ZwAddBootEntry(ptr long)
@ stdcall ZwAddDriverEntry(ptr long)
@ stdcall ZwAdjustPrivilegesToken(ptr long ptr long ptr ptr)
@ stdcall ZwAlertThread(ptr)
@ stdcall -version=0x600+ ZwAllocateReserveObject(ptr ptr long)
@ stdcall ZwAllocateVirtualMemory(ptr ptr long ptr long long)
@ stdcall ZwAllocateVirtualMemoryEx(ptr ptr ptr long long ptr long)
@ stdcall ZwAssignProcessToJobObject(ptr ptr)
@ stdcall ZwCancelIoFile(ptr ptr)
@ stdcall ZwCancelIoFileEx(ptr ptr ptr)
@ stdcall ZwCancelTimer(ptr ptr)
@ stdcall ZwClearEvent(ptr)
@ stdcall ZwClose(ptr)
@ stdcall ZwCloseObjectAuditAlarm(ptr ptr long)
@ stdcall ZwConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall ZwAlpcAcceptConnectPort(ptr ptr long ptr ptr ptr ptr ptr long)
@ stdcall ZwAlpcCancelMessage(ptr long ptr)
@ stdcall ZwAlpcConnectPort(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr)
@ stdcall ZwAlpcConnectPortEx(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr)
@ stdcall ZwAlpcCreatePort(ptr ptr ptr)
@ stdcall ZwAlpcCreatePortSection(ptr long ptr long ptr ptr)
@ stdcall ZwAlpcCreateResourceReserve(ptr long long ptr)
@ stdcall ZwAlpcCreateSectionView(ptr long ptr)
@ stdcall ZwAlpcCreateSecurityContext(ptr long ptr)
@ stdcall ZwAlpcDeletePortSection(ptr long ptr)
@ stdcall ZwAlpcDeleteResourceReserve(ptr long long)
@ stdcall ZwAlpcDeleteSectionView(ptr long ptr)
@ stdcall ZwAlpcDeleteSecurityContext(ptr long ptr)
@ stdcall ZwAlpcDisconnectPort(ptr long)
@ stdcall ZwAlpcOpenSenderProcess(ptr ptr ptr long long ptr)
@ stdcall ZwAlpcOpenSenderThread(ptr ptr ptr long long ptr)
@ stdcall ZwAlpcQueryInformation(ptr long ptr long ptr)
@ stdcall ZwAlpcQueryInformationMessage(ptr ptr long ptr long ptr)
@ stdcall ZwAlpcSendWaitReceivePort(ptr long ptr ptr ptr ptr ptr ptr)
@ stdcall ZwAlpcSetInformation(ptr long ptr long)
@ stdcall ZwCreateDirectoryObject(ptr long ptr)
@ stdcall ZwCreateEvent(ptr long ptr long long)
@ stdcall ZwCreateFile(ptr long ptr ptr ptr long long long long ptr long)
@ stdcall ZwCreateJobObject(ptr long ptr)
@ stdcall ZwCreateKey(ptr long ptr long ptr long ptr)
@ stdcall ZwCreateSection(ptr long ptr ptr long long ptr)
@ stdcall ZwCreateSymbolicLinkObject(ptr long ptr ptr)
@ stdcall ZwCreateTimer(ptr long ptr long)
@ stdcall ZwDeleteBootEntry(long)
@ stdcall ZwDeleteDriverEntry(long)
@ stdcall ZwDeleteFile(ptr)
@ stdcall ZwDeleteKey(ptr)
@ stdcall ZwDeleteValueKey(ptr ptr)
@ stdcall ZwDeviceIoControlFile(ptr ptr ptr ptr ptr long ptr long ptr long)
@ stdcall ZwDisplayString(ptr)
@ stdcall ZwDuplicateObject(ptr ptr ptr ptr long long long)
@ stdcall ZwDuplicateToken(ptr long ptr long long ptr)
@ stdcall ZwEnumerateBootEntries(ptr ptr)
@ stdcall ZwEnumerateDriverEntries(ptr ptr)
@ stdcall ZwEnumerateKey(ptr long long ptr long ptr)
@ stdcall ZwEnumerateValueKey(ptr long long ptr long ptr)
@ stdcall ZwFlushInstructionCache(ptr ptr long)
@ stdcall ZwFlushKey(ptr)
@ stdcall ZwFlushProcessWriteBuffers()
@ stdcall ZwFlushVirtualMemory(ptr ptr ptr ptr)
@ stdcall ZwFreeVirtualMemory(ptr ptr ptr long)
@ stdcall ZwFsControlFile(ptr ptr ptr ptr ptr long ptr long ptr long)
@ stdcall ZwInitiatePowerAction(long long long long)
@ stdcall ZwIsProcessInJob(ptr ptr)
@ stdcall ZwLoadDriver(ptr)
@ stdcall ZwLoadKey(ptr ptr)
@ stdcall ZwMakeTemporaryObject(ptr)
@ stdcall ZwMapViewOfSection(ptr ptr ptr long long ptr ptr long long long)
@ stdcall ZwModifyBootEntry(ptr)
@ stdcall ZwModifyDriverEntry(ptr)
@ stdcall ZwNotifyChangeKey(ptr ptr ptr ptr ptr long long ptr long long)
@ stdcall ZwOpenDirectoryObject(ptr long ptr)
@ stdcall ZwOpenEvent(ptr long ptr)
@ stdcall ZwOpenFile(ptr long ptr ptr long long)
@ stdcall ZwOpenJobObject(ptr long ptr)
@ stdcall ZwOpenKey(ptr long ptr)
@ stdcall ZwOpenProcess(ptr long ptr ptr)
@ stdcall ZwOpenProcessToken(ptr long ptr)
@ stdcall ZwOpenProcessTokenEx(ptr long long ptr)
@ stdcall ZwOpenSection(ptr long ptr)
@ stdcall ZwOpenSymbolicLinkObject(ptr long ptr)
@ stdcall ZwOpenThread(ptr long ptr ptr)
@ stdcall ZwOpenThreadToken(ptr long long ptr)
@ stdcall ZwOpenThreadTokenEx(ptr long long long ptr)
@ stdcall ZwOpenTimer(ptr long ptr)
@ stdcall ZwPowerInformation(long ptr long ptr long)
@ stdcall ZwPulseEvent(ptr ptr)
@ stdcall ZwQueryBootEntryOrder(ptr ptr)
@ stdcall ZwQueryBootOptions(ptr ptr)
@ stdcall ZwQueryDefaultLocale(long ptr)
@ stdcall ZwQueryDefaultUILanguage(ptr)
@ stdcall ZwQueryDirectoryFile(ptr ptr ptr ptr ptr ptr long long long ptr long)
@ stdcall ZwQueryDirectoryObject(ptr ptr long long long ptr ptr)
@ stdcall ZwQueryDriverEntryOrder(ptr ptr)
@ stdcall ZwQueryEaFile(ptr ptr ptr long long ptr long ptr long)
@ stdcall ZwQueryFullAttributesFile(ptr ptr)
@ stdcall ZwQueryInformationFile(ptr ptr ptr long long)
@ stdcall ZwQueryInformationJobObject(ptr long ptr long ptr)
@ stdcall ZwQueryInformationProcess(ptr long ptr long ptr)
@ stdcall ZwQueryInformationThread(ptr long ptr long ptr)
@ stdcall ZwQueryInformationToken(ptr long long long ptr)
@ stdcall ZwQueryInstallUILanguage(ptr)
@ stdcall ZwQueryKey(ptr long ptr long ptr)
@ stdcall ZwQueryObject(ptr long ptr long ptr)
@ stdcall ZwQuerySection(ptr long ptr long ptr)
@ stdcall ZwQuerySecurityObject(ptr long ptr long ptr)
@ stdcall ZwQuerySymbolicLinkObject(ptr ptr ptr)
@ stdcall ZwQuerySystemInformation(long ptr long ptr)
@ stdcall ZwQueryValueKey(ptr ptr long ptr long ptr)
@ stdcall ZwQueryVolumeInformationFile(ptr ptr ptr long long)
@ stdcall ZwReadFile(ptr ptr ptr ptr ptr ptr long ptr ptr)
@ stdcall ZwReplaceKey(ptr ptr ptr)
@ stdcall ZwRequestWaitReplyPort(ptr ptr ptr)
@ stdcall ZwResetEvent(ptr ptr)
@ stdcall ZwRestoreKey(ptr ptr long)
@ stdcall ZwSaveKey(ptr ptr)
@ stdcall ZwSaveKeyEx(ptr ptr long)
@ stdcall ZwSecureConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall ZwSetBootEntryOrder(ptr ptr)
@ stdcall ZwSetBootOptions(ptr long)
@ stdcall ZwSetDefaultLocale(long long)
@ stdcall ZwSetDefaultUILanguage(long)
@ stdcall ZwSetDriverEntryOrder(ptr ptr)
@ stdcall ZwSetEaFile(ptr ptr ptr long)
@ stdcall ZwSetEvent(ptr ptr)
@ stdcall ZwSetInformationFile(ptr ptr ptr long long)
@ stdcall ZwSetInformationJobObject(ptr long ptr long)
@ stdcall ZwSetInformationObject(ptr long ptr long)
@ stdcall ZwSetInformationProcess(ptr long ptr long)
@ stdcall ZwSetInformationThread(ptr long ptr long)
@ stdcall -version=0x600+ ZwRemoveIoCompletionEx(ptr ptr long ptr ptr long)
@ stdcall -version=0x600+ ZwSetIoCompletionEx(ptr ptr long long long long)
@ stdcall ZwSetSecurityObject(ptr long ptr)
@ stdcall ZwSetSystemInformation(long ptr long)
@ stdcall ZwSetSystemTime(ptr ptr)
@ stdcall ZwSetTimer(ptr ptr ptr ptr long long ptr)
@ stdcall ZwSetValueKey(ptr ptr long long ptr long)
@ stdcall ZwSetVolumeInformationFile(ptr ptr ptr long long)
@ stdcall ZwTerminateJobObject(ptr long)
@ stdcall ZwTerminateProcess(ptr long)
@ stdcall ZwTranslateFilePath(ptr long ptr long)
@ stdcall ZwUnloadDriver(ptr)
@ stdcall ZwUnloadKey(ptr)
@ stdcall ZwUnmapViewOfSection(ptr ptr)
@ stdcall ZwWaitForMultipleObjects(long ptr long long ptr)
@ stdcall ZwWaitForSingleObject(ptr long ptr)
@ stdcall ZwWriteFile(ptr ptr ptr ptr ptr ptr long ptr ptr)
@ stdcall ZwYieldExecution()
@ cdecl -arch=!i386 __C_specific_handler(ptr long ptr ptr)
@ cdecl -arch=arm __jump_unwind()
@ cdecl -arch=x86_64,arm64 __chkstk()
;@ cdecl -arch=x86_64,arm64 __misaligned_access()
@ cdecl -arch=i386 _CIcos()
@ cdecl -arch=i386 _CIsin()
@ cdecl -arch=i386 _CIsqrt()
@ cdecl -arch=i386,arm64 _abnormal_termination()
@ cdecl -arch=i386 _alldiv()
@ cdecl -arch=i386 _alldvrm()
@ cdecl -arch=i386 _allmul()
@ cdecl -arch=i386 _alloca_probe()
@ cdecl -arch=i386 _allrem()
@ cdecl -arch=i386 _allshl()
@ cdecl -arch=i386 _allshr()
@ cdecl -arch=i386 _aulldiv()
@ cdecl -arch=i386 _aulldvrm()
@ cdecl -arch=i386 _aullrem()
@ cdecl -arch=i386 _aullshr()
@ cdecl -arch=i386,arm64 _except_handler2()
@ cdecl -arch=i386,arm64 _except_handler3()
@ cdecl -arch=i386,arm64 _global_unwind2()
@ cdecl _itoa()
@ cdecl _itow()
@ cdecl -arch=i386,arm64 _local_unwind2()
@ cdecl -arch=win64 _local_unwind()
@ cdecl _purecall()
@ cdecl -arch=arm,win64 _setjmp(ptr ptr)
@ cdecl -arch=arm,win64 _setjmpex(ptr ptr)
@ cdecl _snprintf()
@ cdecl _snwprintf()
@ cdecl _stricmp()
@ cdecl _strlwr()
@ cdecl _strnicmp()
@ cdecl _strnset()
@ cdecl _strrev()
@ cdecl _strset()
@ cdecl _strupr()
@ cdecl -version=0x400-0x502 -impsym _swprintf() swprintf # Compatibility with pre NT6
@ cdecl -version=0x600+ _swprintf()
@ cdecl _vsnprintf()
@ cdecl _vsnwprintf()
@ cdecl _wcsicmp()
@ cdecl _wcslwr()
@ cdecl _wcsnicmp()
@ cdecl _wcsnset()
@ cdecl _wcsrev()
@ cdecl _wcsupr()
@ cdecl atoi()
@ cdecl atol()
@ cdecl isdigit()
@ cdecl islower()
@ cdecl isprint()
@ cdecl isspace()
@ cdecl isupper()
@ cdecl isxdigit()
@ cdecl -arch=arm,win64 longjmp(ptr long)
@ cdecl mbstowcs()
@ cdecl mbtowc()
@ cdecl memchr()
@ cdecl memcmp()
@ cdecl memcpy()
@ cdecl memmove()
@ cdecl memset()
@ cdecl qsort()
@ cdecl rand()
@ varargs sprintf(ptr str)
@ cdecl srand()
@ cdecl strcat()
@ cdecl strchr()
@ cdecl strcmp()
@ cdecl strcpy()
@ cdecl strlen()
@ cdecl strncat()
@ cdecl strncmp()
@ cdecl strncpy()
@ cdecl strrchr()
@ cdecl strspn()
@ cdecl strstr()
@ cdecl swprintf() _swprintf # Non-conforming swprintf
@ cdecl tolower()
@ cdecl toupper() toupper_nt_mb
@ cdecl towlower()
@ cdecl towupper()
@ stdcall vDbgPrintEx(long long str ptr)
@ stdcall vDbgPrintExWithPrefix(str long long str ptr)
@ cdecl vsprintf(ptr str ptr)
@ cdecl wcscat()
@ cdecl wcschr()
@ cdecl wcscmp()
@ cdecl wcscpy()
@ cdecl wcscspn()
@ cdecl wcslen()
@ cdecl wcsncat()
@ cdecl wcsncmp()
@ cdecl wcsncpy()
@ cdecl wcsrchr()
@ cdecl wcsspn()
@ cdecl wcsstr()
@ cdecl wcstombs()
@ cdecl wctomb()

# FIXME: check if this is correct
@ stdcall -arch=arm __dtoi64()
@ stdcall -arch=arm __dtou64()
@ stdcall -arch=arm __i64tod()
@ stdcall -arch=arm __u64tod()
@ stdcall -arch=arm __rt_sdiv()
@ stdcall -arch=arm __rt_sdiv64()
@ stdcall -arch=arm __rt_udiv()
@ stdcall -arch=arm __rt_udiv64()
@ stdcall -arch=arm __rt_srsh()

; HAL dependencies
@ stdcall -arch=arm64,riscv64,ppc KfLowerIrql(long)
@ stdcall -arch=arm64,riscv64,ppc KeGetCurrentIrql()
@ stdcall -arch=x86_64 KeGetCurrentIrql() KxGetCurrentIrql
; ARM64 SMP diagnostics (smpdbg) recorders, called from the HAL
@ stdcall -arch=arm64 SmpDbgTimerBegin(long long)
@ stdcall -arch=arm64 SmpDbgTimerEoi(long long)
@ stdcall -arch=arm64 SmpDbgTimerReject(long long)
@ stdcall -arch=arm64 KxSaveFloatingPointState(ptr)
@ stdcall -arch=arm64 KxRestoreFloatingPointState(ptr)
@ stdcall -arch=ppc KeRaiseIrqlToSynchLevel()

# ==========================================================================
# Win11 ARM64 export parity (arm64 only). Generated batch; see commit msg.
# ==========================================================================
@ stdcall -arch=riscv64 HalIsHyperThreadingEnabled() hal.HalIsHyperThreadingEnabled
# --- Already-implemented ntoskrnl functions, now exported on arm64 ---
@ stdcall -arch=win64 ExBlockPushLock()
@ stdcall -arch=win64 ExTimedWaitForUnblockPushLock()
@ stdcall -arch=win64 ExTryToAcquireResourceExclusiveLite()
@ stdcall -arch=win64 ExWaitForUnblockPushLock()
@ stdcall -arch=win64 FsRtlOplockBreakToNone()
@ stdcall -arch=arm64 KdLogDbgPrint()
@ stdcall -arch=win64 KeAlertThread()
@ stdcall -arch=win64 KeRemoveQueueApc()
@ stdcall -arch=win64 KeTestAlertThread()
@ stdcall -arch=arm64 KiDispatchInterrupt()
@ stdcall -arch=win64 MmCopyVirtualMemory()
@ stdcall -arch=arm64 MmLoadSystemImage()
@ stdcall MmMapViewInSystemSpaceEx(ptr ptr ptr ptr long)
@ stdcall -arch=arm64 MmUnloadSystemImage()
@ stdcall -arch=win64 NtEnumerateSystemEnvironmentValuesEx()
@ stdcall -arch=win64 NtReadFileScatter()
@ stdcall -arch=win64 NtSetInformationToken()
@ stdcall -arch=win64 NtWriteFileGather()
@ stdcall ObDereferenceObjectDeferDelete(ptr)
@ stdcall -arch=win64 ObDuplicateObject()
@ stdcall ObIsKernelHandle(ptr)
@ fastcall ObReferenceObjectSafe(ptr)
@ stdcall -arch=win64 PsReferenceProcessFilePointer()
@ stdcall -arch=win64 PsResumeProcess()
@ stdcall -arch=win64 PsSuspendProcess()
@ stdcall -arch=win64 RtlAddAccessAllowedObjectAce()
@ stdcall -arch=win64 RtlAddAccessDeniedAceEx()
@ stdcall -arch=win64 RtlAddAccessDeniedObjectAce()
@ stdcall -arch=win64 RtlAddAuditAccessAceEx()
@ stdcall -arch=win64 RtlAddAuditAccessObjectAce()
@ stdcall -arch=win64 RtlCopyLuidAndAttributesArray()
@ stdcall -arch=win64 RtlCopySidAndAttributesArray()
@ stdcall -arch=win64 RtlCreateUnicodeStringFromAsciiz()
@ stdcall RtlCreateUserThread(ptr ptr long long long long ptr ptr ptr ptr)
@ stdcall -arch=win64 RtlCultureNameToLCID()
@ stdcall RtlDowncaseUnicodeChar(long)
@ stdcall RtlDuplicateUnicodeString(long ptr ptr)
@ stdcall RtlFindExportedRoutineByName(ptr str)
@ stdcall -arch=win64 RtlFindNextForwardRunSet()
@ stdcall -arch=win64 RtlFirstFreeAce()
@ stdcall -arch=win64 RtlFormatMessage()
@ stdcall -arch=win64 RtlGetControlSecurityDescriptor()
@ stdcall -arch=win64 RtlGetNtProductType()
@ stdcall -arch=win64 RtlImageNtHeaderEx()
@ stdcall -arch=win64 RtlLCIDToCultureName()
@ stdcall -arch=win64 RtlLargeIntegerToChar()
@ stdcall -arch=win64 RtlLocalTimeToSystemTime()
@ stdcall -arch=win64 RtlLookupFirstMatchingElementGenericTableAvl()
@ stdcall -arch=win64 RtlOpenCurrentUser()
@ stdcall -arch=win64 RtlQueryInformationAcl()
@ stdcall -arch=win64 RtlRaiseStatus()
@ stdcall RtlSetControlSecurityDescriptor(ptr long long)
@ stdcall -arch=win64 RtlSystemTimeToLocalTime()
@ stdcall RtlUTF8ToUnicodeN(ptr long ptr str long)
@ stdcall -arch=win64 RtlValidAcl()
@ stdcall -arch=win64 RtlValidateUnicodeString()
@ stdcall -arch=win64 SeCaptureSubjectContextEx()
@ stdcall -arch=win64 SeCreateAccessStateEx()
@ stdcall SeLocateProcessImageName(ptr ptr)
@ stdcall SeTokenIsWriteRestricted(ptr)
@ stdcall ZwAllocateLocallyUniqueId(ptr)
@ stdcall -arch=win64 ZwCompareTokens()
@ stdcall ZwCreateIoCompletion(ptr long ptr long)
@ stdcall ZwCreateProcessEx(ptr long ptr ptr long ptr ptr ptr long)
@ stdcall -arch=win64 ZwCreateSemaphore()
@ stdcall ZwFlushBuffersFile(ptr ptr)
@ stdcall -arch=win64 ZwGetWriteWatch()
@ stdcall -arch=win64 ZwImpersonateAnonymousToken()
@ stdcall -arch=win64 ZwLoadKeyEx()
@ stdcall ZwLockFile(ptr ptr ptr ptr ptr ptr ptr long long long)
@ stdcall -arch=win64 ZwLockProductActivationKeys()
@ stdcall -arch=win64 ZwLockVirtualMemory()
@ stdcall -arch=win64 ZwNotifyChangeDirectoryFile()
@ stdcall ZwProtectVirtualMemory(ptr ptr ptr long ptr)
@ stdcall -arch=arm64 ZwQueryIntervalProfile()
@ stdcall -arch=win64 ZwQueryQuotaInformationFile()
@ stdcall -arch=win64 ZwQuerySystemEnvironmentValueEx()
@ stdcall -arch=arm64 ZwQueryTimerResolution()
@ stdcall ZwQueryVirtualMemory(ptr ptr long ptr long ptr)
@ stdcall -arch=win64 ZwReleaseSemaphore()
@ stdcall ZwRemoveIoCompletion(ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 ZwRenameKey()
@ stdcall -arch=win64 ZwRequestPort()
@ stdcall -arch=win64 ZwResetWriteWatch()
@ stdcall -arch=win64 ZwResumeThread()
@ stdcall -arch=win64 ZwSetInformationKey()
@ stdcall -arch=win64 ZwSetInformationToken()
@ stdcall -arch=arm64 ZwSetIntervalProfile()
@ stdcall -arch=win64 ZwSetIoCompletion()
@ stdcall -arch=win64 ZwSetQuotaInformationFile()
@ stdcall -arch=win64 ZwSetSystemEnvironmentValueEx()
@ stdcall -arch=arm64 ZwSetTimerResolution()
@ stdcall -arch=arm64 ZwStartProfile()
@ stdcall -arch=arm64 ZwStopProfile()
@ stdcall -arch=win64 ZwSuspendThread()
@ stdcall -arch=win64 ZwSystemDebugControl()
@ stdcall -arch=win64 ZwTraceEvent()
@ stdcall -arch=win64 ZwUnloadKey2()
@ stdcall -arch=win64 ZwUnloadKeyEx()
@ stdcall -arch=win64 ZwUnlockFile()
@ stdcall -arch=win64 ZwUnlockVirtualMemory()
@ cdecl -arch=win64 _atoi64()
@ cdecl -arch=win64 _finite()
@ cdecl -arch=win64 _i64toa_s()
@ cdecl -arch=win64 _i64tow_s()
@ cdecl -arch=win64 _itoa_s()
@ cdecl -arch=win64 _itow_s()
@ cdecl -arch=win64 _ltoa_s()
@ cdecl -arch=win64 _ltow_s()
@ cdecl -arch=win64 _ui64toa_s()
@ cdecl -arch=win64 _ui64tow_s()
@ cdecl -arch=win64 _vswprintf()
@ cdecl -arch=win64 _wtoi()
@ cdecl -arch=win64 _wtol()
@ cdecl -arch=win64 bsearch()
@ stdcall -arch=win64 iswalnum()
@ cdecl -arch=win64 iswdigit()
@ cdecl -arch=win64 iswspace()
@ cdecl -arch=win64 strnlen(ptr int64)
@ cdecl -arch=win64 wcscat_s(ptr int64 ptr)
@ cdecl -arch=win64 wcscpy_s(ptr int64 ptr)
@ cdecl -arch=win64 wcsncat_s(ptr int64 ptr int64)
@ cdecl -arch=win64 wcsncpy_s(ptr int64 ptr int64)
@ cdecl -arch=win64 wcsnlen(ptr int64)
@ cdecl -arch=x86_64 sqrt(double)
@ cdecl -arch=win64 wcstoul()
# --- Data exports (already defined in the kernel) ---
@ extern -arch=arm64 NtBuildLab
@ extern -arch=win64 PsLoadedModuleList
@ extern -arch=win64 PsLoadedModuleResource
@ extern -arch=win64 SeSystemDefaultSd
# --- Data exports (ARM64 parity stubs and forwarded variables) ---
@ extern CmKeyObjectType
@ extern -arch=win64 ExActivationObjectType
@ extern -arch=win64 ExCompositionObjectType
@ extern -arch=win64 ExCoreMessagingObjectType
@ extern -arch=win64 ExRawInputManagerObjectType
@ extern ExTimerObjectType
@ extern IoCompletionObjectType
@ extern KdComPortInUse
@ extern -arch=win64 KdEventLoggingEnabled
@ extern KdHvComPortInUse
@ extern -arch=arm64 KeDynamicPartitioningSupported
@ extern -arch=win64 MmBadPointer
@ extern -arch=arm64 NtBuildGUID
@ extern -arch=win64 POGOBuffer
@ extern PsPartitionType
@ extern -arch=win64 PsSiloContextNonPagedType
@ extern -arch=win64 PsSiloContextPagedType
@ extern -arch=win64 PsUILanguageComitted
@ extern -arch=win64 SeILSigningPolicyPtr
@ extern TmEnlistmentObjectType
@ extern TmResourceManagerObjectType
@ extern TmTransactionManagerObjectType
@ extern TmTransactionObjectType
@ extern -arch=win64 psMUITest
@ stdcall -arch=win64 AlpcCreateSecurityContext(ptr ptr long ptr)
@ stdcall -arch=win64 AlpcGetHeaderSize(long)
@ stdcall -arch=win64 AlpcGetMessageAttribute(ptr long)
@ stdcall -arch=win64 AlpcInitializeMessageAttribute(long ptr long ptr)
# --- Unimplemented Win11 exports (auto-generated stubs raise STATUS via DbgPrint) ---
@ stub -arch=win64 BgkDisplayCharacter
@ stub -arch=win64 BgkGetConsoleState
@ stub -arch=win64 BgkGetCursorState
@ stub -arch=win64 BgkSetCursor
@ stub -arch=win64 CarCopyRuleViolationDetails
@ stub -arch=win64 CarCreateRuleViolationDetails
@ stub -arch=win64 CarDeleteRuleViolationDetails
@ stub -arch=win64 CarDeregisterRuleClassConfiguration
@ stub -arch=win64 CarDeregisterRuleOverride
@ stub -arch=win64 CarInitializeRuleViolationDetails
@ stub -arch=win64 CarQueryReportAction
@ stub -arch=win64 CarQueryReportActionForTriage
@ stub -arch=win64 CarRegisterDefaultRuleClassConfiguration
@ stub -arch=win64 CarRegisterRuleClassConfiguration
@ stub -arch=win64 CarRegisterRuleOverride
@ stub -arch=win64 CarRegisterRuleOverrideAllContexts
@ stub -arch=win64 CarRegisterRuleOverridesAllContexts
@ stub -arch=win64 CarReportDifPluginRuleViolation
@ stub -arch=win64 CarSetCustomIdInRuleOverride
@ stub -arch=win64 CarSetCustomRuleIdRange
@ stub -arch=win64 CcAddDirtyPagesToExternalCache
@ stdcall -arch=win64 CcAsyncCopyRead(ptr ptr long long ptr ptr ptr ptr)
@ stub -arch=win64 CcDeductDirtyPagesFromExternalCache
@ stdcall -arch=win64 CcErrorCallbackRoutine(ptr)
@ stub -arch=win64 CcFlushCacheToLsn
@ stub -arch=win64 CcGetCachedDirtyPageCountForFile
@ stub -arch=win64 CcGetNumberOfMappedPages
@ stdcall -arch=win64 CcInitializeCacheMapEx(ptr ptr long ptr ptr long)
@ stdcall -arch=win64 CcInitializeCacheMapEx2(ptr ptr long ptr ptr long)
@ stdcall -arch=win64 CcIsCacheManagerCallbackNeeded(long)
@ stdcall -arch=win64 CcIsThereDirtyDataEx(ptr ptr)
@ stub -arch=win64 CcIsThereDirtyLoggedPages
@ stub -arch=win64 CcRegisterExternalCache
@ stdcall -arch=win64 CcScheduleReadAheadEx(ptr ptr long ptr)
@ stdcall -arch=win64 CcSetFileSizesEx(ptr ptr)
@ stub -arch=win64 CcSetLogHandleForFileEx
@ stub -arch=win64 CcSetLoggedDataThreshold
@ stdcall -arch=win64 CcSetParallelFlushFile(ptr long)
@ stub -arch=win64 CcSetReadAheadGranularityEx
@ stub -arch=win64 CcTestControl
@ stub -arch=win64 CcUnmapFileOffsetFromSystemCache
@ stub -arch=win64 CcUnregisterExternalCache
@ stub -arch=win64 CcZeroDataOnDisk
@ stdcall CmCallbackGetKeyObjectID(ptr ptr ptr ptr)
@ stdcall CmCallbackGetKeyObjectIDEx(ptr ptr ptr ptr long)
@ stdcall CmCallbackReleaseKeyObjectIDEx(ptr)
@ stdcall CmGetBoundTransaction(ptr ptr)
@ stdcall CmGetCallbackVersion(ptr ptr)
@ stdcall CmRegisterCallbackEx(ptr ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 CmRegisterMachineHiveLoadedNotification()
@ stdcall CmSetCallbackObjectContext(ptr ptr ptr ptr)
@ stub -arch=win64 CmUnregisterMachineHiveLoadedNotification
@ stdcall DbgSetDebugPrintCallback(ptr long)
@ stdcall DbgkLkmdRegisterCallback(ptr ptr long)
@ stdcall DbgkLkmdUnregisterCallback(ptr)
@ stdcall -arch=win64 DbgkWerCaptureLiveKernelDump(ptr long ptr ptr ptr ptr ptr ptr long)
@ stub -arch=win64 DbgkWerCaptureLiveKernelDump2
@ stub -arch=win64 DifEnumeratePluginData
@ stub -arch=win64 DifFindThreadContextData
@ stub -arch=win64 DifGetPluginPerDriverData
@ stub -arch=win64 DifObjTrkInsertItem
@ stub -arch=win64 DifObjTrkQeuryInvokeDeleteRange
@ stub -arch=win64 DifObjTrkRemoveItem
@ stub -arch=win64 DifPluginSimplePerfControl
@ stub -arch=win64 DifPopThreadContextData
@ stub -arch=win64 DifPushThreadContextData
@ stdcall DifRegisterClassDriverPlugin(long ptr long ptr)
@ stub -arch=win64 DifRegisterObjectTracking
@ stub -arch=win64 DifRegisterPlugin
@ stub -arch=win64 DifUtilDbgPrint
@ stub -arch=win64 EmClientQueryRuleState
@ stub -arch=win64 EmClientRuleDeregisterNotification
@ stub -arch=win64 EmClientRuleEvaluate
@ stub -arch=win64 EmClientRuleRegisterNotification
@ stub -arch=win64 EmProviderDeregister
@ stub -arch=win64 EmProviderDeregisterEntry
@ stub -arch=win64 EmProviderRegister
@ stub -arch=win64 EmProviderRegisterEntry
@ stub -arch=win64 EmpProviderRegister
@ stdcall EtwActivityIdControl(long ptr)
@ stub -arch=win64 EtwEnableTrace
@ stdcall EtwEventEnabled(int64 ptr)
@ stdcall EtwProviderEnabled(int64 long int64)
@ stdcall EtwRegisterClassicProvider(ptr long ptr ptr ptr)
@ stub -arch=win64 EtwSendTraceBuffer
@ stdcall -arch=win64 EtwSetInformation(int64 long ptr long)
@ stdcall EtwTelemetryCoverageReport(ptr)
@ stub -arch=win64 EtwWriteEndScenario
@ stdcall EtwWriteEx(int64 ptr int64 long ptr ptr long ptr)
@ stub -arch=win64 EtwWriteStartScenario
@ stdcall EtwWriteString(int64 long int64 ptr ptr)
@ stdcall EtwWriteTransfer(int64 ptr ptr ptr long ptr)
@ stdcall EtwpDisableStackWalkApc()
@ stdcall EtwpReenableStackWalkApc(long)
@ stub -arch=win64 ExAccessByte
@ stub -arch=win64 ExAcquireAutoExpandPushLockExclusive
@ stub -arch=win64 ExAcquireAutoExpandPushLockShared
@ stub -arch=win64 ExAcquireCacheAwarePushLockExclusive
@ stub -arch=win64 ExAcquireCacheAwarePushLockExclusiveEx
@ stub -arch=win64 ExAcquireCacheAwarePushLockSharedEx
@ stdcall ExAcquireFastResourceExclusive(ptr ptr long) ExpAcquireFastResourceExclusive
@ stdcall ExAcquireFastResourceShared(ptr ptr long) ExpAcquireFastResourceShared
@ stub -arch=win64 ExAcquireFastResourceSharedStarveExclusive
@ stub -arch=win64 ExAcquireFastResourceWithFlags
@ fastcall ExAcquirePushLockExclusiveEx(ptr long)
@ fastcall ExAcquirePushLockSharedEx(ptr long)
@ stdcall ExAcquireSpinLockExclusive(ptr)
@ stdcall ExAcquireSpinLockExclusiveAtDpcLevel(ptr)
@ stdcall ExAcquireSpinLockShared(ptr)
@ stdcall ExAcquireSpinLockSharedAtDpcLevel(ptr)
@ stub -arch=win64 ExAllocateAutoExpandPushLock
@ stub -arch=win64 ExAllocateCacheAwarePushLock
@ stdcall -arch=win64 ExAllocateFromLookasideListEx(ptr) ExiAllocateFromLookasideListEx
@ stdcall -arch=win64 ExAllocateFromNPagedLookasideList(ptr) ExiAllocateFromNPagedLookasideList
@ stdcall ExAllocatePool2(int64 ptr long)
@ stdcall ExAllocatePool3(int64 ptr long ptr long)
@ stdcall -version=0x603+ ExAllocateTimer(ptr ptr long)
@ fastcall -arch=win64 ExBlockOnAddressPushLock(ptr ptr ptr int64 ptr)
@ stub -arch=win64 ExCancelDpcEventWait
@ stdcall -version=0x603+ ExCancelTimer(ptr ptr)
@ stub -arch=win64 ExCleanupAutoExpandPushLock
@ stdcall -arch=win64 ExCleanupRundownProtectionCacheAware(ptr)
@ stub -arch=win64 ExConvertFastResourceExclusiveToShared
@ stub -arch=win64 ExConvertPushLockExclusiveToShared
@ stub -arch=win64 ExCreateDpcEvent
@ stdcall -arch=win64 ExCreatePool(long ptr ptr ptr)
@ stub -arch=win64 ExDeleteDpcEvent
@ stdcall ExDeleteFastResource(ptr) ExpDeleteFastResource
@ stdcall -version=0x603+ ExDeleteTimer(ptr long long ptr)
@ stdcall -arch=win64 ExDestroyPool(ptr)
@ stub -arch=win64 ExDisownFastResource
@ stub -arch=win64 ExEnterPriorityRegionAndAcquireResourceExclusive
@ stdcall ExEnterPriorityRegionAndAcquireResourceShared(ptr) ExpEnterPriorityRegionAndAcquireResourceShared
@ stdcall -arch=win64 ExEnumerateSystemFirmwareTables(long ptr long ptr)
@ stub -arch=win64 ExFetchLicenseData
@ stub -arch=win64 ExFreeAutoExpandPushLock
@ stub -arch=win64 ExFreeCacheAwarePushLock
@ stdcall -arch=win64 ExFreePool2(ptr long ptr long)
@ stdcall ExFreeToLookasideListEx(ptr ptr) ExpFreeToLookasideListExExport
@ stdcall ExFreeToNPagedLookasideList(ptr ptr) ExpFreeToNPagedLookasideListExport
@ stdcall ExGetFirmwareEnvironmentVariable(ptr ptr ptr ptr ptr)
@ stdcall ExGetFirmwareType()
@ stub -arch=win64 ExGetLicenseTamperState
@ stub -arch=win64 ExGetPrmInterface
@ stdcall -arch=win64 ExGetSystemFirmwareTable(long long ptr long ptr)
@ stub -arch=win64 ExInitializeAutoExpandPushLock
@ stdcall ExInitializeFastOwnerEntry(ptr) ExpInitializeFastOwnerEntry
@ stdcall ExInitializeFastResource(ptr) ExpInitializeFastResource
@ stub -arch=win64 ExInitializeFastResource2
@ stub -arch=win64 ExInitializeFastResourceAcquired
@ stdcall ExInitializePushLock(ptr)
@ stub -arch=win64 ExInitializeResourceLite2
@ stdcall -arch=win64 ExInitializeRundownProtectionCacheAwareEx(ptr long)
@ stdcall ExIsFastResourceContended(ptr) ExpIsFastResourceContended
@ stdcall ExIsFastResourceHeld(ptr) ExpIsFastResourceHeld
@ stdcall ExIsFastResourceHeldExclusive(ptr) ExpIsFastResourceHeldExclusive
@ stdcall ExIsManufacturingModeEnabled()
@ stdcall ExIsSoftBoot()
@ stub -arch=win64 ExMoveFastResourceOwnershipWithFlags
@ stub -arch=win64 ExNotifyBootDeviceRemoval
@ stdcall ExQueryFastCacheDevLicense()
@ stdcall -arch=win64 ExQueryTimerResolution(ptr ptr ptr)
@ stdcall -arch=win64 ExQueryWnfStateData(ptr ptr ptr ptr)
@ stub -arch=win64 ExQueueDpcEventWait
@ stdcall -arch=win64 ExRcuFreePool(ptr ptr)
@ stdcall -arch=arm64 ExRealTimeIsUniversal()
@ stub -arch=win64 ExRegisterBootDevice
@ stub -arch=win64 ExRegisterExtension
@ stub -arch=win64 ExReinitializeFastResource
@ stub -arch=win64 ExReleaseAutoExpandPushLockExclusive
@ stub -arch=win64 ExReleaseAutoExpandPushLockShared
@ stub -arch=win64 ExReleaseCacheAwarePushLockExclusive
@ stub -arch=win64 ExReleaseCacheAwarePushLockExclusiveEx
@ stub -arch=win64 ExReleaseCacheAwarePushLockSharedEx
@ stub -arch=win64 ExReleaseDisownedFastResource
@ stub -arch=win64 ExReleaseDisownedFastResourceExclusive
@ stub -arch=win64 ExReleaseDisownedFastResourceShared
@ stdcall ExReleaseFastResource(ptr ptr) ExpReleaseFastResource
@ stub -arch=win64 ExReleaseFastResourceExclusive
@ stub -arch=win64 ExReleaseFastResourceShared
@ fastcall -arch=win64 ExReleasePushLockEx(ptr long)
@ fastcall ExReleasePushLockExclusiveEx(ptr long)
@ fastcall ExReleasePushLockSharedEx(ptr long)
@ stub -arch=win64 ExReleaseResourceAndLeavePriorityRegion
@ stdcall ExReleaseSpinLockExclusive(ptr long)
@ stdcall ExReleaseSpinLockExclusiveFromDpcLevel(ptr)
@ stdcall ExReleaseSpinLockShared(ptr long)
@ stdcall ExReleaseSpinLockSharedFromDpcLevel(ptr)
@ stdcall -arch=win64 ExSecurePoolUpdate(ptr long ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 ExSecurePoolValidate(ptr long ptr ptr)
@ stdcall ExSetFirmwareEnvironmentVariable(ptr ptr ptr long long)
@ stub -arch=win64 ExSetLicenseTamperState
@ stdcall ExSetResourceOwnerPointerEx(ptr ptr long)
@ stdcall -version=0x603+ ExSetTimer(ptr int64 int64 ptr)
@ stdcall -version=0x603+ -arch=win64 ExShareAddressSpaceWithDevice(ptr ptr)
@ stub -arch=arm64 ExShareSystemAddressSpaceWithDevice
@ stub -arch=win64 ExSizeOfAutoExpandPushLock
@ stub -arch=arm64 ExStopSharingAddressSpaceWithDevice
@ stub -arch=arm64 ExStopSharingSystemAddressSpaceWithDevice
@ stdcall -arch=win64 ExSubscribeWnfStateChange(ptr ptr long long ptr ptr)
@ stub -arch=arm64 ExSvmBeginDeviceReset
@ stub -arch=arm64 ExSvmFinalizeDeviceReset
@ stub -arch=win64 ExTryAcquireAutoExpandPushLockExclusive
@ stub -arch=win64 ExTryAcquireAutoExpandPushLockShared
@ stub -arch=win64 ExTryAcquireCacheAwarePushLockExclusiveEx
@ stub -arch=win64 ExTryAcquireCacheAwarePushLockSharedEx
@ fastcall ExTryAcquirePushLockExclusiveEx(ptr long)
@ fastcall ExTryAcquirePushLockSharedEx(ptr long)
@ stdcall ExTryAcquireSpinLockExclusiveAtDpcLevel(ptr)
@ stdcall ExTryAcquireSpinLockSharedAtDpcLevel(ptr)
@ stub -arch=win64 ExTryConvertPushLockSharedToExclusiveEx
@ stdcall ExTryConvertSharedSpinLockExclusive(ptr)
@ stub -arch=win64 ExTryQueueWorkItem
@ stub -arch=win64 ExTryToConvertFastResourceSharedToExclusive
@ stub -arch=win64 ExUnblockOnAddressPushLockEx
@ stub -arch=win64 ExUnblockPushLockEx
@ stub -arch=win64 ExUnregisterExtension
@ stdcall -arch=win64 ExUnsubscribeWnfStateChange(ptr)
@ stub -arch=win64 ExUpdateLicenseData
@ fastcall -arch=win64 ExfTryAcquirePushLockShared(ptr)
@ cdecl FirstEntrySList(ptr)
@ stdcall FsRtlAcknowledgeEcp(ptr)
@ stub -arch=win64 FsRtlAcquireEofLock
@ stub -arch=win64 FsRtlAcquireHeaderMutex
@ stdcall -arch=win64 FsRtlAddBaseMcbEntryEx(ptr int64 int64 int64)
@ stdcall -arch=win64 FsRtlAddToTunnelCacheEx(ptr int64 ptr ptr long long ptr)
@ stdcall -arch=win64 FsRtlAllocateAePushLock(long long)
@ stdcall FsRtlAllocateExtraCreateParameter(ptr long long ptr long ptr)
@ stdcall FsRtlAllocateExtraCreateParameterFromLookasideList(ptr long long ptr ptr ptr)
@ stdcall FsRtlAllocateExtraCreateParameterList(long ptr)
@ stdcall FsRtlCancellableWaitForMultipleObjects(long ptr long ptr ptr ptr)
@ stdcall FsRtlCancellableWaitForSingleObject(ptr ptr ptr)
@ stdcall -arch=win64 FsRtlChangeBackingFileObject(ptr ptr long long)
@ stdcall -arch=win64 FsRtlCheckFileSystemFilterCallbacksRegistered(ptr)
@ stdcall -arch=win64 FsRtlCheckOplockEx2(ptr ptr long long ptr ptr ptr int64 ptr ptr)
@ stdcall -arch=win64 FsRtlCheckOplockForFsFilterCallback(ptr ptr long)
@ stdcall -arch=win64 FsRtlCheckUpperOplock(ptr long ptr ptr ptr long)
@ stdcall -arch=win64 FsRtlCurrentOplock(ptr)
@ stub -arch=win64 FsRtlDedupChangeInit
@ stub -arch=win64 FsRtlDedupChangeLogOverwriteOrFree
@ stub -arch=win64 FsRtlDedupChangeLogWrite
@ stub -arch=win64 FsRtlDedupChangeUninit
@ stdcall FsRtlDeleteExtraCreateParameterLookasideList(ptr long)
@ stub -arch=win64 FsRtlDisallowLegacyFilterOnDevice
@ stdcall FsRtlFindExtraCreateParameter(ptr ptr ptr ptr)
@ stdcall -arch=win64 FsRtlFindInTunnelCacheEx(ptr int64 ptr ptr ptr long ptr ptr)
@ stdcall -arch=win64 FsRtlFreeAePushLock(ptr)
@ stdcall FsRtlFreeExtraCreateParameter(ptr)
@ stdcall FsRtlFreeExtraCreateParameterList(ptr)
@ stdcall -arch=win64 FsRtlGetCurrentProcessLoaderList()
@ stub -arch=win64 FsRtlGetDirectImageOriginalBase
@ stub -arch=win64 FsRtlGetFileExtents
@ stub -arch=win64 FsRtlGetFileNameInformation
@ stub -arch=win64 FsRtlGetIoAtEof
@ stdcall -arch=win64 FsRtlGetSupportedFeatures(ptr ptr)
@ stdcall -arch=win64 FsRtlGetVirtualDiskNestingLevel(ptr ptr ptr)
@ stub -arch=win64 FsRtlHeatInit
@ stub -arch=win64 FsRtlHeatLogIo
@ stub -arch=win64 FsRtlHeatLogTierMove
@ stub -arch=win64 FsRtlHeatUninit
@ stdcall -arch=win64 FsRtlIncrementCcFastMdlReadWait()
@ stdcall FsRtlInitExtraCreateParameterLookasideList(ptr long ptr long)
@ stdcall -arch=win64 FsRtlInitializeBaseMcbEx(ptr long long)
@ stub -arch=win64 FsRtlInitializeEofLock
@ stdcall FsRtlInitializeExtraCreateParameter(ptr long ptr long ptr ptr)
@ stdcall FsRtlInitializeExtraCreateParameterList(ptr)
@ stdcall FsRtlInsertExtraCreateParameter(ptr ptr)
@ stdcall FsRtlInsertPerFileContext(ptr ptr)
@ stub -arch=win64 FsRtlInsertPerFileContextWithReserve
@ stdcall -arch=win64 FsRtlIs32BitProcess(ptr)
@ stdcall -arch=win64 FsRtlIsDaxVolume(ptr)
@ stdcall FsRtlIsEcpAcknowledged(ptr)
@ stdcall FsRtlIsEcpFromUserMode(ptr)
@ stdcall -arch=win64 FsRtlIsExtentDangling(long long long)
@ stdcall -arch=win64 FsRtlIsMobileOS()
@ stdcall -arch=win64 FsRtlIsNameInUnUpcasedExpression(ptr ptr long ptr)
@ stdcall -arch=win64 FsRtlIsNonEmptyDirectoryReparsePointAllowed(long)
@ stdcall -arch=win64 FsRtlIsSystemPagingFile(ptr)
@ stdcall -arch=win64 FsRtlIssueDeviceIoControl(ptr long long ptr long ptr long ptr)
@ stdcall -arch=win64 FsRtlKernelFsControlFile(ptr long ptr long ptr long ptr)
@ stdcall -arch=win64 FsRtlLogCcFlushError(ptr ptr ptr long long)
@ stdcall FsRtlLookupPerFileContext(ptr ptr ptr)
@ stdcall -arch=win64 FsRtlMdlReadEx(ptr ptr long long ptr ptr)
@ stdcall -arch=win64 FsRtlMupGetProviderIdFromName(ptr ptr)
@ stdcall -arch=win64 FsRtlMupGetProviderInfoFromFileObject(ptr long ptr ptr)
@ stdcall -arch=win64 FsRtlNotifyCleanupAll(ptr ptr)
@ stub -arch=win64 FsRtlNotifyFilterChangeDirectoryLite
@ stub -arch=win64 FsRtlNotifyFilterReportChangeLite
@ stub -arch=win64 FsRtlNotifyFilterReportChangeLiteEx
@ stdcall -arch=win64 FsRtlNotifyVolumeEventEx(ptr long ptr)
@ stub -arch=win64 FsRtlOpenFileSystemRegistryKeyFromFsGuid
@ stdcall -arch=win64 FsRtlOplockBreakH2(ptr ptr long ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 FsRtlOplockBreakToNoneEx(ptr ptr long ptr ptr ptr)
@ stdcall -arch=win64 FsRtlOplockFsctrlEx(ptr ptr long long)
@ stdcall -arch=win64 FsRtlOplockGetAnyBreakOwnerProcess(ptr)
@ stdcall -arch=win64 FsRtlOplockKeysEqual(ptr ptr)
@ stdcall -arch=win64 FsRtlPrepareMdlWriteEx(ptr ptr long long ptr ptr)
@ stdcall FsRtlPrepareToReuseEcp(ptr)
@ stdcall -arch=win64 FsRtlQueryCachedVdl(ptr ptr)
@ stdcall -arch=win64 FsRtlQueryInformationFile(ptr ptr long long ptr)
@ cdecl FsRtlQueryKernelEaFile(ptr ptr long long ptr long ptr long ptr)
@ stdcall -arch=win64 FsRtlQueryMaximumVirtualDiskNestingLevel()
@ stub -arch=win64 FsRtlRegisterFltMgrCalls
@ stub -arch=win64 FsRtlRegisterMupCalls
@ stdcall FsRtlRegisterUncProviderEx(ptr ptr ptr long)
@ stdcall FsRtlRegisterUncProviderEx2(ptr ptr ptr ptr)
@ stub -arch=win64 FsRtlReleaseEofLock
@ stub -arch=win64 FsRtlReleaseFileNameInformation
@ stub -arch=win64 FsRtlReleaseHeaderMutex
@ stdcall FsRtlRemoveExtraCreateParameter(ptr ptr ptr ptr)
@ stdcall FsRtlRemovePerFileContext(ptr ptr ptr)
@ stub -arch=win64 FsRtlRemovePerFileContextWithReserve
@ stub -arch=win64 FsRtlSendModernAppTermination
@ stdcall -arch=win64 FsRtlSetDriverBacking(ptr long)
@ stdcall FsRtlSetEcpListIntoIrp(ptr ptr)
@ cdecl FsRtlSetKernelEaFile(ptr ptr long)
@ stdcall FsRtlTeardownPerFileContexts(ptr)
@ stub -arch=win64 FsRtlTryToAcquireHeaderMutex
@ stdcall -arch=win64 FsRtlUpperOplockFsctrl(ptr ptr long long long)
@ stdcall -arch=win64 FsRtlVolumeDeviceToCorrelationId(ptr ptr)
@ stub -arch=arm64 HalFlushIoBuffers
@ stub -arch=arm64 HviGetHardwareFeatures
@ stub -arch=arm64 HviGetHypervisorFeatures
@ stub -arch=arm64 HviIsAnyHypervisorPresent
@ stub -arch=arm64 HviIsHypervisorVendorMicrosoft
@ stub -arch=win64 HvlGetApicIdFromLpIndex
@ stdcall -arch=arm64 HvlGetHypervisorVendorId()
@ stub -arch=win64 HvlGetLpIndexFromApicId
@ stub -arch=win64 HvlGetLpIndexFromProcessorIndex
@ stub -arch=win64 HvlInvokeFastExtendedHypercall
@ stub -arch=win64 HvlInvokeHypercall
@ stub -arch=win64 HvlIsSchedulerAssistAvailable
@ stub -arch=win64 HvlMapDmaRanges
@ stub -arch=win64 HvlQueryActiveHypervisorProcessorCount
@ stub -arch=win64 HvlQueryActiveProcessors
@ stub -arch=win64 HvlQueryConnection
@ stub -arch=win64 HvlQueryHypervisorProcessorNodeNumber
@ stub -arch=win64 HvlQueryNumaDistance
@ stub -arch=win64 HvlQueryProcessorTopology
@ stub -arch=win64 HvlQueryProcessorTopologyCount
@ stub -arch=win64 HvlQueryProcessorTopologyEx
@ stub -arch=win64 HvlQueryProcessorTopologyHighestId
@ stub -arch=win64 HvlQueryStartedProcessors
@ stub -arch=win64 HvlReadPerformanceStateCounters
@ stub -arch=win64 HvlRegisterInterruptCallback
@ stdcall -arch=win64 HvlRegisterWheaErrorNotification(ptr)
@ stub -arch=win64 HvlSchedulerAssistAcknowledgeEvents
@ stub -arch=win64 HvlUnmapDmaRanges
@ stub -arch=win64 HvlUnregisterInterruptCallback
@ stdcall -arch=win64 HvlUnregisterWheaErrorNotification(ptr)
@ stub -arch=win64 HvlUpdatePerformanceStateCountersForLp
@ stdcall InbvNotifyDisplayOwnershipChange(long)
@ stdcall InbvSetVirtualFrameBuffer(ptr)
@ stdcall InbvSetDisplayWriteRoutine(ptr)
@ stdcall InbvQueryBootScreen(ptr long ptr ptr)
@ stdcall InbvDiscardBootScreen()
@ stdcall InbvCopyBootScreen(ptr long long long)
@ stdcall -arch=win64 InterlockedPushListSList(ptr ptr ptr long) RtlInterlockedPushListSList
@ stdcall -arch=win64 IoAcquireKsrPersistentMemory(ptr ptr ptr ptr)
@ stdcall -arch=win64 IoAcquireKsrPersistentMemoryEx(ptr ptr ptr ptr ptr ptr ptr)
@ stub -arch=win64 IoAddBugcheckTriageThread
@ stub -arch=win64 IoAdjustStackSizeForRedirection
@ stdcall IoAllocateIrpEx(ptr long long)
@ stub -arch=win64 IoAllocateMiniCompletionPacket
@ stdcall -arch=win64 IoAllocateSfioStreamIdentifier(ptr long ptr ptr)
@ stdcall -arch=win64 IoApplyPriorityInfoThread(ptr ptr ptr)
@ stub -arch=win64 IoBoostThreadIo
@ stub -arch=win64 IoCancelMiniCompletionPacket
@ stdcall -arch=win64 IoCheckFileObjectOpenedAsCopyDestination(ptr)
@ stdcall -arch=win64 IoCheckFileObjectOpenedAsCopySource(ptr)
@ stdcall -arch=win64 IoCheckLinkShareAccess(long long ptr ptr ptr long)
@ stub -arch=win64 IoCheckRedirectionTrustLevel
@ stdcall -arch=win64 IoCheckShareAccessEx(long long ptr ptr long ptr)
@ stdcall IoCleanupIrp(ptr)
@ stdcall IoClearActivityIdThread(ptr)
@ stub -arch=win64 IoClearAdapterCryptoEngineExtension
@ stdcall -arch=win64 IoClearFsTrackOffsetState(ptr)
@ stdcall IoClearIrpExtraCreateParameter(ptr)
@ stub -arch=win64 IoComputeRedirectionTrustLevel
@ stub -arch=win64 IoConvertFileHandleToKernelHandle
@ stub -arch=win64 IoCopyDeviceObjectHint
@ stub -arch=win64 IoCreateArcName
@ stdcall -arch=win64 IoCreateDriverProxyExtension(ptr long ptr)
@ stdcall IoCreateFileEx(ptr long ptr ptr ptr long long long long ptr long long ptr long ptr)
@ stdcall -arch=win64 IoCreateStreamFileObjectEx2(ptr ptr ptr ptr ptr)
@ stub -arch=win64 IoCreateSymbolicLink2
@ stdcall IoCreateSystemThread(ptr ptr long ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 IoDecrementKeepAliveCount(ptr ptr)
@ stdcall -arch=win64 IoDriverProxyCreateHotSwappableWorkerThread(ptr ptr long ptr ptr ptr ptr)
@ stub -arch=win64 IoDuplicateDependency
@ stdcall -arch=win64 IoEnumerateKsrPersistentMemoryEx(ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 IoFreeKsrPersistentMemory(ptr)
@ stub -arch=win64 IoFreeMiniCompletionPacket
@ stdcall -arch=win64 IoFreeSfioStreamIdentifier(ptr ptr)
@ stdcall IoGetActivityIdIrp(ptr ptr)
@ stdcall IoGetActivityIdThread()
@ stub -arch=win64 IoGetAdapterCryptoEngineExtension
@ stdcall -arch=win64 IoGetAffinityInterrupt(ptr ptr)
@ stdcall -arch=win64 IoGetBootDiskInformationLite(ptr)
@ stdcall -arch=win64 IoGetContainerInformation(long ptr ptr long)
@ stdcall -arch=win64 IoGetCopyInformationExtension(ptr ptr)
@ stdcall IoGetDeviceDirectory(ptr long long ptr ptr)
@ stdcall IoGetDeviceInterfacePropertyData(ptr ptr long long long ptr ptr ptr)
@ stdcall IoGetDeviceNumaNode(ptr ptr)
@ stdcall IoGetDriverDirectory(ptr long long ptr)
@ stdcall -arch=win64 IoGetDriverProxyEndpointWrapper(ptr long)
@ stdcall -arch=win64 IoGetDriverProxyFeatures(ptr ptr)
@ stdcall -arch=win64 IoGetFsTrackOffsetState(ptr ptr ptr)
@ stdcall -arch=win64 IoGetFsZeroingOffset(ptr ptr)
@ stub -arch=win64 IoGetGenericIrpExtension
@ stdcall -arch=win64 IoGetInitiatorProcess(ptr)
@ stdcall -arch=win64 IoGetIoAttributionHandle(ptr ptr)
@ stdcall IoGetIommuInterface(long ptr)
@ stdcall IoGetIommuInterfaceEx(long int64 ptr)
@ stdcall -arch=win64 IoGetKsrPersistentMemoryBuffer(ptr ptr ptr)
@ stdcall -arch=win64 IoGetOplockKeyContext(ptr)
@ stdcall -arch=win64 IoGetOplockKeyContextEx(ptr)
@ stdcall -arch=win64 IoGetSfioStreamIdentifier(ptr ptr)
@ stdcall -arch=win64 IoGetShadowFileInformation(ptr)
@ stdcall -arch=win64 IoGetSilo(ptr)
@ stdcall -arch=win64 IoGetSiloParameters(ptr)
@ stub -arch=win64 IoGetSymlinkSupportInformation
@ stdcall IoGetTransactionParameterBlock(ptr)
@ stdcall -arch=win64 IoIncrementKeepAliveCount(ptr ptr)
@ stdcall -arch=win64 IoInitializeIrpEx(ptr ptr long long)
@ stub -arch=win64 IoInitializeMiniCompletionPacket
@ stdcall IoInitializeWorkItem(ptr ptr)
@ stdcall -arch=win64 IoIrpHasFsTrackOffsetExtensionType(ptr)
@ stub -arch=win64 IoIsActivityTracingEnabled
@ stdcall -arch=win64 IoIsFileObjectIgnoringSharing(ptr)
@ stdcall -arch=win64 IoIsInitiator32bitProcess(ptr)
@ stdcall -arch=win64 IoIsValidIrpStatus(long)
@ stdcall -arch=win64 IoMakeAssociatedIrpEx(ptr ptr long)
@ stdcall -arch=win64 IoMapKsrPersistentMemoryEx(ptr ptr ptr ptr ptr ptr)
@ stdcall IoOpenDriverRegistryKey(ptr long long long ptr)
@ stdcall IoPropagateActivityIdToThread(ptr ptr ptr)
@ stub -arch=win64 IoPropagateIrpExtension
@ stub -arch=win64 IoPropagateIrpExtensionEx
@ stdcall IoQueryFullDriverPath(ptr ptr)
@ stdcall -arch=win64 IoQueryInformationByName(ptr ptr ptr long long long ptr)
@ stub -arch=arm64 IoQueryInterface
@ stdcall -arch=win64 IoQueryKsrPersistentMemorySize(ptr ptr ptr)
@ stdcall -arch=win64 IoQueryKsrPersistentMemorySizeEx(ptr ptr ptr ptr ptr ptr)
@ stub -arch=win64 IoQueueWorkItemToNode
@ stdcall -arch=win64 IoRecordIoAttribution(ptr ptr)
@ stdcall IoRegisterBootDriverCallback(ptr ptr)
@ stdcall -arch=win64 IoRegisterContainerNotification(long ptr ptr long ptr)
@ stdcall -arch=win64 IoRegisterDriverProxyEndpoints(ptr ptr long ptr ptr)
@ stdcall -arch=win64 IoRegisterFsRegistrationChangeMountAware(ptr ptr long)
@ stub -arch=win64 IoRegisterIoTracking
@ stub -arch=win64 IoRegisterPriorityCallback
@ stub -arch=win64 IoRemoveIoCompletion
@ stdcall -arch=win64 IoRemoveLinkShareAccess(ptr ptr ptr)
@ stdcall -arch=win64 IoRemoveLinkShareAccessEx(ptr ptr ptr long)
@ stdcall IoReplaceFileObjectName(ptr ptr long)
@ stdcall -arch=win64 IoReplacePartitionUnit(ptr ptr long)
@ stdcall IoReportInterruptActive(ptr)
@ stdcall IoReportInterruptInactive(ptr)
@ stdcall IoReportRootDevice(ptr)
@ stdcall -arch=win64 IoRequestDeviceEjectEx(ptr ptr ptr ptr)
@ stdcall -arch=win64 IoRequestDeviceRemovalForReset(ptr long)
@ stub -arch=win64 IoReserveDependency
@ stdcall -arch=win64 IoReserveKsrPersistentMemory(ptr ptr long long ptr)
@ stdcall -arch=win64 IoReserveKsrPersistentMemoryEx(ptr ptr ptr ptr long long long ptr)
@ stub -arch=win64 IoResolveDependency
@ stdcall IoSetActivityIdIrp(ptr ptr)
@ stdcall IoSetActivityIdThread(ptr)
@ stub -arch=win64 IoSetAdapterCryptoEngineExtension
@ stub -arch=win64 IoSetDependency
@ stdcall -arch=win64 IoSetFileObjectIgnoreSharing(ptr)
@ stdcall -arch=win64 IoSetFsTrackOffsetState(ptr ptr int64)
@ stdcall -arch=win64 IoSetFsZeroingOffset(ptr long)
@ stdcall -arch=win64 IoSetFsZeroingOffsetRequired(ptr)
@ stub -arch=win64 IoSetGenericIrpExtension
@ stdcall -arch=win64 IoSetIoAttributionIrp(ptr ptr long)
@ stub -arch=win64 IoSetIoCompletionEx
@ stub -arch=win64 IoSetIoCompletionEx3
@ stdcall -arch=win64 IoSetIoPriorityHint(ptr long)
@ stub -arch=win64 IoSetIoPriorityHintIntoFileObject
@ stub -arch=win64 IoSetIoPriorityHintIntoThread
@ stdcall IoSetIrpExtraCreateParameter(ptr ptr)
@ stdcall -arch=win64 IoSetLinkShareAccess(long long ptr ptr ptr long)
@ stdcall -arch=win64 IoSetShadowFileInformation(ptr ptr ptr)
@ stdcall -arch=win64 IoSetShareAccessEx(long long ptr ptr ptr)
@ stdcall -arch=win64 IoSizeOfIrpEx(ptr long)
@ stub -arch=win64 IoSizeofGenericIrpExtension
@ stdcall IoSizeofWorkItem()
@ stub -arch=win64 IoSteerInterrupt
@ stub -arch=win64 IoTestDependency
@ stdcall -arch=win64 IoTransferActivityId(ptr ptr)
@ stdcall -arch=win64 IoTryQueueWorkItem(ptr ptr long ptr)
@ stdcall IoUninitializeWorkItem(ptr)
@ stdcall IoUnregisterBootDriverCallback(ptr)
@ stdcall -arch=win64 IoUnregisterContainerNotification(ptr)
@ stub -arch=win64 IoUnregisterIoTracking
@ stdcall IoUnregisterPlugPlayNotificationEx(ptr)
@ stub -arch=win64 IoUnregisterPriorityCallback
@ stdcall -arch=win64 IoUpdateLinkShareAccess(ptr ptr ptr)
@ stdcall -arch=win64 IoUpdateLinkShareAccessEx(ptr ptr ptr long)
@ stdcall -arch=win64 IoVolumeDeviceNameToGuid(ptr ptr)
@ stdcall -arch=win64 IoVolumeDeviceNameToGuidPath(ptr ptr)
@ stdcall IoWithinStackLimits(ptr ptr)
@ stdcall -arch=win64 IoWriteKsrPersistentMemory(ptr ptr long)
@ stdcall -arch=win64 IofGetDriverProxyWrapperFromEndpoint(ptr ptr ptr)
@ stub -arch=arm64 KdAcquireDebuggerLock
@ stub -arch=win64 KdDeregisterPowerHandler
@ stub -arch=arm64 KdGetDebugDevice
@ stub -arch=arm64 KdPowerTransitionEx
@ stub -arch=win64 KdRegisterPowerHandler
@ stub -arch=arm64 KdReleaseDebuggerLock
@ stub -arch=arm64 KdSetEventLoggingPresent
@ stdcall -arch=win64 KeAddGroupAffinityEx(ptr long int64)
@ stdcall -arch=win64 KeAddProcessorAffinityEx(ptr long)
@ stdcall -arch=win64 KeAddProcessorGroupAffinity(ptr long)
@ stdcall -arch=win32 KeAddTriageDumpDataBlock(ptr ptr long)
@ stdcall -arch=win64 KeAddTriageDumpDataBlock(ptr ptr int64)
@ stub -arch=win64 KeAllocateCalloutStack
@ stub -arch=win64 KeAllocateCalloutStackEx
@ stub -arch=arm64 KeAllocateProcessorProfileStructures
@ stdcall -arch=win64 KeAndAffinityEx(ptr ptr ptr)
@ stdcall -arch=win64 KeAndAffinityEx2(ptr ptr ptr)
@ stdcall -arch=win64 KeAndGroupAffinityEx(ptr ptr ptr)
@ stub -arch=arm64 KeCancelTimer2
@ stdcall -arch=win64 KeCheckProcessorAffinityEx(ptr long)
@ stdcall -arch=win64 KeCheckProcessorGroupAffinity(ptr long)
@ stub -arch=arm64 KeClockInterruptNotify
@ stdcall -arch=win64 KeComplementAffinityEx(ptr ptr)
@ stdcall -arch=win64 KeComplementAffinityEx2(ptr ptr)
@ stdcall KeConvertAuxiliaryCounterToPerformanceCounter(int64 ptr ptr)
@ stdcall -arch=win64 KeConvertPerformanceCounterToAuxiliaryCounter(int64 ptr ptr)
@ stdcall -arch=win64 KeCopyAffinityEx(ptr ptr)
@ stdcall -arch=win64 KeCopyAffinityEx2(ptr ptr)
@ stdcall -arch=win64 KeCountSetBitsAffinityEx(ptr)
@ stdcall -arch=win64 KeCountSetBitsGroupAffinity(ptr)
@ stdcall -arch=win64 KeDeregisterProcessorChangeCallback(ptr)
@ stdcall KeDispatchSecondaryInterrupt(long long ptr)
@ stdcall -arch=win64 KeEnumerateNextProcessor(ptr ptr)
@ stdcall -arch=win64 KeFindFirstSetLeftAffinityEx(ptr)
@ stdcall -arch=win64 KeFindFirstSetLeftGroupAffinity(ptr)
@ stdcall -arch=win64 KeFindFirstSetRightAffinityEx(ptr)
@ stdcall -arch=win64 KeFindFirstSetRightGroupAffinity(ptr)
@ stdcall -arch=win64 KeFirstGroupAffinityEx(ptr ptr)
@ stub -arch=win64 KeFreeCalloutStack
@ stub -arch=arm64 KeGetClockOwner
@ stub -arch=arm64 KeGetClockTimerResolution
@ stdcall -arch=win64 KeGetEffectiveIrql()
@ stub -arch=arm64 KeGetNextClockTickDuration
@ stdcall KeGetProcessorIndexFromNumber(ptr)
@ stdcall KeGetProcessorNumberFromIndex(long ptr)
@ stub -arch=win64 KeHwPolicyLocateResource
@ stdcall -arch=win64 KeInitializeAffinityEx(ptr)
@ stdcall -arch=win64 KeInitializeAffinityEx2(ptr long)
@ stdcall -arch=win64 KeInitializeEnumerationContext(ptr ptr)
@ stdcall -arch=win64 KeInitializeEnumerationContextFromAffinity(ptr long int64)
@ stdcall -arch=win64 KeInitializeEnumerationContextFromGroup(ptr ptr)
@ stdcall -arch=arm64,riscv64 KeInitializeSecondaryInterruptServices()
@ stub -arch=arm64 KeInitializeTimer2
@ stdcall KeInitializeTriageDumpDataArray(ptr long)
@ stdcall -arch=win64 KeInterlockedClearProcessorAffinityEx(ptr long)
@ stdcall -arch=win64 KeInterlockedSetProcessorAffinityEx(ptr long)
@ fastcall KeInvalidateRangeAllCaches(ptr long)
@ stub -arch=arm64 KeInvalidateRangeAllCachesNoIpi
@ stdcall -arch=win64 KeIsEmptyAffinityEx(ptr)
@ stdcall -arch=win64 KeIsEqualAffinityEx(ptr ptr)
@ stdcall -arch=win64 KeIsSingleGroupAffinityEx(ptr ptr)
@ stdcall -arch=win64 KeIsSubsetAffinityEx(ptr ptr)
@ stub -arch=arm64 KeNotifyProcessorFreezeSupported
@ stdcall -arch=win64 KeOrAffinityEx(ptr ptr ptr)
@ stdcall -arch=win64 KeOrAffinityEx2(ptr ptr ptr)
@ stdcall -arch=win64 KeProcessorGroupAffinity(ptr long)
@ stdcall KeQueryActiveGroupCount()
@ stdcall -arch=win64 KeQueryActiveProcessorAffinity(ptr)
@ stdcall -arch=win64 KeQueryActiveProcessorAffinity2(ptr ptr)
@ stdcall -arch=win64 KeQueryAuxiliaryCounterFrequency(ptr)
@ stdcall KeQueryDpcWatchdogInformation(ptr)
@ stdcall -arch=win64 KeQueryEffectivePriorityThread(ptr)
@ stdcall KeQueryGroupAffinity(long)
@ stdcall KeQueryGroupAffinityEx(ptr long)
@ stdcall -arch=win64 KeQueryHardwareCounterConfiguration(ptr long ptr)
@ stdcall -arch=win64 KeQueryHeteroCpuPolicyThread(ptr long)
@ stub -arch=win64 KeQueryInterruptPartitionCount
@ stub -arch=win64 KeQueryInterruptPartitionInformation
@ stdcall KeQueryLogicalProcessorRelationship(ptr long ptr ptr)
@ stdcall KeQueryMaximumGroupCount()
@ stdcall KeQueryNodeActiveAffinity(long ptr ptr)
@ stdcall KeQueryNodeActiveAffinity2(long ptr long ptr)
@ stdcall KeQueryNodeActiveProcessorCount(long)
@ stdcall -arch=win64 KeQueryNodeMaximumProcessorCount(long)
@ stdcall -arch=win64 KeQueryPrcbAddress(long)
@ stub -arch=win64 KeQuerySystemCpuPartitionAffinity
@ stdcall -arch=arm64 KeQueryTotalCycleTimeProcess(ptr ptr)
@ stdcall KeQueryTotalCycleTimeThread(ptr ptr)
@ stdcall -arch=win64 KeQueryTypeEvent(ptr)
@ stdcall -arch=win64 KeQueryUnbiasedInterruptTime()
@ stdcall KeQueryUnbiasedInterruptTimePrecise(ptr)
@ fastcall -arch=win64 KeRcuReadLock()
@ fastcall -arch=win64 KeRcuReadUnlock()
@ stdcall -arch=win64 KeRcuSynchronize()
@ stdcall -arch=win64 KeRegisterProcessorChangeCallback(ptr ptr long)
@ stdcall -arch=win64 KeReinitializeAffinityEx(ptr)
@ stdcall -arch=win64 KeRemoveGroupAffinityEx(ptr long int64)
@ stdcall -arch=win64 KeRemoveProcessorAffinityEx(ptr long)
@ stdcall -arch=win64 KeRemoveProcessorGroupAffinity(ptr long)
@ stdcall KeRemoveQueueDpcEx(ptr long)
@ stdcall -arch=win64 KeRemoveQueueEx(ptr long long ptr ptr long)
@ stub -arch=win64 KeReportCacheIncoherentDevice
@ stdcall -arch=win64 KeRestoreExtendedProcessorState(ptr)
@ stub -arch=arm64 KeRestoreProcessorState
@ stdcall KeRevertToUserGroupAffinityThread(ptr)
@ stdcall -arch=win64 KeSaveExtendedProcessorState(int64 ptr)
@ stdcall -arch=win64 KeSetActualBasePriorityThread(ptr long)
@ stdcall -arch=win64 KeSetHardwareCounterConfiguration(ptr long)
@ stdcall -arch=win64 KeSetHeteroCpuPolicyThread(ptr long long)
@ stdcall -arch=win64 KeSetSelectedCpuSetsThread(ptr long ptr)
@ stdcall KeSetSystemGroupAffinityThread(ptr ptr)
@ stdcall KeSetTargetProcessorDpcEx(ptr ptr)
@ stdcall -version=0x603+ -arch=arm64 KeSetTimer2(ptr int64 int64 ptr)
@ stdcall -arch=win64,arm KeShouldYieldProcessor()
@ stdcall -arch=win64 KeSizeOfAffinityEx(long)
@ stdcall -arch=win64 KeSrcuAllocate(long)
@ stdcall -arch=win64 KeSrcuFree(ptr)
@ fastcall -arch=win64 KeSrcuReadLock(ptr ptr)
@ fastcall -arch=win64 KeSrcuReadUnlock(ptr ptr)
@ stdcall -arch=win64 KeSrcuSynchronize(ptr)
@ stub -arch=arm64 KeStallWhileFrozen
@ stub -arch=win64 KeStartDynamicProcessor
@ stdcall -arch=win64 KeSubtractAffinityEx(ptr ptr ptr)
@ stdcall -arch=win64 KeSubtractAffinityEx2(ptr ptr ptr)
@ stub -arch=arm64 KeSweepIcacheRange
@ stub -arch=arm64 KeSweepLocalCaches
@ stub -arch=arm64 KeSynchronizeTimeToQpc
@ stub -arch=arm64 KeSystemFullyCacheCoherent
@ stub -arch=win64 KeUpdateThreadTag
@ stub -arch=arm64 KiConnectHalInterrupt
@ stub -arch=arm64 KiReplayInterrupt
@ stub -arch=win64 KitLogFeatureUsage
@ stdcall -arch=win64 KseQueryDeviceData(ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 KseQueryDeviceDataList(ptr ptr long ptr)
@ stdcall -arch=win64 KseQueryDeviceFlags(ptr ptr ptr)
@ stdcall -arch=win64 KseRegisterShim(ptr ptr long)
@ stdcall -arch=win64 KseRegisterShimEx(ptr ptr long ptr)
@ stdcall -arch=win64 KseSetDeviceFlags(ptr ptr int64)
@ stdcall -arch=win64 KseUnregisterShim(ptr ptr ptr)
@ stub -arch=win64 LdrFindResourceEx_U
@ stub -arch=win64 LdrResSearchResource
@ stdcall -arch=win64 MmAddVerifierSpecialThunks(ptr ptr long)
@ stdcall -arch=win64 MmAllocateContiguousMemoryEx(ptr int64 int64 int64 long long ptr long long ptr)
@ stdcall -arch=win64 MmAllocateContiguousMemorySpecifyCacheNode(long long long long long long long long long)
@ stdcall MmAllocateContiguousNodeMemory(long long long long long long long long long)
@ stdcall -arch=win64 MmAllocateMappingAddressEx(long long long)
@ stdcall MmAllocateMdlForIoSpace(ptr long ptr)
@ stub -arch=win64 MmAllocateMemoryRanges
@ stdcall -arch=win64 MmAllocateNodePagesForMdlEx(long long long long long long long long long long)
@ stdcall -arch=win64 MmAllocatePartitionNodePagesForMdlEx(int64 int64 int64 long long long long ptr)
@ stdcall -arch=win64 MmAreMdlPagesCached(ptr)
@ stub -arch=win64 MmChangeImageProtection
@ stub -arch=win64 MmConfigureGraphicsPtes
@ stdcall -arch=win32 MmCopyMemory(ptr int64 long long ptr)
@ stdcall -arch=win64 MmCopyMemory(ptr int64 int64 long ptr)
@ stdcall -arch=win64 MmForceSectionClosedEx(ptr long)
@ stub -arch=win64 MmFreeMemoryRanges
@ stdcall -arch=win64 MmFreePagesFromMdlEx(ptr long)
@ stdcall -arch=win64 MmGetCacheAttribute(int64 ptr)
@ stdcall -arch=win64 MmGetCacheAttributeEx(int64 long ptr)
@ stdcall MmGetMaximumFileSectionSize()
@ stub -arch=win64 MmGetPageBadStatus
@ stdcall MmGetPhysicalMemoryRangesEx(ptr)
@ stdcall -arch=win64 MmGetPhysicalMemoryRangesEx2(ptr long)
@ stub -arch=win64 MmGetSectionInformation
@ stdcall -arch=win64 MmIsDriverSuspectForVerifier(ptr)
@ stdcall -arch=win64,arm MmIsDriverVerifyingByAddress(ptr)
@ stdcall -arch=win64 MmIsFileSectionActive(ptr long ptr)
@ stub -arch=arm64 MmLockPreChargedPagedPool
@ stdcall MmMapIoSpaceEx(long long long long)
@ stdcall -arch=win64 MmMapMdl(ptr long ptr ptr)
@ stdcall -arch=win64 MmMapMemoryDumpMdlEx(ptr long ptr long)
@ stdcall MmMapViewInSessionSpaceEx(ptr ptr ptr ptr ptr) MmpMapViewInSessionSpaceEx
@ stdcall -arch=win64 MmMdlPageContentsState(ptr long)
@ stdcall -arch=win64 MmMdlPagesAreZero(ptr)
@ stub -arch=arm64 MmObtainChargesToLockPagedPool
@ stdcall -version=0x602+ MmPrefetchVirtualAddresses(ptr)
@ stdcall -arch=win64 MmProtectDriverSection(ptr long long)
@ stub -arch=win64 MmQueryMemoryRanges
@ stub -arch=arm64 MmReturnChargesToLockPagedPool
@ stdcall MmRotatePhysicalView(ptr ptr ptr long ptr ptr)
@ stdcall -arch=win64 MmSecureVirtualMemoryEx(ptr long long long)
@ stub -arch=win64 MmSetGraphicsPtes
@ stdcall -arch=win64 MmSetPermanentCacheAttribute(int64 int64 long long)
@ stub -arch=arm64 MmUnlockPreChargedPagedPool
@ stdcall -arch=arm64 NtAlertThreadByThreadId(ptr)
@ stdcall NtCommitComplete(ptr ptr)
@ stdcall NtCommitEnlistment(ptr ptr)
@ stdcall NtCommitTransaction(ptr long)
@ stub -arch=win64 NtCompareSigningLevels
@ stdcall -arch=win64 NtCopyFileChunk(ptr ptr ptr ptr long ptr ptr ptr ptr long)
@ stub -arch=win64 NtCreateCrossVmEvent
@ stdcall NtCreateEnlistment(ptr long ptr ptr ptr long long ptr)
@ stdcall NtCreateResourceManager(ptr long ptr ptr ptr long ptr)
@ stdcall NtCreateTransaction(ptr long ptr ptr ptr long long long ptr ptr)
@ stdcall NtCreateTransactionManager(ptr long ptr ptr long long)
@ stdcall NtEnumerateTransactionObject(ptr long ptr long ptr)
@ stub -arch=win64 NtFreezeTransactions
@ stub -arch=win64 NtGetEnvironmentVariableEx
@ stdcall NtGetNotificationResourceManager(ptr ptr long ptr ptr long ptr)
@ stub -arch=win64 NtImageInfo
@ stdcall -arch=win64 NtNotifyChangeDirectoryFileEx(ptr ptr ptr ptr ptr ptr long long long long)
@ stdcall NtOpenEnlistment(ptr long ptr ptr ptr)
@ stdcall NtOpenResourceManager(ptr long ptr ptr ptr)
@ stdcall NtOpenTransaction(ptr long ptr ptr ptr)
@ stdcall NtOpenTransactionManager(ptr long ptr ptr ptr long)
@ stdcall NtPrePrepareComplete(ptr ptr)
@ stdcall NtPrePrepareEnlistment(ptr ptr)
@ stdcall NtPrepareComplete(ptr ptr)
@ stdcall NtPrepareEnlistment(ptr ptr)
@ stdcall NtPropagationComplete(ptr long long ptr)
@ stdcall NtPropagationFailed(ptr long long)
@ stdcall -arch=win64 NtQueryDirectoryFileEx(ptr ptr ptr ptr ptr ptr long long long ptr)
@ stub -arch=win64 NtQueryEnvironmentVariableInfoEx
@ stdcall -arch=win64 NtQueryInformationByName(ptr ptr ptr long long)
@ stdcall NtQueryInformationEnlistment(ptr long ptr long ptr)
@ stdcall NtQueryInformationResourceManager(ptr long ptr long ptr)
@ stdcall NtQueryInformationTransaction(ptr long ptr long ptr)
@ stdcall NtQueryInformationTransactionManager(ptr long ptr long ptr)
@ stdcall -arch=win64 NtQuerySecurityAttributesToken(ptr ptr long ptr long ptr)
@ stdcall -version=0x601+ -arch=win64 NtQuerySystemInformationEx(long ptr long ptr long ptr)
@ stdcall NtReadOnlyEnlistment(ptr ptr)
@ stdcall NtRecoverEnlistment(ptr ptr)
@ stdcall NtRecoverResourceManager(ptr)
@ stdcall NtRecoverTransactionManager(ptr)
@ stdcall NtRollbackComplete(ptr ptr)
@ stdcall NtRollbackEnlistment(ptr ptr)
@ stdcall NtRollbackTransaction(ptr long)
@ stub -arch=win64 NtSetCachedSigningLevel
@ stdcall NtSetInformationEnlistment(ptr long ptr long)
@ stdcall NtSetInformationResourceManager(ptr long ptr long)
@ stdcall NtSetInformationTransaction(ptr long ptr long)
@ stdcall -arch=win64 NtSetInformationVirtualMemory(ptr long ptr ptr ptr long)
@ stub -arch=win64 NtThawTransactions
@ stdcall NtTraceControl(long ptr long ptr long ptr)
@ stdcall -arch=arm64 NtWaitForAlertByThreadId(ptr ptr)
@ stdcall -arch=win64 ObDereferenceObjectDeferDeleteWithTag(ptr long)
@ stdcall ObGetFilterVersion()
@ stub -arch=win64 ObIsDosDeviceLocallyMapped
@ stub -arch=win64 ObOpenObjectByNameEx
@ stdcall -arch=win64 ObOpenObjectByPointerWithTag(ptr long ptr long ptr long long ptr)
@ stdcall ObReferenceObjectByHandleWithTag(ptr long ptr long long ptr ptr)
@ stdcall -arch=win64 ObReferenceObjectByPointerWithTag(ptr long ptr long long)
@ fastcall -arch=win64 ObReferenceObjectSafeWithTag(ptr long)
@ stdcall ObRegisterCallbacks(ptr ptr)
@ stdcall ObUnRegisterCallbacks(ptr)
@ stdcall ObWaitForMultipleObjects(long ptr long long long long ptr)
@ stdcall ObWaitForSingleObject(ptr long long long ptr)
@ fastcall ObfDereferenceObjectWithTag(ptr long)
@ fastcall ObfReferenceObjectWithTag(ptr long)
@ stdcall PcwAddInstance(ptr ptr long long ptr)
@ stdcall PcwCloseInstance(ptr)
@ stdcall PcwCreateInstance(ptr ptr ptr long ptr)
@ stdcall PcwRegister(ptr ptr)
@ stdcall PcwUnregister(ptr)
@ stub -arch=win64 PfFileInfoNotify
@ stdcall PoClearPowerRequest(ptr long)
@ stub -arch=win64 PoCpuIdledSinceLastCallImprecise
@ stdcall PoCreatePowerLimitRequest(ptr ptr ptr ptr)
@ stdcall PoCreatePowerRequest(ptr ptr ptr)
@ stdcall PoDeletePowerLimitRequest(ptr)
@ stdcall PoDeletePowerRequest(ptr)
@ stub -arch=arm64 PoDirectedDripsClearDeviceFlags
@ stub -arch=arm64 PoDirectedDripsSetDeviceFlags
@ stdcall PoDisableSleepStates(long long ptr)
@ stdcall -arch=win64 PoEndDeviceBusy(ptr)
@ stub -arch=win64 PoEnergyEstimationEnabled
@ stub -arch=arm64 PoFxAddDeviceRelation
@ stub -arch=win64 PoFxEnableDStateReporting
@ stdcall -version=0xA00+ PoFxIssueComponentPerfStateChange(ptr long long ptr ptr)
@ stdcall -arch=win64 PoFxIssueComponentPerfStateChangeMultiple(ptr long long long ptr ptr)
@ stdcall -arch=win64 PoFxNotifySurprisePowerOn(ptr)
@ stdcall -version=0x603+ PoFxPowerOnCrashdumpDevice(ptr ptr)
@ stub -arch=win64 PoFxProcessorNotification
@ stdcall -version=0xA00+ PoFxQueryCurrentComponentPerfState(ptr long long long ptr)
@ stdcall -version=0xA00+ PoFxRegisterComponentPerfStates(ptr long int64 ptr ptr ptr)
@ stdcall -arch=win64 PoFxRegisterCoreDevice(ptr ptr ptr)
@ stdcall -version=0x603+ PoFxRegisterCrashdumpDevice(ptr)
@ stdcall -arch=win64 PoFxRegisterDripsWatchdogCallback(ptr ptr long ptr)
@ stdcall -version=0xA00+ PoFxRegisterPlugin(ptr ptr)
@ stdcall -version=0xA00+ PoFxRegisterPluginEx(ptr int64 ptr)
@ stub -arch=win64 PoFxRegisterPrimaryDevice
@ stub -arch=arm64 PoFxRemoveDeviceRelation
@ stdcall -arch=win64 PoFxSetComponentWake(ptr long long)
@ stdcall -arch=win64 PoFxSetTargetDripsDevicePowerState(ptr long)
@ stub -arch=arm64 PoGetProcessorIdleAccounting
@ stub -arch=arm64 PoInitiateProcessorWake
@ stdcall PoLatencySensitivityHint(long)
@ stub -arch=win64 PoNotifyMediaBuffering
@ stdcall PoNotifyVSyncChange(long)
@ stdcall PoQueryPowerLimitAttributes(ptr long ptr ptr)
@ stdcall PoQueryPowerLimitValue(ptr long ptr)
@ stdcall PoReenableSleepStates(ptr)
@ stub -arch=win64 PoRegisterCoalescingCallback
@ stdcall -arch=win64 PoRegisterForEffectivePowerModeNotifications(long ptr ptr ptr ptr)
@ stdcall -arch=win64 PoSetDeviceBusyEx(ptr)
@ stub -arch=win64 PoSetFixedWakeSource
@ stub -arch=win64 PoSetPowerButtonHoldState
@ stdcall PoSetPowerLimitValue(ptr ptr long ptr)
@ stdcall PoSetPowerRequest(ptr long)
@ stdcall -arch=win64 PoSetSystemWakeDevice(ptr)
@ stdcall PoSetUserPresent(long)
@ stdcall -arch=win64 PoStartDeviceBusy(ptr)
@ stub -arch=win64 PoUnregisterCoalescingCallback
@ stdcall -arch=win64 PoUnregisterFromEffectivePowerModeNotifications(ptr)
@ stub -arch=win64 PoUserShutdownCancelled
@ stub -arch=win64 PoUserShutdownInitiated
@ stdcall PsAcquireProcessExitSynchronization(ptr)
@ stdcall -arch=win64 PsAcquireSiloHardReference(ptr)
@ stdcall PsAdjustWin32kPriorityFloor(ptr long)
@ stdcall -arch=win64 PsAllocSiloContextSlot(ptr ptr)
@ stdcall -arch=win64 PsAllocateAffinityToken(ptr)
@ stub -arch=win64 PsAssignProcessToJobObject
@ stdcall PsAttachSiloToCurrentThread(ptr)
@ stub -arch=win64 PsChargeProcessWakeCounter
@ stub -arch=win64 PsCheckProcessFileSigningLevel
@ stdcall -arch=win64 PsCreateSiloContext(ptr long long ptr ptr)
@ stub -arch=win64 PsCreateSystemThreadEx
@ stdcall PsDereferenceKernelStack(ptr)
@ stdcall -arch=win64 PsDereferenceSiloContext(ptr)
@ stdcall PsDetachSiloFromCurrentThread(ptr)
@ stdcall PsEnterPriorityRegion()
@ stdcall -arch=win64 PsFreeAffinityToken(ptr)
@ stdcall -arch=win64 PsFreeSiloContextSlot(long)
@ stdcall PsGetCurrentServerSilo()
@ stdcall -arch=win64 PsGetCurrentServerSiloName()
@ stdcall -arch=win64 PsGetCurrentSilo()
@ stub -arch=win64 PsGetEffectiveContainerId
@ stdcall -arch=win64 PsGetEffectiveServerSilo(ptr)
@ stdcall PsGetHostSilo()
@ stdcall PsGetJobProperty(ptr ptr)
@ stdcall -arch=win64 PsGetJobServerSilo(ptr ptr)
@ stdcall -arch=win64 PsGetJobSilo(ptr ptr)
@ stdcall -arch=win64 PsGetParentSilo(ptr)
@ stdcall -arch=win64 PsGetPermanentSiloContext(ptr long ptr)
@ stub -arch=win64 PsGetProcessActiveThreadCount
@ stdcall PsGetProcessCommonJob(ptr ptr)
@ stdcall PsGetProcessDxgProcess(ptr)
@ stdcall PsGetProcessMachine(ptr)
@ stdcall PsGetProcessProtection(ptr)
@ stdcall PsGetProcessSequenceNumber(ptr)
@ stdcall PsGetProcessServerSilo(ptr)
@ stub -arch=win64 PsGetProcessSignatureLevel
@ stub -arch=win64 PsGetProcessSilo
@ stdcall -version=0xA00+ PsGetProcessStartKey(ptr)
@ stdcall PsGetServerSiloServiceSessionId(ptr)
@ stdcall -arch=win64 PsGetSiloContainerId(ptr)
@ stdcall -arch=win64 PsGetSiloContext(ptr long ptr)
@ stub -arch=win64 PsGetSiloIdentifier
@ stdcall -arch=win64 PsGetSiloMonitorContextSlot(ptr)
@ stdcall -arch=win64 PsGetThreadCreateTime(ptr)
@ stdcall -arch=win64 PsGetThreadExitStatus(ptr)
@ stdcall PsGetThreadProperty(ptr ptr long)
@ stdcall -arch=win64 PsGetThreadServerSilo(ptr)
@ stdcall PsGetWin32KFilterSet()
@ stdcall -arch=win64 PsInsertPermanentSiloContext(ptr long ptr)
@ stdcall -arch=win64 PsInsertSiloContext(ptr long ptr)
@ stub -arch=win64 PsIsComponentEnabled
@ stdcall PsIsCurrentThreadInServerSilo()
@ stdcall PsIsCurrentThreadPrefetching()
@ stdcall PsIsHostSilo(ptr)
@ stdcall PsIsProcessCommitRelinquished(ptr)
@ stub -arch=win64 PsIsProcessInAppSilo
@ stdcall PsIsProtectedProcess(ptr)
@ stdcall PsIsProtectedProcessLight(ptr)
@ stdcall PsIsWin32KFilterAuditEnabled()
@ stdcall PsIsWin32KFilterAuditEnabledForProcess(ptr)
@ stdcall PsIsWin32KFilterEnabled()
@ stdcall PsIsWin32KFilterEnabledForProcess(ptr)
@ stdcall PsLeavePriorityRegion()
@ stdcall -arch=win64 PsMakeSiloContextPermanent(ptr long)
@ stdcall PsPicoCreateProcess(long ptr ptr)
@ stdcall PsPicoCreateThread(ptr ptr ptr ptr ptr)
@ stdcall PsPicoGetProcessContext(ptr)
@ stdcall PsPicoGetThreadContext(ptr)
@ stdcall PsPicoRegisterProvider(ptr)
@ stdcall PsPicoSetProcessName(ptr str)
@ stdcall PsPicoTerminateCurrentThread(long)
@ stdcall PsPicoTerminateThread(ptr long)
@ stdcall PsQueryCurrentApiSetSchema()
@ stdcall PsQueryProcessAttributesByToken(ptr ptr ptr)
@ stdcall -arch=win64 PsQueryProcessAvailableCpus(ptr ptr ptr ptr)
@ stdcall -arch=win64 PsQueryProcessAvailableCpusCount(ptr ptr ptr)
@ stub -arch=win64 PsQueryProcessCommandLine
@ stub -arch=win64 PsQueryProcessExceptionFlags
@ stub -arch=win64 PsQuerySyscallProviderInformation
@ stdcall -arch=win64 PsQuerySystemAvailableCpus(ptr ptr ptr)
@ stdcall -arch=win64 PsQuerySystemAvailableCpusCount(ptr ptr)
@ stdcall -arch=win64 PsQueryTotalCycleTimeProcess(ptr ptr)
@ stdcall PsReferenceKernelStack(ptr)
@ stdcall -arch=win64 PsReferenceSiloContext(ptr)
@ stub -arch=win64 PsRegisterAltSystemCallHandler
@ stub -arch=win64 PsRegisterPicoProvider
@ stdcall -arch=win64 PsRegisterProcessAvailableCpusChangeNotification(ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 PsRegisterSiloMonitor(ptr ptr)
@ stub -arch=win64 PsRegisterSyscallProvider
@ stdcall -arch=win64 PsRegisterSystemAvailableCpusChangeNotification(ptr ptr ptr ptr)
@ stdcall PsReleaseProcessExitSynchronization(ptr)
@ stub -arch=win64 PsReleaseProcessWakeCounter
@ stdcall -arch=win64 PsReleaseSiloHardReference(ptr)
@ stdcall -arch=win64 PsRemoveSiloContext(ptr long ptr)
@ stdcall -arch=win64 PsReplaceSiloContext(ptr long ptr ptr)
@ stdcall -arch=win64 PsRevertToUserMultipleGroupAffinityThread(ptr)
@ stdcall -version=0xA00+ PsSetCreateProcessNotifyRoutineEx2(long ptr long)
@ stdcall -arch=win64 PsSetCreateThreadNotifyRoutineEx(long ptr)
@ stdcall PsSetCurrentThreadPrefetching(long)
@ stdcall PsSetJobProperty(ptr ptr ptr)
@ stdcall -arch=win64 PsSetLoadImageNotifyRoutineEx(ptr ptr)
@ stdcall PsSetProcessDxgProcess(ptr ptr)
@ stdcall PsSetProcessFaultInformation(ptr ptr)
@ stdcall PsSetProcessesWindowState(long ptr)
@ stdcall -arch=win64 PsSetSystemMultipleGroupAffinityThread(ptr long ptr)
@ stdcall PsSetThreadProperty(ptr ptr ptr)
@ stdcall -arch=win64 PsStartSiloMonitor(ptr)
@ stdcall -arch=win64 PsTerminateServerSilo(ptr long)
@ stdcall PsTlsAlloc(ptr long ptr)
@ stdcall PsTlsFree(long)
@ stdcall PsTlsGetValue(long ptr)
@ stdcall PsTlsSetValue(long ptr)
@ stdcall PsUnEstablishWin32Callouts()
@ stdcall -arch=win64 PsUnregisterAvailableCpusChangeNotification(ptr)
@ stdcall -arch=win64 PsUnregisterSiloMonitor(ptr)
@ stub -arch=win64 PsUnregisterSyscallProvider
@ stdcall PsUpdateComponentPower(ptr long int64)
@ stub -arch=win64 PsUpdateNetworkCounters
@ stdcall PsWow64GetProcessMachine(ptr)
@ stub -arch=win64 PsWow64IsMachineSupported
@ stdcall -arch=arm64 ReadTimeStampCounter() KiReadTimeStampCounter
@ stub -arch=win64 RtlAddAccessFilterAce
@ stdcall RtlAddAtomToAtomTableEx(ptr wstr ptr long)
@ stdcall RtlAddMandatoryAce(ptr long long long long ptr)
@ stub -arch=win64 RtlAddProcessTrustLabelAce
@ stub -arch=win64 RtlAddResourceAttributeAce
@ stdcall -arch=win64 RtlAreBitsClearEx(ptr int64 int64) RtlAreBitsClear64
@ stub -arch=win64 RtlAreBitsSetEx
@ stdcall RtlArmFeatureUsageProviderFlushNotification(ptr)
@ stdcall RtlAvlInsertNodeEx(ptr ptr long ptr)
@ stdcall RtlAvlRemoveNode(ptr ptr)
@ stdcall RtlCapabilityCheck(ptr ptr ptr)
@ stdcall RtlCapabilityCheckForSingleSessionSku(ptr ptr ptr)
@ stdcall RtlCheckPortableOperatingSystem(ptr)
@ stub -arch=win64 RtlCheckSystemBootStatusIntegrity
@ stub -arch=win64 RtlCheckTokenCapability
@ stdcall RtlCheckTokenMembership(ptr ptr ptr)
@ stub -arch=win64 RtlCheckTokenMembershipEx
@ stdcall -arch=win64 RtlClearAllBitsEx(ptr) RtlClearAllBits64
@ stdcall -arch=win64 RtlClearBitEx(ptr int64) RtlClearBit64
@ stub -arch=win64 RtlClearBitsEx
@ stdcall RtlCmDecodeMemIoResource(ptr ptr)
@ stdcall RtlCmEncodeMemIoResource(ptr long int64 int64)
@ stdcall RtlCompareAltitudes(ptr ptr)
@ stub -arch=win64 RtlCompareExchangePointerMapping
@ stub -arch=win64 RtlCompareExchangePropertyStore
@ stdcall RtlCompareUnicodeStrings(wstr long wstr long long)
@ stub -arch=win64 RtlConstructCrossVmEventPath
@ stub -arch=win64 RtlConstructCrossVmMutexPath
@ stdcall RtlConvertHostPerfCounterToPerfCounter(int64 int64 ptr)
@ stdcall RtlCopyBitMap(ptr ptr long)
@ stdcall -arch=win64 RtlCopyBitMapEx(ptr ptr int64) RtlCopyBitMap64
@ stub -arch=win64 RtlCopyContext
@ stub -arch=win64 RtlCopyExtendedContext
@ stdcall RtlCrc32(ptr long long)
@ stdcall RtlCrc64(ptr long int64)
@ stdcall RtlCreateAtomTableEx(long long ptr)
@ stdcall -arch=win64 RtlCreateHashTableEx(ptr long long long)
@ stdcall -arch=win64 RtlDecompressBufferEx(long ptr long ptr long ptr ptr)
@ stdcall -arch=win64 RtlDecompressBufferEx2(long ptr long ptr long long ptr ptr)
@ stdcall -arch=win64 RtlDecompressFragmentEx(long ptr long ptr long long long ptr ptr)
@ stdcall -arch=win64 RtlDeleteElementGenericTableAvlEx(ptr ptr)
@ stub -arch=win64 RtlDeriveCapabilitySidsFromName
@ stdcall -arch=win64 RtlDrainNonVolatileFlush(ptr)
@ stdcall -arch=win64 RtlEndStrongEnumerationHashTable(ptr ptr)
@ stub -arch=win64 RtlEqualWnfChangeStamps
@ stdcall RtlEthernetAddressToStringA(ptr ptr)
@ stdcall RtlEthernetAddressToStringW(ptr ptr)
@ stdcall RtlEthernetStringToAddressA(str ptr ptr)
@ stdcall RtlEthernetStringToAddressW(wstr ptr ptr)
@ stdcall -arch=win64 RtlExtendCorrelationVector(ptr)
@ stdcall -arch=win64 RtlExtractBitMap(ptr ptr long long)
@ stub -arch=win64 RtlExtractBitMapEx
@ stdcall -arch=win64 RtlFillMemoryNonTemporal(ptr long long)
@ stdcall -arch=win64 RtlFillNonVolatileMemory(ptr ptr long long long)
@ stub -arch=win64 RtlFindAceByType
@ stdcall -arch=win64 RtlFindClearBitsAndSetEx(ptr int64 int64) RtlFindClearBitsAndSet64
@ stub -arch=win64 RtlFindClearBitsEx
@ stdcall -arch=win64 RtlFindClosestEncodableLength(int64 ptr)
@ stub -arch=win64 RtlFindNextForwardRunClearCapped
@ stub -arch=win64 RtlFindNextForwardRunClearEx
@ stub -arch=win64 RtlFindNextForwardRunSetEx
@ stub -arch=win64 RtlFindSetBitsAndClearEx
@ stdcall -arch=win64 RtlFindSetBitsEx(ptr int64 int64) RtlFindSetBits64
@ stdcall RtlFindUnicodeSubstring(ptr ptr long)
@ stub -arch=win64 RtlFlushFeatureUsage
@ stdcall -arch=win64 RtlFlushNonVolatileMemory(ptr ptr long long)
@ stdcall -arch=win64 RtlFlushNonVolatileMemoryRanges(ptr ptr long long)
@ stdcall -arch=win64 RtlFreeNonVolatileToken(ptr)
@ stdcall -arch=win64 RtlFreeUTF8String(ptr)
@ stdcall RtlGenerateClass5Guid(ptr ptr long ptr)
@ stdcall RtlGetAcesBufferSize(ptr ptr)
@ stdcall RtlGetActiveConsoleId()
@ stub -arch=win64 RtlGetAppContainerNamedObjectPath
@ stdcall -arch=win64 RtlGetAppContainerParent(ptr ptr)
@ stdcall RtlGetAppContainerSidType(ptr ptr)
@ stdcall RtlGetConsoleSessionForegroundProcessId()
@ stdcall RtlGetCurrentServiceSessionId()
@ stub -arch=win64 RtlGetEnabledExtendedAndSupervisorFeatures
@ stdcall -arch=win64 RtlGetEnabledExtendedFeatures(int64)
@ stub -arch=win64 RtlGetExtendedContextLength
@ stdcall RtlGetIntegerAtom(wstr ptr)
@ stub -arch=win64 RtlGetLastRange
@ stdcall -version=0xA00+ RtlGetMultiTimePrecise(ptr long ptr)
@ stdcall -arch=win64 RtlGetNonVolatileToken(ptr long ptr)
@ stdcall RtlGetNtSystemRoot()
@ stdcall -arch=win64 RtlGetPersistedStateLocation(wstr wstr wstr long ptr long ptr)
@ stdcall RtlGetProductInfo(long long long long ptr)
@ stub -arch=win64 RtlGetSessionProperties
@ stdcall RtlGetSuiteMask()
@ stub -arch=win64 RtlGetSystemBootStatus
@ stub -arch=win64 RtlGetSystemBootStatusEx
@ stdcall RtlGetSystemGlobalData(long ptr long)
@ stdcall RtlGetThreadLangIdByIndex(long long ptr ptr)
@ stub -arch=win64 RtlGetTokenNamedObjectPath
@ stdcall -arch=win64 RtlIdnToAscii(long wstr long ptr ptr)
@ stdcall -arch=win64 RtlIdnToNameprepUnicode(long wstr long ptr ptr)
@ stdcall -arch=win64 RtlIdnToUnicode(long wstr long ptr ptr)
@ stdcall -arch=win64 RtlIncrementCorrelationVector(ptr)
@ stdcall -arch=win64 RtlInitStringEx(ptr str)
@ stdcall -arch=win64 RtlInitStrongEnumerationHashTable(ptr ptr)
@ stdcall RtlInitUTF8String(ptr str)
@ stdcall -arch=win64 RtlInitUTF8StringEx(ptr str)
@ stdcall -arch=win64 RtlInitializeBitMapEx(ptr ptr int64) RtlInitializeBitMap64
@ stdcall -arch=win64 RtlInitializeCorrelationVector(ptr long ptr)
@ stub -arch=win64 RtlInitializeExtendedContext
@ varargs RtlInitializeSidEx(ptr ptr long)
@ stub -arch=win64 RtlInterlockedClearBitRun
@ stub -arch=win64 RtlInterlockedClearBitRunEx
@ stub -arch=win64 RtlInterlockedSetBitRun
@ stub -arch=win64 RtlInterlockedSetBitRunEx
@ stub -arch=win64 RtlInterlockedSetClearRun
@ stdcall RtlIntersectBitMaps(ptr ptr)
@ stdcall -arch=win64 RtlIntersectBitMapsEx(ptr ptr) RtlIntersectBitMaps64
@ stub -arch=win64 RtlInvertRangeListEx
@ stdcall RtlIoDecodeMemIoResource(ptr ptr ptr ptr)
@ stdcall RtlIoEncodeMemIoResource(ptr long int64 int64 int64 int64)
@ stdcall RtlIsApiSetImplemented(str)
@ stdcall -arch=win64 RtlIsCloudFilesPlaceholder(long long)
@ stub -arch=win64 RtlIsElevatedRid
@ stub -arch=win64 RtlIsFunctionalityAvailable
@ stdcall RtlIsMultiSessionSku()
@ stdcall -arch=win64 RtlIsMultiUsersInSessionSku()
@ stdcall -arch=win64 RtlIsNonEmptyDirectoryReparsePointAllowed(long)
@ stdcall -arch=win64 RtlIsNormalizedString(long ptr long ptr)
@ stdcall RtlIsNtDdiVersionAvailable(long)
@ stdcall -arch=win64 RtlIsPartialPlaceholder(long long)
@ stdcall -arch=win64 RtlIsPartialPlaceholderFileHandle(ptr ptr)
@ stdcall -arch=win64 RtlIsPartialPlaceholderFileInfo(ptr long ptr)
@ stub -arch=win64 RtlIsProcessorFeaturePresent
@ stdcall -arch=win64 RtlIsSandboxedToken(ptr long)
@ stdcall RtlIsServicePackVersionInstalled(long)
@ stdcall RtlIsStateSeparationEnabled()
@ stdcall -arch=win64 RtlIsUntrustedObject(ptr ptr ptr)
@ stdcall RtlIsZeroMemory(ptr ptr)
@ stub -arch=win64 RtlLoadString
@ stub -arch=win64 RtlLocateSupervisorFeature
@ stdcall RtlLogUnexpectedCodepath()
@ stub -arch=win64 RtlMergeBitMaps
@ stub -arch=win64 RtlMergeBitMapsEx
@ stdcall -arch=win64 RtlNormalizeSecurityDescriptor(ptr long ptr ptr long)
@ stdcall -arch=win64 RtlNormalizeString(long ptr long ptr ptr)
@ stdcall RtlNotifyFeatureUsage(ptr)
@ stub -arch=win64 RtlNumberOfClearBitsEx
@ stdcall -arch=win64 RtlNumberOfClearBitsInRange(ptr long long)
@ stub -arch=win64 RtlNumberOfSetBitsEx
@ stdcall RtlNumberOfSetBitsInRange(ptr long long)
@ stdcall -arch=win64 RtlNumberOfSetBitsInRangeEx(ptr int64 int64) RtlNumberOfSetBitsInRange64
@ stdcall RtlNumberOfSetBitsUlongPtr(long)
@ stub -arch=win64 RtlOpenImageFileOptionsKey
@ stdcall -arch=win64 RtlOsDeploymentState(long)
@ stub -arch=win64 RtlOwnerAcesPresent
@ stub -arch=arm64 RtlPcToFileName
@ stub -arch=arm64 RtlPcToFilePath
@ stub -arch=win64 RtlQueryAllFeatureConfigurations
@ stub -arch=arm64 RtlQueryAllInternalFeatureConfigurations
@ stdcall RtlQueryDynamicTimeZoneInformation(ptr)
@ stdcall RtlQueryElevationFlags(ptr)
@ stdcall RtlQueryFeatureConfiguration(long long ptr ptr)
@ stdcall RtlQueryFeatureConfigurationChangeStamp()
@ stub -arch=win64 RtlQueryImageFileKeyOption
@ stdcall RtlQueryModuleInformation(ptr long ptr)
@ stdcall RtlQueryPackageClaims(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall RtlQueryPackageIdentity(ptr ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 RtlQueryPackageIdentityEx(ptr ptr ptr ptr ptr ptr ptr)
@ stub -arch=win64 RtlQueryPointerMapping
@ stdcall -arch=win64 RtlQueryProcessPlaceholderCompatibilityMode()
@ stub -arch=win64 RtlQueryPropertyStore
@ stdcall -arch=win64 RtlQueryRegistryValueWithFallback(ptr ptr ptr long ptr ptr ptr)
@ stdcall -arch=win64 RtlQueryRegistryValuesEx(long wstr ptr ptr ptr)
@ stdcall -arch=win64 RtlQueryThreadPlaceholderCompatibilityMode()
@ stdcall -arch=win64 RtlQueryValidationRunlevel(ptr)
@ stdcall -arch=win64 RtlRaiseCustomSystemEventTrigger(ptr)
@ stdcall RtlRbInsertNodeEx(ptr ptr long ptr)
@ stdcall RtlRbRemoveNode(ptr ptr)
@ stub -arch=win64 RtlRbReplaceNode
@ stdcall RtlRecordFeatureUsage(long long long ptr)
@ stdcall RtlRegisterFeatureConfigurationChangeNotification(ptr ptr ptr ptr)
@ stdcall RtlRegisterFeatureUsageProvider(ptr ptr ptr long)
@ stub -arch=win64 RtlRemovePointerMapping
@ stub -arch=win64 RtlRemovePropertyStore
@ stdcall -arch=win64 RtlReplaceSidInSd(ptr ptr ptr ptr)
@ stub -arch=win64 RtlRestoreSystemBootStatusDefaults
@ stdcall RtlRunOnceBeginInitialize(ptr long ptr)
@ stdcall RtlRunOnceComplete(ptr long ptr)
@ stdcall RtlRunOnceExecuteOnce(ptr ptr ptr ptr)
@ stdcall RtlRunOnceInitialize(ptr)
@ stdcall RtlSetActiveConsoleId(long)
@ stub -arch=win64 RtlSetAllBitsEx
@ stdcall -arch=win64 RtlSetBitEx(ptr int64) RtlSetBit64
@ stub -arch=win64 RtlSetBitsEx
@ stdcall RtlSetConsoleSessionForegroundProcessId(int64)
@ stub -arch=win64 RtlSetDynamicTimeZoneInformation
@ stdcall RtlSetPortableOperatingSystem(long)
@ stdcall -arch=win64 RtlSetProcessPlaceholderCompatibilityMode(long)
@ stub -arch=win64 RtlSetSystemBootStatus
@ stub -arch=win64 RtlSetSystemBootStatusEx
@ stdcall -arch=win64 RtlSetSystemGlobalData(long ptr long)
@ stdcall -arch=win64 RtlSetThreadPlaceholderCompatibilityMode(long)
@ stub -arch=win64 RtlShiftLeftBitMap
@ stub -arch=win64 RtlShiftLeftBitMapEx
@ stub -arch=win64 RtlSidHashInitialize
@ stub -arch=win64 RtlSidHashLookup
@ stdcall RtlStringFromGUIDEx(ptr ptr long)
@ stdcall -arch=win64 RtlStronglyEnumerateEntryHashTable(ptr ptr)
@ stdcall RtlSuffixUnicodeString(ptr ptr long)
@ stdcall -arch=win64 RtlTestBitEx(ptr int64) RtlTestBit64
@ stdcall RtlUTF8StringToUnicodeString(ptr ptr long)
@ stub -arch=arm64 RtlUdiv128
@ stdcall -arch=win64 RtlUnicodeStringToInt64(ptr long ptr ptr)
@ stdcall -arch=win64 RtlUnicodeStringToUTF8String(ptr ptr long)
@ stdcall RtlUnregisterFeatureConfigurationChangeNotification(ptr)
@ stdcall RtlUnregisterFeatureUsageProvider(ptr)
@ stub -arch=arm64 RtlUnsignedMultiplyHigh
@ stdcall -arch=win64 RtlValidateCorrelationVector(ptr)
@ stdcall -arch=win64 RtlVirtualUnwind2(long int64 int64 ptr ptr ptr ptr ptr ptr ptr ptr ptr long)
@ stdcall -arch=win64 RtlWriteNonVolatileMemory(ptr ptr ptr long long)
@ stub -arch=win64 SeAccessCheckEx
@ stdcall -arch=win64 SeAccessCheckFromState(ptr ptr ptr long long ptr ptr long ptr ptr)
@ stdcall -arch=win64 SeAccessCheckFromStateEx(ptr ptr ptr long long ptr ptr long ptr ptr)
@ stub -arch=win64 SeAccessCheckWithHint
@ stdcall -arch=win64 SeAdjustAccessStateForAccessConstraints(ptr ptr ptr)
@ stdcall -arch=win64 SeAdjustAccessStateForTrustLabel(ptr ptr ptr)
@ stdcall -arch=win64 SeAdjustObjectSecurity(ptr ptr ptr ptr ptr ptr)
@ stdcall -arch=win64 SeAuditFipsCryptoSelftests(long long)
@ stdcall -arch=win64 SeAuditHardLinkCreationWithTransaction(ptr ptr long ptr)
@ stdcall -arch=win64 SeAuditTransactionStateChange(ptr ptr long)
@ stdcall -arch=win64 SeAuditingAnyFileEventsWithContext(ptr ptr)
@ stdcall -arch=win64 SeAuditingAnyFileEventsWithContextEx(ptr ptr ptr)
@ stdcall -arch=win64 SeAuditingFileEventsWithContextEx(long ptr ptr ptr)
@ stub -arch=win64 SeAuditingWithTokenForSubcategory
@ stdcall -arch=win64 SeCheckForCriticalAceRemoval(ptr ptr ptr ptr)
@ stub -arch=win64 SeCloseObjectAuditAlarmForNonObObject
@ stub -arch=win64 SeCompareSigningLevels
@ stdcall -arch=win64 SeComputeAutoInheritByObjectType(ptr ptr ptr)
@ stub -arch=win64 SeConvertSecurityDescriptorToStringSecurityDescriptor
@ stub -arch=win64 SeConvertSidToStringSid
@ stdcall SeConvertStringSecurityDescriptorToSecurityDescriptor(wstr long ptr ptr)
@ stub -arch=win64 SeConvertStringSidToSid
@ stub -arch=win64 SeCreateAndRegisterAccessCheckDebugContext
@ stub -arch=win64 SeCreateClientSecurityEx
@ stub -arch=win64 SeCreateClientSecurityFromSubjectContextEx
@ stdcall SeDeleteClientSecurity(ptr)
@ stdcall -arch=win64 SeDeleteObjectAuditAlarmWithTransaction(ptr ptr ptr)
@ stdcall -arch=win64 SeEtwWriteKMCveEvent(ptr ptr)
@ stdcall -arch=win64 SeExamineSacl(ptr ptr ptr long long ptr ptr)
@ stub -arch=win64 SeGetCachedSigningLevel
@ stub -arch=win64 SeGetLinkedToken
@ stub -arch=win64 SeGetLogonSessionToken
@ stdcall SeIsParentOfChildAppContainer(ptr ptr)
@ stdcall -arch=win64 SeMarkLogonSessionForTerminationNotificationEx(ptr ptr)
@ stub -arch=win64 SeOpenObjectAuditAlarmForNonObObject
@ stdcall -arch=win64 SeOpenObjectAuditAlarmWithTransaction(ptr ptr ptr ptr ptr long long long ptr ptr)
@ stdcall -arch=win64 SeOpenObjectForDeleteAuditAlarmWithTransaction(ptr ptr ptr ptr ptr long long long ptr ptr)
@ stub -arch=win64 SeQuerySecureBootPlatformManifest
@ stub -arch=win64 SeQuerySecureBootPolicyValue
@ stub -arch=win64 SeQuerySecurityAttributesToken
@ stub -arch=win64 SeQuerySecurityAttributesTokenAccessInformation
@ stdcall -arch=win64 SeQueryServerSiloToken(ptr ptr)
@ stdcall -arch=win64 SeQuerySessionIdTokenEx(ptr ptr ptr)
@ stdcall -arch=win64 SeRegisterImageVerificationCallback(long long ptr ptr ptr ptr)
@ stdcall -arch=win64 SeRegisterLogonSessionTerminatedRoutineEx(ptr ptr)
@ stdcall -arch=win64 SeReportSecurityEventWithSubCategory(long ptr ptr ptr long)
@ stdcall SeSecurityAttributePresent(ptr ptr long)
@ stub -arch=win64 SeSetSecurityAttributesToken
@ stub -arch=win64 SeSetSecurityAttributesTokenEx
@ stub -arch=win64 SeSetSessionIdTokenWithLinked
@ stdcall -arch=win64 SeShouldCheckForAccessRightsFromParent(ptr ptr ptr)
@ stub -arch=win64 SeSrpAccessCheck
@ stdcall -arch=win64 SeTokenFromAccessInformation(ptr ptr long ptr)
@ stub -arch=win64 SeUnRegisterAndFreeAccessCheckDebugContext
@ stdcall -arch=win64 SeUnregisterImageVerificationCallback(ptr)
@ stdcall -arch=win64 SeUnregisterLogonSessionTerminatedRoutineEx(ptr ptr)
@ stub -arch=win64 SkAcquirePushLockExclusive
@ stub -arch=win64 SkAllocatePool
@ stub -arch=win64 SkFreePool
@ stub -arch=win64 SkInitializePushLock
@ stub -arch=win64 SkIsSecureKernel
@ stub -arch=win64 SkQuerySecureKernelInformation
@ stub -arch=win64 SkReleasePushLockExclusive
@ stub -arch=win64 TmCancelPropagationRequest
@ stdcall TmCommitComplete(ptr ptr)
@ stdcall TmCommitEnlistment(ptr ptr)
@ stdcall TmCommitTransaction(ptr long)
@ stdcall TmCreateEnlistment(ptr long long ptr ptr ptr long long ptr)
@ stub -arch=win64 TmCurrentTransaction
@ stdcall TmDereferenceEnlistmentKey(ptr ptr)
@ stdcall TmEnableCallbacks(ptr ptr ptr)
@ stub -arch=win64 TmEndPropagationRequest
@ stub -arch=win64 TmFreezeTransactions
@ stdcall TmGetTransactionId(ptr ptr)
@ stub -arch=win64 TmInitSystem
@ stub -arch=win64 TmInitSystemPhase2
@ stdcall TmInitializeTransactionManager(ptr ptr ptr long)
@ stub -arch=win64 TmIsKTMCommitCoordinator
@ stdcall TmIsTransactionActive(ptr)
@ stdcall TmPrePrepareComplete(ptr ptr)
@ stdcall TmPrePrepareEnlistment(ptr ptr)
@ stdcall TmPrepareComplete(ptr ptr)
@ stdcall TmPrepareEnlistment(ptr ptr)
@ stdcall TmPropagationComplete(ptr long long ptr)
@ stdcall TmPropagationFailed(ptr long long)
@ stdcall TmReadOnlyEnlistment(ptr ptr)
@ stdcall TmRecoverEnlistment(ptr ptr)
@ stdcall TmRecoverResourceManager(ptr)
@ stdcall TmRecoverTransactionManager(ptr ptr)
@ stdcall TmReferenceEnlistmentKey(ptr ptr)
@ stdcall TmRenameTransactionManager(ptr ptr)
@ stdcall TmRequestOutcomeEnlistment(ptr ptr)
@ stdcall TmRollbackComplete(ptr ptr)
@ stdcall TmRollbackEnlistment(ptr ptr)
@ stdcall TmRollbackTransaction(ptr long)
@ stub -arch=win64 TmSetCurrentTransaction
@ stdcall TmSinglePhaseReject(ptr ptr)
@ stub -arch=win64 TmThawTransactions
@ stdcall TtmNotifyDeviceArrival(long ptr ptr long ptr)
@ stdcall TtmNotifyDeviceDeparture(long ptr)
@ stdcall TtmNotifyDeviceInput(long ptr long)
@ stub -arch=win64 VfInsertContext
@ stub -arch=win64 VfQueryDeviceContext
@ stub -arch=win64 VfQueryDispatchTable
@ stub -arch=win64 VfQueryDriverContext
@ stub -arch=win64 VfQueryIrpContext
@ stub -arch=win64 VfRemoveContext
@ stdcall -arch=win64 VslCreateSecureSection(ptr ptr ptr long long)
@ stdcall -arch=win64 VslDeleteSecureSection(ptr)
@ stub -arch=win64 VslExchangeEntropy
@ stub -arch=arm64 VslGetSecurePciDeviceAlternateFunctionNumberForVtl0Dma
@ stub -arch=arm64 VslGetSecurePciDeviceBootConfiguration
@ stub -arch=arm64 VslGetSecurePciEnabled
@ stub -arch=arm64 VslQuerySecureDevice
@ stub -arch=win64 VslRetrieveMailbox
@ stdcall -arch=win64 WheaAddErrorSource(ptr ptr)
@ stdcall -arch=win64 WheaAddErrorSourceDeviceDriver(ptr ptr long)
@ stdcall -arch=win64 WheaAddErrorSourceDeviceDriverV1(ptr ptr long long)
@ stdcall -arch=win64 WheaAddHwErrorReportSectionDeviceDriver(ptr long ptr)
@ stub -arch=win64 WheaAttemptClearPoison
@ stub -arch=win64 WheaAttemptPhysicalPageOffline
@ stdcall -arch=win64 WheaAttemptRowOffline(long ptr long ptr)
@ stdcall -arch=win64 WheaConfigureErrorSource(long ptr)
@ stdcall -arch=win64 WheaCreateHwErrorReportDeviceDriver(long ptr)
@ stub -arch=win64 WheaDeferredRecoveryService
@ stub -arch=win64 WheaEnterCriticalState
@ stdcall -arch=win64 WheaErrorSourceGetState(long)
@ stub -arch=win64 WheaExitCriticalState
@ stub -arch=win64 WheaGetCurrentProcessName
@ stub -arch=win64 WheaGetErrorSource
@ stdcall -arch=win64 WheaGetErrorSourceInfo(long ptr ptr long)
@ stdcall -arch=win64 WheaGetNotifyAllOfflinesPolicy()
@ stdcall -arch=win64 WheaHighIrqlLogSelEventHandlerRegister(ptr ptr)
@ stdcall -arch=win64 WheaHighIrqlLogSelEventHandlerUnregister()
@ stdcall -arch=win64 WheaHwErrorReportAbandonDeviceDriver(ptr)
@ stub -arch=win64 WheaHwErrorReportGetLogDataBufferDeviceDriver
@ stub -arch=win64 WheaHwErrorReportMarkAsCriticalDeviceDriver
@ stub -arch=win64 WheaHwErrorReportSetFatalSeverityDeviceDriver
@ stdcall -arch=win64 WheaHwErrorReportSetSectionNameDeviceDriver(ptr long ptr)
@ stdcall -arch=win64 WheaHwErrorReportSetSeverityDeviceDriver(ptr long)
@ stdcall -arch=win64 WheaHwErrorReportSubmitDeviceDriver(ptr)
@ stub -arch=win64 WheaInitializeDeferredRecoveryObject
@ stdcall -arch=win64 WheaInitializeRecordHeader(ptr)
@ stdcall -arch=win64 WheaIsCriticalState()
@ stdcall -arch=win64 WheaIsLogSelHandlerInitialized()
@ stdcall -arch=win64 WheaLogInternalEvent(ptr)
@ stdcall -arch=win64 WheaPrmTranslateDimmAddress(ptr ptr)
@ stdcall -arch=win64 WheaPrmTranslatePhysicalAddress(int64 ptr)
@ stub -arch=win64 WheaProcessWaitingETWEvents
@ stub -arch=win64 WheaRecoveryBugCheck
@ stdcall -arch=win64 WheaRegisterErrorSourceOverride(ptr ptr ptr)
@ stdcall -arch=win64 WheaRemoveErrorSource(long)
@ stdcall -arch=win64 WheaRemoveErrorSourceDeviceDriver(long)
@ stub -arch=win64 WheaReportFatalHwErrorDeviceDriverEx
@ stdcall -arch=win64 WheaReportHwError(ptr)
@ stdcall -arch=win64 WheaReportHwErrorDeviceDriver(long ptr ptr long ptr long str)
@ stub -arch=win64 WheaReportHwErrorDeviceDriverEx
@ stub -arch=win64 WheaRequestDeferredRecovery
@ stdcall -arch=win64 WheaSignalHandlerOverride(long long)
@ stub -arch=win64 WheaTerminateProcess
@ stdcall -arch=win64 WheaUnconfigureErrorSource(long)
@ stdcall -arch=win64 WheaUnregisterErrorSourceOverride(long long)
@ stdcall -arch=arm64 ZwAlertThreadByThreadId(ptr)
@ stdcall ZwAssociateWaitCompletionPacket(ptr ptr ptr ptr ptr long ptr ptr)
@ stdcall ZwCancelWaitCompletionPacket(ptr long)
@ stdcall ZwCommitComplete(ptr ptr)
@ stdcall ZwCommitEnlistment(ptr ptr)
@ stdcall -arch=win64 ZwCommitRegistryTransaction(ptr long)
@ stdcall ZwCommitTransaction(ptr long)
@ stub -arch=win64 ZwCreateCpuPartition
@ stub -arch=win64 ZwCreateCrossVmEvent
@ stdcall ZwCreateEnlistment(ptr long ptr ptr ptr long long ptr)
@ stdcall ZwCreateKeyTransacted(ptr long ptr long ptr long ptr ptr)
@ stub -arch=win64 ZwCreatePartition
@ stub -arch=arm64 ZwCreateProfileEx
@ stdcall -arch=win64 ZwCreateRegistryTransaction(ptr long ptr long)
@ stdcall ZwCreateResourceManager(ptr long ptr ptr ptr long ptr)
@ stub -arch=win64 ZwCreateSectionEx
@ stdcall ZwCreateTransaction(ptr long ptr ptr ptr long long long ptr ptr)
@ stdcall ZwCreateTransactionManager(ptr long ptr ptr long long)
@ stdcall ZwCreateWaitCompletionPacket(ptr long ptr)
@ stdcall -version=0x602+ -arch=win64 ZwCreateWnfStateName(ptr long long long ptr long ptr)
@ stdcall -version=0x602+ -arch=win64 ZwDeleteWnfStateData(ptr ptr)
@ stdcall -version=0x602+ -arch=win64 ZwDeleteWnfStateName(ptr)
@ stdcall ZwEnumerateTransactionObject(ptr long ptr long ptr)
@ stdcall -arch=win64 ZwFlushBuffersFileEx(ptr long ptr long ptr)
@ stub -arch=win64 ZwGetCachedSigningLevel
@ stub -arch=win64 ZwGetNextProcess
@ stdcall -version=0x600+ ZwGetNextThread(ptr ptr long long long ptr)
@ stdcall ZwGetNotificationResourceManager(ptr ptr long ptr ptr long ptr)
@ stdcall ZwManagePartition(ptr ptr long ptr long)
@ stdcall -arch=win64 ZwMapViewOfSectionEx(ptr ptr ptr ptr ptr long long ptr long)
@ stdcall -arch=win64 ZwNotifyChangeDirectoryFileEx(ptr ptr ptr ptr ptr ptr long long long long)
@ stub -arch=win64 ZwNotifyChangeSession
@ stub -arch=win64 ZwOpenCpuPartition
@ stdcall ZwOpenEnlistment(ptr long ptr ptr ptr)
@ stdcall -version=0x601+ ZwOpenKeyEx(ptr long ptr long)
@ stdcall ZwOpenKeyTransacted(ptr long ptr ptr)
@ stdcall ZwOpenKeyTransactedEx(ptr long ptr long ptr)
@ stdcall ZwOpenPartition(ptr long ptr)
@ stub -arch=win64 ZwOpenRegistryTransaction
@ stdcall ZwOpenResourceManager(ptr long ptr ptr ptr)
@ stub -arch=win64 ZwOpenSession
@ stdcall ZwOpenTransaction(ptr long ptr ptr ptr)
@ stdcall ZwOpenTransactionManager(ptr long ptr ptr ptr long)
@ stdcall ZwPrePrepareComplete(ptr ptr)
@ stdcall ZwPrePrepareEnlistment(ptr ptr)
@ stdcall ZwPrepareComplete(ptr ptr)
@ stdcall ZwPrepareEnlistment(ptr ptr)
@ stdcall ZwPropagationComplete(ptr long long ptr)
@ stdcall ZwPropagationFailed(ptr long long)
@ stdcall -arch=win64 ZwQueryDirectoryFileEx(ptr ptr ptr ptr ptr ptr long long long ptr)
@ stdcall -arch=win64 ZwQueryInformationByName(ptr ptr ptr long long)
@ stub -arch=win64 ZwQueryInformationCpuPartition
@ stdcall ZwQueryInformationEnlistment(ptr long ptr long ptr)
@ stdcall ZwQueryInformationResourceManager(ptr long ptr long ptr)
@ stdcall ZwQueryInformationTransaction(ptr long ptr long ptr)
@ stdcall ZwQueryInformationTransactionManager(ptr long ptr long ptr)
@ stdcall ZwQueryLicenseValue(ptr ptr ptr long ptr)
@ stdcall -arch=win64 ZwQuerySecurityAttributesToken(ptr ptr long ptr long ptr)
@ stub -arch=win64 ZwQuerySecurityPolicy
@ stdcall -version=0x601+ -arch=win64 ZwQuerySystemInformationEx(long ptr long ptr long ptr)
@ stdcall -version=0x602+ -arch=win64 ZwQueryWnfStateData(ptr ptr ptr ptr ptr ptr)
@ stdcall -version=0x602+ -arch=win64 ZwQueryWnfStateNameInformation(ptr long ptr ptr long)
@ stdcall ZwReadOnlyEnlistment(ptr ptr)
@ stdcall ZwRecoverEnlistment(ptr ptr)
@ stdcall ZwRecoverResourceManager(ptr)
@ stdcall ZwRecoverTransactionManager(ptr)
@ stdcall ZwRollbackComplete(ptr ptr)
@ stdcall ZwRollbackEnlistment(ptr ptr)
@ stub -arch=win64 ZwRollbackRegistryTransaction
@ stdcall ZwRollbackTransaction(ptr long)
@ stub -arch=win64 ZwSetCachedSigningLevel
@ stub -arch=win64 ZwSetInformationCpuPartition
@ stdcall ZwSetInformationEnlistment(ptr long ptr long)
@ stdcall ZwSetInformationResourceManager(ptr long ptr long)
@ stdcall ZwSetInformationTransaction(ptr long ptr long)
@ stdcall -arch=win64 ZwSetInformationVirtualMemory()
@ stdcall ZwSetTimerEx(ptr long ptr long)
@ stdcall ZwTraceControl(long ptr long ptr long ptr)
@ stdcall -version=0x602+ -arch=win64 ZwUpdateWnfStateData(ptr ptr long ptr ptr long long)
@ stdcall -arch=arm64 ZwWaitForAlertByThreadId(ptr ptr)
@ stub -arch=win64 _makepath_s
@ cdecl _snprintf_s()
@ stub -arch=win64 _snscanf_s
@ cdecl _snwprintf_s()
@ cdecl _snwscanf_s()
@ stub -arch=win64 _splitpath_s
@ stub -arch=win64 _strnset_s
@ stub -arch=win64 _strset_s
@ stub -arch=win64 _strtoui64
@ stub -arch=win64 _ultoa_s
@ cdecl _ultow_s()
@ cdecl _vsnprintf_s()
@ cdecl _vsnwprintf_s()
@ cdecl _wcslwr_s()
@ cdecl _wcsnset_s()
@ stub -arch=win64 _wcsset_s
@ stub -arch=win64 _wmakepath_s
@ cdecl _wsplitpath_s()
@ cdecl bsearch_s()
@ cdecl memcpy_s()
@ cdecl memmove_s()
@ stub -arch=win64 qsort_s
@ cdecl sprintf_s()
@ cdecl sscanf_s()
@ cdecl strcat_s()
@ cdecl strcpy_s()
@ cdecl strncat_s()
@ cdecl strncpy_s()
@ cdecl strtok_s(str str ptr)
@ cdecl swprintf_s()
@ cdecl swscanf_s()
@ cdecl vsprintf_s()
@ cdecl vswprintf_s()
@ extern -arch=win64 IoRingObjectType
@ stdcall -arch=x86_64 CcRegisterExternalCacheEx(ptr ptr ptr)
@ stdcall -arch=x86_64 CcUnregisterExternalCacheEx(ptr)
@ stdcall -arch=x86_64 CcUpdateExternalCacheInfoEx(ptr ptr)
@ stub -arch=win64 ClipInitHandles
@ stub -arch=win64 ExAllocateTimerInternal
@ stub -arch=win64 ExAllocateTimerInternal2
@ stub -arch=win64 ExQueryLicenseValueInternal
@ stub -arch=win64 ExQueueWorkItemEx
@ stub -arch=win64 ExUpdateOsPfnInRegistry
@ stub -arch=win64 ExpEtwTraceLicensingCacheChange
@ stub -arch=win64 ExpGetKernelDataProtection
@ stub -arch=win64 ExpSetKernelDataProtection
@ stub -arch=win64 KeExpandKernelStackAndCalloutInternal
@ stub -arch=win64 KeYieldExecution
@ stub -arch=win64 MmGetNumberOfPhysicalPages
@ stub -arch=win64 NtCreateIoRing
@ stub -arch=win64 NtQueryIoRingCapabilities
@ stub -arch=win64 NtSetInformationIoRing
@ stub -arch=win64 NtSubmitIoRing
@ stub -arch=win64 PnpFreeSystemPdoList
@ stub -arch=win64 PnpGetDeviceInstancePropertyData
@ stub -arch=win64 PnpGetDeviceInstanceRegistryValue
@ stub -arch=win64 PnpGetSystemPdoList
@ stub -arch=win64 PsCaptureUserProcessParameters
@ stub -arch=win64 RtlGetHostNtSystemRoot
@ stub -arch=win64 RtlIsFeatureEnabledForEnterprise
@ stub -arch=win64 SeCodeIntegrityGetBuildExpiryTime
@ stub -arch=win64 VslCapturePgoData
@ stub -arch=win64 VslTestRoutine
@ stub -arch=win64 ZwCreateIoRing
@ stub -arch=win64 ZwQueryIoRingCapabilities
@ stub -arch=win64 ZwSetInformationIoRing
@ stub -arch=win64 ZwSubmitIoRing
@ stub -arch=x86_64 CsanRead16NoCheck
@ stub -arch=x86_64 CsanRead64NoCheck
@ stub -arch=x86_64 CsanRead8NoCheck
@ stub -arch=x86_64 CsanReadNoCheck
@ stub -arch=x86_64 CsanWrite16NoCheck
@ stub -arch=x86_64 CsanWrite64NoCheck
@ stub -arch=x86_64 CsanWrite8NoCheck
@ stub -arch=x86_64 CsanWriteNoCheck
@ stdcall -arch=x86_64 ExInitializeDeviceAts(ptr long)
@ stub -arch=x86_64 HvlLpReadMultipleMsr
@ stub -arch=x86_64 HvlLpWriteMultipleMsr
@ stub -arch=x86_64 HvlPerformEndOfInterrupt
@ stub -arch=x86_64 IoLoadCrashDumpDriver
@ stub -arch=x86_64 KasanMarkAddressInvalid
@ stub -arch=x86_64 KasanMarkAddressRedZone
@ stub -arch=x86_64 KasanMarkAddressValid
@ stub -arch=x86_64 KasanTrackAddress
@ stub -arch=x86_64 KasanValidateAddress
@ stub -arch=x86_64 KeConnectInterruptForHal
@ stdcall -arch=x86_64 KeDeregisterBoundCallback(ptr)
@ stub -arch=x86_64 KeFlushCurrentTbImmediately
@ stub -arch=x86_64 KeGetXSaveFeatureFlags
@ stdcall -arch=x86_64 KeRegisterBoundCallback(ptr)
@ stub -arch=x86_64 WheaIsAltContextAllocPossible
@ stdcall -arch=x86_64 WheaRegisterInUsePageOfflineNotification(ptr ptr)
@ stdcall -arch=x86_64 WheaUnregisterInUsePageOfflineNotification(ptr)
@ stub -arch=x86_64 __asan_alloca_poison
@ stub -arch=x86_64 __asan_allocas_unpoison
@ stub -arch=x86_64 __asan_load1
@ stub -arch=x86_64 __asan_load16
@ stub -arch=x86_64 __asan_load16_volatile
@ stub -arch=x86_64 __asan_load1_volatile
@ stub -arch=x86_64 __asan_load2
@ stub -arch=x86_64 __asan_load2_volatile
@ stub -arch=x86_64 __asan_load4
@ stub -arch=x86_64 __asan_load4_volatile
@ stub -arch=x86_64 __asan_load8
@ stub -arch=x86_64 __asan_load8_volatile
@ stub -arch=x86_64 __asan_loadN
@ stub -arch=x86_64 __asan_loadN_volatile
@ stub -arch=x86_64 __asan_memcpy
@ stub -arch=x86_64 __asan_memmove
@ stub -arch=x86_64 __asan_memset
@ stub -arch=x86_64 __asan_report_load1
@ stub -arch=x86_64 __asan_report_load16
@ stub -arch=x86_64 __asan_report_load2
@ stub -arch=x86_64 __asan_report_load4
@ stub -arch=x86_64 __asan_report_load8
@ stub -arch=x86_64 __asan_report_loadN
@ stub -arch=x86_64 __asan_report_store1
@ stub -arch=x86_64 __asan_report_store16
@ stub -arch=x86_64 __asan_report_store2
@ stub -arch=x86_64 __asan_report_store4
@ stub -arch=x86_64 __asan_report_store8
@ stub -arch=x86_64 __asan_report_storeN
@ stub -arch=x86_64 __asan_set_shadow_00
@ stub -arch=x86_64 __asan_set_shadow_f8
@ stub -arch=x86_64 __asan_store1
@ stub -arch=x86_64 __asan_store16
@ stub -arch=x86_64 __asan_store16_volatile
@ stub -arch=x86_64 __asan_store1_volatile
@ stub -arch=x86_64 __asan_store2
@ stub -arch=x86_64 __asan_store2_volatile
@ stub -arch=x86_64 __asan_store4
@ stub -arch=x86_64 __asan_store4_volatile
@ stub -arch=x86_64 __asan_store8
@ stub -arch=x86_64 __asan_store8_volatile
@ stub -arch=x86_64 __asan_storeN
@ stub -arch=x86_64 __asan_storeN_volatile
@ stub -arch=x86_64 __asan_wrap_memchr
@ stub -arch=x86_64 __asan_wrap_memcmp
@ stub -arch=x86_64 __asan_wrap_strcat
@ stub -arch=x86_64 __asan_wrap_strcmp
@ stub -arch=x86_64 __asan_wrap_strcpy
@ stub -arch=x86_64 __asan_wrap_strlen
@ stub -arch=x86_64 __asan_wrap_strncmp
@ stub -arch=x86_64 __asan_wrap_strncpy
@ stub -arch=x86_64 __asan_wrap_wcslen
@ stub -arch=x86_64 __misaligned_access
@ cdecl -arch=x86_64 sqrtf()
@ stdcall -arch=win64 ZwCreateUserProcess(ptr ptr long long ptr ptr long long ptr ptr ptr)
@ stdcall -arch=win64 ZwPlugPlayControl(long ptr long)

# ARM: the HAL lives in the kernel; hal.dll forwards these exports here.
@ fastcall -arch=arm ExAcquireFastMutex(ptr)
@ fastcall -arch=arm ExReleaseFastMutex(ptr)
@ fastcall -arch=arm ExTryToAcquireFastMutex(ptr)
@ stdcall -arch=arm,arm64 HalAcquireDisplayOwnership(ptr)
@ stdcall -arch=arm,arm64 HalAdjustResourceList(ptr)
@ stdcall -arch=arm,arm64 HalAllProcessorsStarted()
@ stdcall -arch=arm,arm64 HalAllocateAdapterChannel(ptr ptr long ptr)
@ stdcall -arch=arm,arm64 HalAllocateCommonBuffer(ptr long ptr long)
@ stdcall -arch=arm,arm64 HalAllocateCrashDumpRegisters(ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalAllocateHardwareCounters(ptr long ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalFreeHardwareCounters(ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalEnumerateEnvironmentVariablesEx(long ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalSetEnvironmentVariableEx(ptr ptr ptr long long)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalQueryEnvironmentVariableInfoEx(long ptr ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalBugCheckSystem(ptr ptr)
@ stdcall -arch=arm,arm64 HalAssignSlotResources(ptr ptr ptr ptr long long long ptr)
@ stdcall -arch=arm,arm64 HalBeginSystemInterrupt(long long ptr)
@ stdcall -arch=arm,arm64 HalCalibratePerformanceCounter(ptr long long)
@ fastcall -arch=arm,arm64 HalClearSoftwareInterrupt(long)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalDisableInterrupt(ptr)
@ stdcall -arch=arm,arm64 HalDisableSystemInterrupt(long long)
@ stdcall -arch=arm,arm64 HalDisplayString(str)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalEnableInterrupt(ptr)
@ stdcall -arch=arm,arm64 HalEnableSystemInterrupt(long long long)
@ stdcall -arch=arm,arm64 HalEndSystemInterrupt(long long)
@ stdcall -arch=arm,arm64 HalFlushCommonBuffer(long long long long long)
@ stdcall -arch=arm,arm64 HalFreeCommonBuffer(ptr long long long ptr long)
@ stdcall -arch=arm,arm64 HalGetAdapter(ptr ptr)
@ stdcall -arch=arm,arm64 HalGetBusData(long long long ptr long)
@ stdcall -arch=arm,arm64 HalGetBusDataByOffset(long long long ptr long long)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetEnvironmentVariableEx(ptr ptr ptr ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetInterruptTargetInformation(ptr)
@ stdcall -arch=arm,arm64 HalGetEnvironmentVariable(str long str)
@ fastcall -arch=arm,arm64 HalGetInterruptSource()
@ stdcall -arch=arm,arm64 HalGetInterruptVector(long long long long ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetVectorInput(long ptr ptr ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetMemoryCachingRequirements(int64 long ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetMessageRoutingInfo(ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalGetProcessorIdByNtNumber(long ptr)
@ stdcall -arch=arm,arm64 HalInitSystem(long ptr)
@ stdcall -arch=arm,arm64 HalInitializeProcessor(long ptr)
@ stdcall -arch=arm,arm64 HalMakeBeep(long)
@ stdcall -arch=arm,arm64 HalProcessorIdle()
@ stdcall -arch=arm,arm64 HalQueryDisplayParameters(ptr ptr ptr ptr)
@ stdcall -arch=arm,arm64 HalQueryRealTimeClock(ptr)
@ stdcall -arch=arm,arm64 HalReadDmaCounter(ptr)
@ stdcall -arch=arm,arm64 HalReportResourceUsage()
@ fastcall -arch=arm,arm64 HalRequestSoftwareInterrupt(long)
@ stdcall -arch=arm,arm64 HalReturnToFirmware(long)
@ stdcall -arch=arm,arm64 HalSetBusData(long long long ptr long)
@ stdcall -arch=arm,arm64 HalSetBusDataByOffset(long long long ptr long long)
@ stdcall -arch=arm,arm64 HalSetDisplayParameters(long long)
@ stdcall -arch=arm,arm64 HalSetEnvironmentVariable(str str)
@ stdcall -arch=arm,arm64 HalSetProfileInterval(long)
@ stdcall -arch=arm,arm64 HalSetRealTimeClock(ptr)
@ stdcall -arch=arm,arm64 HalSetTimeIncrement(long)
@ stdcall -arch=arm,arm64 HalStartNextProcessor(ptr ptr)
@ stdcall -arch=arm,arm64 HalStartProfileInterrupt(long)
@ stdcall -arch=arm,arm64 HalStopProfileInterrupt(long)
@ fastcall -arch=arm,arm64 HalSweepIcache()
@ fastcall -arch=arm,arm64 HalSweepDcache()
@ fastcall -arch=arm,arm64 HalSystemVectorDispatchEntry(long long long)
@ stdcall -arch=arm,arm64 HalTranslateBusAddress(long long long long ptr ptr)
@ stdcall -arch=arm,arm64 -version=0x0601+ HalConvertDeviceIdtToIrql(long)
@ stdcall -arch=arm,arm64 HalpConfigurePciRootBridge(ptr)
@ stdcall -arch=arm,arm64 HalpAcpiQueryFaults(ptr long ptr)
@ stdcall -arch=arm,arm64 HalpRegisterPciRouteQuery(ptr)
@ stdcall -arch=arm,arm64 HalpSetPciRoutingMap(ptr long)
@ stdcall -arch=arm,arm64 HalpRecordPciMaxGsi(ptr)
@ stdcall -arch=arm,arm64 HalpGetMessageRoutingInfo(ptr)
@ stdcall -arch=arm,arm64 IoFlushAdapterBuffers(ptr ptr ptr ptr long long)
@ stdcall -arch=arm,arm64 IoFreeAdapterChannel(ptr)
@ stdcall -arch=arm,arm64 IoFreeMapRegisters(ptr ptr long)
@ stdcall -arch=arm,arm64 IoMapTransfer(ptr ptr ptr ptr ptr long)
@ fastcall -arch=arm KeAcquireInStackQueuedSpinLock(ptr ptr)
@ fastcall -arch=arm KeAcquireInStackQueuedSpinLockRaiseToSynch(ptr ptr)
@ fastcall -arch=arm KeAcquireQueuedSpinLock(ptr)
@ fastcall -arch=arm KeAcquireQueuedSpinLockRaiseToSynch(ptr)
@ stdcall -arch=arm KeAcquireSpinLock(ptr ptr)
@ fastcall -arch=arm KeAcquireSpinLockRaiseToSynch(ptr)
@ stdcall -arch=arm,arm64 KeFlushWriteBuffer()
@ stdcall -arch=arm KeGetCurrentIrql()
@ stdcall -arch=arm KeLowerIrql(long)
@ stdcall -arch=arm,arm64 KeQueryPerformanceCounter(ptr)
@ stdcall -arch=arm KeRaiseIrql(long ptr)
@ stdcall -arch=arm KeRaiseIrqlToDpcLevel()
@ stdcall -arch=arm KeRaiseIrqlToSynchLevel()
@ fastcall -arch=arm KeReleaseInStackQueuedSpinLock(ptr)
@ fastcall -arch=arm KeReleaseQueuedSpinLock(ptr long)
@ stdcall -arch=arm KeReleaseSpinLock(ptr long)
@ stdcall -arch=arm,arm64 KeStallExecutionProcessor(long)
@ fastcall -arch=arm KeTryToAcquireQueuedSpinLock(long ptr)
@ fastcall -arch=arm KeTryToAcquireQueuedSpinLockRaiseToSynch(long ptr)
@ fastcall -arch=arm KfAcquireSpinLock(ptr)
@ fastcall -arch=arm KfLowerIrql(long)
@ fastcall -arch=arm KfRaiseIrql(long)
@ fastcall -arch=arm KfReleaseSpinLock(ptr long)
@ stdcall -arch=arm,arm64 READ_PORT_BUFFER_UCHAR(ptr ptr long)
@ stdcall -arch=arm,arm64 READ_PORT_BUFFER_ULONG(ptr ptr long)
@ stdcall -arch=arm,arm64 READ_PORT_BUFFER_USHORT(ptr ptr long)
@ stdcall -arch=arm,arm64 READ_PORT_UCHAR(ptr)
@ stdcall -arch=arm,arm64 READ_PORT_ULONG(ptr)
@ stdcall -arch=arm,arm64 READ_PORT_USHORT(ptr)
@ stdcall -arch=arm,arm64 WRITE_PORT_BUFFER_UCHAR(ptr ptr long)
@ stdcall -arch=arm,arm64 WRITE_PORT_BUFFER_ULONG(ptr ptr long)
@ stdcall -arch=arm,arm64 WRITE_PORT_BUFFER_USHORT(ptr ptr long)
@ stdcall -arch=arm,arm64 WRITE_PORT_UCHAR(ptr long)
@ stdcall -arch=arm,arm64 WRITE_PORT_ULONG(ptr long)
@ stdcall -arch=arm,arm64 WRITE_PORT_USHORT(ptr long)
@ stdcall -arch=arm,arm64 HalGetPciConfigDataByOffset(long long long ptr long long)
@ stdcall -arch=arm,arm64 HalFreeMsiMessageAddressEx(long)
@ stdcall -arch=arm,arm64 HalGetMsiMessageAddressEx(long int64 int64 long long ptr ptr ptr)
@ stdcall -arch=arm,arm64 HalQueryPciBusRange(ptr ptr)
@ stdcall -arch=arm,arm64 HalQueryPciMsiSupport(long long ptr ptr ptr ptr ptr)
@ stdcall -arch=arm,arm64 HalQueryPciRoutedInterrupt(long long long long long ptr)
@ stdcall -arch=arm,arm64 HalRequestDebugWakeIpi(long)
@ stdcall -arch=arm,arm64 HalArm64DbgGicState(long ptr ptr ptr ptr)
@ stdcall -arch=arm,arm64 HalArm64DbgPendInterrupt(long)
@ stdcall -arch=arm,arm64 HalArm64ProfileSample(long)
@ stdcall -arch=arm,arm64 HalArm64ConnectInterrupt(long)
@ stdcall -arch=arm,arm64 HalArm64TranslateDeviceTreeInterrupt(ptr long ptr long ptr ptr)
@ stdcall -arch=arm,arm64 HalArm64DisconnectInterrupt(long)
@ stdcall -arch=arm,arm64 HalRequestIpi(long ptr)
@ stdcall -arch=arm,arm64 HalSendSoftwareInterrupt(int64 long)
@ stdcall -arch=arm,arm64 HalSetPciConfigDataByOffset(long long long ptr long long)
@ stdcall -arch=arm,arm64 HalpConfigureDmaAdapter(ptr ptr long)
@ stdcall -arch=arm,arm64 HalpSetDmaAdapterCoherency(ptr long)
@ stdcall -arch=arm,arm64 HalpKdReadPciConfig(long long ptr long long)
@ stdcall -arch=arm,arm64 HalpGetInterruptTargetInformation(ptr)
@ fastcall -arch=arm,arm64 HalSetGicPriorityMask(long)
@ fastcall -arch=arm,arm64 HalGetGicPriorityMask()
@ stdcall -arch=arm,arm64 HalPerformEndOfInterrupt()
@ stdcall -arch=arm,arm64 HalDmaAllocateCrashDumpRegistersEx(ptr long long ptr ptr)
@ stdcall -arch=arm,arm64 HalDmaFreeCrashDumpRegistersEx(ptr long)
@ stdcall -arch=arm,arm64 HalEnumerateProcessors(ptr ptr)
@ stdcall -arch=arm,arm64 HalQueryMaximumProcessorCount()
@ stdcall -arch=arm,arm64 HalRegisterDynamicProcessor(ptr ptr)
@ stdcall -arch=arm,arm64 HalStartDynamicProcessor(ptr ptr)
@ stdcall -arch=arm,arm64 HalIsHyperThreadingEnabled()
@ stdcall -arch=arm,arm64 HalBeginSystemInterruptUnspecified(long ptr)
@ stdcall -arch=arm,arm64 HalRequestClockInterrupt(long)
@ stdcall -arch=arm,arm64 HalRequestDeferredRecoveryServiceInterrupt()
@ stdcall -arch=arm,arm64 HalRequestIpiSpecifyVector(long ptr long)
@ stdcall -arch=arm,arm64 HalSetMpam0(int64)
@ stdcall -arch=arm,arm64 HalAcpiGetTableEx(ptr long)
@ stdcall -arch=arm,arm64 HalInitializeOnResume(ptr)
@ stdcall -arch=arm,arm64 HalRegisterErrataCallbacks(ptr)
@ stdcall -arch=arm,arm64 HalWheaHandleSea(ptr)
@ stdcall -arch=arm,arm64 HalWheaHandleSei(ptr)
@ stdcall -arch=arm,arm64 HalWheaUpdateCmciPolicy(ptr)
