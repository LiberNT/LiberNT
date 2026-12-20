
list(APPEND SOURCE
    ClassPropertyAndLog.c
    CM_Set_DevNode_Registry_Property.c
    CopyFilesRenameList.c
    AcpiDeviceCapabilities.c
    ClassAddProperty.c
    CfgMgr32EnumSubkeys.c
    ClassInstallParams.c
    devclass.c
    DeviceClassName.c
    DeviceDescription.c
    DeviceExtension.c
    DeviceInterfaceAlias.c
    DeviceSecurityAlias.c
    DisabledService.c
    NewClassInstall.c
    DeviceListLowIntegrity.c
    InterfaceKeySection.c
    InterfaceListLowIntegrity.c
    InterfaceNeedsSection.c
    KmdfServiceSection.c
    PackageRootDevice.c
    DriverFeatureScore.c
    DriverFilesNeedReboot.c
    DriverFilesNeedsSection.c
    DriverInfoDetailIds.c
    DriverPackageIncludes.c
    DriverPackageSignerScore.c
    DriverStoreDestination.c
    HalDeviceIds.c
    DevicePdoName.c
    DisableableParents.c
    DeviceDisablePersist.c
    DevicePowerOnDisable.c
    DeviceRemoveVeto.c
    DeviceSafeRemoval.c
    DeviceSurpriseRemoval.c
    GenericButtonStart.c
    HostBridgeStart.c
    InboxClasses.c
    InboxAudioIncludes.c
    InboxDriverDate.c
    InboxIdeControllers.c
    InboxNetworkAdapters.c
    InstallCatalog.c
    InterruptAffinityPolicy.c
    InvalidDeviceInfoSet.c
    LegacyDeviceParent.c
    NestedNeedsSection.c
    NetInterfaceNames.c
    NewDeviceInstall.c
    ParentIdPrefix.c
    PciBridgeInterrupt.c
    PciBridgeWindows.c
    PciBridgeRestart.c
    PciPortResources.c
    PciDebuggerDevice.c
    PciDeviceIds.c
    ProcessorDeviceIds.c
    SoftwareBusRestart.c
    SetupCommitFileQueue.c
    UsbCyclePort.c
    SetupDiInstallClassExA.c
    SetupDiInterfaceSubkeys.c
    SetupDiOpenDeviceInterface.c
    SetupDiGetActualModelsSection.c
    SetupDiGetDeviceInterfaceDetail.c
    SetupInstallFile.c
    SetupInstallRegisterDlls.c
    AddRegRegistryView.c
    SetupInstallServicesFromInfSectionEx.c
    RamdiskBus.c
    ReenumerateFlags.c
    ServiceFilterNoLegacyNode.c
    SoftwareComponent.c
    SysButtonDevices.c
    UsbHubInformation.c
    SwDevice.c
    UsbInterfaceIds.c
    WineFakeDlls.c
    testlist.c)

add_executable(setupapi_apitest ${SOURCE})
target_link_libraries(setupapi_apitest ${PSEH_LIB})
set_module_type(setupapi_apitest win32cui)
add_importlibs(setupapi_apitest advapi32 cfgmgr32 crypt32 newdev setupapi user32 ole32 msvcrt kernel32)
add_rostests_file(TARGET setupapi_apitest)
