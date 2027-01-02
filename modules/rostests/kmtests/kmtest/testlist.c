/*
 * PROJECT:     ReactOS kernel-mode tests
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Kernel-Mode Test Suite user-mode test list
 */

#include <kmt_test.h>

KMT_TESTFUNC Test_CcCopyRead;
KMT_TESTFUNC Test_CcCopyWrite;
KMT_TESTFUNC Test_CcLogHandle;
KMT_TESTFUNC Test_CcMapData;
KMT_TESTFUNC Test_CcPinMappedData;
KMT_TESTFUNC Test_CcPinRead;
KMT_TESTFUNC Test_PsProcessNotify;
KMT_TESTFUNC Test_PsTerminateWait;
KMT_TESTFUNC Test_CcSetFileSizes;
KMT_TESTFUNC Test_Example;
KMT_TESTFUNC Test_FileAttributes;
KMT_TESTFUNC Test_FindFile;
KMT_TESTFUNC Test_PipeClientComputerName;
KMT_TESTFUNC Test_SecureMemoryCache;
KMT_TESTFUNC Test_NtFilterToken;
KMT_TESTFUNC Test_NtFilterTokenCapture;
KMT_TESTFUNC Test_SeLowBoxToken;
KMT_TESTFUNC Test_SeAuditAlarm;
KMT_TESTFUNC Test_SeSecurityDirectory;
KMT_TESTFUNC Test_SeSaclParts;
KMT_TESTFUNC Test_FltMgrIo;
KMT_TESTFUNC Test_FltMgrVolInfo;
KMT_TESTFUNC Test_FltMgrExtras;
KMT_TESTFUNC Test_FltMgrNames;
KMT_TESTFUNC Test_FltMgrScan;
KMT_TESTFUNC Test_FltMgrTx;
KMT_TESTFUNC Test_CmFlushReaders;
KMT_TESTFUNC Test_CmQueryMultipleValues;
KMT_TESTFUNC Test_FsRtlUncProvider;
KMT_TESTFUNC Test_NtfsTxfRecovery;
KMT_TESTFUNC Test_FltMgrLoad;
KMT_TESTFUNC Test_FltMgrReg;
KMT_TESTFUNC Test_FltStab;
KMT_TESTFUNC Test_HidPDescription;
KMT_TESTFUNC Test_IoAddDeviceUnload;
KMT_TESTFUNC Test_IoStartStateOrder;
KMT_TESTFUNC Test_DxgkAsyncStart;
KMT_TESTFUNC Test_DxgkBootDisplayOwner;
KMT_TESTFUNC Test_DxgkDisplayOnlyRender;
KMT_TESTFUNC Test_DxgkDriverCapsOnce;
KMT_TESTFUNC Test_DxgkEnumHeldRelations;
KMT_TESTFUNC Test_DxgkPowerStart;
KMT_TESTFUNC Test_DxgkWin32kHandOver;
KMT_TESTFUNC Test_DisplayClassInstall;
KMT_TESTFUNC Test_IoAsyncStart;
KMT_TESTFUNC Test_IoAsyncEnum;
KMT_TESTFUNC Test_IoFilterMessages;
KMT_TESTFUNC Test_IoFilterRequirements;
KMT_TESTFUNC Test_IoFilterReregister;
KMT_TESTFUNC Test_IoCreateFile;
KMT_TESTFUNC Test_IoI8042StartInformation;
KMT_TESTFUNC Test_IoDeviceObject;
KMT_TESTFUNC Test_IoHandleAccess;
KMT_TESTFUNC Test_IoIs32bitProcess;
KMT_TESTFUNC Test_IoQueryDirectory;
KMT_TESTFUNC Test_IoQueryEa;
KMT_TESTFUNC Test_IoRemoveIoCompletionCount;
KMT_TESTFUNC Test_IoCustomTargetEvent;
KMT_TESTFUNC Test_IoPlugPlayEvent;
KMT_TESTFUNC Test_IoDeviceTree;
KMT_TESTFUNC Test_IoDriverDatabase;
KMT_TESTFUNC Test_IoDriverKey;
KMT_TESTFUNC Test_IoErrorLogRecord;
KMT_TESTFUNC Test_EtwWriteIrql;
KMT_TESTFUNC Test_IoInterfaceOrder;
KMT_TESTFUNC Test_IoMessageRestart;
KMT_TESTFUNC Test_IoPciOrphanPdo;
KMT_TESTFUNC Test_IoPciCompanion;
KMT_TESTFUNC Test_IoPciStartLists;
KMT_TESTFUNC Test_IoMessageRestartBlock;
KMT_TESTFUNC Test_IoRemovalPolicy;
KMT_TESTFUNC Test_IoAffinityPolicy;
KMT_TESTFUNC Test_IoAffinityPolicyXhci;
KMT_TESTFUNC Test_IoRemoveChildren;
KMT_TESTFUNC Test_IoReadWrite;
KMT_TESTFUNC Test_IoPowerData;
KMT_TESTFUNC Test_IoCancelOpen;
KMT_TESTFUNC Test_IoSecureOpen;
KMT_TESTFUNC Test_ExCpuSetInformation;
KMT_TESTFUNC Test_ExHandleInformation;
KMT_TESTFUNC Test_ExHandleListChurn;
KMT_TESTFUNC Test_PsThreadCpuSets;
KMT_TESTFUNC Test_KdBreakRequest;
KMT_TESTFUNC Test_KdDebugService;
KMT_TESTFUNC Test_KdLiveDump;
KMT_TESTFUNC Test_KdPullRemoteFile;
KMT_TESTFUNC Test_KsBusNotify;
KMT_TESTFUNC Test_KeContextSegments;
KMT_TESTFUNC Test_KeNonCanonicalReturn;
KMT_TESTFUNC Test_KeSystemCallInt2E;
KMT_TESTFUNC Test_IoRemoveChild;
KMT_TESTFUNC Test_IoClassRemove;
KMT_TESTFUNC Test_IoDisableVeto;
KMT_TESTFUNC Test_IoRemoveUnload;
KMT_TESTFUNC Test_IoSwDeviceInUse;
KMT_TESTFUNC Test_IoSwDeviceRemoveInUse;
KMT_TESTFUNC Test_IoSwDeviceUninstallInUse;
KMT_TESTFUNC Test_MmLoadedImageFile;
KMT_TESTFUNC Test_MmMapLockedPagesSpecifyCache;
KMT_TESTFUNC Test_MmSessionView;
KMT_TESTFUNC Test_MmSessionViewCommitted;
KMT_TESTFUNC Test_NtCreateSection;
KMT_TESTFUNC Test_NtSystemDebugControl;
KMT_TESTFUNC Test_NtUserPhysicalPages;
KMT_TESTFUNC Test_NtProcessClone;
KMT_TESTFUNC Test_PoDisplayState;
KMT_TESTFUNC Test_PoHibernate;
KMT_TESTFUNC Test_PoSettingSession;
KMT_TESTFUNC Test_PoSleepInformation;
KMT_TESTFUNC Test_PoExecutionState;
KMT_TESTFUNC Test_PoSessionPowerInitUser;
KMT_TESTFUNC Test_PoSystemVideoStateUser;
KMT_TESTFUNC Test_PoShutdownPersist;
KMT_TESTFUNC Test_PoShutdownTime;
KMT_TESTFUNC Test_PoInitiatePowerAction;
KMT_TESTFUNC Test_BatteryClassNotify;
KMT_TESTFUNC Test_KsBda;
KMT_TESTFUNC Test_KsPinInstances;
KMT_TESTFUNC Test_KsPinKeepsFilter;
KMT_TESTFUNC Test_KeWaitTerminate;
KMT_TESTFUNC Test_PoIrp;
KMT_TESTFUNC Test_PoBatteryState;
KMT_TESTFUNC Test_PoFxState;
KMT_TESTFUNC Test_PoRequestPowerIrpIrql;
KMT_TESTFUNC Test_NdisSgDma;
KMT_TESTFUNC Test_NdisCheckForHang;
KMT_TESTFUNC Test_NdisMessageDpc;
KMT_TESTFUNC Test_NdisMessageBlock;
KMT_TESTFUNC Test_NdisMessageFallback;
KMT_TESTFUNC Test_NdisMessageHold;
KMT_TESTFUNC Test_IoDeviceNumaNode;
KMT_TESTFUNC Test_IoStartDependency;
KMT_TESTFUNC Test_ExWddmPoFx;
KMT_TESTFUNC Test_RtlAvlTree;
KMT_TESTFUNC Test_RtlCaptureContext;
KMT_TESTFUNC Test_RtlException;
KMT_TESTFUNC Test_RtlGetVersion;
KMT_TESTFUNC Test_RtlIntSafe;
KMT_TESTFUNC Test_RtlMemory;
KMT_TESTFUNC Test_RtlRegistry;
KMT_TESTFUNC Test_RtlSehUnwind;
KMT_TESTFUNC Test_RtlSplayTree;
KMT_TESTFUNC Test_RtlStack;
KMT_TESTFUNC Test_RtlStrSafe;
KMT_TESTFUNC Test_RtlTokenMembership;
KMT_TESTFUNC Test_SeLinkedPair;
KMT_TESTFUNC Test_SeTokenLayout;
KMT_TESTFUNC Test_RtlUnicodeString;
KMT_TESTFUNC Test_TcpIpIoctl;
KMT_TESTFUNC Test_TcpIpTdi;
KMT_TESTFUNC Test_TcpIpEcmp;
KMT_TESTFUNC Test_TcpIpOptions;
KMT_TESTFUNC Test_TcpIpMptcp;
KMT_TESTFUNC Test_TcpIpConnect;
KMT_TESTFUNC Test_TcpIpCancelReceive;
KMT_TESTFUNC Test_WfpContext;
KMT_TESTFUNC Test_WfpBindRedirect;
KMT_TESTFUNC Test_WfpBindRedirectV6;
KMT_TESTFUNC Test_WfpListen;
KMT_TESTFUNC Test_WskDatagram;
KMT_TESTFUNC Test_WskName;
KMT_TESTFUNC Test_WfpTcp;
KMT_TESTFUNC Test_WfpUdp;
KMT_TESTFUNC Test_WfpState;
KMT_TESTFUNC Test_WfpUser;

/* tests with a leading '-' will not be listed */
const KMT_TEST TestList[] =
{
    { "CcCopyRead",                    Test_CcCopyRead },
    { "CcCopyWrite",                   Test_CcCopyWrite },
    { "CcLogHandle",                   Test_CcLogHandle },
    { "CcMapData",                     Test_CcMapData },
    { "CcPinMappedData",               Test_CcPinMappedData },
    { "CcPinRead",                     Test_CcPinRead },
    { "PsProcessNotify",               Test_PsProcessNotify },
    { "PsTerminateWait",               Test_PsTerminateWait },
    { "CcSetFileSizes",                Test_CcSetFileSizes },
    { "-Example",                     Test_Example },
    { "FileAttributes",               Test_FileAttributes },
    { "FindFile",                     Test_FindFile },
    { "PipeClientComputerName",       Test_PipeClientComputerName },
    { "SecureMemoryCache",            Test_SecureMemoryCache },
    { "NtFilterToken",                Test_NtFilterToken },
    { "NtFilterTokenCapture",         Test_NtFilterTokenCapture },
    { "SeLowBoxToken",                Test_SeLowBoxToken },
    { "SeAuditAlarm",                 Test_SeAuditAlarm },
    { "SeSecurityDirectory",          Test_SeSecurityDirectory },
    { "SeSaclParts",                  Test_SeSaclParts },
    { "FltMgrIo",                     Test_FltMgrIo },
    { "FltMgrVolInfo",                Test_FltMgrVolInfo },
    { "FltMgrExtras",                 Test_FltMgrExtras },
    { "FltMgrNames",                  Test_FltMgrNames },
    { "FltMgrScan",                   Test_FltMgrScan },
    { "FltMgrTx",                     Test_FltMgrTx },
    { "CmFlushReaders",               Test_CmFlushReaders },
    { "CmQueryMultipleValues",        Test_CmQueryMultipleValues },
    { "FsRtlUncProvider",             Test_FsRtlUncProvider },
    { "NtfsTxfRecovery",              Test_NtfsTxfRecovery },
    { "-FltMgrLoad",                  Test_FltMgrLoad }, // TODO: WIP/untested/crashes.
    { "-FltMgrReg",                   Test_FltMgrReg }, // TODO: WIP/untested/crashes.
    { "FltStab",                      Test_FltStab },
    { "HidPDescription",              Test_HidPDescription },
    { "IoAddDeviceUnload",            Test_IoAddDeviceUnload },
    { "IoStartStateOrder",            Test_IoStartStateOrder },
    { "DxgkAsyncStart",               Test_DxgkAsyncStart },
    { "DxgkBootDisplayOwner",         Test_DxgkBootDisplayOwner },
    { "DxgkDisplayOnlyRender",        Test_DxgkDisplayOnlyRender },
    { "DxgkDriverCapsOnce",           Test_DxgkDriverCapsOnce },
    { "DxgkEnumHeldRelations",        Test_DxgkEnumHeldRelations },
    { "DxgkPowerStart",               Test_DxgkPowerStart },
    { "DxgkWin32kHandOver",           Test_DxgkWin32kHandOver },
    { "DisplayClassInstall",          Test_DisplayClassInstall },
    { "IoAsyncStart",                 Test_IoAsyncStart },
    { "IoAsyncEnum",                  Test_IoAsyncEnum },
    { "IoFilterMessages",             Test_IoFilterMessages },
    { "IoFilterRequirements",         Test_IoFilterRequirements },
    { "IoFilterReregister",           Test_IoFilterReregister },
    { "IoCreateFile",                 Test_IoCreateFile },
    { "IoI8042StartInformation",      Test_IoI8042StartInformation },
    { "IoDeviceObject",               Test_IoDeviceObject },
    { "IoHandleAccess",               Test_IoHandleAccess },
    { "IoIs32bitProcess",             Test_IoIs32bitProcess },
    { "IoQueryDirectory",             Test_IoQueryDirectory },
    { "IoQueryEa",                    Test_IoQueryEa },
    { "IoRemoveIoCompletionCount",    Test_IoRemoveIoCompletionCount },
    { "-IoCustomTargetEvent",         Test_IoCustomTargetEvent },
    { "IoPlugPlayEvent",              Test_IoPlugPlayEvent },
    { "-IoDeviceTree",                Test_IoDeviceTree },
    { "-IoDriverDatabase",            Test_IoDriverDatabase },
    { "-IoDriverKey",                 Test_IoDriverKey },
    { "IoErrorLogRecord",             Test_IoErrorLogRecord },
    { "EtwWriteIrql",                 Test_EtwWriteIrql },
    { "-IoInterfaceOrder",            Test_IoInterfaceOrder },
    { "-IoMessageRestart",            Test_IoMessageRestart },
    { "IoPciOrphanPdo",               Test_IoPciOrphanPdo },
    { "-IoPciCompanion",              Test_IoPciCompanion },
    { "-IoPciStartLists",             Test_IoPciStartLists },
    { "-IoMessageRestartBlock",       Test_IoMessageRestartBlock },
    { "-IoRemovalPolicy",             Test_IoRemovalPolicy },
    { "-IoAffinityPolicy",            Test_IoAffinityPolicy },
    { "-IoAffinityPolicyXhci",        Test_IoAffinityPolicyXhci },
    { "-IoRemoveChildren",            Test_IoRemoveChildren },
    { "IoReadWrite",                  Test_IoReadWrite },
    { "IoPowerData",                  Test_IoPowerData },
    { "IoCancelOpen",                 Test_IoCancelOpen },
    { "IoSecureOpen",                 Test_IoSecureOpen },
    { "ExCpuSetInformation",          Test_ExCpuSetInformation },
    { "ExHandleInformation",          Test_ExHandleInformation },
    { "ExHandleListChurn",            Test_ExHandleListChurn },
    { "PsThreadCpuSets",              Test_PsThreadCpuSets },
    { "-KdBreakRequest",              Test_KdBreakRequest },
    { "KdDebugService",               Test_KdDebugService },
    { "KdLiveDump",                   Test_KdLiveDump },
    { "KdPullRemoteFile",             Test_KdPullRemoteFile },
    { "KsBusNotify",                  Test_KsBusNotify },
    { "IoRemoveChild",                Test_IoRemoveChild },
    { "IoClassRemove",                Test_IoClassRemove },
    { "-IoDisableVeto",               Test_IoDisableVeto },
    { "IoRemoveUnload",               Test_IoRemoveUnload },
    { "IoSwDeviceInUse",              Test_IoSwDeviceInUse },
    { "IoSwDeviceRemoveInUse",        Test_IoSwDeviceRemoveInUse },
    { "IoSwDeviceUninstallInUse",     Test_IoSwDeviceUninstallInUse },
    { "MmLoadedImageFile",            Test_MmLoadedImageFile },
    { "MmMapLockedPagesSpecifyCache", Test_MmMapLockedPagesSpecifyCache },
    { "MmSessionView",                Test_MmSessionView },
    { "MmSessionViewCommitted",       Test_MmSessionViewCommitted },
    { "NtCreateSection",              Test_NtCreateSection },
    { "NdisSgDma",                    Test_NdisSgDma },
    { "NdisCheckForHang",             Test_NdisCheckForHang },
    { "NdisMessageDpc",               Test_NdisMessageDpc },
    { "NdisMessageBlock",             Test_NdisMessageBlock },
    { "NdisMessageFallback",          Test_NdisMessageFallback },
    { "NdisMessageHold",              Test_NdisMessageHold },
    { "NtSystemDebugControl",         Test_NtSystemDebugControl },
    { "NtUserPhysicalPages",          Test_NtUserPhysicalPages },
    { "NtProcessClone",               Test_NtProcessClone },
    { "PoDisplayState",               Test_PoDisplayState },
    { "PoHibernate",                  Test_PoHibernate },
    { "PoSettingSession",             Test_PoSettingSession },
    { "PoSleepInformation",           Test_PoSleepInformation },
    { "PoExecutionState",             Test_PoExecutionState },
    { "PoSessionPowerInitUser",       Test_PoSessionPowerInitUser },
    { "PoSystemVideoStateUser",       Test_PoSystemVideoStateUser },
    { "-PoShutdownPersist",           Test_PoShutdownPersist },
    { "-PoShutdownTime",              Test_PoShutdownTime },
    { "-PoInitiatePowerAction",       Test_PoInitiatePowerAction },
    { "ExWddmPoFx",                    Test_ExWddmPoFx },
    { "PoBatteryState",                Test_PoBatteryState },
    { "PoFxState",                     Test_PoFxState },
    { "PoRequestPowerIrpIrql",         Test_PoRequestPowerIrpIrql },
    { "IoDeviceNumaNode",              Test_IoDeviceNumaNode },
    { "IoStartDependency",             Test_IoStartDependency },
    { "BatteryClassNotify",           Test_BatteryClassNotify },
    { "KsBda",                        Test_KsBda },
    { "KsPinInstances",               Test_KsPinInstances },
    { "KsPinKeepsFilter",             Test_KsPinKeepsFilter },
    { "KeWaitTerminate",              Test_KeWaitTerminate },
    { "PoIrp",                        Test_PoIrp },
    { "RtlAvlTree",                   Test_RtlAvlTree },
    { "RtlException",                 Test_RtlException },
    { "RtlGetVersion",                Test_RtlGetVersion },
    { "RtlIntSafe",                   Test_RtlIntSafe },
    { "RtlMemory",                    Test_RtlMemory },
    { "RtlRegistry",                  Test_RtlRegistry },
    { "RtlSehUnwind",                 Test_RtlSehUnwind },
    { "RtlSplayTree",                 Test_RtlSplayTree },
    { "RtlStack",                     Test_RtlStack },
    { "RtlStrSafe",                   Test_RtlStrSafe },
    { "RtlTokenMembership",           Test_RtlTokenMembership },
    { "SeLinkedPair",                 Test_SeLinkedPair },
    { "SeTokenLayout",                Test_SeTokenLayout },
    { "RtlUnicodeString",             Test_RtlUnicodeString },
    { "TcpIpTdi",                     Test_TcpIpTdi },
    { "TcpIpEcmp",                    Test_TcpIpEcmp },
    { "TcpIpOptions",                 Test_TcpIpOptions },
    { "TcpIpMptcp",                   Test_TcpIpMptcp },
    { "TcpIpConnect",                 Test_TcpIpConnect },
    { "TcpIpCancelReceive",           Test_TcpIpCancelReceive },
    { "WfpContext",                   Test_WfpContext },
    { "WfpBindRedirect",              Test_WfpBindRedirect },
    { "WfpBindRedirectV6",            Test_WfpBindRedirectV6 },
    { "WfpListen",                    Test_WfpListen },
    { "WskDatagram",                  Test_WskDatagram },
    { "WskName",                      Test_WskName },
    { "WfpTcp",                       Test_WfpTcp },
    { "WfpUdp",                       Test_WfpUdp },
    { "WfpState",                     Test_WfpState },
    { "WfpUser",                      Test_WfpUser },
#ifdef _M_AMD64
    { "KeContextSegments",            Test_KeContextSegments },
    { "KeNonCanonicalReturn",         Test_KeNonCanonicalReturn },
    { "KeSystemCallInt2E",            Test_KeSystemCallInt2E },
    { "RtlCaptureContextUM",          Test_RtlCaptureContext },
#endif
    { NULL,                           NULL },
};
