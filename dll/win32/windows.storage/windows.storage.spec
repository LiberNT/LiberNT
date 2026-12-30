2 stdcall SHChangeNotifyRegister(long long long long long ptr)
4 stdcall SHChangeNotifyDeregister(long)
5 stub CreateStorageItemFromPath_FullTrustCaller
6 stub CreateStorageItemFromPath_FullTrustCaller_ForPackage
7 stub GatherProviderSettings
8 stub GetUserChoiceForUrl
9 stub PathContainedByManifestedKnownFolder_FullTrustCaller_ForPackage
10 stub RegisterChangeNotifications
11 stub UnregisterChangeNotifications
27 stdcall ILSaveToStream(ptr ptr)
28 stdcall SHILCreateFromPath(ptr ptr ptr) SHILCreateFromPathAW
42 stdcall IsLFNDriveW(wstr)
68 stdcall SHGetSetSettings(ptr long long)
74 stdcall SHCreateStdEnumFmtEtc(long ptr ptr)
75 stdcall PathYetAnotherMakeUniqueName(ptr wstr wstr wstr)
77 stub @
90 stdcall SHFindFiles(ptr ptr)
95 stub @
100 stdcall SHRestricted(long)
147 stdcall SHCLSIDFromString(ptr ptr)
172 stub @
243 stub @
244 stub @
245 stub SHTestTokenMembership
264 stub @
644 stdcall SHChangeNotification_Lock(long long ptr ptr)
645 stdcall SHChangeNotification_Unlock(long)
660 stub @
680 stdcall IsUserAnAdmin()
740 stub @
750 stub @
761 stub @
764 stub @
765 stub @
781 stub @
788 stub @
789 stub @
791 stub @
814 stub @
815 stub @
816 stub @
817 stub @
818 stub @
819 stub @
823 stub @
824 stub @
825 stub @
830 stub @
844 stub @
845 stub @
846 stdcall ILLoadFromStreamEx(ptr ptr)
847 stub @
849 stub @
850 stub @
851 stub @
862 stub @
866 stub @
873 stub @
880 stub @
887 stub @
897 stub @
898 stub @
910 stub @
911 stub @
913 stub @
914 stub @
915 stub @
916 stub @
923 stub @
925 stub CreateStorageItemFromShellItem_FullTrustCaller_ForPackage
928 stub @
938 stub GetCachedFileUpdateInformation
942 stub CreateStorageItemFromShellItem
943 stub CreateExtrinsicPropertyStore
945 stub GetInfoForFileInUse
946 stub SHChangeNotifySuspendResume
947 stub CreateStorageProviderPropertyStore
1001 stub @
1002 stub @
1003 stub @
2000 stub @
2001 stub @
2002 stub @
2003 stub @
2004 stub @
2005 stub @
2006 stub @
2007 stub @
2008 stub @
2009 stub @

@ stub ApplyProviderSettings
@ stdcall AssocCreateForClasses(ptr long ptr ptr)
@ stdcall AssocGetDetailsOfPropKey(ptr ptr ptr ptr ptr)
@ stub AssocShouldProcessUseAppToAppLaunching
@ stub BrokerAppSiloShellItemsForApplicationUserModelId
@ stub BrokerAppSiloShellItemsForPackageFamilyName
@ stub CCachedShellItem_CreateInstance
@ stub CCollectionFactory_CreateInstance
@ stub CDesktopFolder_CreateInstanceWithBindContext
@ stub CFSFolder_AdjustForSlowColumn
@ stub CFSFolder_CreateFolder
@ stub CFSFolder_IsCommonItem
@ stub CFileOperationRecorder_CreateInstance
@ stub CFreeThreadedItemContainer_CreateInstance
@ cdecl CMruLongList_CreateInstance(ptr ptr ptr)
@ stub CPrivateProfileCache_Save
@ stub CRegFolder_CreateAndInit
@ cdecl CRegFolder_CreateInstance(ptr ptr ptr ptr)
@ stub CShellItemArrayAsCollection_CreateInstance
@ stub CShellItemArrayAsVirtualizedObjectArray_CreateInstance
@ stub CShellItemArrayWithCommonParent_CreateInstance
@ stub CShellItemArray_CreateInstance
@ stub CShellItem_CreateInstance
@ stub CStorageItem_GetValidatedStorageItemObject
@ stub CTaskAddDoc_Create
@ stub CViewSettings_CreateInstance
@ stub CheckSmartScreenWithAltFile
@ stub CopyDefaultLibrariesFromGroupPolicy
@ stub CreateItemArrayFromItemStore
@ stub CreateItemArrayFromObjectArray
@ stub CreateLocalizationDesktopIni
@ stub CreateSortColumnArray
@ stub CreateStorageItemFromPath_PartialTrustCaller
@ stub CreateVolatilePropertyStore
@ stub CustomStatePropertyDescription_CreateWithItemPropertyStore
@ stub CustomStatePropertyDescription_CreateWithStateIdentifier
@ stub DataAccessCaches_InvalidateForLibrary
@ stub DeserializeTextToLink
@ stub DetermineFolderDestinationParentAppID
@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetActivationFactory(ptr ptr)
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall -private DllMain(long long ptr)
@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
@ stdcall DragQueryFileW(long long ptr long)
@ stub EnumShellItemsFromEnumFullIdList
@ stub GetCommandProviderForFolderType
@ stub GetFileUndoText
@ stub GetFindDataForPath
@ stub GetFindDataFromFileInformationByHandle
@ stub GetRegDataDrivenCommand
@ stub GetRegDataDrivenCommandWithAssociation
@ stub GetSelectionStateFromItemArray
@ stub GetSystemPersistedStorageItemList
@ stub GetSystemPersistedStorageItemListForUser
@ stub GetThreadFlags
@ stub Global_WindowsStorage_MaxIcons
@ stub Global_WindowsStorage_Untyped_FileClassSRWLock
@ stub Global_WindowsStorage_Untyped_MountPoint
@ stub Global_WindowsStorage_Untyped_pFileClassCacheTable
@ stub Global_WindowsStorage_Untyped_pFileHanderMap
@ stub Global_WindowsStorage_Untyped_rgshil
@ stub Global_WindowsStorage_afNotRedirected
@ stub Global_WindowsStorage_ccIcon
@ stub Global_WindowsStorage_csIconCache
@ stub Global_WindowsStorage_csSCN
@ stub Global_WindowsStorage_dwThreadBindCtx
@ stub Global_WindowsStorage_dwThreadInitializing
@ stub Global_WindowsStorage_esServerMode
@ stub Global_WindowsStorage_fEndInitialized
@ stub Global_WindowsStorage_fIconCacheHasBeenSuccessfullyCreated
@ stub Global_WindowsStorage_fIconCacheIsValid
@ stub Global_WindowsStorage_fNeedsInitBroadcast
@ stub Global_WindowsStorage_hwndSCN
@ stub Global_WindowsStorage_iLastSysIcon
@ stub Global_WindowsStorage_iLastSystemColorDepth
@ stub Global_WindowsStorage_iUseLinkPrefix
@ stub Global_WindowsStorage_lProcessClassCount
@ stub Global_WindowsStorage_lrFlags
@ stub Global_WindowsStorage_nImageManagerVersion
@ stub Global_WindowsStorage_tlsChangeClientProxy
@ stub Global_WindowsStorage_tlsIconCache
@ stub Global_WindowsStorage_tlsThreadFlags
@ stub Global_WindowsStorage_ulNextID
@ stub GrantPathAccess_FullTrustCaller_ForPackage
@ stub GrantWorkingDirectoryAccess_FullTrustCaller_ForPackage
@ cdecl HCR_GetClassNameA(ptr ptr long)
@ cdecl HCR_GetDefaultVerbW(ptr wstr ptr long)
@ cdecl HCR_GetExecuteCommandW(ptr wstr wstr ptr long)
@ cdecl HCR_GetIconW(wstr ptr wstr long ptr)
@ cdecl HCR_GetProgIdKeyOfExtension(wstr ptr long)
@ cdecl HCR_GetUserChoiceProgIdW(wstr ptr long)
@ cdecl HCR_GetUrlUserChoiceProgIdW(wstr ptr long)
@ cdecl HCR_MapTypeToValueW(wstr ptr long long)
@ cdecl HLM_GetIconW(long ptr long ptr)
@ stub HideExtension
@ stdcall ILAppendID(ptr ptr long)
@ stdcall ILClone(ptr)
@ stdcall ILCloneFirst(ptr)
@ stdcall ILCombine(ptr ptr)
@ stdcall ILCreateFromPathA(str)
@ stdcall ILCreateFromPathAW(ptr)
@ stdcall ILCreateFromPathW(wstr)
@ stdcall ILFindChild(ptr ptr)
@ stdcall ILFindLastID(ptr)
@ stdcall ILFree(ptr)
@ stdcall ILGetDisplayName(ptr ptr)
@ stdcall ILGetDisplayNameEx(ptr ptr ptr long)
@ cdecl ILGetDisplayNameExW(ptr ptr ptr long)
@ stdcall ILGetNext(ptr)
@ stdcall ILGetSize(ptr)
@ stdcall ILGlobalClone(ptr)
@ stdcall ILGlobalFree(ptr)
@ stdcall ILIsEqual(ptr ptr)
@ stdcall ILIsParent(ptr ptr long)
@ stdcall ILLoadFromStream(ptr ptr)
@ stdcall ILRemoveLastID(ptr)
@ stdcall IShellLink_ConstructFromPath(ptr ptr ptr)
@ stdcall IsLFNDriveA(str)
@ stdcall IsLFNDriveAW(ptr)
@ stub IsLibraryCreatedByPolicy
@ stub IsLibraryPolicyEnabled
@ stub IsNameListedUnderKey
@ stdcall KnownFolderManager_Constructor(ptr ptr ptr)
@ stub NeverProvidedByJunction
@ stdcall PathAppendAW(ptr ptr)
@ stdcall PathCleanupSpec(ptr ptr)
@ stdcall PathFileExistsAW(ptr)
@ stdcall PathGetShortPathAW(ptr)
@ stdcall PathIsExe(ptr) PathIsExeAW
@ cdecl PathIsExeW(wstr)
@ stdcall PathIsRootAW(ptr)
@ stdcall PathMakeUniqueName(ptr long ptr ptr ptr) PathMakeUniqueNameAW
@ stdcall PathProcessCommandAW(long long long long)
@ stdcall PathQualifyAW(ptr)
@ stdcall PathRemoveFileSpecAW(ptr)
@ stdcall PathResolveAW(str long long)
@ stdcall PathResolveW(ptr ptr long)
@ stub QueryStorageAccess_FullTrustCaller_ForPackage
@ stub QueryStorageAccess_FullTrustCaller_ForToken
@ stub RebaseOnDriveLetter
@ stub RebaseOnVolumeID
@ stub RegistryVerbs_GetHandlerMultiSelectModel
@ cdecl SH32_InternalRestricted(long)
@ stdcall SHAssocEnumHandlers(wstr long ptr) shell32.SHAssocEnumHandlers
@ stdcall SHAssocEnumHandlersForProtocolByApplication(wstr ptr ptr)
@ stdcall SHBindToFolderIDListParent(ptr ptr ptr ptr ptr)
@ stdcall SHBindToFolderIDListParentEx(ptr ptr ptr ptr ptr ptr)
@ stdcall SHBindToObject(ptr ptr ptr ptr ptr)
@ stdcall SHBindToParent(ptr ptr ptr ptr)
@ stdcall SHChangeNotify(long long ptr ptr)
@ stub SHChangeNotifyRegisterThread
@ stdcall SHCloneSpecialIDList(long long long)
@ stub SHCoCreateInstanceWorker
@ stub SHCreateAssocHandler
@ stdcall SHCreateAssociationRegistration(ptr ptr)
@ stdcall SHCreateDataObject(ptr long ptr ptr ptr ptr)
@ stdcall SHCreateDefaultExtractIcon(ptr ptr)
@ stdcall SHCreateDirectory(long ptr)
@ stdcall SHCreateDirectoryExA(long str ptr)
@ stdcall SHCreateDirectoryExW(long wstr ptr)
@ stdcall SHCreateItemFromIDList(ptr ptr ptr)
@ stdcall SHCreateItemFromParsingName(wstr ptr ptr ptr)
@ stdcall SHCreateItemFromRelativeName(ptr wstr ptr ptr ptr)
@ stdcall SHCreateItemInKnownFolder(ptr long wstr ptr ptr)
@ stdcall SHCreateItemWithParent(ptr ptr ptr ptr ptr)
@ stub SHCreateItemWithParentAndChildId
@ stdcall SHCreateShellItem(ptr ptr ptr ptr)
@ stdcall SHCreateShellItemArray(ptr ptr long ptr ptr)
@ stdcall SHCreateShellItemArrayFromDataObject(ptr ptr ptr)
@ stdcall SHCreateShellItemArrayFromIDLists(long ptr ptr)
@ stdcall SHCreateShellItemArrayFromShellItem(ptr ptr ptr)
@ stub SHCreateShellItemArrayWithFolderParent
@ cdecl SHELL32_AssocGetFSDirectoryDescription(ptr long)
@ cdecl SHELL32_AssocGetFileDescription(wstr ptr long)
@ cdecl SHELL32_CreateSimpleIDListFromPath(wstr long)
@ cdecl SHELL_AddAutomaticDestination(wstr ptr)
@ cdecl SHELL_FS_HideExtension(wstr)
@ cdecl SHELL_FS_ProcessDisplayFilename(ptr long)
@ cdecl SHELL_GetCachedGlobalCounter(ptr ptr)
@ cdecl SHELL_RegisterShellFolders()
@ stdcall SHELL_StrCmpLogical(wstr wstr)
@ stub SHFileOperationWithAdditionalFlags
@ stdcall SHFlushSFCache()
@ stdcall SHGetDataFromIDListA(ptr ptr long ptr long)
@ stdcall SHGetDataFromIDListW(ptr ptr long ptr long)
@ stdcall SHGetDesktopFolder(ptr)
@ stdcall SHGetFileInfoW(wstr long ptr long long)
@ stdcall SHGetFolderLocation(long long long long ptr)
@ stdcall SHGetFolderPathA(long long long long ptr)
@ stdcall SHGetFolderPathAndSubDirA(long long long long str ptr)
@ stdcall SHGetFolderPathAndSubDirW(long long long long wstr ptr)
@ stdcall SHGetFolderPathEx(ptr long ptr ptr long)
@ stdcall SHGetFolderPathW(long long long long ptr)
@ stdcall SHGetIDListFromObject(ptr ptr)
@ stdcall SHGetInstanceExplorer(ptr)
@ stdcall SHGetItemFromDataObject(ptr long ptr ptr)
@ stdcall SHGetItemFromObject(ptr ptr ptr)
@ stdcall SHGetKnownFolderIDList(ptr long ptr ptr)
@ stub SHGetKnownFolderIDList_Internal
@ stdcall SHGetKnownFolderItem(ptr long long ptr ptr)
@ stdcall SHGetKnownFolderPath(ptr long ptr ptr)
@ stdcall SHGetNameFromIDList(ptr long ptr)
@ stdcall SHGetPathCchFromIDListW(ptr ptr long)
@ stdcall SHGetPathFromIDListA(ptr ptr)
@ stdcall SHGetPathFromIDListEx(ptr ptr long long)
@ stdcall SHGetPathFromIDListW(ptr ptr)
@ stdcall SHGetPropertyStoreFromIDList(ptr long ptr ptr)
@ stdcall SHGetPropertyStoreFromParsingName(wstr ptr long ptr ptr)
@ stdcall SHGetSpecialFolderLocation(long long ptr)
@ stdcall SHGetSpecialFolderPathA(long ptr long long)
@ stdcall SHGetSpecialFolderPathW(long ptr long long)
@ stdcall SHGetStockIconInfo(long long ptr)
@ stdcall SHGetTemporaryPropertyForItem(ptr ptr ptr)
@ stdcall SHHandleUpdateImage(ptr)
@ stdcall SHILCreateFromPathW(wstr ptr ptr)
@ stub SHKnownFolderFromCSIDL
@ stub SHKnownFolderToCSIDL
@ stdcall SHLogILFromFSIL(ptr)
@ stdcall SHOpenFolderAndSelectItems(ptr long ptr long)
@ stdcall SHParseDisplayName(wstr ptr ptr long ptr)
@ stdcall SHPathGetExtensionW(wstr long long)
@ stub SHPrepareKnownFoldersCommon
@ stub SHPrepareKnownFoldersUser
@ stub SHResolveLibrary
@ stdcall SHSetFolderPathA(long ptr long str)
@ stdcall SHSetFolderPathW(long ptr long wstr)
@ stdcall SHSetKnownFolderPath(ptr long ptr wstr)
@ stdcall SHSetLocalizedName(wstr wstr long)
@ stdcall SHSetTemporaryPropertyForItem(ptr ptr ptr)
@ stdcall SHSettingsChanged(ptr ptr)
@ stdcall SHSimpleIDListFromPathAW(ptr)
@ stdcall SHSimpleIDListFromPathW(wstr)
@ stub SHSysErrorMessageBox
@ stdcall SHUpdateImageA(str long long long)
@ stdcall SHUpdateImageW(wstr long long long)
@ stub STORAGE_AddItemToRecentDocs
@ stub STORAGE_AddNewFolderToFrequentPlaces
@ stub STORAGE_CEnumFiles_CreateInstance
@ stub STORAGE_CStatusProvider_CreateInstance
@ stub STORAGE_CStorageItem_GetValidatedStorageItem
@ stub STORAGE_CStorageItem_GetValidatedStorageItemObject
@ stub STORAGE_ClearDestinationsForAllApps
@ stub STORAGE_CreateSortColumnArrayFromListDesc
@ stub STORAGE_CreateStorageItemFromPath_FullTrustCaller
@ stub STORAGE_CreateStorageItemFromPath_FullTrustCaller_ForPackage
@ stub STORAGE_CreateStorageItemFromPath_PartialTrustCaller
@ stub STORAGE_CreateStorageItemFromShellItem_FullTrustCaller
@ stub STORAGE_CreateStorageItemFromShellItem_FullTrustCaller_ForPackage
@ stub STORAGE_CreateStorageItemFromShellItem_FullTrustCaller_ForPackage_WithProcessHandle
@ stub STORAGE_CreateStorageItemFromShellItem_FullTrustCaller_ForPackage_WithProcessHandleAndSecondaryStreamName
@ stub STORAGE_CreateStorageItemFromShellItem_FullTrustCaller_UseImplicitFlagsAndPackage
@ stub STORAGE_FillResultWithNullForKeys
@ stub STORAGE_GetShellItemFromStorageItem
@ stub STORAGE_GetSystemPersistedStorageItemList
@ stub STORAGE_MakeDestinationItem
@ stub STORAGE_PathIsEqualOrSubFolderOfKnownFolders
@ stub STORAGE_SHAddToRecentDocs
@ stub STORAGE_SHAddToRecentDocsEx
@ stub STORAGE_SHConfirmOperation
@ stub STORAGE_SHCreateDirectory
@ stub STORAGE_SHCreateDirectoryExA
@ stub STORAGE_SHCreateDirectoryExWWorker
@ stub STORAGE_SHCreateShellItemArray
@ stub STORAGE_SHCreateShellItemArrayFromDataObject
@ stub STORAGE_SHCreateShellItemArrayFromIDLists
@ stub STORAGE_SHCreateShellItemArrayFromShellItem
@ stub STORAGE_SHFileOperation
@ stub STORAGE_SHFileOperationA
@ stub STORAGE_SHFreeNameMappings
@ stub STORAGE_SHGetDesktopFolderWorker
@ stub STORAGE_SHGetPathFromMsUri
@ stub STORAGE_SHOpenFolderAndSelectItems
@ stub STORAGE_SHPathPrepareForWriteA
@ stub STORAGE_SHPathPrepareForWriteW
@ stub STORAGE_SHValidateMSUri
@ stub SendNotificationsForLibraryItem
@ stub SerializeLinkToText
@ stub SetThreadFlags
@ stdcall ShellExecuteA(long str str str str long)
@ stdcall ShellExecuteExW(long)
@ stdcall ShellExecuteW(long wstr wstr wstr wstr long)
@ stub StateRepoVerbsCache_Destroy
@ stub StateRepoVerbsCache_GetContextMenuVerbs
@ stub StateRepoVerbsCache_RebuildCacheAsync
@ stub StorageItemHelpers_IsSupportedRemovablePath
@ stub Storage_Internal_GetAccessListForPackage
@ stub _CleanRecentDocs
@ cdecl _ILCopyCidaToaPidl(ptr ptr)
@ cdecl _ILCopyaPidl(ptr long)
@ cdecl _ILCreateControlPanel()
@ cdecl _ILCreateDesktop()
@ cdecl _ILCreateMyDocuments()
@ cdecl _ILFreeaPidl(ptr long)
@ cdecl _ILGetDataPointer(ptr)
@ cdecl _ILGetDepth(ptr)
@ cdecl _ILGetDrive(ptr ptr long)
@ cdecl _ILGetExtension(ptr ptr long)
@ cdecl _ILGetFileDateTime(ptr ptr)
@ cdecl _ILGetFileSize(ptr ptr long)
@ cdecl _ILGetFileStructW(ptr)
@ cdecl _ILIsCPanelStruct(ptr)
@ cdecl _ILIsDesktop(ptr)
@ cdecl _ILIsDrive(ptr)
@ cdecl _ILIsFolder(ptr)
@ cdecl _ILIsMyComputer(ptr)
@ cdecl _ILIsPidlSimple(ptr)
@ cdecl _ILIsSpecialFolder(ptr)
@ cdecl _ILIsUnicode(ptr)
@ cdecl _ILIsValue(ptr)
@ cdecl _ILSimpleGetTextW(ptr ptr long)
@ stub _PredictReasonableImpact
@ stdcall -private StorageCreateRandomAccessStreamOnFile(wstr long ptr ptr)
@ stdcall -private StorageCreateRandomAccessStreamOverStream(ptr long ptr ptr)
@ stdcall -private StorageCreateStreamOverRandomAccessStream(ptr ptr ptr)
