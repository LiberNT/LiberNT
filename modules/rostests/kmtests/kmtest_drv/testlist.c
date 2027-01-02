/*
 * PROJECT:     ReactOS kernel-mode tests
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Kernel-Mode Test Suite kernel-mode test list
 */

#include <kmt_test.h>

KMT_TESTFUNC Test_CddDisplay;
KMT_TESTFUNC Test_CmSecurity;
KMT_TESTFUNC Test_DxgkBootDisplayOwner;
KMT_TESTFUNC Test_DxgkDeviceWork;
KMT_TESTFUNC Test_DxgkHotPlugWork;
KMT_TESTFUNC Test_DxgkChildConnectionRecord;
KMT_TESTFUNC Test_DxgkChildDescriptor;
KMT_TESTFUNC Test_DxgkChildPanelRotation;
KMT_TESTFUNC Test_DxgkDisplayDetectControl;
KMT_TESTFUNC Test_DxgkPostDisplayHandoff;
KMT_TESTFUNC Test_DxgkStopScreen;
KMT_TESTFUNC Test_UsbAudioFunction;
KMT_TESTFUNC Test_UsbAudioMidi;
KMT_TESTFUNC Test_UsbAudioPace;
KMT_TESTFUNC Test_UsbAudioTopology;
KMT_TESTFUNC Test_WdSessionManager;
KMT_TESTFUNC Test_DxgkWin32kImports;
KMT_TESTFUNC Test_DxgkPresentMoves;
KMT_TESTFUNC Test_DxgkPresentUserSource;
KMT_TESTFUNC Test_MonitorBrightnessKey;
KMT_TESTFUNC Test_DxgkGpuVaAddress;
KMT_TESTFUNC Test_DxgkGpuVaPageTable;
KMT_TESTFUNC Test_DxgkGpuVaPte;
KMT_TESTFUNC Test_DxgkFenceOrdering;
KMT_TESTFUNC Test_DxgkMonitoredFence;
KMT_TESTFUNC Test_DxgkPeriodicFence;
KMT_TESTFUNC Test_DxgkPagingOperation;
KMT_TESTFUNC Test_DxgkPagingMultipass;
KMT_TESTFUNC Test_DxgkResidencyBudget;
KMT_TESTFUNC Test_DxgkResidencyReference;
KMT_TESTFUNC Test_DxgkOfferReclaim;
KMT_TESTFUNC Test_DxgkAllocationList;
KMT_TESTFUNC Test_DxgkPatchLocation;
KMT_TESTFUNC Test_DxgkDmaRing;
KMT_TESTFUNC Test_DxgkVidPnTopology;
KMT_TESTFUNC Test_DxgkVidPnModeSet;
KMT_TESTFUNC Test_DxgkFlipQueue;
KMT_TESTFUNC Test_DxgkPointerShape;
KMT_TESTFUNC Test_DxgkDeviceMap;
KMT_TESTFUNC Test_DxgkHandleTable;
KMT_TESTFUNC Test_DxgkAdapterCaps;
KMT_TESTFUNC Test_DxgkNodeAffinity;
KMT_TESTFUNC Test_DxgkNodeStatistics;
KMT_TESTFUNC Test_DxgkTdrPolicy;
KMT_TESTFUNC Test_DxgkSharedPower;
KMT_TESTFUNC Test_DxgkFenceConcurrency;
KMT_TESTFUNC Test_DxgkGpuFaultPolicy;
KMT_TESTFUNC Test_DxgkKeyedMutex;
KMT_TESTFUNC Test_DxgkCoreConcurrency;
KMT_TESTFUNC Test_DxgkContextSync;
KMT_TESTFUNC Test_DxgkPresentQueue;
KMT_TESTFUNC Test_DxgkVsyncPower;
KMT_TESTFUNC Test_Rpi5Vc4Pointer;
KMT_TESTFUNC Test_DxgkSyncWait;
KMT_TESTFUNC Test_DxgkTrackedWork;
KMT_TESTFUNC Test_DxgkVidMmDestroy;
KMT_TESTFUNC Test_DxgkVidMmWorkerDrain;
KMT_TESTFUNC Test_DxgkHostAperture;
KMT_TESTFUNC Test_DxgkrnlPublicExports;
KMT_TESTFUNC Test_Dxgmms2ContextStream;
KMT_TESTFUNC Test_Dxgmms2Scheduler;
KMT_TESTFUNC Test_Dxgmms2Timeline;
KMT_TESTFUNC Test_Dxgmms2VidMm;
#ifdef KMT_DXGK_WDDM_ABI
KMT_TESTFUNC Test_DxgkWddmAbi;
#endif
#ifdef KMT_KCSAN
KMT_TESTFUNC Test_KernelRaceLookaside;
KMT_TESTFUNC Test_KernelRaceSampling;
#endif
#ifdef KMT_KASAN
KMT_TESTFUNC Test_KernelPoolShadow;
#endif
#ifdef KMT_KUBSAN
KMT_TESTFUNC Test_KubsanHandlers;
#endif
#ifdef KMT_SOFTGPU_GPUVA_ISOLATION
KMT_TESTFUNC Test_SoftGpuGpuVaIsolation;
#endif
#ifdef KMT_SOFTGPU_2D_POLICY
KMT_TESTFUNC Test_SoftGpu2DPolicy;
#endif
#ifdef KMT_SOFTGPU_VIDPN_POLICY
KMT_TESTFUNC Test_SoftGpuVidPnPolicy;
#endif
#ifdef KMT_SOFTGPU_VSYNC_POLICY
KMT_TESTFUNC Test_SoftGpuSlabHandoff;
KMT_TESTFUNC Test_SoftGpuVsyncPolicy;
#endif
KMT_TESTFUNC Test_Example;
KMT_TESTFUNC Test_ExAuxKlibFirmwareTable;
KMT_TESTFUNC Test_ExCallback;
KMT_TESTFUNC Test_ExDoubleList;
KMT_TESTFUNC Test_ExEnumHandleTable;
KMT_TESTFUNC Test_ExFastMutex;
KMT_TESTFUNC Test_ExHardError;
KMT_TESTFUNC Test_ExHardErrorInteractive;
KMT_TESTFUNC Test_ExHardErrorMode;
KMT_TESTFUNC Test_ExInterlocked;
KMT_TESTFUNC Test_ExPoolBench;
KMT_TESTFUNC Test_ExPool2;
KMT_TESTFUNC Test_ExPools;
KMT_TESTFUNC Test_ExCallbackExtra;
KMT_TESTFUNC Test_ExFastMutexExtra;
KMT_TESTFUNC Test_ExLookaside;
KMT_TESTFUNC Test_ExPoolExtra;
KMT_TESTFUNC Test_ExProbeForWrite;
KMT_TESTFUNC Test_ExAutoExpandPushLock;
KMT_TESTFUNC Test_IoGenericIrpExtension;
KMT_TESTFUNC Test_ExTryQueueWorkItem;
KMT_TESTFUNC Test_ExUnblockPushLock;
KMT_TESTFUNC Test_KeCalloutStack;
KMT_TESTFUNC Test_SeQuerySecurityAttributes;
KMT_TESTFUNC Test_SeAccessCheckVariants;
KMT_TESTFUNC Test_PoCoalescingCallback;
KMT_TESTFUNC Test_IoMiniCompletionPacket;
KMT_TESTFUNC Test_KeSweepLocalCaches;
KMT_TESTFUNC Test_PsSiloIdentifier;
KMT_TESTFUNC Test_ExCacheAwarePushLock;
KMT_TESTFUNC Test_EmErrataManager;
KMT_TESTFUNC Test_HalFlushIoBuffers;
KMT_TESTFUNC Test_ExPushLockConvert;
KMT_TESTFUNC Test_RtlInterlockedBitRun;
KMT_TESTFUNC Test_KdPowerHandler;
KMT_TESTFUNC Test_IoActivityTracing;
KMT_TESTFUNC Test_RtlProcessTrustLabelAce;
KMT_TESTFUNC Test_ExFastResource;
KMT_TESTFUNC Test_KeTimer2;
KMT_TESTFUNC Test_RtlKernelExtras2;
KMT_TESTFUNC Test_SeKernelExtras2;
KMT_TESTFUNC Test_SeStringSid2;
KMT_TESTFUNC Test_SeLinkedToken2;
KMT_TESTFUNC Test_SeAccessInformation2;
KMT_TESTFUNC Test_PsKernelExtras2;
KMT_TESTFUNC Test_IoKernelExtras2;
KMT_TESTFUNC Test_FsRtlNotifyLite;
KMT_TESTFUNC Test_IoBoostAndBootDevice;
KMT_TESTFUNC Test_PoFxDeviceRelation;
KMT_TESTFUNC Test_SeStringSidNames2;
KMT_TESTFUNC Test_WheaFatalReport;
KMT_TESTFUNC Test_IoStartDependencyReserve;
KMT_TESTFUNC Test_IoStartDependencyResolve;
KMT_TESTFUNC Test_ExPushLock;
KMT_TESTFUNC Test_ExPriorityRegionShared;
KMT_TESTFUNC Test_ExResourceExtra;
KMT_TESTFUNC Test_ExResourceStress;
KMT_TESTFUNC Test_ExTimerExtra;
KMT_TESTFUNC Test_ExTimerInvalidAttributes;
KMT_TESTFUNC Test_ExTimerCombinedAttributes;
KMT_TESTFUNC Test_ExTimeZone;
KMT_TESTFUNC Test_ExHeadless;
KMT_TESTFUNC Test_ExLicenseDif;
KMT_TESTFUNC Test_IoArbiter;
KMT_TESTFUNC Test_IoFileSystemPriority;
KMT_TESTFUNC Test_IoLargeMemoryResource;
KMT_TESTFUNC Test_IoCancelKM;
KMT_TESTFUNC Test_IoCloseIrqlKM;
KMT_TESTFUNC Test_PsProcessInfo;
KMT_TESTFUNC Test_PsProtection;
KMT_TESTFUNC Test_PsEnergy;
KMT_TESTFUNC Test_PsTls;
KMT_TESTFUNC Test_PsSilo;
KMT_TESTFUNC Test_ObTagged;
KMT_TESTFUNC Test_KeRcu;
KMT_TESTFUNC Test_ExExtrasRundownClassic;
KMT_TESTFUNC Test_ExExtrasFirmware;
KMT_TESTFUNC Test_ExExtrasRcu;
KMT_TESTFUNC Test_ExExtrasPool;
KMT_TESTFUNC Test_ExExtrasPrm;
KMT_TESTFUNC Test_ExWorkerOnDemand;
KMT_TESTFUNC Test_PoExtras;
KMT_TESTFUNC Test_MmExtras;
KMT_TESTFUNC Test_MmExtrasMapViewEx;
KMT_TESTFUNC Test_MmMapMdlTwice;
KMT_TESTFUNC Test_SeExtras;
KMT_TESTFUNC Test_IoExtrasFile;
KMT_TESTFUNC Test_IoExtrasIrp;
KMT_TESTFUNC Test_IoExtrasWork;
KMT_TESTFUNC Test_IoExtrasBootDisk;
KMT_TESTFUNC Test_IoExtrasPriority;
KMT_TESTFUNC Test_IoExtrasPropagate;
KMT_TESTFUNC Test_IoExtrasRedirection;
KMT_TESTFUNC Test_IoExtrasKsr;
KMT_TESTFUNC Test_RtlExtras;
KMT_TESTFUNC Test_FsRtlExtrasMcb;
KMT_TESTFUNC Test_FsRtlExtrasTunnel;
KMT_TESTFUNC Test_FsRtlExtrasNames;
KMT_TESTFUNC Test_FsRtlExtrasMisc;
KMT_TESTFUNC Test_FsRtlExtrasVdl;
KMT_TESTFUNC Test_FsRtlExtrasEcpIrp;
KMT_TESTFUNC Test_FsRtlExtrasNotify;
KMT_TESTFUNC Test_WheaApi;
KMT_TESTFUNC Test_PsAvailableCpus;
KMT_TESTFUNC Test_PsPrefetching;
KMT_TESTFUNC Test_KeDpcWatchdog;
KMT_TESTFUNC Test_IoDevicePropertyData;
KMT_TESTFUNC Test_KsAvCapture;
KMT_TESTFUNC Test_KsAvClock;
KMT_TESTFUNC Test_KsAvClones;
KMT_TESTFUNC Test_KsAvConnected;
KMT_TESTFUNC Test_KsAvDevice;
KMT_TESTFUNC Test_KsAvEarlyOpen;
KMT_TESTFUNC Test_KsAvFilter;
KMT_TESTFUNC Test_KsAvFrames;
KMT_TESTFUNC Test_KsAvPin;
KMT_TESTFUNC Test_KsAvPinKinds;
KMT_TESTFUNC Test_KsAvPinStop;
KMT_TESTFUNC Test_KsAvPower;
KMT_TESTFUNC Test_KseShim;
KMT_TESTFUNC Test_KseDeviceData;
KMT_TESTFUNC Test_PsPropertyThread;
KMT_TESTFUNC Test_PsPropertyJob;
KMT_TESTFUNC Test_PsPropertyThreadExit;
KMT_TESTFUNC Test_PsPropertyDispatch;
KMT_TESTFUNC Test_PsModern;
KMT_TESTFUNC Test_PsModernIdentity;
KMT_TESTFUNC Test_PsModernPolicy;
KMT_TESTFUNC Test_PsModernPriority;
KMT_TESTFUNC Test_PsWin32kPriorityFloor;
KMT_TESTFUNC Test_PsWin32kPriorityFloorScheduling;
KMT_TESTFUNC Test_PsThreadPriorityBoost;
KMT_TESTFUNC Test_PsUnEstablishWin32Callouts;
KMT_TESTFUNC Test_PsWddmFault;
KMT_TESTFUNC Test_PsWddmWindow;
KMT_TESTFUNC Test_PsWin32Callouts;
KMT_TESTFUNC Test_PsWin32Thread;
KMT_TESTFUNC Test_RtlStringSupportKM;
#ifdef KMT_SMP_TESTS
KMT_TESTFUNC Test_KeArm64Apc;
KMT_TESTFUNC Test_KeArm64Dispatcher;
KMT_TESTFUNC Test_KeArm64WakePlacement;
KMT_TESTFUNC Test_KeArm64Interrupt;
KMT_TESTFUNC Test_KeArm64IpiBroadcast;
KMT_TESTFUNC Test_KeArm64ProcessorChange;
KMT_TESTFUNC Test_KeArm64Numa;
KMT_TESTFUNC Test_KeArm64DpcImportance;
KMT_TESTFUNC Test_KeArm64Smp;
KMT_TESTFUNC Test_KeArm64Smt;
KMT_TESTFUNC Test_KeArm64SubNodeSched;
KMT_TESTFUNC Test_KeArm64ThreadProcess;
KMT_TESTFUNC Test_KeArm64AffinityEx;
KMT_TESTFUNC Test_KeArm64SpinLock;
#endif
#ifdef KMT_WIN11_TESTS
KMT_TESTFUNC Test_Win11NewKM;
KMT_TESTFUNC Test_MmWin11KM;
KMT_TESTFUNC Test_MmMdlWin11KM;
KMT_TESTFUNC Test_MmPoolWin11KM;
KMT_TESTFUNC Test_MmSectionWin11KM;
KMT_TESTFUNC Test_MmPteWin11KM;
#endif
KMT_TESTFUNC Test_ExResource;
KMT_TESTFUNC Test_ExResourceDeleteHeld;
KMT_TESTFUNC Test_ExResourceBoost;
KMT_TESTFUNC Test_ExLockOwnerResource;
KMT_TESTFUNC Test_ExLockOwnerFast;
KMT_TESTFUNC Test_ExLockOwnerOther;
KMT_TESTFUNC Test_ExResourceBoostOwnerPointer;
KMT_TESTFUNC Test_ExRundown;
KMT_TESTFUNC Test_ExSequencedList;
KMT_TESTFUNC Test_ExSingleList;
KMT_TESTFUNC Test_ExSystemInformation;
KMT_TESTFUNC Test_ExModuleInformation;
KMT_TESTFUNC Test_ExSystemTimeCallback;
KMT_TESTFUNC Test_ExTimer;
KMT_TESTFUNC Test_ExUuid;
KMT_TESTFUNC Test_CcLazyWriter;
KMT_TESTFUNC Test_FsRtlDissect;
KMT_TESTFUNC Test_FsRtlExpression;
KMT_TESTFUNC Test_FsRtlLegal;
KMT_TESTFUNC Test_FsRtlMcb;
KMT_TESTFUNC Test_FsRtlPerFileObjectContext;
KMT_TESTFUNC Test_FsRtlQueryFileLock;
KMT_TESTFUNC Test_FsRtlRemoveDotsFromPath;
KMT_TESTFUNC Test_FsRtlSectionLock;
KMT_TESTFUNC Test_FsRtlKernelEa;
KMT_TESTFUNC Test_FsRtlTunnel;
KMT_TESTFUNC Test_FsRtlVolumeNotify;
#if defined(_M_IX86) || defined(_M_AMD64)
KMT_TESTFUNC Test_AcpiPciLinkRouting;
KMT_TESTFUNC Test_HalBusData;
KMT_TESTFUNC Test_HalMessageState;
KMT_TESTFUNC Test_HalPortIo;
#endif
KMT_TESTFUNC Test_HalAcpiCache;
KMT_TESTFUNC Test_HalBusDataIrql;
KMT_TESTFUNC Test_HalDmaAlignment;
KMT_TESTFUNC Test_HalDmaMapRegisters;
KMT_TESTFUNC Test_HdAudBusInterface;
KMT_TESTFUNC Test_KsClockFunctions;
KMT_TESTFUNC Test_KsClockObject;
KMT_TESTFUNC Test_KsClockTimes;
KMT_TESTFUNC Test_KsCreateItems;
KMT_TESTFUNC Test_KsCreateAllocatorRequest;
KMT_TESTFUNC Test_KsCreateClockRequest;
KMT_TESTFUNC Test_KsCreateNodeRequest;
KMT_TESTFUNC Test_KsCreateRequest;
KMT_TESTFUNC Test_KsDefaultAllocator;
KMT_TESTFUNC Test_KsDefaultClock;
KMT_TESTFUNC Test_KsDefaults;
KMT_TESTFUNC Test_KsEvent;
KMT_TESTFUNC Test_KsFastRequests;
KMT_TESTFUNC Test_KsHandlers;
KMT_TESTFUNC Test_KsIrpQueue;
KMT_TESTFUNC Test_KsMergeTables;
KMT_TESTFUNC Test_KsMethod;
KMT_TESTFUNC Test_KsMethodFlags;
KMT_TESTFUNC Test_KsQuietHandlers;
KMT_TESTFUNC Test_KsOwnItems;
KMT_TESTFUNC Test_KsListQuery;
KMT_TESTFUNC Test_KsObjectHeader;
KMT_TESTFUNC Test_KsPinIntersection;
KMT_TESTFUNC Test_KsPinProperties;
KMT_TESTFUNC Test_KsProbeAgain;
KMT_TESTFUNC Test_KsProbeExtra;
KMT_TESTFUNC Test_KsProbeModify;
KMT_TESTFUNC Test_KsProbeNothing;
KMT_TESTFUNC Test_KsProbeRead;
KMT_TESTFUNC Test_KsProbeSizes;
KMT_TESTFUNC Test_KsProbeWrite;
KMT_TESTFUNC Test_KsProperty;
KMT_TESTFUNC Test_KsPropertyFlags;
KMT_TESTFUNC Test_KsRegistry;
KMT_TESTFUNC Test_KsResource;
KMT_TESTFUNC Test_KsSecurityLock;
KMT_TESTFUNC Test_KsSpecific;
KMT_TESTFUNC Test_KsStackDepth;
KMT_TESTFUNC Test_KsTopologyProperties;
KMT_TESTFUNC Test_KsWorker;
KMT_TESTFUNC Test_KsBag;
KMT_TESTFUNC Test_KsBusNotifyEnd;
KMT_TESTFUNC Test_KsBusNotifyStart;
KMT_TESTFUNC Test_KsClassObjects;
KMT_TESTFUNC Test_KsAvFactory;
KMT_TESTFUNC Test_KsAvEvents;
KMT_TESTFUNC Test_KsAggregate;
KMT_TESTFUNC Test_KsUnknown;
KMT_TESTFUNC Test_KsFile;
KMT_TESTFUNC Test_KsFileInformation;
KMT_TESTFUNC Test_KsFraming;
KMT_TESTFUNC Test_KsAvInject;
KMT_TESTFUNC Test_KsAvIrpReturn;
KMT_TESTFUNC Test_KsAvLock;
KMT_TESTFUNC Test_KsAvObject;
KMT_TESTFUNC Test_KsAvGate;
KMT_TESTFUNC Test_KsAvGateOfPin;
KMT_TESTFUNC Test_KsAvHandshake;
KMT_TESTFUNC Test_KsAvProcess;
KMT_TESTFUNC Test_KsAvSource;
KMT_TESTFUNC Test_KsAvTimeout;
KMT_TESTFUNC Test_KsAvTopology;
KMT_TESTFUNC Test_DrmContent;
KMT_TESTFUNC Test_PcMidi;
KMT_TESTFUNC Test_PcPorts;
KMT_TESTFUNC Test_PcAdapter;
KMT_TESTFUNC Test_PcForward;
KMT_TESTFUNC Test_PcStart;
KMT_TESTFUNC Test_PcResources;
KMT_TESTFUNC Test_PcRuntimePower;
KMT_TESTFUNC Test_PcServiceGroup;
KMT_TESTFUNC Test_PcTime;
KMT_TESTFUNC Test_PcWaveCyclic;
KMT_TESTFUNC Test_PcWavePci;
KMT_TESTFUNC Test_PcWaveRT;
KMT_TESTFUNC Test_HalRealTimeClock;
KMT_TESTFUNC Test_HalSystemInfo;
KMT_TESTFUNC Test_IoContainerId;
KMT_TESTFUNC Test_IoRootPdo;
KMT_TESTFUNC Test_IoDriverKeyOpen;
KMT_TESTFUNC Test_IoDriverState;
KMT_TESTFUNC Test_IoAllocateIrpEx;
KMT_TESTFUNC Test_IoDriverSection;
KMT_TESTFUNC Test_IoGetRequestorProcess;
KMT_TESTFUNC Test_IoCreateDeviceSecure;
KMT_TESTFUNC Test_IoDeleteDeviceName;
KMT_TESTFUNC Test_IoReadPartitionTable;
KMT_TESTFUNC Test_IoPciMessageEnable;
KMT_TESTFUNC Test_IoPagingIrpRetire;
KMT_TESTFUNC Test_IoCreateFile;
KMT_TESTFUNC Test_IoCreateFileAccessCheck;
KMT_TESTFUNC Test_IoCreateSystemThread;
KMT_TESTFUNC Test_IoCustomTargetEventReport;
KMT_TESTFUNC Test_IoPlugPlayEventReport;
KMT_TESTFUNC Test_IoDeviceInterface;
KMT_TESTFUNC Test_IoEnumerateDeviceObjectList;
KMT_TESTFUNC Test_IoQueryFileDosDeviceName;
KMT_TESTFUNC Test_IoDeviceTextProperties;
KMT_TESTFUNC Test_IoDeviceSecurity;
KMT_TESTFUNC Test_IoEvent;
KMT_TESTFUNC Test_IoInterfaceDisable;
KMT_TESTFUNC Test_IoInterfaceDirectory;
KMT_TESTFUNC Test_IoInterfaceOrderCheck;
KMT_TESTFUNC Test_IoResourceSearch;
KMT_TESTFUNC Test_IoMessageInterruptClaim;
KMT_TESTFUNC Test_IoCreateDriverContext;
KMT_TESTFUNC Test_IoCreateDriverImage;
KMT_TESTFUNC Test_IoBuildFsdRequest;
KMT_TESTFUNC Test_IoDefaultDispatch;
KMT_TESTFUNC Test_PciLineInterrupt;
KMT_TESTFUNC Test_IoStorageDumpPath;
KMT_TESTFUNC Test_IoWmiAcpi;
KMT_TESTFUNC Test_ZwWriteFileAppend;
KMT_TESTFUNC Test_IoFilesystem;
KMT_TESTFUNC Test_IoInterrupt;
KMT_TESTFUNC Test_IoIommu;
KMT_TESTFUNC Test_InbvVirtualFrameBuffer;
KMT_TESTFUNC Test_IoIrp;
KMT_TESTFUNC Test_IoWaitCompletionPacket;
KMT_TESTFUNC Test_ExWorkItem;
KMT_TESTFUNC Test_ExWddm;
KMT_TESTFUNC Test_ExWddmAvl;
KMT_TESTFUNC Test_ExWddmEnergy;
KMT_TESTFUNC Test_ExWddmFault;
KMT_TESTFUNC Test_ExWddmInbv;
#ifdef KMT_KSR_APISET
KMT_TESTFUNC Test_ExWddmKsr;
KMT_TESTFUNC Test_ExWddmKsrLoad;
#endif
KMT_TESTFUNC Test_ExWddmPower;
KMT_TESTFUNC Test_ExWddmPoFx;
KMT_TESTFUNC Test_ExWddmPlatform;
KMT_TESTFUNC Test_ExWddmProviders;
KMT_TESTFUNC Test_ExWddmRotate;
KMT_TESTFUNC Test_ExWddmRotateValid;
KMT_TESTFUNC Test_ExWddmRtl;
KMT_TESTFUNC Test_ExWddmTls;
KMT_TESTFUNC Test_ExWddmWindow;
KMT_TESTFUNC Test_IoMdl;
KMT_TESTFUNC Test_IoModern;
KMT_TESTFUNC Test_IoDeviceNumaNode;
KMT_TESTFUNC Test_IoReportRootDevice;
#if defined(_M_IX86) || defined(_M_AMD64)
KMT_TESTFUNC Test_IoTimerKM;
#endif
KMT_TESTFUNC Test_IoVolume;
KMT_TESTFUNC Test_IoVolumeFullSizeEx;
KMT_TESTFUNC Test_KdBootLog;
KMT_TESTFUNC Test_KdBreakContinue;
KMT_TESTFUNC Test_KdFreezeThaw;
KMT_TESTFUNC Test_KdTimeSlipEvent;
KMT_TESTFUNC Test_KdTransportModule;
KMT_TESTFUNC Test_KdbSchedulerCommands;
KMT_TESTFUNC Test_KdbDeviceCommands;
KMT_TESTFUNC Test_KdbCliCommands;
KMT_TESTFUNC Test_KdbObjectCommands;
KMT_TESTFUNC Test_KdbRunControl;
KMT_TESTFUNC Test_KdbMemoryCommands;
KMT_TESTFUNC Test_KdbContextCommands;
KMT_TESTFUNC Test_KdbLocks;
KMT_TESTFUNC Test_KdbThreadApc;
KMT_TESTFUNC Test_KdChangeOption;
KMT_TESTFUNC Test_KdBootDebugger;
KMT_TESTFUNC Test_KdComPortInUse;
KMT_TESTFUNC Test_KdbSystemBreak;
KMT_TESTFUNC Test_KdShutdownCrash;
KMT_TESTFUNC Test_KdDebuggerDataBlock;
KMT_TESTFUNC Test_KdDebuggerPresent;
KMT_TESTFUNC Test_KdPrintComponent;
KMT_TESTFUNC Test_KdPrintStatus;
KMT_TESTFUNC Test_KdSystemDebugControl;
KMT_TESTFUNC Test_KdUsbNetRules;
KMT_TESTFUNC Test_KsecBcrypt;
KMT_TESTFUNC Test_KsecBcryptKeyPair;
KMT_TESTFUNC Test_KsecBcryptSign;
KMT_TESTFUNC Test_KsecEntropySource;
KMT_TESTFUNC Test_KeWddmExports;
KMT_TESTFUNC Test_KeWin32kImports;
KMT_TESTFUNC Test_KeApc;
KMT_TESTFUNC Test_KeApcInject;
KMT_TESTFUNC Test_KeApcScheduling;
KMT_TESTFUNC Test_KeApcQueueTransitions;
KMT_TESTFUNC Test_KeDpcQueueTransitions;
#ifdef _M_AMD64
KMT_TESTFUNC Test_KeSaveDebugRegisters;
KMT_TESTFUNC Test_KeSwitchReaper;
KMT_TESTFUNC Test_KeXState;
KMT_TESTFUNC Test_KeSwitchSelfWake;
KMT_TESTFUNC Test_KeTrapDebugRegisters;
KMT_TESTFUNC Test_KeTrapFilterX87;
KMT_TESTFUNC Test_KeStandbySteal;
#endif
KMT_TESTFUNC Test_KeDeferredReady;
KMT_TESTFUNC Test_KeIdleSteal;
KMT_TESTFUNC Test_KeCacheInvalidation;
KMT_TESTFUNC Test_KeCrashDumpHeader;
KMT_TESTFUNC Test_KePersistentThreadState;
KMT_TESTFUNC Test_KeClockHeldOff;
KMT_TESTFUNC Test_KeClockKeepAlive;
KMT_TESTFUNC Test_KeClockWatchdog;
KMT_TESTFUNC Test_KeModern;
#ifdef _M_ARM64
KMT_TESTFUNC Test_HalCrashDumpRegisters;
KMT_TESTFUNC Test_HalArm64Ipi;
KMT_TESTFUNC Test_HalArm64Layout;
KMT_TESTFUNC Test_HalArm64Stage1;
KMT_TESTFUNC Test_HalArm64Stage2;
KMT_TESTFUNC Test_HalArm64Stage3;
KMT_TESTFUNC Test_HalArm64Stage4;
KMT_TESTFUNC Test_HalArm64Stage5;
KMT_TESTFUNC Test_KdArm64Layout;
KMT_TESTFUNC Test_KeArm64;
KMT_TESTFUNC Test_KeArm64PmrMigration;
KMT_TESTFUNC Test_KeArm64Frames;
KMT_TESTFUNC Test_KeArm64Intrinsics;
KMT_TESTFUNC Test_KeArm64IpiPreemption;
KMT_TESTFUNC Test_KeArm64Irql;
KMT_TESTFUNC Test_KeArm64LoaderCache;
KMT_TESTFUNC Test_KeArm64PcrPrcb;
KMT_TESTFUNC Test_KeArm64Profile;
KMT_TESTFUNC Test_RtlArm64Context;
KMT_TESTFUNC Test_RtlArm64UnwindLayout;
KMT_TESTFUNC Test_KeArm64DpcIpi;
KMT_TESTFUNC Test_UsbXhciArm64DmaMemory;
#endif
KMT_TESTFUNC Test_KeDeviceQueue;
KMT_TESTFUNC Test_KeDpc;
KMT_TESTFUNC Test_KeDpcFlush;
KMT_TESTFUNC Test_KeDpcInsertRace;
KMT_TESTFUNC Test_KeDpcReadyThread;
KMT_TESTFUNC Test_KeDpcRemove;
KMT_TESTFUNC Test_KeDriverExports;
KMT_TESTFUNC Test_KeEvent;
KMT_TESTFUNC Test_KeExpandKernelStack;
KMT_TESTFUNC Test_KeFloatPointState;
KMT_TESTFUNC Test_KeGuardedMutex;
KMT_TESTFUNC Test_CmBootFlush;
KMT_TESTFUNC Test_CmSaveKeyFlush;
KMT_TESTFUNC Test_CmCallbacks;
KMT_TESTFUNC Test_CmTransactions;
KMT_TESTFUNC Test_CmKeyKM;
KMT_TESTFUNC Test_CmVolatileParent;
KMT_TESTFUNC Test_EtwRegisterKM;
KMT_TESTFUNC Test_EtwSessionKM;
KMT_TESTFUNC Test_EtwSessionIrqlKM;
KMT_TESTFUNC Test_PcwKM;
KMT_TESTFUNC Test_WmiEventKM;
KMT_TESTFUNC Test_EtwWriteIrqlKM;
KMT_TESTFUNC Test_IoBuildIoctlKM;
KMT_TESTFUNC Test_IoCsqKM;
KMT_TESTFUNC Test_IoNullDeviceKM;
KMT_TESTFUNC Test_ZwDuplicateKM;
KMT_TESTFUNC Test_ZwFileKM;
KMT_TESTFUNC Test_ZwStubLayout;
KMT_TESTFUNC Test_KeIpiKM;
KMT_TESTFUNC Test_KeBroadcastDpc;
KMT_TESTFUNC Test_KePrcbAddress;
KMT_TESTFUNC Test_KeIrql;
KMT_TESTFUNC Test_KeMutex;
KMT_TESTFUNC Test_KeAffinityKM;
KMT_TESTFUNC Test_KeBugCheckCbKM;
KMT_TESTFUNC Test_KeBugCheckStop;
KMT_TESTFUNC Test_KeBadInstructionPointer;
KMT_TESTFUNC Test_KeKernelStackOverflow;
KMT_TESTFUNC Test_KeServiceTable;
KMT_TESTFUNC Test_PsCidTable;
KMT_TESTFUNC Test_KeSystemThreadException;
KMT_TESTFUNC Test_KeUnhandledException;
KMT_TESTFUNC Test_KePcr;
KMT_TESTFUNC Test_KePerformanceCounter;
KMT_TESTFUNC Test_RtlImageKM;
KMT_TESTFUNC Test_CrtSecureKM;
KMT_TESTFUNC Test_CrtSecureKMNarrow;
KMT_TESTFUNC Test_RtlQueryRegistryKM;
KMT_TESTFUNC Test_RtlChunksKM;
KMT_TESTFUNC Test_RtlImageResourcesKM;
KMT_TESTFUNC Test_RtlRandomKM;
KMT_TESTFUNC Test_ZwSystemInfoKM;
KMT_TESTFUNC Test_KePulseWaiter;
KMT_TESTFUNC Test_KeQueue;
KMT_TESTFUNC Test_KeSemaphore;
KMT_TESTFUNC Test_KeProcessStackCount;
KMT_TESTFUNC Test_KeCycleTime;
KMT_TESTFUNC Test_KeQueryBasePriority;
KMT_TESTFUNC Test_KeProcessor;
KMT_TESTFUNC Test_KePriorityRaise;
KMT_TESTFUNC Test_KeQuantumBalance;
KMT_TESTFUNC Test_KeQuantumEnd;
KMT_TESTFUNC Test_KeShouldYieldProcessor;
KMT_TESTFUNC Test_KeSpinLock;
KMT_TESTFUNC Test_KeThreadedDpc;
KMT_TESTFUNC Test_KeTime;
KMT_TESTFUNC Test_KeTimer2KM;
KMT_TESTFUNC Test_KeUnalignedAccess;
KMT_TESTFUNC Test_MmSecureKM;
KMT_TESTFUNC Test_KeTimer;
KMT_TESTFUNC Test_KeWaitMultiple;
KMT_TESTFUNC Test_KernelType;
KMT_TESTFUNC Test_MmAllocateContiguousNode;
KMT_TESTFUNC Test_MmAllocatePagesReclaim;
KMT_TESTFUNC Test_MmContiguousAfterBurst;
KMT_TESTFUNC Test_MmContiguousCacheTypes;
KMT_TESTFUNC Test_MmMdl;
KMT_TESTFUNC Test_MmMdlDispatch;
KMT_TESTFUNC Test_MmMdlPagingRead;
KMT_TESTFUNC Test_MmLargePages;
KMT_TESTFUNC Test_MmSection;
KMT_TESTFUNC Test_MmSectionPartition;
KMT_TESTFUNC Test_MmSystemViewCache;
KMT_TESTFUNC Test_MmSystemViewSpace;
KMT_TESTFUNC Test_MmDriverImageAddress;
KMT_TESTFUNC Test_MmUnloadedDrivers;
KMT_TESTFUNC Test_MmWddmRanges;
KMT_TESTFUNC Test_MmPhysicalAddressRace;
KMT_TESTFUNC Test_MmWddmRotate;
KMT_TESTFUNC Test_MmWddmRotateValid;
KMT_TESTFUNC Test_MmReservedMapping;
KMT_TESTFUNC Test_MmSelfMap;
KMT_TESTFUNC Test_MmUserLayout;
KMT_TESTFUNC Test_MmLoaderBlock;
KMT_TESTFUNC Test_NdisIfProvider;
KMT_TESTFUNC Test_NdisRwLock;
KMT_TESTFUNC Test_NdisWdiIhvResponse;
KMT_TESTFUNC Test_NdisWdiStationCaps;
KMT_TESTFUNC Test_NdisProcessorGroup;
KMT_TESTFUNC Test_NdisLegacyHelpers;
KMT_TESTFUNC Test_NdisMiniportCharacteristics;
KMT_TESTFUNC Test_NdisWriteEventLogEntry;
KMT_TESTFUNC Test_NpfsConnect;
KMT_TESTFUNC Test_NpfsCreate;
KMT_TESTFUNC Test_NpfsFileInfo;
KMT_TESTFUNC Test_NpfsReadWrite;
KMT_TESTFUNC Test_NpfsVolumeInfo;
KMT_TESTFUNC Test_ObCallbacks;
KMT_TESTFUNC Test_ObHandle;
KMT_TESTFUNC Test_ObQuery;
KMT_TESTFUNC Test_ObReference;
KMT_TESTFUNC Test_ObSecurity;
KMT_TESTFUNC Test_ObDriveLink;
KMT_TESTFUNC Test_ObSymbolicLink;
KMT_TESTFUNC Test_ObType;
KMT_TESTFUNC Test_ObTypeClean;
KMT_TESTFUNC Test_ObTypeNoClean;
KMT_TESTFUNC Test_ObTypes;
KMT_TESTFUNC Test_PoDisplayStateOff;
KMT_TESTFUNC Test_PoDisplayStateOn;
KMT_TESTFUNC Test_PoPowerButton;
KMT_TESTFUNC Test_PoSettingSession;
KMT_TESTFUNC Test_PoSessionPowerInit;
KMT_TESTFUNC Test_PoSystemVideoState;
KMT_TESTFUNC Test_PoSetSystemState;
KMT_TESTFUNC Test_PoSleepInformation;
KMT_TESTFUNC Test_PoPepVersions;
KMT_TESTFUNC Test_PoBatteryState;
KMT_TESTFUNC Test_PoFxState;
KMT_TESTFUNC Test_PoRequestPowerIrpIrql;
KMT_TESTFUNC Test_PoPowerLimit;
KMT_TESTFUNC Test_TmTransactions;
KMT_TESTFUNC Test_PoDefinedPowerSetting;
KMT_TESTFUNC Test_PoPowerSettings;
KMT_TESTFUNC Test_PoThermalFanSpeed;
KMT_TESTFUNC Test_PoThermalZone;
KMT_TESTFUNC Test_PoThermalZonePolicy;
KMT_TESTFUNC Test_PoThermalZoneHot;
KMT_TESTFUNC Test_PoThermalZoneCritical;
KMT_TESTFUNC Test_PoThermalZonePassive;
KMT_TESTFUNC Test_PoThermalZoneFailedRead;
KMT_TESTFUNC Test_PoEffectivePowerMode;
KMT_TESTFUNC Test_PoEnergySaver;
KMT_TESTFUNC Test_PoLockConsoleOnWake;
KMT_TESTFUNC Test_PoPpmProcessor;
KMT_TESTFUNC Test_PoKernelPowerRequest;
KMT_TESTFUNC Test_PsNotify;
KMT_TESTFUNC Test_PsQuota;
KMT_TESTFUNC Test_PsGetVersion;
KMT_TESTFUNC Test_PsSystemThread;
KMT_TESTFUNC Test_PsPico;
KMT_TESTFUNC Test_PsJobCommit;
KMT_TESTFUNC Test_SeAccessCheckKM;
KMT_TESTFUNC Test_SeInheritance;
KMT_TESTFUNC Test_SeLinkedPairKM;
KMT_TESTFUNC Test_SeLogonSession;
KMT_TESTFUNC Test_SeSddl;
KMT_TESTFUNC Test_SeSddlListOrder;
KMT_TESTFUNC Test_SeQueryInfoToken;
KMT_TESTFUNC Test_SeQueryTokenClasses;
KMT_TESTFUNC Test_SeTokenFiltering;
KMT_TESTFUNC Test_SeTokenLayoutKM;
KMT_TESTFUNC Test_SePrimaryTokenRelease;
KMT_TESTFUNC Test_SeAccessState;
KMT_TESTFUNC Test_RtlAvlTree;
KMT_TESTFUNC Test_RtlAtomEx;
KMT_TESTFUNC Test_RtlAssertUnanswered;
KMT_TESTFUNC Test_RtlCaptureContext;
KMT_TESTFUNC Test_RtlException;
KMT_TESTFUNC Test_RtlGetVersion;
KMT_TESTFUNC Test_RtlIntSafe;
KMT_TESTFUNC Test_RtlIsValidOemCharacter;
KMT_TESTFUNC Test_MmDriverMemory;
KMT_TESTFUNC Test_MmMapIoSpaceLowMemory;
KMT_TESTFUNC Test_MmMemoryNotification;
KMT_TESTFUNC Test_MmMapReserve;
KMT_TESTFUNC Test_MmPhysical;
KMT_TESTFUNC Test_MmPrefetchPages;
KMT_TESTFUNC Test_MmPrivatePages;
KMT_TESTFUNC Test_IoSafeBootPolicy;
KMT_TESTFUNC Test_IoStackKM;
KMT_TESTFUNC Test_IoActivityId;
KMT_TESTFUNC Test_IoI8042Hook;
KMT_TESTFUNC Test_IoI8042Sync;
KMT_TESTFUNC Test_IoAcpiArguments;
KMT_TESTFUNC Test_IoAcpiFaults;
KMT_TESTFUNC Test_IoAcpiIoctl;
KMT_TESTFUNC Test_IoAcpiOsc;
KMT_TESTFUNC Test_IoAcpiLateController;
KMT_TESTFUNC Test_IoAcpiResources;
KMT_TESTFUNC Test_IoAcpiRoots;
KMT_TESTFUNC Test_IoAcpiTableHandle;
KMT_TESTFUNC Test_IoAcpiWake;
KMT_TESTFUNC Test_IoBusDeviceText;
KMT_TESTFUNC Test_IoDeviceTextReference;
KMT_TESTFUNC Test_IoPciWake;
KMT_TESTFUNC Test_IoErrorLogEntry;
KMT_TESTFUNC Test_IoPciPdoPnp;
KMT_TESTFUNC Test_IoRamdiskPnp;
KMT_TESTFUNC Test_IoPciBusFdo;
KMT_TESTFUNC Test_IoPciRemoveUnstarted;
KMT_TESTFUNC Test_IoPciOrphanPdo;
KMT_TESTFUNC Test_IoPciD3Cold;
KMT_TESTFUNC Test_IoPciDeviceName;
KMT_TESTFUNC Test_IoPciDevicePresent;
KMT_TESTFUNC Test_IoPciPowerState;
KMT_TESTFUNC Test_IoPciDeviceReset;
KMT_TESTFUNC Test_IoPciExpressInterfaces;
KMT_TESTFUNC Test_IoPciInterfaceVersion;
KMT_TESTFUNC Test_IoPciEnumeration;
KMT_TESTFUNC Test_IoPciCompanion;
KMT_TESTFUNC Test_IoPciBridgeWindow;
KMT_TESTFUNC Test_IoPciMaxPayload;
KMT_TESTFUNC Test_IoPciRanges;
KMT_TESTFUNC Test_IoPciRom;
KMT_TESTFUNC Test_IoPciStartCommand;
KMT_TESTFUNC Test_IoSerialControl;
KMT_TESTFUNC Test_IoSerialResources;
KMT_TESTFUNC Test_IoStackLimits;
KMT_TESTFUNC Test_IoStartPacket;
KMT_TESTFUNC Test_IoTargetChangeAsync;
KMT_TESTFUNC Test_IoVpb;
KMT_TESTFUNC Test_IoWdmVersion;
KMT_TESTFUNC Test_SmcLib;
KMT_TESTFUNC Test_SmcLibRemove;
KMT_TESTFUNC Test_StorAhciPortStart;
KMT_TESTFUNC Test_KeCriticalRegionKM;
KMT_TESTFUNC Test_ObOpenByPointer;
KMT_TESTFUNC Test_ObSdCache;
KMT_TESTFUNC Test_ObSecurityMethod;
KMT_TESTFUNC Test_ObSecurityDescKM;
KMT_TESTFUNC Test_PsNotifyKM;
KMT_TESTFUNC Test_PsNotifyLimit;
KMT_TESTFUNC Test_RtlBitmapKM;
KMT_TESTFUNC Test_RtlBitmapEx;
KMT_TESTFUNC Test_RtlGuidKM;
KMT_TESTFUNC Test_RtlHashTableKM;
KMT_TESTFUNC Test_RtlTimeKM;
KMT_TESTFUNC Test_RtlGenericTableKM;
KMT_TESTFUNC Test_RtlTableElementKM;
KMT_TESTFUNC Test_RtlMemory;
KMT_TESTFUNC Test_RtlRangeList;
KMT_TESTFUNC Test_RtlTokenMembership;
KMT_TESTFUNC Test_RtlTokenMembershipLevel;
KMT_TESTFUNC Test_RtlTokenMembershipLpac;
KMT_TESTFUNC Test_RtlTokenMembershipDenied;
KMT_TESTFUNC Test_RtlTokenMembershipRestricted;
KMT_TESTFUNC Test_RtlCmResource;
KMT_TESTFUNC Test_RtlCompareAltitudesKM;
KMT_TESTFUNC Test_RtlDirectoryEnumKM;
KMT_TESTFUNC Test_RtlPrefixTableKM;
KMT_TESTFUNC Test_RtlGenerate8dot3NameKM;
KMT_TESTFUNC Test_RtlUnicodePrefixKM;
KMT_TESTFUNC Test_RtlHeapKM;
KMT_TESTFUNC Test_RtlOemCharacterKM;
KMT_TESTFUNC Test_RtlBootStatusKM;
KMT_TESTFUNC Test_ExInterlockedPopLost;
KMT_TESTFUNC Test_RtlAvlRemoveKM;
KMT_TESTFUNC Test_RtlFrameChainKM;
KMT_TESTFUNC Test_RtlTraceDatabaseKM;
KMT_TESTFUNC Test_RtlRangeSetKM;
KMT_TESTFUNC Test_RtlRegistry;
KMT_TESTFUNC Test_RtlSehUnwind;
KMT_TESTFUNC Test_RtlSplayTree;
KMT_TESTFUNC Test_RtlStack;
KMT_TESTFUNC Test_RtlStrSafe;
KMT_TESTFUNC Test_RtlUnicodeString;
KMT_TESTFUNC Test_ZwAllocateVirtualMemory;
KMT_TESTFUNC Test_ZwCreateSection;
KMT_TESTFUNC Test_ZwMapViewOfSection;
KMT_TESTFUNC Test_ZwWaitForMultipleObjects;

const KMT_TEST TestList[] =
{
    { "CddDisplay",                         Test_CddDisplay },
    { "CmSecurity",                         Test_CmSecurity },
    { "DxgkDeviceWork",                    Test_DxgkDeviceWork },
    { "-DxgkBootDisplayOwner",             Test_DxgkBootDisplayOwner },
    { "DxgkHotPlugWork",                   Test_DxgkHotPlugWork },
    { "DxgkChildConnectionRecord",         Test_DxgkChildConnectionRecord },
    { "DxgkChildDescriptor",               Test_DxgkChildDescriptor },
    { "DxgkChildPanelRotation",            Test_DxgkChildPanelRotation },
    { "DxgkDisplayDetectControl",          Test_DxgkDisplayDetectControl },
    { "DxgkPostDisplayHandoff",            Test_DxgkPostDisplayHandoff },
    { "DxgkStopScreen",                    Test_DxgkStopScreen },
    { "UsbAudioFunction",                   Test_UsbAudioFunction },
    { "UsbAudioMidi",                       Test_UsbAudioMidi },
    { "UsbAudioPace",                       Test_UsbAudioPace },
    { "UsbAudioTopology",                   Test_UsbAudioTopology },
    { "WdSessionManager",                   Test_WdSessionManager },
    { "DxgkWin32kImports",                  Test_DxgkWin32kImports },
    { "DxgkPresentMoves",                  Test_DxgkPresentMoves },
    { "DxgkPresentUserSource",             Test_DxgkPresentUserSource },
    { "DxgkGpuVaAddress",                   Test_DxgkGpuVaAddress },
    { "DxgkGpuVaPageTable",                 Test_DxgkGpuVaPageTable },
    { "DxgkGpuVaPte",                       Test_DxgkGpuVaPte },
    { "DxgkFenceOrdering",                  Test_DxgkFenceOrdering },
    { "DxgkMonitoredFence",                 Test_DxgkMonitoredFence },
    { "DxgkPeriodicFence",                  Test_DxgkPeriodicFence },
    { "DxgkPagingOperation",                Test_DxgkPagingOperation },
    { "DxgkPagingMultipass",                Test_DxgkPagingMultipass },
    { "DxgkResidencyBudget",                Test_DxgkResidencyBudget },
    { "DxgkResidencyReference",             Test_DxgkResidencyReference },
    { "DxgkOfferReclaim",                   Test_DxgkOfferReclaim },
    { "DxgkAllocationList",                 Test_DxgkAllocationList },
    { "DxgkPatchLocation",                  Test_DxgkPatchLocation },
    { "DxgkDmaRing",                        Test_DxgkDmaRing },
    { "DxgkVidPnTopology",                  Test_DxgkVidPnTopology },
    { "DxgkVidPnModeSet",                   Test_DxgkVidPnModeSet },
    { "DxgkFlipQueue",                      Test_DxgkFlipQueue },
    { "DxgkPointerShape",                   Test_DxgkPointerShape },
    { "DxgkDeviceMap",                      Test_DxgkDeviceMap },
    { "DxgkHandleTable",                    Test_DxgkHandleTable },
    { "DxgkAdapterCaps",                    Test_DxgkAdapterCaps },
    { "DxgkNodeAffinity",                   Test_DxgkNodeAffinity },
    { "DxgkNodeStatistics",                 Test_DxgkNodeStatistics },
    { "DxgkTdrPolicy",                      Test_DxgkTdrPolicy },
    { "DxgkFenceConcurrency",               Test_DxgkFenceConcurrency },
    { "DxgkGpuFaultPolicy",                 Test_DxgkGpuFaultPolicy },
    { "DxgkSharedPower",                    Test_DxgkSharedPower },
    { "DxgkKeyedMutex",                     Test_DxgkKeyedMutex },
    { "DxgkCoreConcurrency",                Test_DxgkCoreConcurrency },
    { "DxgkContextSync",                   Test_DxgkContextSync },
    { "DxgkPresentQueue",                  Test_DxgkPresentQueue },
    { "DxgkVsyncPower",                    Test_DxgkVsyncPower },
    { "Rpi5Vc4Pointer",                    Test_Rpi5Vc4Pointer },
    { "DxgkSyncWait",                      Test_DxgkSyncWait },
    { "DxgkTrackedWork",                   Test_DxgkTrackedWork },
    { "DxgkVidMmDestroy",                  Test_DxgkVidMmDestroy },
    { "DxgkVidMmWorkerDrain",              Test_DxgkVidMmWorkerDrain },
    { "DxgkHostAperture",                  Test_DxgkHostAperture },
    { "DxgkrnlPublicExports",              Test_DxgkrnlPublicExports },
    { "Dxgmms2ContextStream",              Test_Dxgmms2ContextStream },
    { "Dxgmms2Scheduler",                  Test_Dxgmms2Scheduler },
    { "Dxgmms2Timeline",                   Test_Dxgmms2Timeline },
    { "Dxgmms2VidMm",                      Test_Dxgmms2VidMm },
#ifdef KMT_DXGK_WDDM_ABI
    { "DxgkWddmAbi",                       Test_DxgkWddmAbi },
#endif
#ifdef KMT_KCSAN
    { "KernelRaceLookaside",               Test_KernelRaceLookaside },
    { "KernelRaceSampling",                Test_KernelRaceSampling },
#endif
#ifdef KMT_KASAN
    { "KernelPoolShadow",                  Test_KernelPoolShadow },
#endif
#ifdef KMT_KUBSAN
    { "KubsanHandlers",                    Test_KubsanHandlers },
#endif
#ifdef KMT_SOFTGPU_GPUVA_ISOLATION
    { "SoftGpuGpuVaIsolation",             Test_SoftGpuGpuVaIsolation },
#endif
#ifdef KMT_SOFTGPU_2D_POLICY
    { "SoftGpu2DPolicy",                    Test_SoftGpu2DPolicy },
#endif
#ifdef KMT_SOFTGPU_VIDPN_POLICY
    { "SoftGpuVidPnPolicy",                Test_SoftGpuVidPnPolicy },
#endif
#ifdef KMT_SOFTGPU_VSYNC_POLICY
    { "SoftGpuSlabHandoff",                Test_SoftGpuSlabHandoff },
    { "SoftGpuVsyncPolicy",                Test_SoftGpuVsyncPolicy },
#endif
    { "ExAuxKlibFirmwareTable",             Test_ExAuxKlibFirmwareTable },
    { "ExCallback",                         Test_ExCallback },
    { "ExDoubleList",                       Test_ExDoubleList },
    { "ExEnumHandleTable",                  Test_ExEnumHandleTable },
    { "ExFastMutex",                        Test_ExFastMutex },
    { "ExHardError",                        Test_ExHardError },
    { "ExHardErrorMode",                    Test_ExHardErrorMode },
    /* Keep the UI-driven variant available by name, but out of automated runs. */
    { "-ExHardErrorInteractive",            Test_ExHardErrorInteractive },
    { "ExInterlocked",                      Test_ExInterlocked },
    { "-ExPoolBench",                       Test_ExPoolBench },
    { "ExPool2",                            Test_ExPool2 },
    { "ExPools",                            Test_ExPools },
    { "ExLookaside",                        Test_ExLookaside },
    { "ExCallbackExtra",                    Test_ExCallbackExtra },
    { "ExFastMutexExtra",                   Test_ExFastMutexExtra },
    { "ExPoolExtra",                        Test_ExPoolExtra },
    { "ExProbeForWrite",                    Test_ExProbeForWrite },
    { "ExAutoExpandPushLock",          Test_ExAutoExpandPushLock },
    { "IoGenericIrpExtension",         Test_IoGenericIrpExtension },
    { "ExTryQueueWorkItem",            Test_ExTryQueueWorkItem },
    { "ExUnblockPushLock",             Test_ExUnblockPushLock },
    { "KeCalloutStack",                Test_KeCalloutStack },
    { "SeQuerySecurityAttributes",     Test_SeQuerySecurityAttributes },
    { "SeAccessCheckVariants",         Test_SeAccessCheckVariants },
    { "PoCoalescingCallback",          Test_PoCoalescingCallback },
    { "IoMiniCompletionPacket",        Test_IoMiniCompletionPacket },
    { "KeSweepLocalCaches",            Test_KeSweepLocalCaches },
    { "PsSiloIdentifier",              Test_PsSiloIdentifier },
    { "ExCacheAwarePushLock",          Test_ExCacheAwarePushLock },
    { "EmErrataManager",               Test_EmErrataManager },
    { "HalFlushIoBuffers",             Test_HalFlushIoBuffers },
    { "ExPushLockConvert",             Test_ExPushLockConvert },
    { "RtlInterlockedBitRun",          Test_RtlInterlockedBitRun },
    { "KdPowerHandler",                Test_KdPowerHandler },
    { "IoActivityTracing",             Test_IoActivityTracing },
    { "RtlProcessTrustLabelAce",       Test_RtlProcessTrustLabelAce },
    { "ExFastResource",                Test_ExFastResource },
    { "KeTimer2",                      Test_KeTimer2 },
    { "RtlKernelExtras2",              Test_RtlKernelExtras2 },
    { "SeKernelExtras2",               Test_SeKernelExtras2 },
    { "SeStringSid2",                  Test_SeStringSid2 },
    { "SeLinkedToken2",                Test_SeLinkedToken2 },
    { "SeAccessInformation2",          Test_SeAccessInformation2 },
    { "PsKernelExtras2",               Test_PsKernelExtras2 },
    { "IoKernelExtras2",               Test_IoKernelExtras2 },
    { "FsRtlNotifyLite",               Test_FsRtlNotifyLite },
    { "IoBoostAndBootDevice",          Test_IoBoostAndBootDevice },
    { "PoFxDeviceRelation",            Test_PoFxDeviceRelation },
    { "SeStringSidNames2",             Test_SeStringSidNames2 },
    { "-WheaFatalReport",              Test_WheaFatalReport },
    { "-IoStartDependencyReserve",     Test_IoStartDependencyReserve },
    { "-IoStartDependencyResolve",     Test_IoStartDependencyResolve },
    { "ExPushLock",                         Test_ExPushLock },
    { "ExPriorityRegionShared",             Test_ExPriorityRegionShared },
    { "ExResourceExtra",                    Test_ExResourceExtra },
    { "ExResourceStress",                   Test_ExResourceStress },
    { "ExTimerExtra",                       Test_ExTimerExtra },
    { "-ExTimerInvalidAttributes",           Test_ExTimerInvalidAttributes },
    { "-ExTimerCombinedAttributes",          Test_ExTimerCombinedAttributes },
    { "ExTimeZone",                         Test_ExTimeZone },
    { "ExHeadless",                         Test_ExHeadless },
    { "ExLicenseDif",                       Test_ExLicenseDif },
    { "ExResource",                         Test_ExResource },
    { "ExResourceDeleteHeld",               Test_ExResourceDeleteHeld },
    { "ExResourceBoost",                    Test_ExResourceBoost },
    { "ExLockOwnerResource",                Test_ExLockOwnerResource },
    { "ExLockOwnerFast",                    Test_ExLockOwnerFast },
    { "ExLockOwnerOther",                   Test_ExLockOwnerOther },
    { "ExResourceBoostOwnerPointer",        Test_ExResourceBoostOwnerPointer },
    { "ExRundown",                          Test_ExRundown },
    { "ExSequencedList",                    Test_ExSequencedList },
    { "ExSingleList",                       Test_ExSingleList },
    { "ExSystemInformation",                Test_ExSystemInformation },
    { "ExModuleInformation",                Test_ExModuleInformation },
    { "ExSystemTimeCallback",               Test_ExSystemTimeCallback },
    { "ExTimer",                            Test_ExTimer },
    { "ExUuid",                             Test_ExUuid },
    { "CcLazyWriter",                       Test_CcLazyWriter },
    /* This deliberately exercises failure reporting and is not a parity test. */
    { "-Example",                           Test_Example },
    { "FsRtlDissect",                       Test_FsRtlDissect },
    { "FsRtlExpression",                    Test_FsRtlExpression },
    { "FsRtlLegal",                         Test_FsRtlLegal },
    { "FsRtlMcb",                           Test_FsRtlMcb },
    { "FsRtlPerFileObjectContext",          Test_FsRtlPerFileObjectContext },
    { "FsRtlQueryFileLock",                 Test_FsRtlQueryFileLock },
    { "FsRtlRemoveDotsFromPath",            Test_FsRtlRemoveDotsFromPath },
    { "FsRtlSectionLock",                   Test_FsRtlSectionLock },
    { "FsRtlKernelEa",                      Test_FsRtlKernelEa },
    { "FsRtlTunnel",                        Test_FsRtlTunnel },
    { "FsRtlVolumeNotify",                  Test_FsRtlVolumeNotify },
#if defined(_M_IX86) || defined(_M_AMD64)
    { "AcpiPciLinkRouting",                 Test_AcpiPciLinkRouting },
    { "HalBusData",                         Test_HalBusData },
    { "-HalMessageState",                   Test_HalMessageState },
    { "HalPortIo",                          Test_HalPortIo },
#endif
    { "-HalAcpiCache",                       Test_HalAcpiCache },
    { "HalBusDataIrql",                     Test_HalBusDataIrql },
    { "HalDmaAlignment",                    Test_HalDmaAlignment },
    { "HalDmaMapRegisters",                 Test_HalDmaMapRegisters },
    { "HdAudBusInterface",                  Test_HdAudBusInterface },
    { "KsAvCapture",                        Test_KsAvCapture },
    { "KsAvClock",                          Test_KsAvClock },
    { "KsAvClones",                         Test_KsAvClones },
    { "KsAvConnected",                      Test_KsAvConnected },
    { "KsAvDevice",                         Test_KsAvDevice },
    { "KsAvEarlyOpen",                      Test_KsAvEarlyOpen },
    { "KsAvFilter",                         Test_KsAvFilter },
    { "KsAvFrames",                         Test_KsAvFrames },
    { "KsAvPin",                            Test_KsAvPin },
    { "KsAvPinKinds",                       Test_KsAvPinKinds },
    { "KsAvPinStop",                        Test_KsAvPinStop },
    { "KsAvPower",                          Test_KsAvPower },
    { "KsClockFunctions",                   Test_KsClockFunctions },
    { "KsClockObject",                      Test_KsClockObject },
    { "KsClockTimes",                       Test_KsClockTimes },
    { "KsCreateItems",                      Test_KsCreateItems },
    { "KsCreateAllocatorRequest",           Test_KsCreateAllocatorRequest },
    { "KsCreateClockRequest",               Test_KsCreateClockRequest },
    { "KsCreateNodeRequest",                Test_KsCreateNodeRequest },
    { "KsCreateRequest",                    Test_KsCreateRequest },
    { "KsDefaultAllocator",                 Test_KsDefaultAllocator },
    { "KsDefaultClock",                     Test_KsDefaultClock },
    { "KsDefaults",                         Test_KsDefaults },
    { "KsEvent",                            Test_KsEvent },
    { "KsFastRequests",                     Test_KsFastRequests },
    { "KsHandlers",                         Test_KsHandlers },
    { "KsIrpQueue",                         Test_KsIrpQueue },
    { "KsMergeTables",                      Test_KsMergeTables },
    { "KsMethod",                           Test_KsMethod },
    { "KsMethodFlags",                      Test_KsMethodFlags },
    { "KsQuietHandlers",                    Test_KsQuietHandlers },
    { "KsOwnItems",                         Test_KsOwnItems },
    { "KsListQuery",                        Test_KsListQuery },
    { "KsObjectHeader",                     Test_KsObjectHeader },
    { "KsPinIntersection",                  Test_KsPinIntersection },
    { "KsPinProperties",                    Test_KsPinProperties },
    { "KsProbeAgain",                       Test_KsProbeAgain },
    { "KsProbeExtra",                       Test_KsProbeExtra },
    { "KsProbeModify",                      Test_KsProbeModify },
    { "KsProbeNothing",                     Test_KsProbeNothing },
    { "KsProbeRead",                        Test_KsProbeRead },
    { "KsProbeSizes",                       Test_KsProbeSizes },
    { "KsProbeWrite",                       Test_KsProbeWrite },
    { "KsProperty",                         Test_KsProperty },
    { "KsPropertyFlags",                    Test_KsPropertyFlags },
    { "KsRegistry",                         Test_KsRegistry },
    { "KsResource",                         Test_KsResource },
    { "KsSecurityLock",                     Test_KsSecurityLock },
    { "KsSpecific",                         Test_KsSpecific },
    { "KsStackDepth",                       Test_KsStackDepth },
    { "KsTopologyProperties",               Test_KsTopologyProperties },
    { "KsWorker",                           Test_KsWorker },
    { "KsBag",                              Test_KsBag },
    { "-KsBusNotifyEnd",                    Test_KsBusNotifyEnd },
    { "-KsBusNotifyStart",                  Test_KsBusNotifyStart },
    { "KsClassObjects",                     Test_KsClassObjects },
    { "KsAvFactory",                        Test_KsAvFactory },
    { "KsAvEvents",                         Test_KsAvEvents },
    { "KsAggregate",                        Test_KsAggregate },
    { "KsUnknown",                          Test_KsUnknown },
    { "KsFile",                             Test_KsFile },
    { "KsFileInformation",                  Test_KsFileInformation },
    { "KsFraming",                          Test_KsFraming },
    { "KsAvInject",                         Test_KsAvInject },
    { "KsAvIrpReturn",                      Test_KsAvIrpReturn },
    { "KsAvLock",                           Test_KsAvLock },
    { "KsAvObject",                         Test_KsAvObject },
    { "KsAvGate",                           Test_KsAvGate },
    { "KsAvGateOfPin",                      Test_KsAvGateOfPin },
    { "KsAvHandshake",                      Test_KsAvHandshake },
    { "KsAvProcess",                        Test_KsAvProcess },
    { "KsAvSource",                         Test_KsAvSource },
    { "KsAvTimeout",                        Test_KsAvTimeout },
    { "KsAvTopology",                       Test_KsAvTopology },
    { "DrmContent",                         Test_DrmContent },
    { "PcMidi",                             Test_PcMidi },
    { "PcPorts",                            Test_PcPorts },
    { "PcAdapter",                          Test_PcAdapter },
    { "PcForward",                          Test_PcForward },
    { "PcStart",                            Test_PcStart },
    { "PcResources",                        Test_PcResources },
    { "PcRuntimePower",                     Test_PcRuntimePower },
    { "PcServiceGroup",                     Test_PcServiceGroup },
    { "PcTime",                             Test_PcTime },
    { "PcWaveCyclic",                       Test_PcWaveCyclic },
    { "PcWavePci",                          Test_PcWavePci },
    { "PcWaveRT",                           Test_PcWaveRT },
    { "HalRealTimeClock",                   Test_HalRealTimeClock },
    { "HalSystemInfo",                      Test_HalSystemInfo },
    { "IoContainerId",                      Test_IoContainerId },
    { "IoFileSystemPriority",               Test_IoFileSystemPriority },
    { "IoRootPdo",                          Test_IoRootPdo },
    { "-IoDriverKeyOpen",                   Test_IoDriverKeyOpen },
    { "IoDriverState",                      Test_IoDriverState },
    { "IoAllocateIrpEx",                    Test_IoAllocateIrpEx },
    { "IoDriverSection",                    Test_IoDriverSection },
    { "IoGetRequestorProcess",              Test_IoGetRequestorProcess },
    { "IoCreateDeviceSecure",               Test_IoCreateDeviceSecure },
    { "IoDeleteDeviceName",                 Test_IoDeleteDeviceName },
    { "IoReadPartitionTable",               Test_IoReadPartitionTable },
    { "IoCreateFile",                       Test_IoCreateFile },
    { "IoCreateFileAccessCheck",            Test_IoCreateFileAccessCheck },
    { "IoCreateSystemThread",               Test_IoCreateSystemThread },
    { "IoWmiAcpi",                          Test_IoWmiAcpi },
    { "ZwWriteFileAppend",                  Test_ZwWriteFileAppend },
    { "-IoCustomTargetEventReport",         Test_IoCustomTargetEventReport },
    { "-IoPlugPlayEventReport",             Test_IoPlugPlayEventReport },
    { "IoTargetChangeAsync",                Test_IoTargetChangeAsync },
    { "IoDeviceInterface",                  Test_IoDeviceInterface },
    { "IoEnumerateDeviceObjectList",        Test_IoEnumerateDeviceObjectList },
    { "IoQueryFileDosDeviceName",           Test_IoQueryFileDosDeviceName },
    { "IoDeviceTextProperties",             Test_IoDeviceTextProperties },
    { "IoDeviceSecurity",                   Test_IoDeviceSecurity },
    { "IoEvent",                            Test_IoEvent },
    { "IoInterfaceDisable",                 Test_IoInterfaceDisable },
    { "IoInterfaceDirectory",               Test_IoInterfaceDirectory },
    { "-IoInterfaceOrderCheck",             Test_IoInterfaceOrderCheck },
    { "IoResourceSearch",                   Test_IoResourceSearch },
    { "IoMessageInterruptClaim",            Test_IoMessageInterruptClaim },
    { "IoCreateDriverContext",              Test_IoCreateDriverContext },
    { "IoCreateDriverImage",                Test_IoCreateDriverImage },
    { "IoBuildFsdRequest",                  Test_IoBuildFsdRequest },
    { "IoDefaultDispatch",                  Test_IoDefaultDispatch },
    { "PciLineInterrupt",                   Test_PciLineInterrupt },
    { "IoStorageDumpPath",            Test_IoStorageDumpPath },
    { "IoFilesystem",                       Test_IoFilesystem },
    { "IoInterrupt",                        Test_IoInterrupt },
    { "IoIommu",                            Test_IoIommu },
    { "InbvVirtualFrameBuffer",              Test_InbvVirtualFrameBuffer },
    { "IoIrp",                              Test_IoIrp },
    { "IoWaitCompletionPacket",             Test_IoWaitCompletionPacket },
    { "ExWorkItem",                         Test_ExWorkItem },
    { "ExWddm",                            Test_ExWddm },
    { "ExWddmAvl",                         Test_ExWddmAvl },
    { "ExWddmEnergy",                      Test_ExWddmEnergy },
    { "ExWddmFault",                       Test_ExWddmFault },
    { "ExWddmInbv",                        Test_ExWddmInbv },
#ifdef KMT_KSR_APISET
    { "ExWddmKsr",                         Test_ExWddmKsr },
    { "ExWddmKsrLoad",                     Test_ExWddmKsrLoad },
#endif
    { "ExWddmPower",                       Test_ExWddmPower },
    { "ExWddmPoFx",                        Test_ExWddmPoFx },
    { "ExWddmPlatform",                    Test_ExWddmPlatform },
    { "ExWddmProviders",                   Test_ExWddmProviders },
    { "ExWddmRotate",                      Test_ExWddmRotate },
    { "ExWddmRotateValid",                 Test_ExWddmRotateValid },
    { "ExWddmRtl",                         Test_ExWddmRtl },
    { "ExWddmTls",                         Test_ExWddmTls },
    { "ExWddmWindow",                      Test_ExWddmWindow },
    { "IoArbiter",                          Test_IoArbiter },
    { "IoLargeMemoryResource",              Test_IoLargeMemoryResource },
    { "IoCancelKM",                         Test_IoCancelKM },
    { "IoCloseIrqlKM",                      Test_IoCloseIrqlKM },
    { "CmBootFlush",                        Test_CmBootFlush },
    { "CmCallbacks",                        Test_CmCallbacks },
    { "CmTransactions",                     Test_CmTransactions },
    { "CmKeyKM",                            Test_CmKeyKM },
    { "CmVolatileParent",                   Test_CmVolatileParent },
    { "CmSaveKeyFlush",                     Test_CmSaveKeyFlush },
    { "EtwRegisterKM",                      Test_EtwRegisterKM },
    { "EtwSessionKM",                       Test_EtwSessionKM },
    { "EtwSessionIrqlKM",                   Test_EtwSessionIrqlKM },
    { "PcwKM",                              Test_PcwKM },
    { "WmiEventKM",                         Test_WmiEventKM },
    { "IoBuildIoctlKM",                     Test_IoBuildIoctlKM },
    { "IoCsqKM",                            Test_IoCsqKM },
    { "EtwWriteIrqlKM",                     Test_EtwWriteIrqlKM },
    { "IoNullDeviceKM",                     Test_IoNullDeviceKM },
    { "IoMdl",                              Test_IoMdl },
    { "IoModern",                           Test_IoModern },
    { "IoActivityId",                       Test_IoActivityId },
    { "IoI8042Hook",                        Test_IoI8042Hook },
    { "IoI8042Sync",                        Test_IoI8042Sync },
    { "IoAcpiArguments",                    Test_IoAcpiArguments },
    { "IoAcpiFaults",                       Test_IoAcpiFaults },
    { "IoAcpiIoctl",                        Test_IoAcpiIoctl },
    { "IoAcpiOsc",                          Test_IoAcpiOsc },
    { "IoAcpiLateController",               Test_IoAcpiLateController },
    { "IoAcpiResources",                    Test_IoAcpiResources },
    { "IoAcpiRoots",                        Test_IoAcpiRoots },
    { "IoAcpiTableHandle",                  Test_IoAcpiTableHandle },
    { "IoAcpiWake",                         Test_IoAcpiWake },
    { "IoBusDeviceText",                    Test_IoBusDeviceText },
    { "IoDeviceTextReference",              Test_IoDeviceTextReference },
    { "IoPciWake",                          Test_IoPciWake },
    { "IoErrorLogEntry",                    Test_IoErrorLogEntry },
    { "IoPciPdoPnp",                        Test_IoPciPdoPnp },
    { "IoRamdiskPnp",                       Test_IoRamdiskPnp },
    { "IoPciBusFdo",                        Test_IoPciBusFdo },
    { "IoPciRemoveUnstarted",               Test_IoPciRemoveUnstarted },
    { "-IoPciOrphanPdo",                    Test_IoPciOrphanPdo },
    { "IoPciD3Cold",                        Test_IoPciD3Cold },
    { "IoPciDeviceName",                    Test_IoPciDeviceName },
    { "IoPciDevicePresent",                 Test_IoPciDevicePresent },
    { "IoPciPowerState",                    Test_IoPciPowerState },
    { "IoPciDeviceReset",                   Test_IoPciDeviceReset },
    { "IoPciExpressInterfaces",             Test_IoPciExpressInterfaces },
    { "IoPciInterfaceVersion",              Test_IoPciInterfaceVersion },
    { "IoPciEnumeration",                   Test_IoPciEnumeration },
    { "-IoPciCompanion",                    Test_IoPciCompanion },
    { "IoPciBridgeWindow",                  Test_IoPciBridgeWindow },
    { "IoPciMaxPayload",                    Test_IoPciMaxPayload },
    { "IoPciRanges",                        Test_IoPciRanges },
    { "IoPciRom",                           Test_IoPciRom },
    { "IoPciStartCommand",                  Test_IoPciStartCommand },
    { "-IoSerialControl",                   Test_IoSerialControl },
    { "IoSerialResources",                  Test_IoSerialResources },
    { "IoPciMessageEnable",                 Test_IoPciMessageEnable },
    { "IoPagingIrpRetire",                  Test_IoPagingIrpRetire },
    { "IoStackLimits",                      Test_IoStackLimits },
    { "IoStartPacket",                      Test_IoStartPacket },
    { "IoVpb",                              Test_IoVpb },
    { "IoWdmVersion",                       Test_IoWdmVersion },
    { "SmcLib",                             Test_SmcLib },
    { "SmcLibRemove",                       Test_SmcLibRemove },
    { "StorAhciPortStart",                  Test_StorAhciPortStart },
    { "IoDeviceNumaNode",                    Test_IoDeviceNumaNode },
    { "IoReportRootDevice",                 Test_IoReportRootDevice },
    { "IoVolume",                           Test_IoVolume },
    { "IoVolumeFullSizeEx",                 Test_IoVolumeFullSizeEx },
    { "KdBootLog",                          Test_KdBootLog },
    { "-KdBreakContinue",                   Test_KdBreakContinue },
    { "KdFreezeThaw",                       Test_KdFreezeThaw },
    { "-KdTimeSlipEvent",                   Test_KdTimeSlipEvent },
    { "KdTransportModule",                  Test_KdTransportModule },
    { "-KdbSchedulerCommands",              Test_KdbSchedulerCommands },
    { "-KdbSystemBreak",                    Test_KdbSystemBreak },
    { "-KdShutdownCrash",                   Test_KdShutdownCrash },
    { "-KdbDeviceCommands",                 Test_KdbDeviceCommands },
    { "-KdbCliCommands",                    Test_KdbCliCommands },
    { "-KdbObjectCommands",                 Test_KdbObjectCommands },
    { "-KdbRunControl",                     Test_KdbRunControl },
    { "-KdbMemoryCommands",                 Test_KdbMemoryCommands },
    { "-KdbContextCommands",                Test_KdbContextCommands },
    { "-KdbLocks",                          Test_KdbLocks },
    { "-KdbThreadApc",                      Test_KdbThreadApc },
    { "KdChangeOption",                     Test_KdChangeOption },
    { "KdBootDebugger",                     Test_KdBootDebugger },
    { "KdComPortInUse",                     Test_KdComPortInUse },
    { "KdDebuggerDataBlock",                Test_KdDebuggerDataBlock },
    { "KdDebuggerPresent",                  Test_KdDebuggerPresent },
    { "KdPrintComponent",                   Test_KdPrintComponent },
    { "KdPrintStatus",                      Test_KdPrintStatus },
    { "KdSystemDebugControl",               Test_KdSystemDebugControl },
    { "KdUsbNetRules",                      Test_KdUsbNetRules },
    { "KsecBcrypt",                         Test_KsecBcrypt },
    { "KsecBcryptKeyPair",                  Test_KsecBcryptKeyPair },
    { "KsecBcryptSign",                     Test_KsecBcryptSign },
    { "KsecEntropySource",                  Test_KsecEntropySource },
    { "KeWddmExports",                      Test_KeWddmExports },
    { "KeWin32kImports",                    Test_KeWin32kImports },
    { "KeApc",                              Test_KeApc },
    { "KeApcInject",                        Test_KeApcInject },
    { "KeApcScheduling",                    Test_KeApcScheduling },
    { "KeApcQueueTransitions",              Test_KeApcQueueTransitions },
    { "KeDpcQueueTransitions",              Test_KeDpcQueueTransitions },
#ifdef _M_AMD64
    { "KeSaveDebugRegisters",               Test_KeSaveDebugRegisters },
    { "KeSwitchReaper",                     Test_KeSwitchReaper },
    { "KeXState",                           Test_KeXState },
    { "KeSwitchSelfWake",                   Test_KeSwitchSelfWake },
    { "KeTrapDebugRegisters",               Test_KeTrapDebugRegisters },
    { "KeTrapFilterX87",                    Test_KeTrapFilterX87 },
    { "KeStandbySteal",                     Test_KeStandbySteal },
#endif
    { "KeDeferredReady",                    Test_KeDeferredReady },
    { "KeIdleSteal",                        Test_KeIdleSteal },
    { "KeCacheInvalidation",                Test_KeCacheInvalidation },
    { "KeCrashDumpHeader",                  Test_KeCrashDumpHeader },
    { "KePersistentThreadState",            Test_KePersistentThreadState },
    { "KeClockHeldOff",                     Test_KeClockHeldOff },
    { "KeClockKeepAlive",                   Test_KeClockKeepAlive },
    { "KeCycleTime",                        Test_KeCycleTime },
    { "-KeClockWatchdog",                   Test_KeClockWatchdog },
    { "KeModern",                           Test_KeModern },
#ifdef _M_ARM64
    { "HalCrashDumpRegisters",              Test_HalCrashDumpRegisters },
    { "HalArm64Ipi",                        Test_HalArm64Ipi },
    { "HalArm64Layout",                     Test_HalArm64Layout },
    { "HalArm64Stage1",                     Test_HalArm64Stage1 },
    { "HalArm64Stage2",                     Test_HalArm64Stage2 },
    { "HalArm64Stage3",                     Test_HalArm64Stage3 },
    { "HalArm64Stage4",                     Test_HalArm64Stage4 },
    { "HalArm64Stage5",                     Test_HalArm64Stage5 },
    { "KdArm64Layout",                      Test_KdArm64Layout },
    { "KeArm64",                            Test_KeArm64 },
    { "KeArm64PmrMigration",                Test_KeArm64PmrMigration },
    { "KeArm64Frames",                      Test_KeArm64Frames },
    { "KeArm64Intrinsics",                  Test_KeArm64Intrinsics },
    { "KeArm64Irql",                        Test_KeArm64Irql },
    { "KeArm64LoaderCache",                 Test_KeArm64LoaderCache },
    { "KeArm64PcrPrcb",                     Test_KeArm64PcrPrcb },
    { "KeArm64Profile",                     Test_KeArm64Profile },
    { "KeArm64IpiPreemption",               Test_KeArm64IpiPreemption },
    { "RtlArm64Context",                    Test_RtlArm64Context },
    { "RtlArm64UnwindLayout",               Test_RtlArm64UnwindLayout },
    { "KeArm64DpcIpi",                      Test_KeArm64DpcIpi },
    { "UsbXhciArm64DmaMemory",              Test_UsbXhciArm64DmaMemory },
#endif
#if defined(_M_IX86) || defined(_M_AMD64)
    { "IoSafeBootPolicy",                   Test_IoSafeBootPolicy },
    { "IoStackKM",                          Test_IoStackKM },
    { "IoTimerKM",                          Test_IoTimerKM },
#endif
    { "KeAffinityKM",                       Test_KeAffinityKM },
    { "KeBugCheckCbKM",                     Test_KeBugCheckCbKM },
    { "-KeBugCheckStop",                    Test_KeBugCheckStop },
    { "-KeBadInstructionPointer",           Test_KeBadInstructionPointer },
    { "-KeKernelStackOverflow",             Test_KeKernelStackOverflow },
    { "KeServiceTable",                     Test_KeServiceTable },
    { "PsCidTable",                         Test_PsCidTable },
    { "-KeSystemThreadException",           Test_KeSystemThreadException },
    { "-KeUnhandledException",              Test_KeUnhandledException },
    { "KeCriticalRegionKM",                 Test_KeCriticalRegionKM },
    { "KeDeviceQueue",                      Test_KeDeviceQueue },
    { "KeDpc",                              Test_KeDpc },
    { "KeDpcFlush",                         Test_KeDpcFlush },
    { "KeDpcInsertRace",                    Test_KeDpcInsertRace },
    { "KeDpcReadyThread",                   Test_KeDpcReadyThread },
    { "KeDpcRemove",                        Test_KeDpcRemove },
    { "KeDriverExports",                    Test_KeDriverExports },
    { "KeEvent",                            Test_KeEvent },
    { "KeExpandKernelStack",                Test_KeExpandKernelStack },
    { "KeFloatPointState",                  Test_KeFloatPointState },
    { "KeGuardedMutex",                     Test_KeGuardedMutex },
    { "KeIrql",                             Test_KeIrql },
    { "KeIpiKM",                            Test_KeIpiKM },
    { "KeBroadcastDpc",                     Test_KeBroadcastDpc },
    { "KePrcbAddress",                      Test_KePrcbAddress },
    { "KeMutex",                            Test_KeMutex },
    { "KePcr",                              Test_KePcr },
    { "KePerformanceCounter",               Test_KePerformanceCounter },
    { "KePulseWaiter",                      Test_KePulseWaiter },
    { "KeQueue",                            Test_KeQueue },
    { "KeProcessStackCount",                Test_KeProcessStackCount },
    { "KeQueryBasePriority",                Test_KeQueryBasePriority },
    { "KeProcessor",                        Test_KeProcessor },
    { "KePriorityRaise",                    Test_KePriorityRaise },
    { "KeQuantumBalance",                   Test_KeQuantumBalance },
    { "KeQuantumEnd",                       Test_KeQuantumEnd },
    { "KeSemaphore",                        Test_KeSemaphore },
    { "KeShouldYieldProcessor",             Test_KeShouldYieldProcessor },
    { "KeSpinLock",                         Test_KeSpinLock },
    { "KeThreadedDpc",                      Test_KeThreadedDpc },
    { "KeTime",                             Test_KeTime },
    { "KeTimer",                            Test_KeTimer },
    { "KeTimer2KM",                         Test_KeTimer2KM },
    { "KeUnalignedAccess",                  Test_KeUnalignedAccess },
    { "KeWaitMultiple",                     Test_KeWaitMultiple },
    { "KernelType",                         Test_KernelType },
    { "MmAllocateContiguousNode",           Test_MmAllocateContiguousNode },
    { "MmAllocatePagesReclaim",             Test_MmAllocatePagesReclaim },
    { "MmContiguousAfterBurst",             Test_MmContiguousAfterBurst },
    { "MmContiguousCacheTypes",             Test_MmContiguousCacheTypes },
    { "MmMdl",                              Test_MmMdl },
    { "MmMdlDispatch",                      Test_MmMdlDispatch },
    { "MmMdlPagingRead",                    Test_MmMdlPagingRead },
    { "MmLargePages",                       Test_MmLargePages },
    { "MmSecureKM",                         Test_MmSecureKM },
    { "MmSection",                          Test_MmSection },
    { "MmSectionPartition",                 Test_MmSectionPartition },
    { "MmSystemViewCache",                  Test_MmSystemViewCache },
    { "MmSystemViewSpace",                  Test_MmSystemViewSpace },
    { "MmDriverImageAddress",               Test_MmDriverImageAddress },
    { "MmUnloadedDrivers",                  Test_MmUnloadedDrivers },
    { "MmWddmRanges",                       Test_MmWddmRanges },
    { "MmPhysicalAddressRace",              Test_MmPhysicalAddressRace },
    { "MmWddmRotate",                       Test_MmWddmRotate },
    { "MmWddmRotateValid",                  Test_MmWddmRotateValid },
    { "MmMapReserve",                       Test_MmMapReserve },
    { "MmDriverMemory",                     Test_MmDriverMemory },
    { "MmMapIoSpaceLowMemory",              Test_MmMapIoSpaceLowMemory },
    { "MmMemoryNotification",               Test_MmMemoryNotification },
    { "MmPhysical",                         Test_MmPhysical },
    { "MmPrefetchPages",                    Test_MmPrefetchPages },
    { "MmPrivatePages",                     Test_MmPrivatePages },
    { "MmReservedMapping",                  Test_MmReservedMapping },
    { "MmSelfMap",                          Test_MmSelfMap },
    { "MmUserLayout",                       Test_MmUserLayout },
    { "MmLoaderBlock",                      Test_MmLoaderBlock },
    { "MonitorBrightnessKey",               Test_MonitorBrightnessKey },
    { "NdisIfProvider",                     Test_NdisIfProvider },
    { "NdisRwLock",                         Test_NdisRwLock },
    { "NdisWdiIhvResponse",                 Test_NdisWdiIhvResponse },
    { "NdisWdiStationCaps",                 Test_NdisWdiStationCaps },
    { "NdisProcessorGroup",                 Test_NdisProcessorGroup },
    { "NdisLegacyHelpers",                  Test_NdisLegacyHelpers },
    { "NdisMiniportCharacteristics",        Test_NdisMiniportCharacteristics },
    { "NdisWriteEventLogEntry",             Test_NdisWriteEventLogEntry },
    { "NpfsConnect",                        Test_NpfsConnect },
    { "NpfsCreate",                         Test_NpfsCreate },
    { "NpfsFileInfo",                       Test_NpfsFileInfo },
    { "NpfsReadWrite",                      Test_NpfsReadWrite },
    { "NpfsVolumeInfo",                     Test_NpfsVolumeInfo },
    { "ObCallbacks",                        Test_ObCallbacks },
    { "ObHandle",                           Test_ObHandle },
    { "ObOpenByPointer",                    Test_ObOpenByPointer },
    { "ObQuery",                            Test_ObQuery },
    { "ObReference",                        Test_ObReference },
    { "ObDriveLink",                        Test_ObDriveLink },
    { "ObSdCache",                          Test_ObSdCache },
    { "ObSecurity",                         Test_ObSecurity },
    { "ObSecurityDescKM",                   Test_ObSecurityDescKM },
    { "ObSecurityMethod",                   Test_ObSecurityMethod },
    { "ObSymbolicLink",                     Test_ObSymbolicLink },
    { "ObType",                             Test_ObType },
    { "ObTypeClean",                        Test_ObTypeClean },
    { "ObTypeNoClean",                      Test_ObTypeNoClean },
    { "ObTypes",                            Test_ObTypes },
    { "-PoDisplayStateOff",                 Test_PoDisplayStateOff },
    { "-PoDisplayStateOn",                  Test_PoDisplayStateOn },
    { "-PoPowerButton",                     Test_PoPowerButton },
    { "-PoSettingSession",                  Test_PoSettingSession },
    { "PoSessionPowerInit",                 Test_PoSessionPowerInit },
    { "PoSystemVideoState",                 Test_PoSystemVideoState },
    { "PoSetSystemState",                   Test_PoSetSystemState },
    { "-PoSleepInformation",                Test_PoSleepInformation },
    { "PoPepVersions",                      Test_PoPepVersions },
    { "PoBatteryState",                     Test_PoBatteryState },
    { "PoFxState",                          Test_PoFxState },
    { "PoRequestPowerIrpIrql",              Test_PoRequestPowerIrpIrql },
    { "PoPowerLimit",                       Test_PoPowerLimit },
    { "TmTransactions",                     Test_TmTransactions },
    { "PoDefinedPowerSetting",              Test_PoDefinedPowerSetting },
    { "PoPowerSettings",                    Test_PoPowerSettings },
    { "PoThermalFanSpeed",                  Test_PoThermalFanSpeed },
    { "PoThermalZone",                      Test_PoThermalZone },
    { "PoThermalZonePolicy",                Test_PoThermalZonePolicy },
    { "PoThermalZoneHot",                   Test_PoThermalZoneHot },
    { "PoThermalZoneCritical",              Test_PoThermalZoneCritical },
    { "PoThermalZonePassive",               Test_PoThermalZonePassive },
    { "PoThermalZoneFailedRead",            Test_PoThermalZoneFailedRead },
    { "PoEffectivePowerMode",               Test_PoEffectivePowerMode },
    { "PoEnergySaver",                      Test_PoEnergySaver },
    { "PoLockConsoleOnWake",                Test_PoLockConsoleOnWake },
    { "PoPpmProcessor",                     Test_PoPpmProcessor },
    { "PoKernelPowerRequest",               Test_PoKernelPowerRequest },
    { "PsNotify",                           Test_PsNotify },
    { "PsEnergy",                           Test_PsEnergy },
    { "PsTls",                              Test_PsTls },
    { "PsSilo",                             Test_PsSilo },
    { "ObTagged",                           Test_ObTagged },
    { "KeRcu",                              Test_KeRcu },
    { "ExExtrasRundownClassic",             Test_ExExtrasRundownClassic },
    { "ExExtrasFirmware",                   Test_ExExtrasFirmware },
    { "ExExtrasRcu",                        Test_ExExtrasRcu },
    { "ExExtrasPool",                       Test_ExExtrasPool },
    { "ExWorkerOnDemand",                   Test_ExWorkerOnDemand },
    { "ExExtrasPrm",                        Test_ExExtrasPrm },
    { "PoExtras",                           Test_PoExtras },
    { "MmExtras",                           Test_MmExtras },
    { "MmExtrasMapViewEx",                  Test_MmExtrasMapViewEx },
    { "MmMapMdlTwice",                      Test_MmMapMdlTwice },
    { "SeExtras",                           Test_SeExtras },
    { "IoExtrasFile",                       Test_IoExtrasFile },
    { "IoExtrasIrp",                        Test_IoExtrasIrp },
    { "IoExtrasWork",                       Test_IoExtrasWork },
    { "IoExtrasBootDisk",                   Test_IoExtrasBootDisk },
    { "IoExtrasPriority",                   Test_IoExtrasPriority },
    { "IoExtrasPropagate",                  Test_IoExtrasPropagate },
    { "IoExtrasRedirection",                Test_IoExtrasRedirection },
    { "IoExtrasKsr",                        Test_IoExtrasKsr },
    { "RtlExtras",                          Test_RtlExtras },
    { "FsRtlExtrasMcb",                      Test_FsRtlExtrasMcb },
    { "FsRtlExtrasTunnel",                   Test_FsRtlExtrasTunnel },
    { "FsRtlExtrasNames",                    Test_FsRtlExtrasNames },
    { "FsRtlExtrasMisc",                     Test_FsRtlExtrasMisc },
    { "FsRtlExtrasVdl",                      Test_FsRtlExtrasVdl },
    { "FsRtlExtrasEcpIrp",                   Test_FsRtlExtrasEcpIrp },
    { "FsRtlExtrasNotify",                   Test_FsRtlExtrasNotify },
    { "WheaApi",                            Test_WheaApi },
    { "PsAvailableCpus",                    Test_PsAvailableCpus },
    { "PsPrefetching",                      Test_PsPrefetching },
    { "KeDpcWatchdog",                      Test_KeDpcWatchdog },
    { "IoDevicePropertyData",               Test_IoDevicePropertyData },
    { "KseShim",                            Test_KseShim },
    { "KseDeviceData",                      Test_KseDeviceData },
    { "PsPropertyThread",                   Test_PsPropertyThread },
    { "PsPropertyJob",                      Test_PsPropertyJob },
    { "PsPropertyThreadExit",               Test_PsPropertyThreadExit },
    { "PsPropertyDispatch",                 Test_PsPropertyDispatch },
    { "PsModern",                           Test_PsModern },
    { "PsModernIdentity",                   Test_PsModernIdentity },
    { "PsModernPolicy",                     Test_PsModernPolicy },
    { "PsModernPriority",                   Test_PsModernPriority },
    { "PsWin32kPriorityFloor",               Test_PsWin32kPriorityFloor },
    { "PsWin32kPriorityFloorScheduling",     Test_PsWin32kPriorityFloorScheduling },
    { "PsThreadPriorityBoost",              Test_PsThreadPriorityBoost },
    { "PsUnEstablishWin32Callouts",         Test_PsUnEstablishWin32Callouts },
    { "PsWddmFault",                        Test_PsWddmFault },
    { "PsWddmWindow",                       Test_PsWddmWindow },
    { "PsWin32Callouts",                    Test_PsWin32Callouts },
    { "PsQuota",                            Test_PsQuota },
    { "PsWin32Thread",                      Test_PsWin32Thread },
    { "SeAccessCheckKM",                    Test_SeAccessCheckKM },
    { "RtlAvlTreeKM",                       Test_RtlAvlTree },
    { "RtlAtomEx",                          Test_RtlAtomEx },
    { "RtlAssertUnanswered",                Test_RtlAssertUnanswered },
    { "RtlExceptionKM",                     Test_RtlException },
    { "RtlGetVersion",                      Test_RtlGetVersion },
    { "RtlIntSafeKM",                       Test_RtlIntSafe },
    { "RtlIsValidOemCharacter",             Test_RtlIsValidOemCharacter },
    { "PsProcessInfo",                      Test_PsProcessInfo },
    { "PsProtection",                       Test_PsProtection },
    { "PsNotifyKM",                         Test_PsNotifyKM },
    { "PsNotifyLimit",                      Test_PsNotifyLimit },
    { "PsGetVersion",                       Test_PsGetVersion },
    { "PsSystemThread",                     Test_PsSystemThread },
    { "PsPico",                             Test_PsPico },
    { "PsJobCommit",                        Test_PsJobCommit },
    { "RtlBitmapKM",                        Test_RtlBitmapKM },
    { "RtlBitmapEx",                        Test_RtlBitmapEx },
    { "RtlGenericTableKM",                  Test_RtlGenericTableKM },
    { "RtlTableElementKM",                  Test_RtlTableElementKM },
    { "RtlGuidKM",                          Test_RtlGuidKM },
    { "RtlImageKM",                         Test_RtlImageKM },
    { "CrtSecureKM",                        Test_CrtSecureKM },
    { "CrtSecureKMNarrow",                  Test_CrtSecureKMNarrow },
    { "RtlQueryRegistryKM",                 Test_RtlQueryRegistryKM },
    { "RtlChunksKM",                        Test_RtlChunksKM },
    { "RtlImageResourcesKM",                Test_RtlImageResourcesKM },
    { "RtlRandomKM",                        Test_RtlRandomKM },
    { "ZwDuplicateKM",                      Test_ZwDuplicateKM },
    { "ZwFileKM",                           Test_ZwFileKM },
    { "ZwStubLayout",                       Test_ZwStubLayout },
    { "ZwSystemInfoKM",                     Test_ZwSystemInfoKM },
    { "RtlHashTableKM",                     Test_RtlHashTableKM },
    { "RtlMemoryKM",                        Test_RtlMemory },
    { "RtlRangeList",                       Test_RtlRangeList },
    { "RtlTokenMembership",                 Test_RtlTokenMembership },
    { "-RtlTokenMembershipLevel",           Test_RtlTokenMembershipLevel },
    { "-RtlTokenMembershipLpac",            Test_RtlTokenMembershipLpac },
    { "-RtlTokenMembershipDenied",          Test_RtlTokenMembershipDenied },
    { "-RtlTokenMembershipRestricted",      Test_RtlTokenMembershipRestricted },
    { "RtlCmResource",                      Test_RtlCmResource },
    { "RtlCompareAltitudesKM",              Test_RtlCompareAltitudesKM },
    { "RtlDirectoryEnumKM",                 Test_RtlDirectoryEnumKM },
    { "RtlPrefixTableKM",                   Test_RtlPrefixTableKM },
    { "RtlGenerate8dot3NameKM",             Test_RtlGenerate8dot3NameKM },
    { "RtlUnicodePrefixKM",                 Test_RtlUnicodePrefixKM },
    { "RtlHeapKM",                            Test_RtlHeapKM },
    { "RtlOemCharacterKM",                    Test_RtlOemCharacterKM },
    { "RtlBootStatusKM",                      Test_RtlBootStatusKM },
    { "ExInterlockedPopLost",                 Test_ExInterlockedPopLost },
    { "RtlAvlRemoveKM",                       Test_RtlAvlRemoveKM },
    { "RtlFrameChainKM",                      Test_RtlFrameChainKM },
    { "RtlTraceDatabaseKM",                   Test_RtlTraceDatabaseKM },
    { "RtlRangeSetKM",                        Test_RtlRangeSetKM },
    { "RtlRegistryKM",                      Test_RtlRegistry },
    { "RtlTimeKM",                          Test_RtlTimeKM },
    { "RtlStringSupportKM",                 Test_RtlStringSupportKM },
#ifdef KMT_SMP_TESTS
    { "KeArm64Apc",                         Test_KeArm64Apc },
    { "KeArm64Dispatcher",                  Test_KeArm64Dispatcher },
    { "KeArm64WakePlacement",               Test_KeArm64WakePlacement },
    { "KeArm64Interrupt",                   Test_KeArm64Interrupt },
    { "KeArm64ProcessorChange",              Test_KeArm64ProcessorChange },
    { "KeArm64IpiBroadcast",                Test_KeArm64IpiBroadcast },
    { "KeArm64Numa",                        Test_KeArm64Numa },
    { "KeArm64DpcImportance",               Test_KeArm64DpcImportance },
    { "KeArm64Smp",                         Test_KeArm64Smp },
    { "KeArm64Smt",                         Test_KeArm64Smt },
    { "KeArm64SubNodeSched",                Test_KeArm64SubNodeSched },
    { "KeArm64ThreadProcess",               Test_KeArm64ThreadProcess },
    { "KeArm64AffinityEx",                  Test_KeArm64AffinityEx },
    { "KeArm64SpinLock",                    Test_KeArm64SpinLock },
#endif
#ifdef KMT_WIN11_TESTS
    { "Win11NewKM",                         Test_Win11NewKM },
    { "MmWin11KM",                          Test_MmWin11KM },
    { "MmMdlWin11KM",                       Test_MmMdlWin11KM },
    { "MmPoolWin11KM",                      Test_MmPoolWin11KM },
    { "MmSectionWin11KM",                   Test_MmSectionWin11KM },
    { "MmPteWin11KM",                       Test_MmPteWin11KM },
#endif
    { "RtlSehUnwindKM",                     Test_RtlSehUnwind },
    { "RtlSplayTreeKM",                     Test_RtlSplayTree },
    { "RtlStackKM",                         Test_RtlStack },
    { "RtlStrSafeKM",                       Test_RtlStrSafe },
    { "RtlUnicodeStringKM",                 Test_RtlUnicodeString },
    { "SeInheritance",                      Test_SeInheritance },
    { "-SeLinkedPairKM",                    Test_SeLinkedPairKM },
    { "SeLogonSession",                     Test_SeLogonSession },
    { "SeSddl",                             Test_SeSddl },
    { "SeSddlListOrder",                    Test_SeSddlListOrder },
    { "SeQueryInfoToken",                   Test_SeQueryInfoToken },
    { "SeQueryTokenClasses",                Test_SeQueryTokenClasses },
    { "SeTokenFiltering",                   Test_SeTokenFiltering },
    { "-SeTokenLayoutKM",                   Test_SeTokenLayoutKM },
    { "SePrimaryTokenRelease",              Test_SePrimaryTokenRelease },
    { "SeAccessState",                      Test_SeAccessState },
    { "ZwAllocateVirtualMemory",            Test_ZwAllocateVirtualMemory },
    { "ZwCreateSection",                    Test_ZwCreateSection },
    { "ZwMapViewOfSection",                 Test_ZwMapViewOfSection },
    { "ZwWaitForMultipleObjects",           Test_ZwWaitForMultipleObjects},
#ifdef _M_AMD64
    { "RtlCaptureContextKM",                Test_RtlCaptureContext },
#endif
    { NULL,                                 NULL }
};
