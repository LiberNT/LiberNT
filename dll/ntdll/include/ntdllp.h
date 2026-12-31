/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS System Libraries
 * FILE:            dll/ntdll/include/ntdllp.h
 * PURPOSE:         Native Library Internal Header
 * PROGRAMMER:      Alex Ionescu (alex@relsoft.net)
 */

#pragma once

#define LDR_HASH_TABLE_ENTRIES 32

/* Loader flags */
#define IMAGE_LOADER_FLAGS_COMPLUS 0x00000001
#define IMAGE_LOADER_FLAGS_SYSTEM_GLOBAL 0x01000000

/* Page heap flags */
#define DPH_FLAG_DLL_NOTIFY 0x40

typedef struct _LDRP_TLS_DATA
{
    LIST_ENTRY TlsLinks;
    IMAGE_TLS_DIRECTORY TlsDirectory;
    PVOID DllBase;
    BOOLEAN Active;
} LDRP_TLS_DATA, *PLDRP_TLS_DATA;

typedef VOID (NTAPI *PRTLP_FLS_CALLBACK_DISPATCHER)(PFLS_CALLBACK_FUNCTION Callback, PVOID Data);

typedef BOOLEAN (NTAPI *PRTLP_RUN_ONCE_CALLBACK_DISPATCHER)(PRTL_RUN_ONCE_INIT_FN InitFn, PRTL_RUN_ONCE RunOnce, PVOID Parameter, PVOID *Context);

VOID
NTAPI
RtlpSetRunOnceCallbackDispatcher(
    _In_opt_ PRTLP_RUN_ONCE_CALLBACK_DISPATCHER Dispatcher);

VOID
NTAPI
RtlpSetFlsCallbackDispatcher(
    _In_opt_ PRTLP_FLS_CALLBACK_DISPATCHER Dispatcher);

VOID
NTAPI
RtlpCallFlsCallback(
    _In_ PFLS_CALLBACK_FUNCTION Callback,
    _In_opt_ PVOID Data);

PTEB_FLS_DATA
NTAPI
RtlpAllocateFlsData(VOID);

typedef VOID (NTAPI *PRTLP_THREADPOOL_CALLBACK_DISPATCHER)(PVOID Callback, ULONG_PTR Argument0, ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3, ULONG_PTR Argument4);

VOID
NTAPI
RtlpSetThreadpoolCallbackDispatcher(
    _In_opt_ PRTLP_THREADPOOL_CALLBACK_DISPATCHER Dispatcher);

typedef
NTSTATUS
(NTAPI* PLDR_APP_COMPAT_DLL_REDIRECTION_CALLBACK_FUNCTION)(
    _In_ ULONG Flags,
    _In_ PCWSTR DllName,
    _In_ PCWSTR DllPath OPTIONAL,
    _Inout_opt_ PULONG DllCharacteristics,
    _In_ PVOID CallbackData,
    _Outptr_ PWSTR* EffectiveDllPath);

/* Global data */
extern RTL_CRITICAL_SECTION LdrpLoaderLock;
extern RTL_SRWLOCK LdrpModuleDatatableLock;
extern BOOLEAN LdrpInLdrInit;
extern PVOID LdrpHeap;
extern LIST_ENTRY LdrpHashTable[LDR_HASH_TABLE_ENTRIES];
extern BOOLEAN ShowSnaps;
extern UNICODE_STRING LdrpDefaultPath;
extern HANDLE LdrpKnownDllObjectDirectory;
extern ULONG LdrpNumberOfProcessors;
extern ULONG LdrpFatalHardErrorCount;
extern PUNICODE_STRING LdrpTopLevelDllBeingLoaded;
extern PLDR_DATA_TABLE_ENTRY LdrpCurrentDllInitializer;
extern PLDR_DATA_TABLE_ENTRY LdrpNtDllDataTableEntry;
extern UNICODE_STRING LdrApiDefaultExtension;
extern BOOLEAN LdrpLdrDatabaseIsSetup;
extern ULONG LdrpActiveUnloadCount;
extern BOOLEAN LdrpShutdownInProgress;
extern HANDLE LdrpShutdownThreadId;
extern UNICODE_STRING LdrpKnownDllPath;
extern PLDR_DATA_TABLE_ENTRY LdrpGetModuleHandleCache, LdrpLoadedDllHandleCache;
extern BOOLEAN RtlpPageHeapEnabled;
extern ULONG RtlpDphGlobalFlags;
extern BOOLEAN g_ShimsEnabled;
extern PVOID g_pShimEngineModule;
extern PVOID g_pfnSE_DllLoaded;
extern PVOID g_pfnSE_DllUnloaded;
extern PVOID g_pfnSE_InstallBeforeInit;
extern PVOID g_pfnSE_InstallAfterInit;
extern PVOID g_pfnSE_ProcessDying;

NTSTATUS
RtlpGetExtendedParameterZeroBits(
    _In_reads_opt_(ExtendedParameterCount) PMEM_EXTENDED_PARAMETER ExtendedParameters,
    _In_ ULONG ExtendedParameterCount,
    _Out_opt_ PULONG_PTR ZeroBits,
    _Out_ PBOOLEAN EcCode,
    _Out_opt_ PUSHORT ImageMachine);

/* ldrinit.c */
NTSTATUS NTAPI LdrpRunInitializeRoutines(IN PCONTEXT Context OPTIONAL);
VOID NTAPI LdrpInitializeThread(IN PCONTEXT Context);
NTSTATUS NTAPI LdrpInitializeTls(VOID);
NTSTATUS NTAPI LdrpHandleTlsData(IN PLDR_DATA_TABLE_ENTRY LdrEntry);
VOID NTAPI LdrpReleaseTlsData(IN PLDR_DATA_TABLE_ENTRY LdrEntry);
NTSTATUS NTAPI LdrpAllocateTls(VOID);
VOID NTAPI LdrpFreeTls(VOID);
VOID NTAPI LdrpCallTlsInitializers(IN PLDR_DATA_TABLE_ENTRY LdrEntry, IN ULONG Reason);
BOOLEAN NTAPI LdrpCallInitRoutine(IN PDLL_INIT_ROUTINE EntryPoint, IN PVOID BaseAddress, IN ULONG Reason, IN PVOID Context);
BOOLEAN NTAPI
LdrpCallProcessCallbacks(PLDR_DATA_TABLE_ENTRY Entry, ULONG Reason, PVOID Context, PBOOLEAN Completed);
LONG NTAPI LdrpDebugExceptionFilter(IN PEXCEPTION_POINTERS ExceptionPointers);
NTSTATUS NTAPI LdrpInitializeProcess(IN PCONTEXT Context, IN PVOID SystemArgument1);
VOID NTAPI LdrpInitFailure(NTSTATUS Status);
VOID NTAPI LdrpValidateImageForMp(IN PLDR_DATA_TABLE_ENTRY LdrDataTableEntry);
VOID NTAPI LdrpEnsureLoaderLockIsHeld(VOID);
NTSTATUS LdrpArchRegisterScp(PLDR_DATA_TABLE_ENTRY Entry);
VOID LdrpArchUnregisterScp(PLDR_DATA_TABLE_ENTRY Entry);
NTSTATUS NTAPI LdrpProcessLoadConfig(IN PLDR_DATA_TABLE_ENTRY LdrEntry);
#ifdef _M_AMD64
NTSTATUS LdrpInitializeAmd64Guard(PLDR_DATA_TABLE_ENTRY Entry);
NTSTATUS LdrpEnableCfgExport(PVOID Address);
NTSTATUS LdrpEnableAddressTakenImports(PLDR_DATA_TABLE_ENTRY Entry);
#endif

/* ldrpe.c */
PWSTR
NTAPI
LdrpGetModuleLoadPath(IN PVOID DllBase);

NTSTATUS
NTAPI
LdrpSnapThunk(IN PVOID ExportBase,
              IN PVOID ImportBase,
              IN PIMAGE_THUNK_DATA OriginalThunk,
              IN OUT PIMAGE_THUNK_DATA Thunk,
              IN PIMAGE_EXPORT_DIRECTORY ExportEntry,
              IN ULONG ExportSize,
              IN BOOLEAN Static,
              IN LPSTR DllName,
              IN PWSTR DllPath OPTIONAL,
              IN BOOLEAN LookupOnly,
              IN PLDR_DATA_TABLE_ENTRY StaticImporter OPTIONAL,
              IN PVOID ForwarderOwner);

NTSTATUS NTAPI
LdrpWalkImportDescriptor(IN LPWSTR DllPath OPTIONAL,
                         IN PLDR_DATA_TABLE_ENTRY LdrEntry);

/* ldrfind.c */
BOOLEAN
NTAPI
LdrpCheckForLoadedDll(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN BaseNameOnly,
    _In_ BOOLEAN Redirected,
    _Out_ PLDR_DATA_TABLE_ENTRY *LdrEntry);

BOOLEAN
NTAPI
LdrpFindForwarderTarget(
    _In_ PVOID OwnerBase,
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *TargetBase);

NTSTATUS
NTAPI
LdrpFindReferencedForwarder(
    _In_ PVOID OwnerBase,
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *TargetBase);

BOOLEAN
NTAPI
LdrpReferenceLoadedDll(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *BaseAddress);

/* dllredirect.c */
NTSYSAPI
NTSTATUS
NTAPI
LdrpApplyFileNameRedirection(
    _In_ PUNICODE_STRING OriginalName,
    _In_ PUNICODE_STRING Extension,
    _Inout_opt_ PUNICODE_STRING StaticString,
    _Inout_opt_ PUNICODE_STRING DynamicString,
    _Inout_ PUNICODE_STRING *NewName,
    _Out_ PBOOLEAN RedirectedDll,
    _Out_opt_ PBOOLEAN ApiSetRedirected);

/* ldrutils.c */
PVOID NTAPI
RtlFindExportedRoutineByName(
    _In_ PVOID BaseAddress,
    _In_ PCSTR RoutineName);

NTSTATUS NTAPI
LdrpCreateDllSection(IN PUNICODE_STRING FullName,
                     IN HANDLE DllHandle,
                     IN PULONG DllCharacteristics OPTIONAL,
                     OUT PHANDLE SectionHandle);

#if defined(_M_ARM64)
NTSTATUS
LdrpBuildArm64EcImportName(
    PUNICODE_STRING ImportName,
    PUNICODE_STRING RedirectedImportName);
#endif

NTSTATUS
NTAPI
LdrpGetProcedureAddress(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress,
    _In_ BOOLEAN ExecuteInit,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PLDR_DATA_TABLE_ENTRY StaticImporter,
    _In_ PVOID ForwarderOwner);

PLDR_DATA_TABLE_ENTRY NTAPI
LdrpAllocateDataTableEntry(IN PVOID BaseAddress);

VOID NTAPI
LdrpInsertMemoryTableEntry(IN PLDR_DATA_TABLE_ENTRY LdrEntry);

VOID NTAPI
LdrpRemoveMemoryTableEntry(IN PLDR_DATA_TABLE_ENTRY LdrEntry);

VOID
LdrpInsertImageRange(
    _In_ PLDR_DATA_TABLE_ENTRY Entry);

VOID
LdrpRemoveImageRange(
    _In_ PLDR_DATA_TABLE_ENTRY Entry);

PLDR_DATA_TABLE_ENTRY
LdrpFindImageByAddress(
    _In_ PVOID Address);

FORCEINLINE
BOOLEAN
LdrpOwnsLoaderLock(VOID)
{
    return LdrpLoaderLock.OwningThread == NtCurrentTeb()->ClientId.UniqueThread;
}

typedef struct _LDRP_PENDING_IMPORT
{
    struct _LDRP_PENDING_IMPORT *Next;
    PLDR_DATA_TABLE_ENTRY Target;
} LDRP_PENDING_IMPORT, *PLDRP_PENDING_IMPORT;

typedef struct _LDRP_MODULE_ENTRY
{
    LDR_DATA_TABLE_ENTRY Entry;
    LONG InitializationScheduled;
    PVOID ScpFunctionTable;
    PLDRP_PENDING_IMPORT PendingImports;
} LDRP_MODULE_ENTRY, *PLDRP_MODULE_ENTRY;

FORCEINLINE
VOID
LdrpMarkInitializationScheduled(PLDR_DATA_TABLE_ENTRY Entry)
{
    WriteRelease(&CONTAINING_RECORD(Entry, LDRP_MODULE_ENTRY, Entry)->InitializationScheduled, TRUE);
}

FORCEINLINE
BOOLEAN
LdrpIsModuleReady(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    return ReadAcquire(&CONTAINING_RECORD(LdrEntry, LDRP_MODULE_ENTRY, Entry)->InitializationScheduled) != 0;
}

FORCEINLINE
BOOLEAN
LdrpIsModuleInitialized(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    return ReadAcquire((volatile LONG *)&LdrEntry->DdagNode->State) == LdrModulesReadyToRun;
}

FORCEINLINE
BOOLEAN
LdrpIsInitializationPending(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    LONG State;

    if ((LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED)) !=
        LDRP_IMAGE_DLL)
    {
        return FALSE;
    }
    if (!LdrpIsModuleReady(LdrEntry))
        return FALSE;
    State = ReadAcquire((volatile LONG *)&LdrEntry->DdagNode->State);
    return State >= LdrModulesMapped && State < LdrModulesInitializing;
}

FORCEINLINE
PLDRP_PENDING_IMPORT *
LdrpPendingImports(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    return &CONTAINING_RECORD(LdrEntry, LDRP_MODULE_ENTRY, Entry)->PendingImports;
}

VOID LdrpFreePendingImports(_In_ PLDR_DATA_TABLE_ENTRY LdrEntry);
NTSTATUS LdrpInitializePendingModule(_In_ PLDR_DATA_TABLE_ENTRY LdrEntry);

NTSTATUS NTAPI
LdrpLoadDll(IN BOOLEAN Redirected,
            IN PWSTR DllPath OPTIONAL,
            IN PULONG DllCharacteristics OPTIONAL,
            IN PUNICODE_STRING DllName,
            OUT PVOID *BaseAddress,
            IN BOOLEAN CallInit,
            IN LDR_DLL_LOAD_REASON LoadReason,
            IN PLDR_DATA_TABLE_ENTRY Importer OPTIONAL);

BOOLEAN LdrpInitializeNode(PLDR_DATA_TABLE_ENTRY Entry);
VOID LdrpDestroyNode(PLDR_DATA_TABLE_ENTRY Entry);
BOOLEAN LdrpAdjustReference(PLDR_DATA_TABLE_ENTRY Entry, BOOLEAN Release, BOOLEAN AllowLast);
BOOLEAN LdrpReferenceModule(PLDR_DATA_TABLE_ENTRY Entry, BOOLEAN Pin);
BOOLEAN LdrpReferenceModuleLocked(PLDR_DATA_TABLE_ENTRY Entry, BOOLEAN Pin);
BOOLEAN LdrpHasDependency(PLDR_DATA_TABLE_ENTRY Owner, PLDR_DATA_TABLE_ENTRY Target);
NTSTATUS LdrpAddDependency(PLDR_DATA_TABLE_ENTRY Owner, PLDR_DATA_TABLE_ENTRY Target, LDR_DLL_LOAD_REASON Reason);

ULONG NTAPI
LdrpCountUnprocessedEntries(VOID);

NTSTATUS
NTAPI
LdrpSetProtection(PVOID ViewBase,
                  BOOLEAN Restore);

BOOLEAN
NTAPI
LdrpCheckForLoadedDllHandle(IN PVOID Base,
                            OUT PLDR_DATA_TABLE_ENTRY *LdrEntry);

extern const UNICODE_STRING LdrpWow64Directory;
extern const UNICODE_STRING LdrpLogicalDirectory;

BOOLEAN
NTAPI
LdrpGetWow64SystemDllSuffix(
    _In_ PCUNICODE_STRING Name,
    _In_ PCUNICODE_STRING Directory,
    _Out_ PUNICODE_STRING Suffix);

NTSTATUS NTAPI
LdrpMapDll(IN PWSTR SearchPath OPTIONAL,
           IN PWSTR DllPath2,
           IN PWSTR DllName OPTIONAL,
           IN PULONG DllCharacteristics,
           IN PLDR_DATA_TABLE_ENTRY Importer OPTIONAL,
           IN LDR_DLL_LOAD_REASON LoadReason,
           IN BOOLEAN Redirect,
           OUT PLDR_DATA_TABLE_ENTRY *DataTableEntry);

PVOID NTAPI
LdrpFetchAddressOfEntryPoint(PVOID ImageBase);

VOID NTAPI
LdrpFreeUnicodeString(PUNICODE_STRING String);

VOID NTAPI
LdrpRecordUnloadEvent(_In_ PLDR_DATA_TABLE_ENTRY LdrEntry);

VOID NTAPI
LdrpGetShimEngineInterface(VOID);

VOID
NTAPI
LdrpLoadShimEngine(IN PWSTR ImageName,
                   IN PUNICODE_STRING ProcessImage,
                   IN PVOID pShimData);

VOID NTAPI
LdrpUnloadShimEngine(VOID);

/* verifier.c */

NTSTATUS NTAPI
LdrpInitializeApplicationVerifierPackage(IN HANDLE KeyHandle,
                                         IN PPEB Peb,
                                         IN BOOLEAN SystemWide,
                                         IN BOOLEAN ReadAdvancedOptions);

NTSTATUS NTAPI
AVrfInitializeVerifier(VOID);

VOID NTAPI
AVrfDllLoadNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry);

VOID NTAPI
AVrfDllUnloadNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry);

VOID NTAPI
AVrfPageHeapDllNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry);


/* FIXME: Cleanup this mess */
typedef NTSTATUS (NTAPI *PEPFUNC)(PPEB);
NTSTATUS LdrMapSections(HANDLE ProcessHandle,
                        PVOID ImageBase,
                        HANDLE SectionHandle,
                        PIMAGE_NT_HEADERS NTHeaders);
NTSTATUS LdrMapNTDllForProcess(HANDLE ProcessHandle,
                               PHANDLE NTDllSectionHandle);
ULONG
LdrpGetResidentSize(PIMAGE_NT_HEADERS NTHeaders);

NTSTATUS
NTAPI
LdrpLoadImportModule(IN PWSTR DllPath OPTIONAL,
                     IN PLDR_DATA_TABLE_ENTRY Importer,
                     IN LPSTR ImportName,
                     OUT PLDR_DATA_TABLE_ENTRY *DataTableEntry,
                     OUT PBOOLEAN Existing);

VOID
NTAPI
LdrpFinalizeAndDeallocateDataTableEntry(IN PLDR_DATA_TABLE_ENTRY Entry);

VOID
NTAPI
LdrpGuardInvalidateModuleCache(VOID);

BOOLEAN
LdrpGuardDynamicTargetIsExecutable(_In_ PVOID Target);

VOID
NTAPI
LdrpSendDllNotifications(
    _In_ PLDR_DATA_TABLE_ENTRY DllEntry,
    _In_ ULONG NotificationReason);

typedef VOID (NTAPI *PLDRP_DLL_NOTIFICATION_DISPATCHER)(PLDR_DLL_NOTIFICATION_FUNCTION Callback, ULONG NotificationReason, PCLDR_DLL_NOTIFICATION_DATA NotificationData, PVOID Context);

VOID
NTAPI
LdrpSetDllNotificationDispatcher(
    _In_opt_ PLDRP_DLL_NOTIFICATION_DISPATCHER Dispatcher);

/* path.c */
BOOLEAN
NTAPI
RtlDoesFileExists_UStr(
    IN PUNICODE_STRING FileName
);

VOID
NTAPI
RtlpInitializeThreadPooling(
    VOID);

/* CHPE (ARM64EC) emulator integration -- chpe.c */
#if defined(_M_ARM64)

BOOLEAN
NTAPI
ChpeIsChpeProcess(
    VOID);

BOOLEAN
NTAPI
ChpeIsEmulatorReady(
    VOID);

PVOID
NTAPI
ChpeEnterEmulatorCallback(
    VOID);

VOID
NTAPI
ChpeLeaveEmulatorCallback(
    PVOID CallbackToken);

NTSTATUS
NTAPI
ChpeInitializeSyscallWrappers(
    VOID);

NTSTATUS
NTAPI
ChpeInitializeProcess(
    VOID);

NTSTATUS
NTAPI
ChpeInitializeThread(
    VOID);

typedef enum _CHPE_PATCHABLE_CALL
{
    ChpePatchableNtOpenFile,
    ChpePatchableNtQueryAttributesFile,
    ChpePatchableNtClose,
    ChpePatchableCallMaximum
} CHPE_PATCHABLE_CALL;

PVOID
NTAPI
ChpeGetPatchedCall(
    CHPE_PATCHABLE_CALL Call);

ULONG_PTR
NTAPI
ChpeCallPatchedCall(
    PVOID Entry,
    ULONG_PTR Arg0,
    ULONG_PTR Arg1,
    ULONG_PTR Arg2,
    ULONG_PTR Arg3,
    ULONG_PTR Arg4,
    ULONG_PTR Arg5);

VOID
NTAPI
ChpeCleanupThread(
    HANDLE ThreadHandle,
    LONG ExitCode);

NTSTATUS
NTAPI
ChpePrepareThreadTermination(
    HANDLE ThreadHandle,
    LONG ExitCode);

VOID
NTAPI
ChpeNotifyProcessTermination(
    HANDLE ProcessHandle,
    BOOLEAN After,
    NTSTATUS Status);

BOOLEAN
NTAPI
ChpeDispatchException(
    PEXCEPTION_RECORD ExceptionRecord,
    PCONTEXT Context);

extern BOOLEAN (NTAPI *RtlpDispatchExceptionHook)(
    PEXCEPTION_RECORD ExceptionRecord,
    PCONTEXT ContextRecord,
    PBOOLEAN Handled);

VOID
NTAPI
ChpeNotifyMemoryAlloc(
    PVOID Address,
    SIZE_T Size,
    ULONG Type,
    ULONG Prot,
    BOOLEAN After,
    NTSTATUS Status);

VOID
NTAPI
ChpeNotifyMemoryFree(
    PVOID Address,
    SIZE_T Size,
    ULONG FreeType,
    BOOLEAN After,
    NTSTATUS Status);

VOID
NTAPI
ChpeNotifyMemoryProtect(
    PVOID Address,
    SIZE_T Size,
    ULONG NewProt,
    BOOLEAN After,
    NTSTATUS Status);

NTSTATUS
NTAPI
ChpeNotifyMapViewOfSection(
    PVOID Unk1,
    PVOID Address,
    PVOID Unk2,
    SIZE_T Size,
    ULONG AllocType,
    ULONG Prot);

VOID
NTAPI
ChpeNotifyUnmapViewOfSection(
    PVOID Address,
    BOOLEAN After,
    NTSTATUS Status);

VOID
NTAPI
ChpeFlushInstructionCache(
    const void *Address,
    SIZE_T Size);

VOID
NTAPI
ChpeNotifyMemoryDirty(
    PVOID Address,
    SIZE_T Size);

VOID
NTAPI
ChpeNotifyReadFile(
    HANDLE FileHandle,
    PVOID Address,
    SIZE_T Size,
    BOOLEAN After,
    NTSTATUS Status);

BOOLEAN
NTAPI
ChpeIsProcessorFeaturePresent(
    ULONG ProcessorFeature);

VOID
NTAPI
ChpeUpdateProcessorInformation(
    PVOID ProcessorInformation);

BOOLEAN
NTAPI
ChpeShouldEmulateImage(
    PVOID ImageBase);

USHORT
NTAPI
ChpeGetImageMachine(
    PVOID ImageBase);

BOOLEAN
NTAPI
ChpeShouldRedirectImport(
    PVOID ImportBase,
    PUNICODE_STRING ImportName);

NTSTATUS
NTAPI
ChpeValidateImportThunk(
    PVOID ImportBase,
    PVOID ExportBase,
    ULONG_PTR Function,
    PCSTR DllName,
    PCSTR ImportName,
    ULONG Ordinal,
    BOOLEAN IsOrdinal);

BOOLEAN
NTAPI
ChpeRegisterArm64EcImage(
    PVOID ImageBase);

BOOLEAN
NTAPI
ChpeRegisterImageCodeRanges(
    PVOID ImageBase);

BOOLEAN
NTAPI
ChpeMarkEcCodeRange(
    PVOID Address,
    SIZE_T Length);

BOOLEAN
NTAPI
RtlIsEcCode(
    ULONG_PTR CodeAddress);

BOOLEAN
NTAPI
ChpeGetArm64EcRedirection(
    PVOID ImageBase,
    ULONG_PTR SourceRva,
    PULONG_PTR DestinationRva);

BOOLEAN
NTAPI
ChpeGetArm64EcNativeFunction(
    PVOID ExportBase,
    ULONG_PTR Function,
    PULONG_PTR NativeFunction);

BOOLEAN
NTAPI
ChpePatchArm64EcAuxiliaryIat(
    PVOID ImportBase,
    PVOID ExportBase,
    PIMAGE_THUNK_DATA Thunk,
    ULONG_PTR Function);

BOOLEAN
NTAPI
ChpeCallX64DllMain(
    PVOID EntryPoint,
    PVOID BaseAddress,
    ULONG Reason,
    PVOID Context);

ULONG_PTR
NTAPI
ChpeCallArm64Routine(
    PVOID EntryPoint,
    ULONG_PTR Arg0,
    ULONG_PTR Arg1,
    ULONG_PTR Arg2,
    ULONG_PTR Arg3,
    ULONG_PTR Arg4);

VOID
NTAPI
RtlUserThreadStart(
    PVOID StartAddress,
    PVOID Parameter);

VOID
NTAPI
ChpeRtlUserThreadStart(
    PVOID StartAddress,
    PVOID Parameter);

#endif /* _M_ARM64 */

PVOID
NTAPI
LdrpGetThreadStartAddress(
    PVOID StartAddress);

VOID
NTAPI
RtlpUserThreadStart(
    PVOID StartAddress,
    PVOID Parameter);

VOID
NTAPI
LdrpInit(
    PCONTEXT Context,
    PVOID SystemArgument1,
    PVOID SystemArgument2);

NTSTATUS
LdrpPrepareEmulatedProcess(
    _Inout_opt_ PCONTEXT Context,
    _In_ PVOID NtdllBase,
    _Out_ PBOOLEAN Redirected);

PCWSTR
LdrpArchGetEmulationHost(
    _In_ USHORT Machine);

VOID
LdrpArchEnterEmulationHost(
    _Inout_ PCONTEXT Context,
    _In_ PTEB HostTeb,
    _In_ PVOID Stack,
    _In_ PVOID Entry,
    _In_ PVOID Argument);

NTSTATUS
LdrpArchApplyImageView(
    _In_ PVOID ImageBase);

NTSTATUS
LdrpArchLoadEmulation(VOID);

NTSTATUS
LdrpArchStartEmulation(VOID);

VOID
LdrpArchDetachThread(VOID);

VOID
LdrpArchSnapExport(
    _In_ PVOID ExportBase,
    _In_opt_ PVOID ImportBase,
    _Inout_ PULONG_PTR Function);

BOOLEAN
RtlpArchQueryPerformanceCounter(
    _Out_ PLARGE_INTEGER Counter);

BOOLEAN
RtlpArchQueryPerformanceFrequency(
    _Out_ PLARGE_INTEGER Frequency);

#define RTLP_MAX_RESOURCE_LANGUAGES 20

ULONG
RtlpAddResourceLanguage(
    _Inout_updates_(RTLP_MAX_RESOURCE_LANGUAGES) PUSHORT Languages,
    _In_ ULONG Count,
    _In_ USHORT Language);

NTSTATUS
LdrpFindModuleResourceEntry(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO Info,
    _In_ ULONG Level,
    _Out_ PVOID *Resource,
    _In_ BOOLEAN WantDirectory,
    _Out_opt_ PULONG Language);

NTSTATUS
NTAPI
LdrpGetAlternateResourceModule(
    _In_ PVOID BaseAddress,
    _In_ ULONG_PTR Type,
    _In_ USHORT LanguageId,
    _Out_ PVOID *ResourceBase);

NTSTATUS
NTAPI
LdrpGetNeutralResourceModule(
    _In_ PVOID BaseAddress,
    _Out_ PVOID *ResourceBase);

PVOID
NTAPI
LdrpGetResourceModuleForEntry(
    _In_ PVOID BaseAddress,
    _In_ PVOID Entry);

BOOLEAN
NTAPI
LdrpUnloadAlternateResourceModule(
    _In_ PVOID BaseAddress);

BOOLEAN
NTAPI
LdrpFlushAlternateResourceModules(VOID);

VOID
NTAPI
RtlpFreeThreadPreferredUILanguages(VOID);

/* EOF */
