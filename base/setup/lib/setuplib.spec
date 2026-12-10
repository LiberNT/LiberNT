
;; fileqsup and infsupp function pointers to be initialized by the user of this library
;;@ extern SpFileExports
;;@ extern SpInfExports

;; infsupp
@ cdecl INF_GetDataField(ptr long ptr)  ## -private

;; filesup
@ cdecl ConcatPathsV(ptr long long ptr)
@ cdecl CombinePathsV(ptr long long ptr)
@ varargs ConcatPaths(ptr long long)
@ varargs CombinePaths(ptr long long)
@ cdecl SetupCopyFile(wstr wstr long)
@ cdecl SetupDeleteFile(wstr long)
@ cdecl SetupMoveFile(wstr wstr long)

;; genlist
@ stdcall CreateGenericList()
@ stdcall DestroyGenericList(ptr long)
@ stdcall GetCurrentListEntry(ptr)
@ stdcall GetFirstListEntry(ptr)
@ stdcall GetNextListEntry(ptr)
@ stdcall GetListEntryData(ptr)
@ stdcall GetNumberOfListEntries(ptr)
@ stdcall SetCurrentListEntry(ptr ptr)

;; partlist
@ stdcall CreatePartitionList()
@ stdcall IsUefiFirmware()
@ stdcall CreatePartition(ptr ptr int64 ptr)
@ stdcall CreateGptSystemPartitions(ptr ptr ptr ptr)
@ stdcall GptDiskNeedsSystemPartitions(ptr)
@ stdcall MbrDiskNeedsEfiPartition(ptr)
@ stdcall CreateMbrEfiPartition(ptr ptr ptr)
@ stdcall DeletePartition(ptr ptr ptr)
@ stdcall EraseDisk(ptr ptr ptr)
@ stdcall DestroyPartitionList(ptr)
@ stdcall GetNextPartition(ptr ptr)
@ stdcall GetPrevPartition(ptr ptr)
@ stdcall GetAdjUnpartitionedEntry(ptr long)
@ stdcall PartitionCreateChecks(ptr int64 ptr)
@ cdecl -ret64 RoundingDivide(int64 int64)
;;;;
@ cdecl IsPartitionActive(ptr)          ## -private
@ cdecl SelectPartition(ptr long long)

;; partinfo
@ stdcall LookupPartitionTypeString(long ptr)

;; settings
@ cdecl CreateComputerTypeList(ptr)
@ cdecl CreateDisplayDriverList(ptr)
@ cdecl CreateKeyboardDriverList(ptr)
@ cdecl CreateKeyboardLayoutList(ptr wstr ptr)
@ cdecl CreateLanguageList(ptr ptr)
@ cdecl GetDefaultLanguageIndex()

;; mui
@ cdecl MUIDefaultKeyboardLayout(wstr)
@ cdecl MUIGetOEMCodePage(wstr)         ## -private

;; setuplib
@ stdcall CheckUnattendedSetup(ptr)
@ stdcall FinishSetup(ptr)
@ stdcall IsValidInstallDirectory(wstr)
@ stdcall InitDestinationPaths(ptr wstr ptr)
@ stdcall InitializeSetup(ptr ptr ptr ptr)
@ stdcall InitSystemPartition(ptr ptr ptr ptr ptr)
@ stdcall UpdateRegistry(ptr long ptr long wstr ptr)
@ stdcall MountTargetRegistry(ptr)
@ stdcall UnmountTargetRegistry()

;; fsutil
@ stdcall FsVolCommitOpsQueue(ptr ptr ptr ptr ptr)
@ stdcall GetRegisteredFileSystems(long ptr)

;; install
@ stdcall PrepareFileCopy(ptr ptr)
@ stdcall PrepareUpgradeFileCopy(ptr ptr)
@ stdcall EnumerateUpgradeTargets(ptr ptr ptr)
@ stdcall DoFileCopy(ptr ptr ptr)

;; bootsup
@ stdcall InstallBootManagerAndBootEntries(long ptr ptr ptr ptr)
@ stdcall RemoveHostSetupBoot(ptr)
