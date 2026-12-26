/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Base classes of the built-in classes, and queries on them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"
#include "wmirepo.h"

typedef struct _WMI_BASE_CLASS
{
    const WCHAR *Class;
    const WCHAR *Superclass;
    BOOL Abstract;
    const struct column *Columns;
    UINT ColumnCount;
} WMI_BASE_CLASS;

static const struct column Columns_CIM_BasedOn[] =
{
    { L"EndingAddress", CIM_UINT64 },
    { L"StartingAddress", CIM_UINT64 }
};

static const struct column Columns_CIM_BIOSElement[] =
{
    { L"PrimaryBIOS", CIM_BOOLEAN }
};

static const struct column Columns_CIM_CacheMemory[] =
{
    { L"Associativity", CIM_UINT16 },
    { L"CacheType", CIM_UINT16 },
    { L"FlushTimer", CIM_UINT32 },
    { L"Level", CIM_UINT16 },
    { L"LineSize", CIM_UINT32 },
    { L"ReadPolicy", CIM_UINT16 },
    { L"ReplacementPolicy", CIM_UINT16 },
    { L"WritePolicy", CIM_UINT16 }
};

static const struct column Columns_CIM_Card[] =
{
    { L"HostingBoard", CIM_BOOLEAN },
    { L"RequirementsDescription", CIM_STRING },
    { L"RequiresDaughterBoard", CIM_BOOLEAN },
    { L"SlotLayout", CIM_STRING },
    { L"SpecialRequirements", CIM_BOOLEAN }
};

static const struct column Columns_CIM_Chassis[] =
{
    { L"ChassisTypes", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CurrentRequiredOrProduced", CIM_SINT16 },
    { L"HeatGeneration", CIM_UINT16 },
    { L"NumberOfPowerCords", CIM_UINT16 },
    { L"TypeDescriptions", CIM_STRING | CIM_FLAG_ARRAY }
};

static const struct column Columns_CIM_Chip[] =
{
    { L"FormFactor", CIM_UINT16 }
};

static const struct column Columns_CIM_Controller[] =
{
    { L"MaxNumberControlled", CIM_UINT32 },
    { L"ProtocolSupported", CIM_UINT16 },
    { L"TimeOfLastReset", CIM_DATETIME }
};

static const struct column Columns_CIM_CoolingDevice[] =
{
    { L"ActiveCooling", CIM_BOOLEAN }
};

static const struct column Columns_CIM_Dependency[] =
{
    { L"Antecedent", CIM_REFERENCE },
    { L"Dependent", CIM_REFERENCE }
};

static const struct column Columns_CIM_DesktopMonitor[] =
{
    { L"Bandwidth", CIM_UINT32 },
    { L"DisplayType", CIM_UINT16 },
    { L"ScreenHeight", CIM_UINT32 },
    { L"ScreenWidth", CIM_UINT32 }
};

static const struct column Columns_CIM_DiskPartition[] =
{
    { L"Bootable", CIM_BOOLEAN },
    { L"PrimaryPartition", CIM_BOOLEAN }
};

static const struct column Columns_CIM_ElementSetting[] =
{
    { L"Element", CIM_REFERENCE },
    { L"Setting", CIM_REFERENCE }
};

static const struct column Columns_CIM_Fan[] =
{
    { L"DesiredSpeed", CIM_UINT64 },
    { L"VariableSpeed", CIM_BOOLEAN }
};

static const struct column Columns_CIM_LogicalDevice[] =
{
    { L"Availability", CIM_UINT16 },
    { L"ConfigManagerErrorCode", CIM_UINT32 },
    { L"ConfigManagerUserConfig", CIM_BOOLEAN },
    { L"CreationClassName", CIM_STRING },
    { L"DeviceID", CIM_STRING },
    { L"ErrorCleared", CIM_BOOLEAN },
    { L"ErrorDescription", CIM_STRING },
    { L"LastErrorCode", CIM_UINT32 },
    { L"PNPDeviceID", CIM_STRING },
    { L"PowerManagementCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"PowerManagementSupported", CIM_BOOLEAN },
    { L"StatusInfo", CIM_UINT16 },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING }
};

static const struct column Columns_CIM_LogicalDisk[] =
{
    { L"FreeSpace", CIM_UINT64 },
    { L"Size", CIM_UINT64 }
};

static const struct column Columns_CIM_LogicalFile[] =
{
    { L"AccessMask", CIM_UINT32 },
    { L"Archive", CIM_BOOLEAN },
    { L"Compressed", CIM_BOOLEAN },
    { L"CompressionMethod", CIM_STRING },
    { L"CreationClassName", CIM_STRING },
    { L"CreationDate", CIM_DATETIME },
    { L"CSCreationClassName", CIM_STRING },
    { L"CSName", CIM_STRING },
    { L"Drive", CIM_STRING },
    { L"EightDotThreeFileName", CIM_STRING },
    { L"Encrypted", CIM_BOOLEAN },
    { L"EncryptionMethod", CIM_STRING },
    { L"Extension", CIM_STRING },
    { L"FileName", CIM_STRING },
    { L"FileSize", CIM_UINT64 },
    { L"FileType", CIM_STRING },
    { L"FSCreationClassName", CIM_STRING },
    { L"FSName", CIM_STRING },
    { L"Hidden", CIM_BOOLEAN },
    { L"InUseCount", CIM_UINT64 },
    { L"LastAccessed", CIM_DATETIME },
    { L"LastModified", CIM_DATETIME },
    { L"Path", CIM_STRING },
    { L"Readable", CIM_BOOLEAN },
    { L"System", CIM_BOOLEAN },
    { L"Writeable", CIM_BOOLEAN }
};

static const struct column Columns_CIM_ManagedSystemElement[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"Status", CIM_STRING }
};

static const struct column Columns_CIM_MediaAccessDevice[] =
{
    { L"Capabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CapabilityDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
    { L"CompressionMethod", CIM_STRING },
    { L"DefaultBlockSize", CIM_UINT64 },
    { L"ErrorMethodology", CIM_STRING },
    { L"MaxBlockSize", CIM_UINT64 },
    { L"MaxMediaSize", CIM_UINT64 },
    { L"MinBlockSize", CIM_UINT64 },
    { L"NeedsCleaning", CIM_BOOLEAN },
    { L"NumberOfMediaSupported", CIM_UINT32 }
};

static const struct column Columns_CIM_Memory[] =
{
    { L"AdditionalErrorData", CIM_UINT8 | CIM_FLAG_ARRAY },
    { L"CorrectableError", CIM_BOOLEAN },
    { L"EndingAddress", CIM_UINT64 },
    { L"ErrorAccess", CIM_UINT16 },
    { L"ErrorAddress", CIM_UINT64 },
    { L"ErrorData", CIM_UINT8 | CIM_FLAG_ARRAY },
    { L"ErrorDataOrder", CIM_UINT16 },
    { L"ErrorInfo", CIM_UINT16 },
    { L"ErrorResolution", CIM_UINT64 },
    { L"ErrorTime", CIM_DATETIME },
    { L"ErrorTransferSize", CIM_UINT32 },
    { L"OtherErrorDescription", CIM_STRING },
    { L"StartingAddress", CIM_UINT64 },
    { L"SystemLevelAddress", CIM_BOOLEAN }
};

static const struct column Columns_CIM_NetworkAdapter[] =
{
    { L"AutoSense", CIM_BOOLEAN },
    { L"MaxSpeed", CIM_UINT64 },
    { L"NetworkAddresses", CIM_STRING | CIM_FLAG_ARRAY },
    { L"PermanentAddress", CIM_STRING },
    { L"Speed", CIM_UINT64 }
};

static const struct column Columns_CIM_OperatingSystem[] =
{
    { L"CreationClassName", CIM_STRING },
    { L"CSCreationClassName", CIM_STRING },
    { L"CSName", CIM_STRING },
    { L"CurrentTimeZone", CIM_SINT16 },
    { L"Distributed", CIM_BOOLEAN },
    { L"FreePhysicalMemory", CIM_UINT64 },
    { L"FreeSpaceInPagingFiles", CIM_UINT64 },
    { L"FreeVirtualMemory", CIM_UINT64 },
    { L"LastBootUpTime", CIM_DATETIME },
    { L"LocalDateTime", CIM_DATETIME },
    { L"MaxNumberOfProcesses", CIM_UINT32 },
    { L"MaxProcessMemorySize", CIM_UINT64 },
    { L"NumberOfLicensedUsers", CIM_UINT32 },
    { L"NumberOfProcesses", CIM_UINT32 },
    { L"NumberOfUsers", CIM_UINT32 },
    { L"OSType", CIM_UINT16 },
    { L"OtherTypeDescription", CIM_STRING },
    { L"SizeStoredInPagingFiles", CIM_UINT64 },
    { L"TotalSwapSpaceSize", CIM_UINT64 },
    { L"TotalVirtualMemorySize", CIM_UINT64 },
    { L"TotalVisibleMemorySize", CIM_UINT64 },
    { L"Version", CIM_STRING }
};

static const struct column Columns_CIM_PCVideoController[] =
{
    { L"NumberOfColorPlanes", CIM_UINT16 },
    { L"VideoArchitecture", CIM_UINT16 },
    { L"VideoMode", CIM_UINT16 }
};

static const struct column Columns_CIM_PhysicalComponent[] =
{
    { L"HotSwappable", CIM_BOOLEAN },
    { L"Removable", CIM_BOOLEAN },
    { L"Replaceable", CIM_BOOLEAN }
};

static const struct column Columns_CIM_PhysicalElement[] =
{
    { L"CreationClassName", CIM_STRING },
    { L"Manufacturer", CIM_STRING },
    { L"Model", CIM_STRING },
    { L"OtherIdentifyingInfo", CIM_STRING },
    { L"PartNumber", CIM_STRING },
    { L"PoweredOn", CIM_BOOLEAN },
    { L"SerialNumber", CIM_STRING },
    { L"SKU", CIM_STRING },
    { L"Tag", CIM_STRING },
    { L"Version", CIM_STRING }
};

static const struct column Columns_CIM_PhysicalFrame[] =
{
    { L"AudibleAlarm", CIM_BOOLEAN },
    { L"BreachDescription", CIM_STRING },
    { L"CableManagementStrategy", CIM_STRING },
    { L"LockPresent", CIM_BOOLEAN },
    { L"SecurityBreach", CIM_UINT16 },
    { L"ServiceDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
    { L"ServicePhilosophy", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"VisibleAlarm", CIM_BOOLEAN }
};

static const struct column Columns_CIM_PhysicalMedia[] =
{
    { L"Capacity", CIM_UINT64 },
    { L"CleanerMedia", CIM_BOOLEAN },
    { L"MediaDescription", CIM_STRING },
    { L"MediaType", CIM_UINT16 },
    { L"WriteProtectOn", CIM_BOOLEAN }
};

static const struct column Columns_CIM_PhysicalMemory[] =
{
    { L"BankLabel", CIM_STRING },
    { L"Capacity", CIM_UINT64 },
    { L"DataWidth", CIM_UINT16 },
    { L"InterleavePosition", CIM_UINT32 },
    { L"MemoryType", CIM_UINT16 },
    { L"PositionInRow", CIM_UINT32 },
    { L"Speed", CIM_UINT32 },
    { L"TotalWidth", CIM_UINT16 }
};

static const struct column Columns_CIM_PhysicalPackage[] =
{
    { L"Depth", CIM_REAL32 },
    { L"Height", CIM_REAL32 },
    { L"HotSwappable", CIM_BOOLEAN },
    { L"Removable", CIM_BOOLEAN },
    { L"Replaceable", CIM_BOOLEAN },
    { L"Weight", CIM_REAL32 },
    { L"Width", CIM_REAL32 }
};

static const struct column Columns_CIM_Printer[] =
{
    { L"AvailableJobSheets", CIM_STRING | CIM_FLAG_ARRAY },
    { L"Capabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CapabilityDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
    { L"CharSetsSupported", CIM_STRING | CIM_FLAG_ARRAY },
    { L"CurrentCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CurrentCharSet", CIM_STRING },
    { L"CurrentLanguage", CIM_UINT16 },
    { L"CurrentMimeType", CIM_STRING },
    { L"CurrentNaturalLanguage", CIM_STRING },
    { L"CurrentPaperType", CIM_STRING },
    { L"DefaultCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"DefaultCopies", CIM_UINT32 },
    { L"DefaultLanguage", CIM_UINT16 },
    { L"DefaultMimeType", CIM_STRING },
    { L"DefaultNumberUp", CIM_UINT32 },
    { L"DefaultPaperType", CIM_STRING },
    { L"DetectedErrorState", CIM_UINT16 },
    { L"ErrorInformation", CIM_STRING | CIM_FLAG_ARRAY },
    { L"HorizontalResolution", CIM_UINT32 },
    { L"JobCountSinceLastReset", CIM_UINT32 },
    { L"LanguagesSupported", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"MarkingTechnology", CIM_UINT16 },
    { L"MaxCopies", CIM_UINT32 },
    { L"MaxNumberUp", CIM_UINT32 },
    { L"MaxSizeSupported", CIM_UINT32 },
    { L"MimeTypesSupported", CIM_STRING | CIM_FLAG_ARRAY },
    { L"NaturalLanguagesSupported", CIM_STRING | CIM_FLAG_ARRAY },
    { L"PaperSizesSupported", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"PaperTypesAvailable", CIM_STRING | CIM_FLAG_ARRAY },
    { L"PrinterStatus", CIM_UINT16 },
    { L"TimeOfLastReset", CIM_DATETIME },
    { L"VerticalResolution", CIM_UINT32 }
};

static const struct column Columns_CIM_Process[] =
{
    { L"CreationClassName", CIM_STRING },
    { L"CreationDate", CIM_DATETIME },
    { L"CSCreationClassName", CIM_STRING },
    { L"CSName", CIM_STRING },
    { L"ExecutionState", CIM_UINT16 },
    { L"Handle", CIM_STRING | COL_FLAG_KEY },
    { L"KernelModeTime", CIM_UINT64 },
    { L"OSCreationClassName", CIM_STRING },
    { L"OSName", CIM_STRING },
    { L"Priority", CIM_UINT32 },
    { L"TerminationDate", CIM_DATETIME },
    { L"UserModeTime", CIM_UINT64 },
    { L"WorkingSetSize", CIM_UINT64 }
};

static const struct column Columns_CIM_Processor[] =
{
    { L"AddressWidth", CIM_UINT16 },
    { L"CurrentClockSpeed", CIM_UINT32 },
    { L"DataWidth", CIM_UINT16 },
    { L"Family", CIM_UINT16 },
    { L"LoadPercentage", CIM_UINT16 },
    { L"MaxClockSpeed", CIM_UINT32 },
    { L"OtherFamilyDescription", CIM_STRING },
    { L"Role", CIM_STRING },
    { L"Stepping", CIM_STRING },
    { L"UniqueId", CIM_STRING },
    { L"UpgradeMethod", CIM_UINT16 }
};

static const struct column Columns_CIM_Product[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"IdentifyingNumber", CIM_STRING | COL_FLAG_KEY },
    { L"Name", CIM_STRING | COL_FLAG_KEY },
    { L"SKUNumber", CIM_STRING },
    { L"Vendor", CIM_STRING },
    { L"Version", CIM_STRING | COL_FLAG_KEY }
};

static const struct column Columns_CIM_SerialController[] =
{
    { L"Capabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CapabilityDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
    { L"MaxBaudRate", CIM_UINT32 }
};

static const struct column Columns_CIM_Service[] =
{
    { L"CreationClassName", CIM_STRING },
    { L"Started", CIM_BOOLEAN },
    { L"StartMode", CIM_STRING },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING }
};

static const struct column Columns_CIM_ServiceServiceDependency[] =
{
    { L"TypeOfDependency", CIM_UINT16 }
};

static const struct column Columns_CIM_Setting[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"SettingID", CIM_STRING }
};

static const struct column Columns_CIM_SoftwareElement[] =
{
    { L"BuildNumber", CIM_STRING },
    { L"CodeSet", CIM_STRING },
    { L"IdentificationCode", CIM_STRING },
    { L"LanguageEdition", CIM_STRING },
    { L"Manufacturer", CIM_STRING },
    { L"OtherTargetOS", CIM_STRING },
    { L"SerialNumber", CIM_STRING },
    { L"SoftwareElementID", CIM_STRING | COL_FLAG_KEY },
    { L"SoftwareElementState", CIM_UINT16 | COL_FLAG_KEY },
    { L"TargetOperatingSystem", CIM_UINT16 | COL_FLAG_KEY },
    { L"Version", CIM_STRING | COL_FLAG_KEY }
};

static const struct column Columns_CIM_StatisticalInformation[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"Name", CIM_STRING }
};

static const struct column Columns_CIM_StorageExtent[] =
{
    { L"Access", CIM_UINT16 },
    { L"BlockSize", CIM_UINT64 },
    { L"ErrorMethodology", CIM_STRING },
    { L"NumberOfBlocks", CIM_UINT64 },
    { L"Purpose", CIM_STRING }
};

static const struct column Columns_CIM_System[] =
{
    { L"CreationClassName", CIM_STRING },
    { L"NameFormat", CIM_STRING },
    { L"PrimaryOwnerContact", CIM_STRING },
    { L"PrimaryOwnerName", CIM_STRING },
    { L"Roles", CIM_STRING | CIM_FLAG_ARRAY }
};

static const struct column Columns_CIM_UnitaryComputerSystem[] =
{
    { L"InitialLoadInfo", CIM_STRING | CIM_FLAG_ARRAY },
    { L"LastLoadInfo", CIM_STRING },
    { L"PowerManagementCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"PowerManagementSupported", CIM_BOOLEAN },
    { L"PowerState", CIM_UINT16 },
    { L"ResetCapability", CIM_UINT16 }
};

static const struct column Columns_CIM_USBDevice[] =
{
    { L"ClassCode", CIM_UINT8 },
    { L"CurrentAlternateSettings", CIM_UINT8 | CIM_FLAG_ARRAY },
    { L"CurrentConfigValue", CIM_UINT8 },
    { L"NumberOfConfigs", CIM_UINT8 },
    { L"ProtocolCode", CIM_UINT8 },
    { L"SubclassCode", CIM_UINT8 },
    { L"USBVersion", CIM_UINT16 }
};

static const struct column Columns_CIM_USBHub[] =
{
    { L"GangSwitched", CIM_BOOLEAN },
    { L"NumberOfPorts", CIM_UINT8 }
};

static const struct column Columns_CIM_UserDevice[] =
{
    { L"IsLocked", CIM_BOOLEAN }
};

static const struct column Columns_CIM_VideoController[] =
{
    { L"AcceleratorCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
    { L"CapabilityDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
    { L"CurrentBitsPerPixel", CIM_UINT32 },
    { L"CurrentHorizontalResolution", CIM_UINT32 },
    { L"CurrentNumberOfColors", CIM_UINT64 },
    { L"CurrentNumberOfColumns", CIM_UINT32 },
    { L"CurrentNumberOfRows", CIM_UINT32 },
    { L"CurrentRefreshRate", CIM_UINT32 },
    { L"CurrentScanMode", CIM_UINT16 },
    { L"CurrentVerticalResolution", CIM_UINT32 },
    { L"MaxMemorySupported", CIM_UINT32 },
    { L"MaxRefreshRate", CIM_UINT32 },
    { L"MinRefreshRate", CIM_UINT32 },
    { L"NumberOfVideoPages", CIM_UINT32 },
    { L"VideoMemoryType", CIM_UINT16 },
    { L"VideoProcessor", CIM_STRING }
};

static const struct column Columns_Win32_Account[] =
{
    { L"Domain", CIM_STRING | COL_FLAG_KEY },
    { L"LocalAccount", CIM_BOOLEAN },
    { L"SID", CIM_STRING },
    { L"SIDType", CIM_UINT8 }
};

static const struct column Columns_Win32_BaseService[] =
{
    { L"AcceptPause", CIM_BOOLEAN },
    { L"AcceptStop", CIM_BOOLEAN },
    { L"DesktopInteract", CIM_BOOLEAN },
    { L"DisplayName", CIM_STRING },
    { L"ErrorControl", CIM_STRING },
    { L"ExitCode", CIM_UINT32 },
    { L"PathName", CIM_STRING },
    { L"ServiceSpecificExitCode", CIM_UINT32 },
    { L"ServiceType", CIM_STRING },
    { L"StartName", CIM_STRING },
    { L"State", CIM_STRING },
    { L"TagId", CIM_UINT32 }
};

static const struct column Columns_Win32_CurrentTime[] =
{
    { L"Day", CIM_UINT32 },
    { L"DayOfWeek", CIM_UINT32 },
    { L"Hour", CIM_UINT32 },
    { L"Milliseconds", CIM_UINT32 },
    { L"Minute", CIM_UINT32 },
    { L"Month", CIM_UINT32 },
    { L"Quarter", CIM_UINT32 },
    { L"Second", CIM_UINT32 },
    { L"WeekInMonth", CIM_UINT32 },
    { L"Year", CIM_UINT32 }
};

static const struct column Columns_Win32_Perf[] =
{
    { L"Frequency_Object", CIM_UINT64 },
    { L"Frequency_PerfTime", CIM_UINT64 },
    { L"Frequency_Sys100NS", CIM_UINT64 },
    { L"Timestamp_Object", CIM_UINT64 },
    { L"Timestamp_PerfTime", CIM_UINT64 },
    { L"Timestamp_Sys100NS", CIM_UINT64 }
};

static const WMI_BASE_CLASS WmiBaseClasses[] =
{
    { L"CIM_BasedOn", L"CIM_Dependency", TRUE, Columns_CIM_BasedOn, ARRAY_SIZE(Columns_CIM_BasedOn) },
    { L"CIM_Battery", L"CIM_LogicalDevice", TRUE },
    { L"CIM_BIOSElement", L"CIM_SoftwareElement", TRUE, Columns_CIM_BIOSElement, ARRAY_SIZE(Columns_CIM_BIOSElement) },
    { L"CIM_CacheMemory", L"CIM_Memory", TRUE, Columns_CIM_CacheMemory, ARRAY_SIZE(Columns_CIM_CacheMemory) },
    { L"CIM_Card", L"CIM_PhysicalPackage", TRUE, Columns_CIM_Card, ARRAY_SIZE(Columns_CIM_Card) },
    { L"CIM_CDROMDrive", L"CIM_MediaAccessDevice", TRUE },
    { L"CIM_Chassis", L"CIM_PhysicalFrame", TRUE, Columns_CIM_Chassis, ARRAY_SIZE(Columns_CIM_Chassis) },
    { L"CIM_Chip", L"CIM_PhysicalComponent", TRUE, Columns_CIM_Chip, ARRAY_SIZE(Columns_CIM_Chip) },
    { L"CIM_ComputerSystem", L"CIM_System", TRUE },
    { L"CIM_ControlledBy", L"CIM_DeviceConnection", TRUE },
    { L"CIM_Controller", L"CIM_LogicalDevice", TRUE, Columns_CIM_Controller, ARRAY_SIZE(Columns_CIM_Controller) },
    { L"CIM_CoolingDevice", L"CIM_LogicalDevice", TRUE, Columns_CIM_CoolingDevice, ARRAY_SIZE(Columns_CIM_CoolingDevice) },
    { L"CIM_DataFile", L"CIM_LogicalFile" },
    { L"CIM_Dependency", NULL, TRUE, Columns_CIM_Dependency, ARRAY_SIZE(Columns_CIM_Dependency) },
    { L"CIM_DesktopMonitor", L"CIM_Display", TRUE, Columns_CIM_DesktopMonitor, ARRAY_SIZE(Columns_CIM_DesktopMonitor) },
    { L"CIM_DeviceConnection", L"CIM_Dependency", TRUE },
    { L"CIM_Directory", L"CIM_LogicalFile", TRUE },
    { L"CIM_DiskDrive", L"CIM_MediaAccessDevice", TRUE },
    { L"CIM_DiskPartition", L"CIM_StorageExtent", TRUE, Columns_CIM_DiskPartition, ARRAY_SIZE(Columns_CIM_DiskPartition) },
    { L"CIM_Display", L"CIM_UserDevice", TRUE },
    { L"CIM_ElementSetting", NULL, TRUE, Columns_CIM_ElementSetting, ARRAY_SIZE(Columns_CIM_ElementSetting) },
    { L"CIM_Fan", L"CIM_CoolingDevice", TRUE, Columns_CIM_Fan, ARRAY_SIZE(Columns_CIM_Fan) },
    { L"CIM_Keyboard", L"CIM_UserDevice", TRUE },
    { L"CIM_LogicalDevice", L"CIM_LogicalElement", TRUE, Columns_CIM_LogicalDevice, ARRAY_SIZE(Columns_CIM_LogicalDevice) },
    { L"CIM_LogicalDisk", L"CIM_StorageExtent", TRUE, Columns_CIM_LogicalDisk, ARRAY_SIZE(Columns_CIM_LogicalDisk) },
    { L"CIM_LogicalDiskBasedOnPartition", L"CIM_BasedOn", TRUE },
    { L"CIM_LogicalElement", L"CIM_ManagedSystemElement", TRUE },
    { L"CIM_LogicalFile", L"CIM_LogicalElement", TRUE, Columns_CIM_LogicalFile, ARRAY_SIZE(Columns_CIM_LogicalFile) },
    { L"CIM_ManagedSystemElement", NULL, TRUE, Columns_CIM_ManagedSystemElement, ARRAY_SIZE(Columns_CIM_ManagedSystemElement) },
    { L"CIM_MediaAccessDevice", L"CIM_LogicalDevice", TRUE, Columns_CIM_MediaAccessDevice, ARRAY_SIZE(Columns_CIM_MediaAccessDevice) },
    { L"CIM_MediaPresent", L"CIM_Dependency", TRUE },
    { L"CIM_Memory", L"CIM_StorageExtent", TRUE, Columns_CIM_Memory, ARRAY_SIZE(Columns_CIM_Memory) },
    { L"CIM_NetworkAdapter", L"CIM_LogicalDevice", TRUE, Columns_CIM_NetworkAdapter, ARRAY_SIZE(Columns_CIM_NetworkAdapter) },
    { L"CIM_OperatingSystem", L"CIM_LogicalElement", TRUE, Columns_CIM_OperatingSystem, ARRAY_SIZE(Columns_CIM_OperatingSystem) },
    { L"CIM_PCVideoController", L"CIM_VideoController", TRUE, Columns_CIM_PCVideoController, ARRAY_SIZE(Columns_CIM_PCVideoController) },
    { L"CIM_PhysicalComponent", L"CIM_PhysicalElement", TRUE, Columns_CIM_PhysicalComponent, ARRAY_SIZE(Columns_CIM_PhysicalComponent) },
    { L"CIM_PhysicalElement", L"CIM_ManagedSystemElement", TRUE, Columns_CIM_PhysicalElement, ARRAY_SIZE(Columns_CIM_PhysicalElement) },
    { L"CIM_PhysicalFrame", L"CIM_PhysicalPackage", TRUE, Columns_CIM_PhysicalFrame, ARRAY_SIZE(Columns_CIM_PhysicalFrame) },
    { L"CIM_PhysicalMedia", L"CIM_PhysicalComponent", TRUE, Columns_CIM_PhysicalMedia, ARRAY_SIZE(Columns_CIM_PhysicalMedia) },
    { L"CIM_PhysicalMemory", L"CIM_Chip", TRUE, Columns_CIM_PhysicalMemory, ARRAY_SIZE(Columns_CIM_PhysicalMemory) },
    { L"CIM_PhysicalPackage", L"CIM_PhysicalElement", TRUE, Columns_CIM_PhysicalPackage, ARRAY_SIZE(Columns_CIM_PhysicalPackage) },
    { L"CIM_PointingDevice", L"CIM_UserDevice", TRUE },
    { L"CIM_Printer", L"CIM_LogicalDevice", TRUE, Columns_CIM_Printer, ARRAY_SIZE(Columns_CIM_Printer) },
    { L"CIM_Process", L"CIM_LogicalElement", TRUE, Columns_CIM_Process, ARRAY_SIZE(Columns_CIM_Process) },
    { L"CIM_Processor", L"CIM_LogicalDevice", TRUE, Columns_CIM_Processor, ARRAY_SIZE(Columns_CIM_Processor) },
    { L"CIM_Product", NULL, TRUE, Columns_CIM_Product, ARRAY_SIZE(Columns_CIM_Product) },
    { L"CIM_SCSIController", L"CIM_Controller", TRUE },
    { L"CIM_SerialController", L"CIM_Controller", TRUE, Columns_CIM_SerialController, ARRAY_SIZE(Columns_CIM_SerialController) },
    { L"CIM_Service", L"CIM_LogicalElement", TRUE, Columns_CIM_Service, ARRAY_SIZE(Columns_CIM_Service) },
    { L"CIM_ServiceServiceDependency", L"CIM_Dependency", TRUE, Columns_CIM_ServiceServiceDependency, ARRAY_SIZE(Columns_CIM_ServiceServiceDependency) },
    { L"CIM_Setting", NULL, TRUE, Columns_CIM_Setting, ARRAY_SIZE(Columns_CIM_Setting) },
    { L"CIM_SoftwareElement", L"CIM_LogicalElement", TRUE, Columns_CIM_SoftwareElement, ARRAY_SIZE(Columns_CIM_SoftwareElement) },
    { L"CIM_StatisticalInformation", NULL, TRUE, Columns_CIM_StatisticalInformation, ARRAY_SIZE(Columns_CIM_StatisticalInformation) },
    { L"CIM_StorageExtent", L"CIM_LogicalDevice", TRUE, Columns_CIM_StorageExtent, ARRAY_SIZE(Columns_CIM_StorageExtent) },
    { L"CIM_StorageVolume", L"CIM_StorageExtent", TRUE },
    { L"CIM_System", L"CIM_LogicalElement", TRUE, Columns_CIM_System, ARRAY_SIZE(Columns_CIM_System) },
    { L"CIM_SystemResource", L"CIM_LogicalElement", TRUE },
    { L"CIM_UnitaryComputerSystem", L"CIM_ComputerSystem", TRUE, Columns_CIM_UnitaryComputerSystem, ARRAY_SIZE(Columns_CIM_UnitaryComputerSystem) },
    { L"CIM_USBController", L"CIM_Controller", TRUE },
    { L"CIM_USBDevice", L"CIM_LogicalDevice", TRUE, Columns_CIM_USBDevice, ARRAY_SIZE(Columns_CIM_USBDevice) },
    { L"CIM_USBHub", L"CIM_USBDevice", TRUE, Columns_CIM_USBHub, ARRAY_SIZE(Columns_CIM_USBHub) },
    { L"CIM_UserDevice", L"CIM_LogicalDevice", TRUE, Columns_CIM_UserDevice, ARRAY_SIZE(Columns_CIM_UserDevice) },
    { L"CIM_VideoController", L"CIM_Controller", TRUE, Columns_CIM_VideoController, ARRAY_SIZE(Columns_CIM_VideoController) },
    { L"Win32_Account", L"CIM_LogicalElement", TRUE, Columns_Win32_Account, ARRAY_SIZE(Columns_Win32_Account) },
    { L"Win32_BaseBoard", L"CIM_Card" },
    { L"Win32_BaseService", L"CIM_Service", TRUE, Columns_Win32_BaseService, ARRAY_SIZE(Columns_Win32_BaseService) },
    { L"Win32_Battery", L"CIM_Battery" },
    { L"Win32_BIOS", L"CIM_BIOSElement" },
    { L"Win32_CacheMemory", L"CIM_CacheMemory" },
    { L"Win32_CDROMDrive", L"CIM_CDROMDrive" },
    { L"Win32_ComputerSystem", L"CIM_UnitaryComputerSystem" },
    { L"Win32_ComputerSystemProduct", L"CIM_Product" },
    { L"Win32_CurrentTime", NULL, TRUE, Columns_Win32_CurrentTime, ARRAY_SIZE(Columns_Win32_CurrentTime) },
    { L"Win32_DependentService", L"CIM_ServiceServiceDependency" },
    { L"Win32_DesktopMonitor", L"CIM_DesktopMonitor" },
    { L"Win32_DeviceSettings", L"CIM_ElementSetting", TRUE },
    { L"Win32_Directory", L"CIM_Directory" },
    { L"Win32_DiskDrive", L"CIM_DiskDrive" },
    { L"Win32_DiskDriveToDiskPartition", L"CIM_MediaPresent" },
    { L"Win32_DiskPartition", L"CIM_DiskPartition" },
    { L"Win32_DisplayControllerConfiguration", L"CIM_Setting" },
    { L"Win32_Environment", L"CIM_SystemResource" },
    { L"Win32_Fan", L"CIM_Fan" },
    { L"Win32_IP4RouteTable", L"CIM_LogicalElement" },
    { L"Win32_Keyboard", L"CIM_Keyboard" },
    { L"Win32_LocalTime", L"Win32_CurrentTime" },
    { L"Win32_LogicalDisk", L"CIM_LogicalDisk" },
    { L"Win32_LogicalDiskToPartition", L"CIM_LogicalDiskBasedOnPartition" },
    { L"Win32_MethodParameterClass", NULL, TRUE },
    { L"Win32_NetworkAdapter", L"CIM_NetworkAdapter" },
    { L"Win32_NetworkAdapterConfiguration", L"CIM_Setting" },
    { L"Win32_NetworkAdapterSetting", L"Win32_DeviceSettings" },
    { L"Win32_OperatingSystem", L"CIM_OperatingSystem" },
    { L"Win32_PageFileUsage", L"CIM_LogicalElement" },
    { L"Win32_Perf", L"CIM_StatisticalInformation", TRUE, Columns_Win32_Perf, ARRAY_SIZE(Columns_Win32_Perf) },
    { L"Win32_PerfRawData", L"Win32_Perf", TRUE },
    { L"Win32_PerfRawData_Counters_ThermalZoneInformation", L"Win32_PerfRawData" },
    { L"Win32_PhysicalMedia", L"CIM_PhysicalMedia" },
    { L"Win32_PhysicalMemory", L"CIM_PhysicalMemory" },
    { L"Win32_PhysicalMemoryArray", L"CIM_PhysicalPackage" },
    { L"Win32_PnPEntity", L"CIM_LogicalDevice" },
    { L"Win32_PointingDevice", L"CIM_PointingDevice" },
    { L"Win32_Printer", L"CIM_Printer" },
    { L"Win32_Process", L"CIM_Process" },
    { L"Win32_Processor", L"CIM_Processor" },
    { L"Win32_ProcessStartup", L"Win32_MethodParameterClass" },
    { L"Win32_QuickFixEngineering", L"CIM_LogicalElement" },
    { L"Win32_SCSIController", L"CIM_SCSIController" },
    { L"Win32_SerialPort", L"CIM_SerialController" },
    { L"Win32_Service", L"Win32_BaseService" },
    { L"Win32_SoundDevice", L"CIM_LogicalDevice" },
    { L"Win32_StartupCommand", L"CIM_Setting" },
    { L"Win32_SystemDriver", L"Win32_BaseService" },
    { L"Win32_SystemEnclosure", L"CIM_Chassis" },
    { L"Win32_TimeZone", L"CIM_Setting" },
    { L"Win32_USBController", L"CIM_USBController" },
    { L"Win32_USBControllerDevice", L"CIM_ControlledBy" },
    { L"Win32_USBHub", L"CIM_USBHub" },
    { L"Win32_UserAccount", L"Win32_Account" },
    { L"Win32_VideoController", L"CIM_PCVideoController" },
    { L"Win32_Volume", L"CIM_StorageVolume" }
};

static const WMI_BASE_CLASS *
WmiFindBaseClass(const WCHAR *Class)
{
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(WmiBaseClasses); Index++)
    {
        if (!_wcsicmp(WmiBaseClasses[Index].Class, Class))
            return &WmiBaseClasses[Index];
    }
    return NULL;
}

const WCHAR *
WmiGetSuperclass(enum wbm_namespace Namespace, const WCHAR *Class)
{
    const WMI_BASE_CLASS *Entry = NULL;

    if (Namespace == WBEMPROX_NAMESPACE_CIMV2)
        Entry = WmiFindBaseClass(Class);
    return Entry ? Entry->Superclass : NULL;
}

BOOL
WmiIsKindOf(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Ancestor)
{
    while (Class && _wcsicmp(Class, Ancestor))
        Class = WmiGetSuperclass(Namespace, Class);
    return Class != NULL;
}

BOOL
WmiGetAbstractClass(enum wbm_namespace Namespace, const WCHAR *Class, struct table *Table)
{
    const WMI_BASE_CLASS *Entry = NULL;

    if (Namespace == WBEMPROX_NAMESPACE_CIMV2)
        Entry = WmiFindBaseClass(Class);
    if (!Entry || !Entry->Abstract)
        return FALSE;
    memset(Table, 0, sizeof(*Table));
    Table->name = Entry->Class;
    Table->columns = Entry->Columns;
    Table->num_cols = Entry->ColumnCount;
    return TRUE;
}

const WCHAR *
WmiNextAbstractClass(enum wbm_namespace Namespace, ULONG *Index)
{
    while (Namespace == WBEMPROX_NAMESPACE_CIMV2 && *Index < ARRAY_SIZE(WmiBaseClasses))
    {
        const WMI_BASE_CLASS *Entry = &WmiBaseClasses[(*Index)++];

        if (Entry->Abstract)
            return Entry->Class;
    }
    return NULL;
}

HRESULT
WmiGetDerivation(enum wbm_namespace Namespace, const WCHAR *Class, SAFEARRAY **Result)
{
    const WCHAR *Ancestor;
    LONG Index, Count = 0;
    SAFEARRAY *Names;
    BSTR Name;

    *Result = NULL;
    for (Ancestor = WmiGetSuperclass(Namespace, Class); Ancestor; Ancestor = WmiGetSuperclass(Namespace, Ancestor))
        Count++;
    assert(Count <= ARRAY_SIZE(WmiBaseClasses));
    if (!(Names = SafeArrayCreateVector(VT_BSTR, 0, Count)))
        return E_OUTOFMEMORY;
    Ancestor = WmiGetSuperclass(Namespace, Class);
    for (Index = 0; Index < Count; Index++)
    {
        Name = SysAllocString(Ancestor);
        if (!Name || SafeArrayPutElement(Names, &Index, Name) != S_OK)
        {
            SysFreeString(Name);
            SafeArrayDestroy(Names);
            return E_OUTOFMEMORY;
        }
        SysFreeString(Name);
        Ancestor = WmiGetSuperclass(Namespace, Ancestor);
    }
    assert(!Ancestor);
    *Result = Names;
    return S_OK;
}

const WCHAR *
WmiGetDynasty(enum wbm_namespace Namespace, const WCHAR *Class)
{
    const WCHAR *Ancestor;

    while ((Ancestor = WmiGetSuperclass(Namespace, Class)))
        Class = Ancestor;
    return Class;
}

static BOOL
WmiBaseHasProperty(const WCHAR *Class, const WCHAR *Name)
{
    const WMI_BASE_CLASS *Entry;
    UINT Index;

    if (Name[0] == '_' && Name[1] == '_')
        return TRUE;
    while (Class && (Entry = WmiFindBaseClass(Class)))
    {
        for (Index = 0; Index < Entry->ColumnCount; Index++)
        {
            if (!_wcsicmp(Entry->Columns[Index].name, Name))
                return TRUE;
        }
        Class = Entry->Superclass;
    }
    return FALSE;
}

static BOOL
WmiBaseAllowsCondition(const WCHAR *Class, const struct expr *Condition)
{
    if (!Condition)
        return TRUE;
    switch (Condition->type)
    {
        case EXPR_COMPLEX:
            return WmiBaseAllowsCondition(Class, Condition->u.expr.left) &&
                   WmiBaseAllowsCondition(Class, Condition->u.expr.right);
        case EXPR_UNARY:
            return WmiBaseAllowsCondition(Class, Condition->u.expr.left);
        case EXPR_PROPVAL:
            return WmiBaseHasProperty(Class, Condition->u.propval->name);
        default:
            return TRUE;
    }
}

HRESULT
WmiAppendViewRow(struct view *View, const struct view *Source, UINT Index)
{
    UINT *Rows;
    HRESULT hr;

    assert(Source->type == VIEW_TYPE_SELECT);
    assert(Index < Source->result_count);
    assert(View->type != VIEW_TYPE_SELECT);
    assert(View->table_count == View->result_count);
    if (!(Rows = realloc(View->result, (View->result_count + 1) * sizeof(*Rows))))
        return E_OUTOFMEMORY;
    View->result = Rows;
    if ((hr = append_table(View, grab_table(Source->table[0]))) != S_OK)
    {
        release_table(Source->table[0]);
        return hr;
    }
    View->result[View->result_count++] = Source->result[Index];
    assert(View->table_count == View->result_count);
    return S_OK;
}

static HRESULT
WmiAppendClassRows(struct view *View, const WCHAR *Class)
{
    struct view *Rows;
    HRESULT hr;
    UINT Index;

    hr = create_view(VIEW_TYPE_SELECT, View->ns, NULL, NULL, Class, NULL, View->cond, &Rows);
    if (hr != S_OK)
        return hr;
    hr = execute_view(Rows);
    for (Index = 0; hr == S_OK && Index < Rows->result_count; Index++)
        hr = WmiAppendViewRow(View, Rows, Index);
    destroy_view(Rows);
    /* FIXME: a property that the table of a derived class lacks should be NULL there, its rows are left out */
    return hr == WBEM_E_INVALID_QUERY ? S_OK : hr;
}

HRESULT
WmiExecuteBaseClass(struct view *View)
{
    const struct property *Property;
    const struct table *Table = NULL;
    HRESULT hr = S_OK;

    assert(View->type == VIEW_TYPE_BASE_CLASS);
    assert(!View->table_count);
    assert(!View->result_count);
    if (!WmiBaseAllowsCondition(View->path, View->cond))
        return WBEM_E_INVALID_QUERY;
    for (Property = View->proplist; Property; Property = Property->next)
    {
        if (!WmiBaseHasProperty(View->path, Property->name))
            return WBEM_E_INVALID_QUERY;
    }
    while (hr == S_OK && (Table = get_next_builtin_table(View->ns, Table)))
    {
        if (WmiIsKindOf(View->ns, Table->name, View->path))
            hr = WmiAppendClassRows(View, Table->name);
    }
    return hr;
}

HRESULT
WmiCreateEmptyEnum(enum wbm_namespace Namespace, const WCHAR *Class, IEnumWbemClassObject **Result)
{
    struct query *Query;
    HRESULT hr;

    *Result = NULL;
    if (!(Query = create_query(Namespace)))
        return E_OUTOFMEMORY;
    Query->view = NULL;
    hr = create_view(VIEW_TYPE_SELECT, Namespace, NULL, NULL, Class, NULL, NULL, &Query->view);
    if (hr == S_OK)
    {
        assert(Query->view->type == VIEW_TYPE_BASE_CLASS);
        assert(!Query->view->result_count);
        hr = EnumWbemClassObject_create(Query, (void **)Result);
    }
    release_query(Query);
    return hr;
}

HRESULT
WmiCheckQuery(IEnumWbemClassObject **Enum)
{
    IWbemClassObject *Object;
    ULONG Count;
    HRESULT hr;

    hr = IEnumWbemClassObject_Next(*Enum, WBEM_INFINITE, 0, &Object, &Count);
    assert(!Count);
    if (SUCCEEDED(hr))
        return S_OK;
    IEnumWbemClassObject_Release(*Enum);
    *Enum = NULL;
    return hr;
}
