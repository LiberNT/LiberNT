
#define STANDALONE
#include <apitest.h>

extern void func_ClassAddProperty(void);
extern void func_AcpiDeviceCapabilities(void);
extern void func_AcpiDeviceNames(void);
extern void func_CfgMgr32EnumSubkeys(void);
extern void func_ClassDriverId(void);
extern void func_ClassInstallParams(void);
extern void func_CM_Set_DevNode_Registry_Property(void);
extern void func_CopyFilesRenameList(void);
extern void func_NewClassInstall(void);
extern void func_devclass(void);
extern void func_DeviceBusText(void);
extern void func_DevicePropertySurvey(void);
extern void func_AbsentDeviceProperty(void);
extern void func_DeviceNumaProperty(void);
extern void func_DelService(void);
extern void func_DeviceClassName(void);
extern void func_DeviceDescription(void);
extern void func_DeviceDisableScope(void);
extern void func_DeviceExtension(void);
extern void func_DeviceIdChange(void);
extern void func_DeviceInterfaceAlias(void);
extern void func_DeviceSecurityAlias(void);
extern void func_DeviceSecurityString(void);
extern void func_DisabledService(void);
extern void func_InstallCatalog(void);
extern void func_DeviceListLowIntegrity(void);
extern void func_InterfaceInfLines(void);
extern void func_InterfaceKeySection(void);
extern void func_InterfaceListLowIntegrity(void);
extern void func_InterfaceNeedsSection(void);
extern void func_InterfacesNullDriver(void);
extern void func_KmdfServiceSection(void);
extern void func_PackageRootDevice(void);
extern void func_DriverFeatureScore(void);
extern void func_DriverFilesNeedReboot(void);
extern void func_DriverFilesNeedsSection(void);
extern void func_DriverInfoDetailIds(void);
extern void func_DriverLoadProblem(void);
extern void func_DriverPackageIncludes(void);
extern void func_DriverPackageSignerScore(void);
extern void func_DriverStoreDestination(void);
extern void func_DevicePdoName(void);
extern void func_DeviceDisablePersist(void);
extern void func_DevicePowerOnDisable(void);
extern void func_DeviceRemoveVeto(void);
extern void func_DeviceSafeRemoval(void);
extern void func_DeviceSurpriseRemoval(void);
extern void func_GenericButtonStart(void);
extern void func_HostBridgeStart(void);
extern void func_InboxClasses(void);
extern void func_InboxAudioIncludes(void);
extern void func_InboxDriverDate(void);
extern void func_InboxHdAudioControllers(void);
extern void func_InboxIdeControllers(void);
extern void func_InboxNetworkAdapters(void);
extern void func_InboxNullDrivers(void);
extern void func_InterruptAffinityPolicy(void);
extern void func_SetupDiGetActualModelsSection(void);
extern void func_SetupDiGetDeviceInterfaceDetail(void);
extern void func_SetupDiGetHwProfileList(void);
extern void func_InvalidDeviceInfoSet(void);
extern void func_LegacyDeviceParent(void);
extern void func_NestedNeedsSection(void);
extern void func_NetInterfaceNames(void);
extern void func_NewDeviceInstall(void);
extern void func_ParentIdPrefix(void);
extern void func_PciBridgeInterrupt(void);
extern void func_PciBridgeWindows(void);
extern void func_PciDebuggerDevice(void);
extern void func_PciDeviceIds(void);
extern void func_PciBridgeRestart(void);
extern void func_PciPortResources(void);
extern void func_DisableableParents(void);
extern void func_HalDeviceIds(void);
extern void func_ProcessorDeviceIds(void);
extern void func_ProfileDisable(void);
extern void func_SoftwareBusRestart(void);
extern void func_SetupInstallServicesFromInfSectionEx(void);
extern void func_SetupOpenAppendInfFile(void);
extern void func_RamdiskBus(void);
extern void func_ReenumerateFlags(void);
extern void func_SerialPortName(void);
extern void func_ServiceFilterDrivers(void);
extern void func_ServiceFilterNoLegacyNode(void);
extern void func_SoftwareComponent(void);
extern void func_SetupCommitFileQueue(void);
extern void func_UsbCyclePort(void);
extern void func_SetupDiInstallClassExA(void);
extern void func_SetupDiInterfaceSubkeys(void);
extern void func_SetupDiOpenDeviceInterface(void);
extern void func_SetupInstallFile(void);
extern void func_SetupInstallRegisterDlls(void);
extern void func_AddRegRegistryView(void);
extern void func_SysButtonDevices(void);
extern void func_UsbHubInformation(void);
extern void func_PublishedInfReuse(void);
extern void func_SwDevice(void);
extern void func_UsbInterfaceIds(void);
extern void func_WineFakeDlls(void);

extern void func_ClassPropertyAndLog(void);
const struct test winetest_testlist[] =
{
    { "ClassAddProperty", func_ClassAddProperty },
    { "AcpiDeviceCapabilities", func_AcpiDeviceCapabilities },
    { "AcpiDeviceNames", func_AcpiDeviceNames },
    { "CfgMgr32EnumSubkeys", func_CfgMgr32EnumSubkeys },
    { "ClassDriverId", func_ClassDriverId },
    { "ClassInstallParams", func_ClassInstallParams },
    { "CM_Set_DevNode_Registry_Property", func_CM_Set_DevNode_Registry_Property },
    { "CopyFilesRenameList", func_CopyFilesRenameList },
    { "NewClassInstall", func_NewClassInstall },
    { "devclass", func_devclass },
    { "DeviceBusText", func_DeviceBusText },
    { "DevicePropertySurvey", func_DevicePropertySurvey },
    { "AbsentDeviceProperty", func_AbsentDeviceProperty },
    { "DeviceNumaProperty", func_DeviceNumaProperty },
    { "DelService", func_DelService },
    { "DeviceClassName", func_DeviceClassName },
    { "DeviceDescription", func_DeviceDescription },
    { "DeviceDisableScope", func_DeviceDisableScope },
    { "DeviceExtension", func_DeviceExtension },
    { "DeviceIdChange", func_DeviceIdChange },
    { "DeviceInterfaceAlias", func_DeviceInterfaceAlias },
    { "DeviceSecurityAlias", func_DeviceSecurityAlias },
    { "DeviceSecurityString", func_DeviceSecurityString },
    { "DisabledService", func_DisabledService },
    { "InstallCatalog", func_InstallCatalog },
    { "DeviceListLowIntegrity", func_DeviceListLowIntegrity },
    { "InterfaceInfLines", func_InterfaceInfLines },
    { "InterfaceKeySection", func_InterfaceKeySection },
    { "InterfaceListLowIntegrity", func_InterfaceListLowIntegrity },
    { "InterfaceNeedsSection", func_InterfaceNeedsSection },
    { "InterfacesNullDriver", func_InterfacesNullDriver },
    { "KmdfServiceSection", func_KmdfServiceSection },
    { "PackageRootDevice", func_PackageRootDevice },
    { "DriverFeatureScore", func_DriverFeatureScore },
    { "DriverFilesNeedReboot", func_DriverFilesNeedReboot },
    { "DriverFilesNeedsSection", func_DriverFilesNeedsSection },
    { "DriverInfoDetailIds", func_DriverInfoDetailIds },
    { "DriverLoadProblem", func_DriverLoadProblem },
    { "DriverPackageIncludes", func_DriverPackageIncludes },
    { "DriverPackageSignerScore", func_DriverPackageSignerScore },
    { "DriverStoreDestination", func_DriverStoreDestination },
    { "DevicePdoName", func_DevicePdoName },
    { "DeviceDisablePersist", func_DeviceDisablePersist },
    { "DevicePowerOnDisable", func_DevicePowerOnDisable },
    { "DeviceRemoveVeto", func_DeviceRemoveVeto },
    { "DeviceSafeRemoval", func_DeviceSafeRemoval },
    { "DeviceSurpriseRemoval", func_DeviceSurpriseRemoval },
    { "GenericButtonStart", func_GenericButtonStart },
    { "HostBridgeStart", func_HostBridgeStart },
    { "InboxClasses", func_InboxClasses },
    { "InboxAudioIncludes", func_InboxAudioIncludes },
    { "InboxDriverDate", func_InboxDriverDate },
    { "InboxHdAudioControllers", func_InboxHdAudioControllers },
    { "InboxIdeControllers", func_InboxIdeControllers },
    { "InboxNetworkAdapters", func_InboxNetworkAdapters },
    { "InboxNullDrivers", func_InboxNullDrivers },
    { "InterruptAffinityPolicy", func_InterruptAffinityPolicy },
    { "SetupDiGetActualModelsSection", func_SetupDiGetActualModelsSection },
    { "SetupDiGetDeviceInterfaceDetail", func_SetupDiGetDeviceInterfaceDetail },
    { "SetupDiGetHwProfileList", func_SetupDiGetHwProfileList },
    { "InvalidDeviceInfoSet", func_InvalidDeviceInfoSet },
    { "LegacyDeviceParent", func_LegacyDeviceParent },
    { "NestedNeedsSection", func_NestedNeedsSection },
    { "NetInterfaceNames", func_NetInterfaceNames },
    { "NewDeviceInstall", func_NewDeviceInstall },
    { "ParentIdPrefix", func_ParentIdPrefix },
    { "PciBridgeInterrupt", func_PciBridgeInterrupt },
    { "PciBridgeWindows", func_PciBridgeWindows },
    { "PciDebuggerDevice", func_PciDebuggerDevice },
    { "PciDeviceIds", func_PciDeviceIds },
    { "PciBridgeRestart", func_PciBridgeRestart },
    { "PciPortResources", func_PciPortResources },
    { "DisableableParents", func_DisableableParents },
    { "HalDeviceIds", func_HalDeviceIds },
    { "ProcessorDeviceIds", func_ProcessorDeviceIds },
    { "ProfileDisable", func_ProfileDisable },
    { "SoftwareBusRestart", func_SoftwareBusRestart },
    { "SetupInstallServicesFromInfSectionEx", func_SetupInstallServicesFromInfSectionEx},
    { "SetupOpenAppendInfFile", func_SetupOpenAppendInfFile},
    { "RamdiskBus", func_RamdiskBus },
    { "ReenumerateFlags", func_ReenumerateFlags },
    { "SerialPortName", func_SerialPortName },
    { "ServiceFilterDrivers", func_ServiceFilterDrivers },
    { "ServiceFilterNoLegacyNode", func_ServiceFilterNoLegacyNode },
    { "SoftwareComponent", func_SoftwareComponent },
    { "SetupCommitFileQueue", func_SetupCommitFileQueue },
    { "UsbCyclePort", func_UsbCyclePort },
    { "SetupDiInstallClassExA", func_SetupDiInstallClassExA},
    { "SetupDiInterfaceSubkeys", func_SetupDiInterfaceSubkeys },
    { "SetupDiOpenDeviceInterface", func_SetupDiOpenDeviceInterface },
    { "SetupInstallFile", func_SetupInstallFile },
    { "SetupInstallRegisterDlls", func_SetupInstallRegisterDlls },
    { "AddRegRegistryView", func_AddRegRegistryView },
    { "SysButtonDevices", func_SysButtonDevices },
    { "UsbHubInformation", func_UsbHubInformation },
    { "PublishedInfReuse", func_PublishedInfReuse },
    { "SwDevice", func_SwDevice },
    { "UsbInterfaceIds", func_UsbInterfaceIds },
    { "WineFakeDlls", func_WineFakeDlls },
    { "ClassPropertyAndLog", func_ClassPropertyAndLog },
    { 0, 0 }
};
