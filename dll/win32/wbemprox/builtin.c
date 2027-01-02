/*
 * Copyright 2012 Hans Leidekker for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define COBJMACROS

#include <stdarg.h>

#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "winsock2.h"
#include "ws2tcpip.h"
#include "initguid.h"
#include "wbemcli.h"
#include "wbemprov.h"
#include "iphlpapi.h"
#include "netioapi.h"
#include "tlhelp32.h"
#include "winternl.h"
#include "winioctl.h"
#ifdef __LIBERNT__
#include "virtdisk.h"
#endif
#include "winsvc.h"
#include "winver.h"
#include "sddl.h"
#include "ntsecapi.h"
#include "winspool.h"
#include "ntddstor.h"
#include "setupapi.h"
#include "devguid.h"
#include <poclass.h>
#include <acpiioct.h>
#ifdef __LIBERNT__
#include <cfgmgr32.h>
#include <batclass.h>
#include <lm.h>
#include <shlobj.h>
#include <wmistr.h>
#include <wmium.h>
#include <wmidata.h>
#endif

#include "wine/debug.h"
#include "wbemprox_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(wbemprox);

/* column definitions must be kept in sync with record structures below */
static const struct column col_associator[] =
{
    { L"AssocClass", CIM_STRING },
    { L"Class",      CIM_STRING },
    { L"Associator", CIM_STRING }
};
static const struct column col_baseboard[] =
{
    { L"Manufacturer", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Model",        CIM_STRING },
    { L"Name",         CIM_STRING },
    { L"Product",      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SerialNumber", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Tag",          CIM_STRING|COL_FLAG_KEY },
    { L"Version",      CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_bios[] =
{
    { L"BIOSVersion",                    CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"CurrentLanguage",                CIM_STRING },
    { L"Description",                    CIM_STRING },
    { L"EmbeddedControllerMajorVersion", CIM_UINT8 },
    { L"EmbeddedControllerMinorVersion", CIM_UINT8 },
    { L"IdentificationCode",             CIM_STRING },
    { L"Manufacturer",                   CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"Name",                           CIM_STRING|COL_FLAG_KEY },
#else
    { L"Name",                           CIM_STRING },
#endif
    { L"PrimaryBIOS",                    CIM_BOOLEAN },
    { L"ReleaseDate",                    CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"SerialNumber",                   CIM_STRING },
    { L"SMBIOSBIOSVersion",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SMBIOSMajorVersion",             CIM_UINT16 },
    { L"SMBIOSMinorVersion",             CIM_UINT16 },
    { L"SMBIOSPresent",                  CIM_BOOLEAN },
    { L"Status",                         CIM_STRING },
#ifdef __LIBERNT__
    { L"SoftwareElementID",              CIM_STRING|COL_FLAG_KEY },
    { L"SoftwareElementState",           CIM_UINT16|COL_FLAG_KEY },
    { L"SystemBiosMajorVersion",         CIM_UINT8 },
    { L"SystemBiosMinorVersion",         CIM_UINT8 },
    { L"TargetOperatingSystem",          CIM_UINT16|COL_FLAG_KEY },
#else
    { L"SystemBiosMajorVersion",         CIM_UINT8 },
    { L"SystemBiosMinorVersion",         CIM_UINT8 },
#endif
    { L"Version",                        CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};
static const struct column col_cache_memory[] =
{
    { L"BlockSize",      CIM_UINT64 },
    { L"CacheSpeed",     CIM_UINT32 },
    { L"CacheType",      CIM_UINT16 },
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC },
#endif
#else
#ifdef __LIBERNT__
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"DeviceId",       CIM_STRING|COL_FLAG_DYNAMIC },
#endif
#endif
    { L"InstalledSize",  CIM_UINT32 },
    { L"Level",          CIM_UINT16 },
    { L"MaxCacheSize",   CIM_UINT32 },
    { L"NumberOfBlocks", CIM_UINT64 },
    { L"Status",         CIM_STRING },
};
static const struct column col_cdromdrive[] =
{
#ifdef __LIBERNT__
    { L"Caption",      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",     CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Drive",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Id",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Manufacturer", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MediaLoaded",  CIM_BOOLEAN },
    { L"MediaType",    CIM_STRING },
    { L"Name",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PNPDeviceID",  CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"DeviceId",    CIM_STRING|COL_FLAG_KEY },
    { L"Drive",       CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MediaType",   CIM_STRING },
    { L"Name",        CIM_STRING },
    { L"PNPDeviceID", CIM_STRING },
#endif
};
static const struct column col_compsys[] =
{
    { L"Description",               CIM_STRING },
    { L"Domain",                    CIM_STRING },
    { L"DomainRole",                CIM_UINT16 },
    { L"HypervisorPresent",         CIM_BOOLEAN },
    { L"Manufacturer",              CIM_STRING },
    { L"Model",                     CIM_STRING },
#ifdef __LIBERNT__
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC },
#endif
    { L"NumberOfLogicalProcessors", CIM_UINT32 },
    { L"NumberOfProcessors",        CIM_UINT32 },
#ifdef __LIBERNT__
    { L"PartOfDomain",              CIM_BOOLEAN },
#endif
    { L"PCSystemType",              CIM_UINT16 },
    { L"SystemFamily",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SystemSKUNumber",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SystemType",                CIM_STRING },
    { L"TotalPhysicalMemory",       CIM_UINT64 },
    { L"UserName",                  CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_compsysproduct[] =
{
    { L"IdentifyingNumber", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Name",              CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SKUNumber",         CIM_STRING },
    { L"UUID",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Vendor",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Version",           CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};
static const struct column col_datafile[] =
{
    { L"Name",    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Version", CIM_STRING|COL_FLAG_DYNAMIC },
};
#ifdef __LIBERNT__
static const struct column col_dependentservice[] =
{
    { L"Antecedent",       CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Dependent",        CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"TypeOfDependency", CIM_UINT16|COL_FLAG_NULLABLE },
};
static const struct column col_desktopmonitor[] =
{
    { L"DeviceID",              CIM_STRING|COL_FLAG_KEY },
#else
static const struct column col_desktopmonitor[] =
{
#endif
    { L"Name",                  CIM_STRING },
    { L"PixelsPerXLogicalInch", CIM_UINT32 },
    { L"Status",                CIM_STRING },
};
static const struct column col_directory[] =
{
    { L"AccessMask", CIM_UINT32 },
    { L"Name",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};
static const struct column col_diskdrive[] =
{
#ifdef __LIBERNT__
    { L"BytesPerSector", CIM_UINT32 },
    { L"Caption",       CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"Caption",       CIM_STRING },
#endif
#ifdef __LIBERNT__
    { L"DeviceID",      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
#ifdef __LIBERNT__
    { L"Description",   CIM_STRING },
#endif
    { L"Index",         CIM_UINT32 },
    { L"InterfaceType", CIM_STRING },
    { L"Manufacturer",  CIM_STRING },
#ifdef __LIBERNT__
    { L"MediaLoaded",   CIM_BOOLEAN },
#endif
    { L"MediaType",     CIM_STRING },
#ifdef __LIBERNT__
    { L"Model",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Partitions",    CIM_UINT32 },
    { L"PNPDeviceID",   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SectorsPerTrack", CIM_UINT32 },
#else
    { L"Model",         CIM_STRING },
    { L"PNPDeviceID",   CIM_STRING },
#endif
    { L"SerialNumber",  CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"Signature",     CIM_UINT32|COL_FLAG_NULLABLE },
#else
    { L"Signature",     CIM_UINT32 },
#endif
    { L"Size",          CIM_UINT64 },
#ifdef __LIBERNT__
    { L"Status",        CIM_STRING },
    { L"TotalCylinders", CIM_UINT64 },
#endif
    { L"TotalHeads",    CIM_UINT32 },
#ifdef __LIBERNT__
    { L"TotalSectors",  CIM_UINT64 },
    { L"TotalTracks",   CIM_UINT64 },
    { L"TracksPerCylinder", CIM_UINT32 },
#endif
};
static const struct column col_diskdrivetodiskpartition[] =
{
    { L"Antecedent", CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Dependent",  CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};
static const struct column col_diskpartition[] =
{
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    { L"BlockSize",      CIM_UINT64 },
#endif
    { L"Bootable",       CIM_BOOLEAN },
    { L"BootPartition",  CIM_BOOLEAN },
#ifdef __LIBERNT__
    { L"Caption",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
#else
    { L"Bootable",       CIM_BOOLEAN },
    { L"BootPartition",  CIM_BOOLEAN },
#ifdef __LIBERNT__
    { L"DeviceID",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
#endif
    { L"DiskIndex",      CIM_UINT32 },
    { L"Index",          CIM_UINT32 },
#ifdef __LIBERNT__
    { L"Name",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NumberOfBlocks", CIM_UINT64 },
#endif
    { L"PNPDeviceID",    CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"PrimaryPartition", CIM_BOOLEAN },
#endif
    { L"Size",           CIM_UINT64 },
    { L"StartingOffset", CIM_UINT64 },
    { L"Type",           CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_displaycontrollerconfig[] =
{
    { L"BitsPerPixel",         CIM_UINT32 },
    { L"Caption",              CIM_STRING },
    { L"HorizontalResolution", CIM_UINT32 },
    { L"Name",                 CIM_STRING|COL_FLAG_KEY },
    { L"VerticalResolution",   CIM_UINT32 },
};
static const struct column col_ip4routetable[] =
{
    { L"Destination",    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"InterfaceIndex", CIM_SINT32|COL_FLAG_KEY },
    { L"NextHop",        CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};

static const struct column col_localtime[] =
{
    { L"Day",          CIM_UINT32 },
    { L"DayOfWeek",    CIM_UINT32 },
    { L"Hour",         CIM_UINT32 },
    { L"Milliseconds", CIM_UINT32 },
    { L"Minute",       CIM_UINT32 },
    { L"Month",        CIM_UINT32 },
    { L"Quarter",      CIM_UINT32 },
    { L"Second",       CIM_UINT32 },
    { L"WeekInMonth",  CIM_UINT32 },
    { L"Year",         CIM_UINT32 },
};

static const struct column col_logicaldisk[] =
{
    { L"Caption",            CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"DeviceID",           CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",           CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
    { L"DriveType",          CIM_UINT32 },
    { L"FileSystem",         CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"FreeSpace",          CIM_UINT64|COL_FLAG_NULLABLE },
#else
    { L"FreeSpace",          CIM_UINT64 },
#endif
    { L"Name",               CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"Size",               CIM_UINT64|COL_FLAG_NULLABLE },
#else
    { L"Size",               CIM_UINT64 },
#endif
    { L"VolumeName",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"VolumeSerialNumber", CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_logicaldisktopartition[] =
{
    { L"Antecedent", CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Dependent",  CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};
#ifdef __LIBERNT__
static const struct column col_msft_diskimage[] =
{
    { L"Attached",          CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"BlockSize",         CIM_UINT64|COL_FLAG_NULLABLE },
    { L"DevicePath",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"FileSize",          CIM_UINT64|COL_FLAG_NULLABLE },
    { L"ImagePath",         CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"LogicalSectorSize", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"Number",            CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Size",              CIM_UINT64|COL_FLAG_NULLABLE },
    { L"StorageType",       CIM_UINT32|COL_FLAG_KEY },
    { L"Dismount",          CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"Mount",             CIM_FLAG_ARRAY|COL_FLAG_METHOD },
};
#endif
static const struct column col_msft_phys_disk[] =
{
    { L"AdapterSerialNumber",               CIM_STRING },
    { L"AllocatedSize",                     CIM_UINT64 },
    { L"BusType",                           CIM_UINT16 },
    { L"CannotPoolReason",                  CIM_UINT16|CIM_FLAG_ARRAY },
    { L"CanPool",                           CIM_BOOLEAN },
    { L"Description",                       CIM_STRING },
    { L"DeviceId",                          CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"EnclosureNumber",                   CIM_UINT16 },
#ifdef __LIBERNT__
    { L"FirmwareVersion",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"FriendlyName",                      CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"FirmwareVersion",                   CIM_STRING },
    { L"FriendlyName",                      CIM_STRING },
#endif
    { L"FruId",                             CIM_STRING },
    { L"HealthStatus",                      CIM_UINT16 },
    { L"IsIndicationEnabled",               CIM_BOOLEAN },
    { L"IsPartial",                         CIM_BOOLEAN },
    { L"LogicalSectorSize",                 CIM_UINT64 },
    { L"Manufacturer",                      CIM_STRING },
    { L"MediaType",                         CIM_UINT16 },
#ifdef __LIBERNT__
    { L"Model",                             CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"Model",                             CIM_STRING },
#endif
    { L"OperationalDetails",                CIM_STRING|CIM_FLAG_ARRAY },
    { L"OperationalStatus",                 CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"OtherCannotPoolReasonDescription",  CIM_STRING },
    { L"PartNumber",                        CIM_STRING },
    { L"PhysicalLocation",                  CIM_STRING },
    { L"PhysicalSectorSize",                CIM_UINT64 },
    { L"SerialNumber",                      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Size",                              CIM_UINT64 },
    { L"SlotNumber",                        CIM_UINT16 },
    { L"SoftwareVersion",                   CIM_STRING },
    { L"SpindleSpeed",                      CIM_UINT32 },
    { L"SupportedUsages",                   CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"UniqueId",                          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"UniqueIdFormat",                    CIM_UINT16 },
    { L"Usage",                             CIM_UINT16 },
    { L"VirtualDiskFootprint",              CIM_UINT64 },
};
static const struct column col_networkadapter[] =
{
    { L"AdapterType",         CIM_STRING },
#ifdef __LIBERNT__
    { L"AdapterTypeId",       CIM_UINT16 },
#else
    { L"AdapterTypeID",       CIM_UINT16 },
#endif
    { L"Description",         CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"DeviceID",            CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",            CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
    { L"GUID",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Index",               CIM_UINT32 },
    { L"InterfaceIndex",      CIM_UINT32 },
    { L"MACAddress",          CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"Manufacturer",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NetConnectionID",     CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"Manufacturer",        CIM_STRING },
    { L"Name",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NetConnectionID",     CIM_STRING },
#endif
    { L"NetConnectionStatus", CIM_UINT16 },
    { L"NetEnabled",          CIM_BOOLEAN },
    { L"PhysicalAdapter",     CIM_BOOLEAN },
#ifdef __LIBERNT__
    { L"PNPDeviceID",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProductName",         CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"PNPDeviceID",         CIM_STRING },
#endif
    { L"ServiceName",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Speed",               CIM_UINT64 },
};
static const struct column col_networkadapterconfig[] =
{
    { L"DefaultIPGateway",     CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"Description",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DHCPEnabled",          CIM_BOOLEAN },
#ifdef __LIBERNT__
    { L"DHCPServer",           CIM_STRING|COL_FLAG_DYNAMIC },
#endif
    { L"DNSDomain",            CIM_STRING },
    { L"DNSHostName",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DNSServerSearchOrder", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"Index",                CIM_UINT32|COL_FLAG_KEY },
#ifdef __LIBERNT__
    { L"InterfaceIndex",       CIM_UINT32 },
#endif
    { L"IPAddress",            CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"IPConnectionMetric",   CIM_UINT32 },
    { L"IPEnabled",            CIM_BOOLEAN },
    { L"IPSubnet",             CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"MACAddress",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SettingID",            CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
};
static const struct column col_networkadaptersetting[] =
{
    { L"Element", CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Setting", CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
};
static const struct column col_operatingsystem[] =
{
    { L"BootDevice",              CIM_STRING },
    { L"BuildNumber",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"BuildType",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Caption",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CodeSet",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CountryCode",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CSDVersion",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CSName",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CurrentTimeZone",         CIM_SINT16 },
    { L"FreePhysicalMemory",      CIM_UINT64 },
    { L"FreeVirtualMemory",       CIM_UINT64 },
    { L"InstallDate",             CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"LastBootUpTime",          CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"LocalDateTime",           CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Locale",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Manufacturer",            CIM_STRING },
    { L"Name",                    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OperatingSystemSKU",      CIM_UINT32 },
    { L"Organization",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OSArchitecture",          CIM_STRING },
    { L"OSLanguage",              CIM_UINT32 },
    { L"OSProductSuite",          CIM_UINT32 },
    { L"OSType",                  CIM_UINT16 },
    { L"Primary",                 CIM_BOOLEAN },
    { L"ProductType",             CIM_UINT32 },
    { L"RegisteredUser",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SerialNumber",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ServicePackMajorVersion", CIM_UINT16 },
    { L"ServicePackMinorVersion", CIM_UINT16 },
    { L"Status",                  CIM_STRING },
    { L"SuiteMask",               CIM_UINT32 },
    { L"SystemDirectory",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SystemDrive",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"TotalVirtualMemorySize",  CIM_UINT64 },
    { L"TotalVisibleMemorySize",  CIM_UINT64 },
    { L"Version",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"WindowsDirectory",        CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_pagefileusage[] =
{
    { L"AllocatedBaseSize", CIM_UINT32 },
    { L"CurrentUsage",      CIM_UINT32 },
    { L"Name",              CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"PeakUsage",         CIM_UINT32 },
};
static const struct column col_param[] =
{
    { L"Class",        CIM_STRING },
    { L"Method",       CIM_STRING },
    { L"Direction",    CIM_SINT32 },
    { L"Parameter",    CIM_STRING },
    { L"Type",         CIM_UINT32 },
    { L"DefaultValue", CIM_UINT32 },
};
static const struct column col_physicalmedia[] =
{
    { L"SerialNumber",       CIM_STRING },
#ifdef __LIBERNT__
    { L"Tag",                CIM_STRING|COL_FLAG_KEY },
#else
    { L"Tag",                CIM_STRING },
#endif
};
static const struct column col_physicalmemory[] =
{
    { L"Attributes",           CIM_UINT32 },
    { L"BankLabel",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Capacity",             CIM_UINT64 },
    { L"Caption",              CIM_STRING },
    { L"ConfiguredClockSpeed", CIM_UINT32 },
    { L"ConfiguredVoltage",    CIM_UINT32 },
    { L"DataWidth",            CIM_UINT16 },
    { L"DeviceLocator",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"FormFactor",           CIM_UINT16 },
    { L"Manufacturer",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MaxVoltage",           CIM_UINT32 },
    { L"MemoryType",           CIM_UINT16 },
    { L"MinVoltage",           CIM_UINT32 },
    { L"PartNumber",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SerialNumber",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SMBIOSMemoryType",     CIM_UINT32 },
    { L"Speed",                CIM_UINT32 },
    { L"Tag",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"TotalWidth",           CIM_UINT16 },
    { L"TypeDetail",           CIM_UINT16 },
};
static const struct column col_physicalmemoryarray[] =
{
    { L"Caption",              CIM_STRING },
    { L"MaxCapacity",          CIM_UINT32 },
    { L"MaxCapacityEx",        CIM_UINT64 },
    { L"MemoryErrorCorrection", CIM_UINT16 },
    { L"Model",                CIM_STRING },
    { L"Name",                 CIM_STRING },
    { L"Status",               CIM_STRING },
#ifdef __LIBERNT__
    { L"Tag",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
};
static const struct column col_pnpentity[] =
{
    { L"Caption",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ClassGuid",            CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    { L"DeviceID",             CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceID",             CIM_STRING|COL_FLAG_DYNAMIC },
#endif
#else
#ifdef __LIBERNT__
    { L"DeviceID",             CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"DeviceId",             CIM_STRING|COL_FLAG_DYNAMIC },
#endif
#endif
#ifdef __LIBERNT__
    { L"Description",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Manufacturer",         CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"Manufacturer",         CIM_STRING },
#endif
    { L"Name",                 CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"PNPClass",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PNPDeviceID",          CIM_STRING|COL_FLAG_DYNAMIC },
#endif
    { L"Service",              CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_printer[] =
{
    { L"Attributes",           CIM_UINT32 },
#ifdef __LIBERNT__
    { L"DeviceID",             CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",             CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
    { L"DriverName",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"HorizontalResolution", CIM_UINT32 },
    { L"Local",                CIM_BOOLEAN },
    { L"Location",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Network",              CIM_BOOLEAN },
    { L"PortName",             CIM_STRING|COL_FLAG_DYNAMIC },
};
#ifdef __LIBERNT__
static const struct column col_processstartup[] =
{
    { L"CreateFlags",          CIM_UINT32 },
    { L"EnvironmentVariables", CIM_STRING|CIM_FLAG_ARRAY },
    { L"ErrorMode",            CIM_UINT16 },
    { L"FillAttribute",        CIM_UINT32 },
    { L"PriorityClass",        CIM_UINT32 },
    { L"ShowWindow",           CIM_UINT16 },
    { L"Title",                CIM_STRING },
    { L"WinstationDesktop",    CIM_STRING },
    { L"X",                    CIM_UINT32 },
    { L"XCountChars",          CIM_UINT32 },
    { L"XSize",                CIM_UINT32 },
    { L"Y",                    CIM_UINT32 },
    { L"YCountChars",          CIM_UINT32 },
    { L"YSize",                CIM_UINT32 },
};
static const struct column col_process[] =
{
    { L"Caption",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommandLine",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CreationClassName",         CIM_STRING },
    { L"CreationDate",              CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"CSCreationClassName",       CIM_STRING },
    { L"CSName",                    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ExecutablePath",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ExecutionState",            CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Handle",                    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"HandleCount",               CIM_UINT32 },
    { L"InstallDate",               CIM_DATETIME },
    { L"KernelModeTime",            CIM_UINT64 },
    { L"MaximumWorkingSetSize",     CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MinimumWorkingSetSize",     CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OSCreationClassName",       CIM_STRING },
    { L"OSName",                    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherOperationCount",       CIM_UINT64 },
    { L"OtherTransferCount",        CIM_UINT64 },
    { L"PageFaults",                CIM_UINT32 },
    { L"PageFileUsage",             CIM_UINT32 },
    { L"ParentProcessId",           CIM_UINT32 },
    { L"PeakPageFileUsage",         CIM_UINT32 },
    { L"PeakVirtualSize",           CIM_UINT64 },
    { L"PeakWorkingSetSize",        CIM_UINT32 },
    { L"Priority",                  CIM_UINT32 },
    { L"PrivatePageCount",          CIM_UINT64 },
    { L"ProcessId",                 CIM_UINT32 },
    { L"QuotaNonPagedPoolUsage",    CIM_UINT32 },
    { L"QuotaPagedPoolUsage",       CIM_UINT32 },
    { L"QuotaPeakNonPagedPoolUsage", CIM_UINT32 },
    { L"QuotaPeakPagedPoolUsage",   CIM_UINT32 },
    { L"ReadOperationCount",        CIM_UINT64 },
    { L"ReadTransferCount",         CIM_UINT64 },
    { L"SessionId",                 CIM_UINT32 },
    { L"Status",                    CIM_STRING },
    { L"TerminationDate",           CIM_DATETIME },
    { L"ThreadCount",               CIM_UINT32 },
    { L"UserModeTime",              CIM_UINT64 },
    { L"VirtualSize",               CIM_UINT64 },
    { L"WindowsVersion",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"WorkingSetSize",            CIM_UINT64 },
    { L"WriteOperationCount",       CIM_UINT64 },
    { L"WriteTransferCount",        CIM_UINT64 },
    /* methods */
    { L"Create",          CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetOwner",        CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetOwnerSid",     CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"Terminate",       CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#else
static const struct column col_process[] =
{
    { L"Caption",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommandLine",     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ExecutablePath",  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Handle",          CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Name",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ParentProcessID", CIM_UINT32 },
    { L"ProcessID",       CIM_UINT32 },
    { L"ThreadCount",     CIM_UINT32 },
    { L"WorkingSetSize",  CIM_UINT64 },
    /* methods */
    { L"Create",          CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetOwner",        CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#endif
};
static const struct column col_processor[] =
{
    { L"AddressWidth",              CIM_UINT16 },
    { L"Architecture",              CIM_UINT16 },
    { L"Caption",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CpuStatus",                 CIM_UINT16 },
    { L"CurrentClockSpeed",         CIM_UINT32 },
    { L"DataWidth",                 CIM_UINT16 },
    { L"Description",               CIM_STRING|COL_FLAG_DYNAMIC },
#ifdef __LIBERNT__
    { L"DeviceID",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#else
    { L"DeviceId",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
#endif
    { L"Family",                    CIM_UINT16 },
    { L"Level",                     CIM_UINT16 },
    { L"Manufacturer",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MaxClockSpeed",             CIM_UINT32 },
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NumberOfCores",             CIM_UINT32 },
    { L"NumberOfLogicalProcessors", CIM_UINT32 },
    { L"ProcessorId",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProcessorType",             CIM_UINT16 },
    { L"Revision",                  CIM_UINT16 },
#ifdef __LIBERNT__
    { L"Status",                    CIM_STRING },
#endif
    { L"UniqueId",                  CIM_STRING },
    { L"Version",                   CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_qualifier[] =
{
    { L"Class",        CIM_STRING },
    { L"Member",       CIM_STRING },
    { L"Type",         CIM_UINT32 },
    { L"Flavor",       CIM_SINT32 },
    { L"Name",         CIM_STRING },
    { L"IntegerValue", CIM_SINT32 },
    { L"StringValue",  CIM_STRING },
    { L"BoolValue",    CIM_BOOLEAN },
};
static const struct column col_quickfixengineering[] =
{
    { L"Caption",  CIM_STRING },
    { L"Description",  CIM_STRING },
    { L"HotFixID", CIM_STRING|COL_FLAG_KEY },
    { L"InstalledBy",  CIM_STRING },
    { L"InstalledOn",  CIM_STRING },
};
static const struct column col_rawsmbiostables[] =
{
    { L"Active",              CIM_BOOLEAN },
    { L"DmiRevision",         CIM_UINT8 },
    { L"InstanceName",        CIM_STRING|COL_FLAG_KEY },
    { L"Size",                CIM_UINT32 },
    { L"SMBiosData",          CIM_UINT8|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"SmbiosMajorVersion",  CIM_UINT8 },
    { L"SmbiosMinorVersion",  CIM_UINT8 },
    { L"Used20CallingMethod", CIM_BOOLEAN },
};
static const struct column col_serialport[] =
{
    { L"Availability",                CIM_UINT16 },
    { L"Binary",                      CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Capabilities",                CIM_UINT16|CIM_FLAG_ARRAY },
    { L"CapabilityDescriptions",      CIM_STRING|CIM_FLAG_ARRAY },
    { L"Caption",                     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ConfigManagerErrorCode",      CIM_UINT32 },
    { L"ConfigManagerUserConfig",     CIM_BOOLEAN },
    { L"CreationClassName",           CIM_STRING },
    { L"Description",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",                    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ErrorCleared",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ErrorDescription",            CIM_STRING },
    { L"InstallDate",                 CIM_DATETIME },
    { L"LastErrorCode",               CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MaxBaudRate",                 CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MaximumInputBufferSize",      CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MaximumOutputBufferSize",     CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MaxNumberControlled",         CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Name",                        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OSAutoDiscovered",            CIM_BOOLEAN },
    { L"PNPDeviceID",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PowerManagementSupported",    CIM_BOOLEAN },
    { L"ProtocolSupported",           CIM_UINT16|COL_FLAG_NULLABLE },
    { L"ProviderType",                CIM_STRING },
    { L"SettableBaudRate",            CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableDataBits",            CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableFlowControl",         CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableParity",              CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableParityCheck",         CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableRLSD",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SettableStopBits",            CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Status",                      CIM_STRING },
    { L"StatusInfo",                  CIM_UINT16 },
    { L"Supports16BitMode",           CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsDTRDSR",              CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsElapsedTimeouts",     CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsIntTimeouts",         CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsParityCheck",         CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsRLSD",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsRTSCTS",              CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsSpecialCharacters",   CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsXOnXOff",             CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsXOnXOffSet",          CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SystemCreationClassName",     CIM_STRING },
    { L"SystemName",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"TimeOfLastReset",             CIM_DATETIME },
};
static const struct column col_service[] =
{
#ifdef __LIBERNT__
    { L"AcceptPause",               CIM_BOOLEAN },
    { L"AcceptStop",                CIM_BOOLEAN },
    { L"Caption",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CheckPoint",                CIM_UINT32 },
    { L"CreationClassName",         CIM_STRING },
    { L"DelayedAutoStart",          CIM_BOOLEAN },
    { L"Description",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DesktopInteract",           CIM_BOOLEAN },
    { L"DisplayName",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ErrorControl",              CIM_STRING },
    { L"ExitCode",                  CIM_UINT32 },
    { L"InstallDate",               CIM_DATETIME },
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"PathName",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProcessId",                 CIM_UINT32 },
    { L"ServiceSpecificExitCode",   CIM_UINT32 },
    { L"ServiceType",               CIM_STRING },
    { L"Started",                   CIM_BOOLEAN },
    { L"StartMode",                 CIM_STRING },
    { L"StartName",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"State",                     CIM_STRING },
    { L"Status",                    CIM_STRING },
    { L"SystemCreationClassName",   CIM_STRING },
    { L"SystemName",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"TagId",                     CIM_UINT32 },
    { L"WaitHint",                  CIM_UINT32 },
    { L"PauseService",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"ResumeService",             CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StartService",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StopService",               CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#else
    { L"AcceptPause",   CIM_BOOLEAN },
    { L"AcceptStop",    CIM_BOOLEAN },
    { L"DisplayName",   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",          CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ProcessID",     CIM_UINT32 },
    { L"ServiceType",   CIM_STRING },
    { L"StartMode",     CIM_STRING },
    { L"State",         CIM_STRING },
    { L"SystemName",    CIM_STRING|COL_FLAG_DYNAMIC },
    /* methods */
    { L"PauseService",  CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"ResumeService", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StartService",  CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StopService",   CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#endif
};
static const struct column col_sid[] =
{
    { L"AccountName",          CIM_STRING|COL_FLAG_DYNAMIC },
    { L"BinaryRepresentation", CIM_UINT8|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"ReferencedDomainName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SID",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SidLength",            CIM_UINT32 },
};
static const struct column col_softwarelicensingproduct[] =
{
    { L"ApplicationId",     CIM_STRING },
    { L"LicenseIsAddon",    CIM_BOOLEAN },
    { L"LicenseStatus",     CIM_UINT32 },
    { L"PartialProductKey", CIM_STRING },
 };
static const struct column col_sounddevice[] =
{
#ifdef __LIBERNT__
    { L"Caption",      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",     CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Manufacturer", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PNPDeviceID",  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProductName",  CIM_STRING|COL_FLAG_DYNAMIC },
#else
    { L"Caption",      CIM_STRING },
    { L"DeviceID",     CIM_STRING },
    { L"Manufacturer", CIM_STRING },
    { L"Name",         CIM_STRING },
    { L"PNPDeviceID",  CIM_STRING },
    { L"ProductName",  CIM_STRING },
#endif
    { L"Status",       CIM_STRING },
    { L"StatusInfo",   CIM_UINT16 },
};
static const struct column col_fan[] =
{
    { L"ActiveCooling",              CIM_BOOLEAN },
    { L"Availability",               CIM_UINT16 },
    { L"Caption",                    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ConfigManagerErrorCode",     CIM_UINT32 },
    { L"ConfigManagerUserConfig",    CIM_BOOLEAN },
    { L"CreationClassName",          CIM_STRING },
    { L"Description",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DesiredSpeed",               CIM_UINT64 },
    { L"DeviceID",                   CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ErrorCleared",               CIM_BOOLEAN },
    { L"ErrorDescription",           CIM_STRING },
    { L"InstallDate",                CIM_DATETIME },
    { L"LastErrorCode",              CIM_UINT32 },
    { L"Name",                       CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PNPDeviceID",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PowerManagementSupported",   CIM_BOOLEAN },
    { L"Status",                     CIM_STRING },
    { L"StatusInfo",                 CIM_UINT16 },
    { L"SystemCreationClassName",    CIM_STRING },
    { L"SystemName",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"VariableSpeed",              CIM_BOOLEAN },
};
static const struct column col_thermalzoneinformation[] =
{
    { L"Caption",                  CIM_STRING },
    { L"Description",              CIM_STRING },
    { L"Frequency_Object",         CIM_UINT64 },
    { L"Frequency_PerfTime",       CIM_UINT64 },
    { L"Frequency_Sys100NS",       CIM_UINT64 },
    { L"HighPrecisionTemperature", CIM_UINT32 },
    { L"Name",                     CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"PercentPassiveLimit",      CIM_UINT32 },
    { L"Temperature",              CIM_UINT32 },
    { L"ThrottleReasons",          CIM_UINT32 },
    { L"Timestamp_Object",         CIM_UINT64 },
    { L"Timestamp_PerfTime",       CIM_UINT64 },
    { L"Timestamp_Sys100NS",       CIM_UINT64 },
};
static const struct column col_stdregprov[] =
{
    { L"CreateKey",      CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"EnumKey",        CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"EnumValues",     CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetBinaryValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetDWORDValue",  CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"DeleteKey",      CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#ifdef __LIBERNT__
    { L"DeleteValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetDWORDValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetQWORDValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetMultiStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetExpandedStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetQWORDValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetMultiStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetExpandedStringValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetBinaryValue", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"CheckAccess", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
};
static const struct column col_systemdriver[] =
{
    { L"AcceptPause",               CIM_BOOLEAN },
    { L"AcceptStop",                CIM_BOOLEAN },
    { L"Caption",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CreationClassName",         CIM_STRING },
    { L"Description",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DesktopInteract",           CIM_BOOLEAN },
    { L"DisplayName",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ErrorControl",              CIM_STRING },
    { L"ExitCode",                  CIM_UINT32 },
    { L"InstallDate",               CIM_DATETIME },
    { L"Name",                      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"PathName",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ServiceSpecificExitCode",   CIM_UINT32 },
    { L"ServiceType",               CIM_STRING },
    { L"Started",                   CIM_BOOLEAN },
    { L"StartMode",                 CIM_STRING },
    { L"StartName",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"State",                     CIM_STRING },
    { L"Status",                    CIM_STRING },
    { L"SystemCreationClassName",   CIM_STRING },
    { L"SystemName",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"TagId",                     CIM_UINT32 },
    { L"PauseService",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"ResumeService",             CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StartService",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"StopService",               CIM_FLAG_ARRAY|COL_FLAG_METHOD },
#endif
};
static const struct column col_systemenclosure[] =
{
    { L"Caption",      CIM_STRING },
    { L"ChassisTypes", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"Description",  CIM_STRING },
    { L"LockPresent",  CIM_BOOLEAN },
    { L"Manufacturer", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Name",         CIM_STRING },
    { L"SMBIOSAssetTag", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SerialNumber", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Tag",          CIM_STRING|COL_FLAG_KEY },
};
static const struct column col_systemsecurity[] =
{
    { L"GetSD", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"SetSD", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
};
static const struct column col_sysrestore[] =
{
    { L"CreationTime",         CIM_STRING },
    { L"Description",          CIM_STRING },
    { L"EventType",            CIM_UINT32 },
    { L"RestorePointType",     CIM_UINT32 },
    { L"SequenceNumber",       CIM_UINT32 },
    /* methods */
    { L"CreateRestorePoint",   CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"Disable",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"Enable",               CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"GetLastRestoreStatus", CIM_FLAG_ARRAY|COL_FLAG_METHOD },
    { L"Restore",              CIM_FLAG_ARRAY|COL_FLAG_METHOD },
};
#ifdef __LIBERNT__
static const struct column col_environment[] =
{
    { L"Caption",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",    CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstallDate",    CIM_DATETIME },
    { L"Name",           CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Status",         CIM_STRING },
    { L"SystemVariable", CIM_BOOLEAN },
    { L"UserName",       CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"VariableValue",  CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_startupcommand[] =
{
    { L"Caption",     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Command",     CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Location",    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Name",        CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SettingID",   CIM_STRING },
    { L"User",        CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"UserSID",     CIM_STRING|COL_FLAG_DYNAMIC },
};
static const struct column col_timezone[] =
{
    { L"Bias",                CIM_SINT32 },
    { L"Caption",             CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DaylightBias",        CIM_SINT32 },
    { L"DaylightDay",         CIM_UINT32 },
    { L"DaylightDayOfWeek",   CIM_UINT8 },
    { L"DaylightHour",        CIM_UINT32 },
    { L"DaylightMillisecond", CIM_UINT32 },
    { L"DaylightMinute",      CIM_UINT32 },
    { L"DaylightMonth",       CIM_UINT32 },
    { L"DaylightName",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DaylightSecond",      CIM_UINT32 },
    { L"DaylightYear",        CIM_UINT32 },
    { L"Description",         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SettingID",           CIM_STRING },
    { L"StandardBias",        CIM_UINT32 },
    { L"StandardDay",         CIM_UINT32 },
    { L"StandardDayOfWeek",   CIM_UINT8 },
    { L"StandardHour",        CIM_UINT32 },
    { L"StandardMillisecond", CIM_UINT32 },
    { L"StandardMinute",      CIM_UINT32 },
    { L"StandardMonth",       CIM_UINT32 },
    { L"StandardName",        CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"StandardSecond",      CIM_UINT32 },
    { L"StandardYear",        CIM_UINT32 },
};
#define DEVICE_CLASS_COLUMNS \
    { L"Caption",                CIM_STRING|COL_FLAG_DYNAMIC }, \
    { L"ConfigManagerErrorCode", CIM_UINT32|COL_FLAG_NULLABLE }, \
    { L"CreationClassName",      CIM_STRING }, \
    { L"Description",            CIM_STRING|COL_FLAG_DYNAMIC }, \
    { L"DeviceID",               CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY }, \
    { L"Name",                   CIM_STRING|COL_FLAG_DYNAMIC }, \
    { L"PNPDeviceID",            CIM_STRING|COL_FLAG_DYNAMIC }, \
    { L"Status",                 CIM_STRING }, \
    { L"SystemCreationClassName",CIM_STRING }, \
    { L"SystemName",             CIM_STRING|COL_FLAG_DYNAMIC }

static const struct column col_device_class[] = { DEVICE_CLASS_COLUMNS };
static const struct column col_battery[] =
{
    DEVICE_CLASS_COLUMNS,
    { L"BatteryStatus",            CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DesignCapacity",           CIM_UINT32|COL_FLAG_NULLABLE },
    { L"EstimatedChargeRemaining", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"FullChargeCapacity",       CIM_UINT32|COL_FLAG_NULLABLE },
};
#undef DEVICE_CLASS_COLUMNS

static const struct column col_usbcontrollerdevice[] =
{
    { L"Antecedent", CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"Dependent",  CIM_REFERENCE|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
};

static const struct column col_usbhub[] =
{
    { L"Availability",                CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Caption",                     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ClassCode",                   CIM_UINT8|COL_FLAG_NULLABLE },
    { L"ConfigManagerErrorCode",      CIM_UINT32 },
    { L"ConfigManagerUserConfig",     CIM_BOOLEAN },
    { L"CreationClassName",           CIM_STRING },
    { L"CurrentAlternateSettings",    CIM_UINT8|CIM_FLAG_ARRAY },
    { L"CurrentConfigValue",          CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Description",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",                    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ErrorCleared",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ErrorDescription",            CIM_STRING },
    { L"GangSwitched",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"InstallDate",                 CIM_DATETIME },
    { L"LastErrorCode",               CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Name",                        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NumberOfConfigs",             CIM_UINT8|COL_FLAG_NULLABLE },
    { L"NumberOfPorts",               CIM_UINT8|COL_FLAG_NULLABLE },
    { L"PNPDeviceID",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PowerManagementSupported",    CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ProtocolCode",                CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Status",                      CIM_STRING },
    { L"StatusInfo",                  CIM_UINT16|COL_FLAG_NULLABLE },
    { L"SubclassCode",                CIM_UINT8|COL_FLAG_NULLABLE },
    { L"SystemCreationClassName",     CIM_STRING },
    { L"SystemName",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"USBVersion",                  CIM_UINT16|COL_FLAG_NULLABLE },
};
static const struct column col_useraccount[] =
{
    { L"AccountType",        CIM_UINT32 },
    { L"Caption",            CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Disabled",           CIM_BOOLEAN },
    { L"Domain",             CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"FullName",           CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstallDate",        CIM_DATETIME },
    { L"LocalAccount",       CIM_BOOLEAN },
    { L"Lockout",            CIM_BOOLEAN },
    { L"Name",               CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"PasswordChangeable", CIM_BOOLEAN },
    { L"PasswordExpires",    CIM_BOOLEAN },
    { L"PasswordRequired",   CIM_BOOLEAN },
    { L"SID",                CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SIDType",            CIM_UINT8 },
    { L"Status",             CIM_STRING },
};
#endif
static const struct column col_videocontroller[] =
{
    { L"AcceleratorCapabilities",     CIM_UINT16|CIM_FLAG_ARRAY },
    { L"AdapterCompatibility",        CIM_STRING },
    { L"AdapterDACType",              CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AdapterRAM",                  CIM_UINT32 },
    { L"Availability",                CIM_UINT16 },
    { L"CapabilityDescriptions",      CIM_STRING|CIM_FLAG_ARRAY },
    { L"Caption",                     CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ColorTableEntries",           CIM_UINT32 },
    { L"ConfigManagerErrorCode",      CIM_UINT32 },
    { L"ConfigManagerUserConfig",     CIM_BOOLEAN },
    { L"CreationClassName",           CIM_STRING },
    { L"CurrentBitsPerPixel",         CIM_UINT32 },
    { L"CurrentHorizontalResolution", CIM_UINT32 },
    { L"CurrentNumberOfColors",       CIM_UINT64 },
    { L"CurrentNumberOfColumns",      CIM_UINT32 },
    { L"CurrentNumberOfRows",         CIM_UINT32 },
    { L"CurrentRefreshRate",          CIM_UINT32 },
    { L"CurrentScanMode",             CIM_UINT16 },
    { L"CurrentVerticalResolution",   CIM_UINT32 },
    { L"Description",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceID",                    CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"DeviceSpecificPens",          CIM_UINT32 },
    { L"DitherType",                  CIM_UINT32 },
    { L"DriverDate",                  CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"DriverVersion",               CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ErrorCleared",                CIM_BOOLEAN },
    { L"ErrorDescription",            CIM_STRING },
    { L"ICMIntent",                   CIM_UINT32 },
    { L"ICMMethod",                   CIM_UINT32 },
    { L"InfFilename",                 CIM_STRING },
    { L"InfSection",                  CIM_STRING },
    { L"InstalledDisplayDrivers",     CIM_STRING },
    { L"LastErrorCode",               CIM_UINT32 },
    { L"MaxMemorySupported",          CIM_UINT32 },
    { L"MaxNumberControlled",         CIM_UINT32 },
    { L"MaxRefreshRate",              CIM_UINT32 },
    { L"MinRefreshRate",              CIM_UINT32 },
    { L"Monochrome",                  CIM_BOOLEAN },
    { L"Name",                        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"NumberOfColorPlanes",         CIM_UINT16 },
    { L"NumberOfVideoPages",          CIM_UINT32 },
    { L"PNPDeviceID",                 CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PowerManagementSupported",    CIM_BOOLEAN },
    { L"ProtocolSupported",           CIM_UINT16 },
    { L"ReservedSystemPaletteEntries", CIM_UINT32 },
    { L"SpecificationVersion",        CIM_UINT32 },
    { L"Status",                      CIM_STRING },
    { L"StatusInfo",                  CIM_UINT16 },
    { L"SystemCreationClassName",     CIM_STRING },
    { L"SystemName",                  CIM_STRING },
    { L"SystemPaletteEntries",        CIM_UINT32 },
    { L"TimeOfLastReset",             CIM_DATETIME },
    { L"VideoArchitecture",           CIM_UINT16 },
    { L"VideoMemoryType",             CIM_UINT16 },
    { L"VideoMode",                   CIM_UINT16 },
    { L"VideoModeDescription",        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"VideoProcessor",              CIM_STRING|COL_FLAG_DYNAMIC },
};

static const struct column col_volume[] =
{
#ifdef __LIBERNT__
    { L"Automount",                    CIM_BOOLEAN },
    { L"BlockSize",                    CIM_UINT64|COL_FLAG_NULLABLE },
    { L"BootVolume",                   CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Capacity",                     CIM_UINT64|COL_FLAG_NULLABLE },
    { L"Caption",                      CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Compressed",                   CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"DeviceID",                     CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"DirtyBitSet",                  CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"DriveLetter",                  CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DriveType",                    CIM_UINT32 },
    { L"FileSystem",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"FreeSpace",                    CIM_UINT64|COL_FLAG_NULLABLE },
    { L"IndexingEnabled",              CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Label",                        CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MaximumFileNameLength",        CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Name",                         CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PageFilePresent",              CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"QuotasEnabled",                CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"QuotasIncomplete",             CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"QuotasRebuilding",             CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SerialNumber",                 CIM_UINT32|COL_FLAG_NULLABLE },
    { L"SupportsDiskQuotas",           CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SupportsFileBasedCompression", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"SystemName",                   CIM_STRING|COL_FLAG_DYNAMIC },
    { L"SystemVolume",                 CIM_BOOLEAN|COL_FLAG_NULLABLE },
#else
    { L"DeviceId",      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"DriveLetter",   CIM_STRING|COL_FLAG_DYNAMIC },
#endif
};

static const struct column col_winsat[] =
{
    { L"CPUScore",              CIM_REAL32 },
    { L"D3DScore",              CIM_REAL32 },
    { L"DiskScore",             CIM_REAL32 },
    { L"GraphicsScore",         CIM_REAL32 },
    { L"MemoryScore",           CIM_REAL32 },
    { L"TimeTaken",             CIM_STRING|COL_FLAG_KEY },
    { L"WinSATAssessmentState", CIM_UINT32 },
    { L"WinSPRLevel",           CIM_REAL32 },
};

#pragma pack(push,1)
struct record_associator
{
    const WCHAR *assocclass;
    const WCHAR *class;
    const WCHAR *associator;
};
struct record_baseboard
{
    const WCHAR *manufacturer;
    const WCHAR *model;
    const WCHAR *name;
    const WCHAR *product;
    const WCHAR *serialnumber;
    const WCHAR *tag;
    const WCHAR *version;
};
struct record_bios
{
    struct array *biosversion;
    const WCHAR *currentlanguage;
    const WCHAR *description;
    UINT8        ecmajorversion;
    UINT8        ecminorversion;
    const WCHAR *identificationcode;
    const WCHAR *manufacturer;
    const WCHAR *name;
    int          primarybios;
    const WCHAR *releasedate;
    const WCHAR *serialnumber;
    const WCHAR *smbiosbiosversion;
    UINT16       smbiosmajorversion;
    UINT16       smbiosminorversion;
    int          smbiospresent;
    const WCHAR *status;
#ifdef __LIBERNT__
    const WCHAR *softwareelementid;
    UINT16       softwareelementstate;
    UINT8        systembiosmajorversion;
    UINT8        systembiosminorversion;
    UINT16       targetoperatingsystem;
#else
    UINT8        systembiosmajorversion;
    UINT8        systembiosminorversion;
#endif
    const WCHAR *version;
};
struct record_cache_memory
{
    UINT64       block_size;
    UINT32       cache_speed;
    UINT16       cache_type;
    const WCHAR *device_id;
    UINT32       installed_size;
    UINT16       level;
    UINT32       max_cache_size;
    UINT64       number_of_blocks;
    const WCHAR *status;
};
struct record_cdromdrive
{
#ifdef __LIBERNT__
    const WCHAR *caption;
    const WCHAR *description;
    const WCHAR *device_id;
    const WCHAR *drive;
    const WCHAR *id;
    const WCHAR *manufacturer;
    int          medialoaded;
    const WCHAR *mediatype;
    const WCHAR *name;
    const WCHAR *pnpdevice_id;
#else
    const WCHAR *device_id;
    const WCHAR *drive;
    const WCHAR *mediatype;
    const WCHAR *name;
    const WCHAR *pnpdevice_id;
#endif
};
struct record_computersystem
{
    const WCHAR *description;
    const WCHAR *domain;
    UINT16       domainrole;
    int          hypervisorpresent;
    const WCHAR *manufacturer;
    const WCHAR *model;
    const WCHAR *name;
    UINT32       num_logical_processors;
    UINT32       num_processors;
#ifdef __LIBERNT__
    int          partofdomain;
#endif
    UINT16       pcsystemtype;
    const WCHAR *systemfamily;
    const WCHAR *systemskunumber;
    const WCHAR *systemtype;
    UINT64       total_physical_memory;
    const WCHAR *username;
};
struct record_computersystemproduct
{
    const WCHAR *identifyingnumber;
    const WCHAR *name;
    const WCHAR *skunumber;
    const WCHAR *uuid;
    const WCHAR *vendor;
    const WCHAR *version;
};
struct record_datafile
{
    const WCHAR *name;
    const WCHAR *version;
};
#ifdef __LIBERNT__
struct record_dependentservice
{
    const WCHAR *antecedent;
    const WCHAR *dependent;
    UINT16       typeofdependency;
};
struct record_desktopmonitor
{
    const WCHAR *device_id;
#else
struct record_desktopmonitor
{
#endif
    const WCHAR *name;
    UINT32       pixelsperxlogicalinch;
    const WCHAR *status;
};
struct record_directory
{
    UINT32       accessmask;
    const WCHAR *name;
};
struct record_diskdrive
{
#ifdef __LIBERNT__
    UINT32       bytespersector;
#endif
    const WCHAR *caption;
    const WCHAR *device_id;
#ifdef __LIBERNT__
    const WCHAR *description;
#endif
    UINT32       index;
    const WCHAR *interfacetype;
    const WCHAR *manufacturer;
#ifdef __LIBERNT__
    int          medialoaded;
#endif
    const WCHAR *mediatype;
    const WCHAR *model;
#ifdef __LIBERNT__
    const WCHAR *name;
    UINT32       partitions;
#endif
    const WCHAR *pnpdevice_id;
#ifdef __LIBERNT__
    UINT32       sectorspertrack;
#endif
    const WCHAR *serialnumber;
    UINT32       signature;
    UINT64       size;
#ifdef __LIBERNT__
    const WCHAR *status;
    UINT64       totalcylinders;
#endif
    UINT32       total_heads;
#ifdef __LIBERNT__
    UINT64       totalsectors;
    UINT64       totaltracks;
    UINT32       trackspercylinder;
#endif
};
struct record_diskdrivetodiskpartition
{
    const WCHAR *antecedent;
    const WCHAR *dependent;
};
struct record_diskpartition
{
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    UINT64       blocksize;
#endif
    int          bootable;
    int          bootpartition;
#ifdef __LIBERNT__
    const WCHAR *caption;
    const WCHAR *description;
#endif
#else
    int          bootable;
    int          bootpartition;
#endif
    const WCHAR *device_id;
    UINT32       diskindex;
    UINT32       index;
#ifdef __LIBERNT__
    const WCHAR *name;
    UINT64       numberofblocks;
#endif
    const WCHAR *pnpdevice_id;
#ifdef __LIBERNT__
    int          primarypartition;
#endif
    UINT64       size;
    UINT64       startingoffset;
    const WCHAR *type;
};
struct record_displaycontrollerconfig
{
    UINT32       bitsperpixel;
    const WCHAR *caption;
    UINT32       horizontalresolution;
    const WCHAR *name;
    UINT32       verticalresolution;
};
struct record_ip4routetable
{
    const WCHAR *destination;
    INT32        interfaceindex;
    const WCHAR *nexthop;
};

struct record_localtime
{
    UINT32 day;
    UINT32 dayofweek;
    UINT32 hour;
    UINT32 milliseconds;
    UINT32 minute;
    UINT32 month;
    UINT32 quarter;
    UINT32 second;
    UINT32 weekinmonth;
    UINT32 year;
};

struct record_logicaldisk
{
    const WCHAR *caption;
    const WCHAR *device_id;
    UINT32       drivetype;
    const WCHAR *filesystem;
    UINT64       freespace;
    const WCHAR *name;
    UINT64       size;
    const WCHAR *volumename;
    const WCHAR *volumeserialnumber;
};
struct record_logicaldisktopartition
{
    const WCHAR *antecedent;
    const WCHAR *dependent;
};
#ifdef __LIBERNT__
struct record_msft_diskimage
{
    int           attached;
    UINT64        block_size;
    const WCHAR  *device_path;
    UINT64        file_size;
    const WCHAR  *image_path;
    UINT64        logical_sector_size;
    UINT32        number;
    UINT64        size;
    UINT32        storage_type;
    class_method *dismount;
    class_method *mount;
};
#endif
struct record_msft_phys_disk
{
    const WCHAR  *adapter_serial_number;
    UINT64        allocated_size;
    UINT16        bus_type;
    struct array *cannot_pool_reason;
    int           can_pool;
    const WCHAR  *description;
    const WCHAR  *device_id;
    UINT16        enclosure_number;
    const WCHAR  *firmware_version;
    const WCHAR  *friendly_name;
    const WCHAR  *fru_id;
    UINT16        health_status;
    int           is_indication_enabled;
    int           is_partial;
    UINT64        logical_sector_size;
    const WCHAR  *manufacturer;
    UINT16        media_type;
    const WCHAR  *model;
    struct array *operational_details;
    struct array *operational_status;
    const WCHAR  *other_cannot_pool_reason_description;
    const WCHAR  *part_number;
    const WCHAR  *physical_location;
    UINT64        physical_sector_size;
    const WCHAR  *serial_number;
    UINT64        size;
    UINT16        slot_number;
    const WCHAR  *software_version;
    UINT32        spindle_speed;
    struct array *supported_usages;
    const WCHAR  *unique_id;
    UINT16        unique_id_format;
    UINT16        usage;
    UINT64        virtual_disk_footprint;
};
struct record_networkadapter
{
    const WCHAR *adaptertype;
    UINT16       adaptertypeid;
    const WCHAR *description;
    const WCHAR *device_id;
    const WCHAR *guid;
    UINT32       index;
    UINT32       interface_index;
    const WCHAR *mac_address;
    const WCHAR *manufacturer;
    const WCHAR *name;
    const WCHAR *netconnection_id;
    UINT16       netconnection_status;
    int          netenabled;
    int          physicaladapter;
    const WCHAR *pnpdevice_id;
#ifdef __LIBERNT__
    const WCHAR *productname;
#endif
    const WCHAR *servicename;
    UINT64       speed;
};
struct record_networkadapterconfig
{
    const struct array *defaultipgateway;
    const WCHAR        *description;
    int                 dhcpenabled;
#ifdef __LIBERNT__
    const WCHAR        *dhcpserver;
#endif
    const WCHAR        *dnsdomain;
    const WCHAR        *dnshostname;
    const struct array *dnsserversearchorder;
    UINT32              index;
#ifdef __LIBERNT__
    UINT32              interface_index;
#endif
    const struct array *ipaddress;
    UINT32              ipconnectionmetric;
    int                 ipenabled;
    const struct array *ipsubnet;
    const WCHAR        *mac_address;
    const WCHAR        *settingid;
};
#ifdef __LIBERNT__
struct record_networkadaptersetting
{
    const WCHAR *element;
    const WCHAR *setting;
};
#endif
struct record_operatingsystem
{
    const WCHAR *bootdevice;
    const WCHAR *buildnumber;
    const WCHAR *buildtype;
    const WCHAR *caption;
    const WCHAR *codeset;
    const WCHAR *countrycode;
    const WCHAR *csdversion;
    const WCHAR *csname;
    INT16        currenttimezone;
    UINT64       freephysicalmemory;
    UINT64       freevirtualmemory;
    const WCHAR *installdate;
    const WCHAR *lastbootuptime;
    const WCHAR *localdatetime;
    const WCHAR *locale;
    const WCHAR *manufacturer;
    const WCHAR *name;
    UINT32       operatingsystemsku;
    const WCHAR *organization;
    const WCHAR *osarchitecture;
    UINT32       oslanguage;
    UINT32       osproductsuite;
    UINT16       ostype;
    int          primary;
    UINT32       producttype;
    const WCHAR *registereduser;
    const WCHAR *serialnumber;
    UINT16       servicepackmajor;
    UINT16       servicepackminor;
    const WCHAR *status;
    UINT32       suitemask;
    const WCHAR *systemdirectory;
    const WCHAR *systemdrive;
    UINT64       totalvirtualmemorysize;
    UINT64       totalvisiblememorysize;
    const WCHAR *version;
    const WCHAR *windowsdirectory;
};
struct record_pagefileusage
{
    UINT32       allocatedbasesize;
    UINT32       currentusage;
    const WCHAR *name;
    UINT32       peakusage;
};
struct record_param
{
    const WCHAR *class;
    const WCHAR *method;
    INT32        direction;
    const WCHAR *parameter;
    UINT32       type;
    UINT32       defaultvalue;
};
struct record_physicalmedia
{
    const WCHAR *serialnumber;
    const WCHAR *tag;
};
struct record_physicalmemory
{
    UINT32       attributes;
    const WCHAR *banklabel;
    UINT64       capacity;
    const WCHAR *caption;
    UINT32       configuredclockspeed;
    UINT32       configuredvoltage;
    UINT16       datawidth;
    const WCHAR *devicelocator;
    UINT16       formfactor;
    const WCHAR *manufacturer;
    UINT32       maxvoltage;
    UINT16       memorytype;
    UINT32       minvoltage;
    const WCHAR *partnumber;
    const WCHAR *serial;
    UINT32       smbiosmemorytype;
    UINT32       speed;
    const WCHAR *tag;
    UINT16       totalwidth;
    UINT16       typedetail;
};
struct record_physicalmemoryarray
{
    const WCHAR *caption;
    UINT32       max_capacity;
    UINT64       max_capacity_ex;
    UINT16       memoryerrorcorrection;
    const WCHAR *model;
    const WCHAR *name;
    const WCHAR *status;
#ifdef __LIBERNT__
    const WCHAR *tag;
#endif
};
struct record_pnpentity
{
    const WCHAR *caption;
    const WCHAR *class_guid;
    const WCHAR *device_id;
#ifdef __LIBERNT__
    const WCHAR *description;
#endif
    const WCHAR *manufacturer;
    const WCHAR *name;
#ifdef __LIBERNT__
    const WCHAR *pnp_class;
    const WCHAR *pnp_device_id;
#endif
    const WCHAR *service;
};
struct record_printer
{
    UINT32       attributes;
    const WCHAR *device_id;
    const WCHAR *drivername;
    UINT32       horizontalresolution;
    int          local;
    const WCHAR *location;
    const WCHAR *name;
    int          network;
    const WCHAR *portname;
};
struct record_process
{
    const WCHAR *caption;
    const WCHAR *commandline;
#ifdef __LIBERNT__
    const WCHAR *creationclassname;
    const WCHAR *creationdate;
    const WCHAR *cscreationclassname;
    const WCHAR *csname;
    const WCHAR *description;
    const WCHAR *executablepath;
    UINT16       executionstate;
    const WCHAR *handle;
    UINT32       handlecount;
    const WCHAR *installdate;
    UINT64       kernelmodetime;
    UINT32       maximumworkingsetsize;
    UINT32       minimumworkingsetsize;
    const WCHAR *name;
    const WCHAR *oscreationclassname;
    const WCHAR *osname;
    UINT64       otheroperationcount;
    UINT64       othertransfercount;
    UINT32       pagefaults;
    UINT32       pagefileusage;
    UINT32       parentprocessid;
    UINT32       peakpagefileusage;
    UINT64       peakvirtualsize;
    UINT32       peakworkingsetsize;
    UINT32       priority;
    UINT64       privatepagecount;
    UINT32       processid;
    UINT32       quotanonpagedpoolusage;
    UINT32       quotapagedpoolusage;
    UINT32       quotapeaknonpagedpoolusage;
    UINT32       quotapeakpagedpoolusage;
    UINT64       readoperationcount;
    UINT64       readtransfercount;
    UINT32       sessionid;
    const WCHAR *status;
    const WCHAR *terminationdate;
    UINT32       threadcount;
    UINT64       usermodetime;
    UINT64       virtualsize;
    const WCHAR *windowsversion;
    UINT64       workingsetsize;
    UINT64       writeoperationcount;
    UINT64       writetransfercount;
    /* methods */
    class_method *create;
    class_method *get_owner;
    class_method *get_owner_sid;
    class_method *terminate;
#else
    const WCHAR *description;
    const WCHAR *executablepath;
    const WCHAR *handle;
    const WCHAR *name;
    UINT32       pprocess_id;
    UINT32       process_id;
    UINT32       thread_count;
    UINT64       workingsetsize;
    /* methods */
    class_method *create;
    class_method *get_owner;
#endif
};
struct record_processor
{
    UINT16       addresswidth;
    UINT16       architecture;
    const WCHAR *caption;
    UINT16       cpu_status;
    UINT32       currentclockspeed;
    UINT16       datawidth;
    const WCHAR *description;
    const WCHAR *device_id;
    UINT16       family;
    UINT16       level;
    const WCHAR *manufacturer;
    UINT32       maxclockspeed;
    const WCHAR *name;
    UINT32       num_cores;
    UINT32       num_logical_processors;
    const WCHAR *processor_id;
    UINT16       processortype;
    UINT16       revision;
#ifdef __LIBERNT__
    const WCHAR *status;
#endif
    const WCHAR *unique_id;
    const WCHAR *version;
};
struct record_qualifier
{
    const WCHAR *class;
    const WCHAR *member;
    UINT32       type;
    INT32        flavor;
    const WCHAR *name;
    INT32        intvalue;
    const WCHAR *strvalue;
    int          boolvalue;
};
struct record_quickfixengineering
{
    const WCHAR *caption;
    const WCHAR *description;
    const WCHAR *hotfixid;
    const WCHAR *installedby;
    const WCHAR *installedon;
};
struct record_rawsmbiostables
{
    int          active;
    UINT8        dmi_revision;
    const WCHAR *instance_name;
    UINT32       size;
    const struct array *smbiosdata;
    UINT8        major_version;
    UINT8        minor_version;
    int          used_20_calling_method;
};
struct record_serialport
{
    UINT16       availability;
    int          binary;
    const struct array *capabilities;
    const struct array *capability_descriptions;
    const WCHAR *caption;
    UINT32       config_error;
    int          config_user;
    const WCHAR *creation_class_name;
    const WCHAR *description;
    const WCHAR *device_id;
    int          error_cleared;
    const WCHAR *error_description;
    const WCHAR *install_date;
    UINT32       last_error;
    UINT32       max_baud_rate;
    UINT32       max_input_buffer;
    UINT32       max_output_buffer;
    UINT32       max_controlled;
    const WCHAR *name;
    int          auto_discovered;
    const WCHAR *pnp_device_id;
    const struct array *power_capabilities;
    int          power_supported;
    UINT16       protocol;
    const WCHAR *provider_type;
    int          settable_baud;
    int          settable_databits;
    int          settable_flow;
    int          settable_parity;
    int          settable_parity_check;
    int          settable_rlsd;
    int          settable_stopbits;
    const WCHAR *status;
    UINT16       status_info;
    int          supports_16bit;
    int          supports_dtrdsr;
    int          supports_elapsed_timeouts;
    int          supports_int_timeouts;
    int          supports_parity_check;
    int          supports_rlsd;
    int          supports_rtscts;
    int          supports_special_chars;
    int          supports_xonxoff;
    int          supports_xonxoffset;
    const WCHAR *system_class_name;
    const WCHAR *system_name;
    const WCHAR *last_reset;
};
struct record_service
{
#ifdef __LIBERNT__
    int          acceptpause;
    int          acceptstop;
    const WCHAR *caption;
    UINT32       checkpoint;
    const WCHAR *creationclassname;
    int          delayedautostart;
    const WCHAR *description;
    int          desktopinteract;
    const WCHAR *displayname;
    const WCHAR *errorcontrol;
    UINT32       exitcode;
    const WCHAR *installdate;
    const WCHAR *name;
    const WCHAR *pathname;
    UINT32       processid;
    UINT32       servicespecificexitcode;
    const WCHAR *servicetype;
    int          started;
    const WCHAR *startmode;
    const WCHAR *startname;
    const WCHAR *state;
    const WCHAR *status;
    const WCHAR *systemcreationclassname;
    const WCHAR *systemname;
    UINT32       tagid;
    UINT32       waithint;
#else
    int          accept_pause;
    int          accept_stop;
    const WCHAR *displayname;
    const WCHAR *name;
    UINT32       process_id;
    const WCHAR *servicetype;
    const WCHAR *startmode;
    const WCHAR *state;
    const WCHAR *systemname;
    /* methods */
#endif
    class_method *pause_service;
    class_method *resume_service;
    class_method *start_service;
    class_method *stop_service;
};
struct record_sid
{
    const WCHAR *accountname;
    const struct array *binaryrepresentation;
    const WCHAR *referenceddomainname;
    const WCHAR *sid;
    UINT32       sidlength;
};
struct record_softwarelicensingproduct
{
    const WCHAR *application_id;
    int         license_is_addon;
    UINT32      license_status;
    const WCHAR *partial_product_key;
};
struct record_sounddevice
{
    const WCHAR *caption;
#ifdef __LIBERNT__
    const WCHAR *description;
#endif
    const WCHAR *deviceid;
    const WCHAR *manufacturer;
    const WCHAR *name;
    const WCHAR *pnpdeviceid;
    const WCHAR *productname;
    const WCHAR *status;
    UINT16       statusinfo;
};
struct record_fan
{
    int                 active_cooling;
    UINT16              availability;
    const WCHAR        *caption;
    UINT32              config_errorcode;
    int                 config_userconfig;
    const WCHAR        *creation_class_name;
    const WCHAR        *description;
    UINT64              desired_speed;
    const WCHAR        *device_id;
    int                 error_cleared;
    const WCHAR        *error_description;
    const WCHAR        *install_date;
    UINT32              last_error_code;
    const WCHAR        *name;
    const WCHAR        *pnp_device_id;
    const struct array  *power_caps;
    int                 power_supported;
    const WCHAR        *status;
    UINT16              status_info;
    const WCHAR        *system_class_name;
    const WCHAR        *system_name;
    int                 variable_speed;
};
struct record_thermalzoneinformation
{
    const WCHAR *caption;
    const WCHAR *description;
    UINT64       frequency_object;
    UINT64       frequency_perftime;
    UINT64       frequency_sys100ns;
    UINT32       high_precision_temperature;
    const WCHAR *name;
    UINT32       percent_passive_limit;
    UINT32       temperature;
    UINT32       throttle_reasons;
    UINT64       timestamp_object;
    UINT64       timestamp_perftime;
    UINT64       timestamp_sys100ns;
};
struct record_stdregprov
{
    class_method *createkey;
    class_method *enumkey;
    class_method *enumvalues;
    class_method *getbinaryvalue;
    class_method *getstringvalue;
    class_method *setstringvalue;
    class_method *setdwordvalue;
    class_method *deletekey;
#ifdef __LIBERNT__
    class_method *deletevalue;
    class_method *getdwordvalue;
    class_method *getqwordvalue;
    class_method *getmultistringvalue;
    class_method *getexpandedstringvalue;
    class_method *setqwordvalue;
    class_method *setmultistringvalue;
    class_method *setexpandedstringvalue;
    class_method *setbinaryvalue;
    class_method *checkaccess;
#endif
};
struct record_sysrestore
{
    const WCHAR  *creation_time;
    const WCHAR  *description;
    UINT32        event_type;
    UINT32        restore_point_type;
    UINT32        sequence_number;
    class_method *create_restore_point;
    class_method *disable_restore;
    class_method *enable_restore;
    class_method *get_last_restore_status;
    class_method *restore;
};
struct record_systemsecurity
{
    class_method *getsd;
    class_method *setsd;
#ifdef __LIBERNT__
};
struct record_systemdriver
{
    int          acceptpause;
    int          acceptstop;
    const WCHAR *caption;
    const WCHAR *creationclassname;
    const WCHAR *description;
    int          desktopinteract;
    const WCHAR *displayname;
    const WCHAR *errorcontrol;
    UINT32       exitcode;
    const WCHAR *installdate;
    const WCHAR *name;
    const WCHAR *pathname;
    UINT32       servicespecificexitcode;
    const WCHAR *servicetype;
    int          started;
    const WCHAR *startmode;
    const WCHAR *startname;
    const WCHAR *state;
    const WCHAR *status;
    const WCHAR *systemcreationclassname;
    const WCHAR *systemname;
    UINT32       tagid;
    class_method *pause_service;
    class_method *resume_service;
    class_method *start_service;
    class_method *stop_service;
#endif
};
struct record_systemenclosure
{
    const WCHAR        *caption;
    const struct array *chassistypes;
    const WCHAR        *description;
    int                 lockpresent;
    const WCHAR        *manufacturer;
    const WCHAR        *name;
    const WCHAR        *smbiosassettag;
    const WCHAR        *serial_number;
    const WCHAR        *tag;
};
#ifdef __LIBERNT__
struct record_environment
{
    const WCHAR *caption;
    const WCHAR *description;
    const WCHAR *installdate;
    const WCHAR *name;
    const WCHAR *status;
    int          systemvariable;
    const WCHAR *username;
    const WCHAR *variablevalue;
};
struct record_startupcommand
{
    const WCHAR *caption;
    const WCHAR *command;
    const WCHAR *description;
    const WCHAR *location;
    const WCHAR *name;
    const WCHAR *settingid;
    const WCHAR *user;
    const WCHAR *usersid;
};
struct record_timezone
{
    INT32        bias;
    const WCHAR *caption;
    INT32        daylightbias;
    UINT32       daylightday;
    UINT8        daylightdayofweek;
    UINT32       daylighthour;
    UINT32       daylightmillisecond;
    UINT32       daylightminute;
    UINT32       daylightmonth;
    const WCHAR *daylightname;
    UINT32       daylightsecond;
    UINT32       daylightyear;
    const WCHAR *description;
    const WCHAR *settingid;
    UINT32       standardbias;
    UINT32       standardday;
    UINT8        standarddayofweek;
    UINT32       standardhour;
    UINT32       standardmillisecond;
    UINT32       standardminute;
    UINT32       standardmonth;
    const WCHAR *standardname;
    UINT32       standardsecond;
    UINT32       standardyear;
};
struct record_device_class
{
    const WCHAR *caption;
    UINT32       error;
    const WCHAR *creation_class;
    const WCHAR *description;
    const WCHAR *device_id;
    const WCHAR *name;
    const WCHAR *pnp_device_id;
    const WCHAR *status;
    const WCHAR *system_class;
    const WCHAR *system_name;
};
struct record_battery
{
    struct record_device_class device;
    UINT16 battery_status;
    UINT32 design_capacity;
    UINT16 charge;
    UINT32 full_capacity;
};
struct record_usbcontrollerdevice
{
    const WCHAR *antecedent;
    const WCHAR *dependent;
};
struct record_usbhub
{
    UINT16       availability;
    const WCHAR *caption;
    UINT8        class_code;
    UINT32       config_error;
    int          config_user;
    const WCHAR *creation_class_name;
    const struct array *alternate_settings;
    UINT8        config_value;
    const WCHAR *description;
    const WCHAR *device_id;
    int          error_cleared;
    const WCHAR *error_description;
    int          gang_switched;
    const WCHAR *install_date;
    UINT32       last_error;
    const WCHAR *name;
    UINT8        num_configs;
    UINT8        num_ports;
    const WCHAR *pnp_device_id;
    const struct array *power_capabilities;
    int          power_supported;
    UINT8        protocol_code;
    const WCHAR *status;
    UINT16       status_info;
    UINT8        subclass_code;
    const WCHAR *system_class_name;
    const WCHAR *system_name;
    UINT16       usb_version;
};
struct record_useraccount
{
    UINT32       accounttype;
    const WCHAR *caption;
    const WCHAR *description;
    int          disabled;
    const WCHAR *domain;
    const WCHAR *fullname;
    const WCHAR *installdate;
    int          localaccount;
    int          lockout;
    const WCHAR *name;
    int          passwordchangeable;
    int          passwordexpires;
    int          passwordrequired;
    const WCHAR *sid;
    UINT8        sidtype;
    const WCHAR *status;
};
#endif
struct record_videocontroller
{
    const struct array *accelerator_caps;
    const WCHAR *adapter_compatibility;
    const WCHAR *adapter_dactype;
    UINT32       adapter_ram;
    UINT16       availability;
    const struct array *capability_desc;
    const WCHAR *caption;
    UINT32       color_table_entries;
    UINT32       config_errorcode;
    int          config_userconfig;
    const WCHAR *creation_class_name;
    UINT32       current_bitsperpixel;
    UINT32       current_horizontalres;
    UINT64       current_numcolors;
    UINT32       current_numcolumns;
    UINT32       current_numrows;
    UINT32       current_refreshrate;
    UINT16       current_scanmode;
    UINT32       current_verticalres;
    const WCHAR *description;
    const WCHAR *device_id;
    UINT32       device_pens;
    UINT32       dither_type;
    const WCHAR *driverdate;
    const WCHAR *driverversion;
    int          error_cleared;
    const WCHAR *error_desc;
    UINT32       icm_intent;
    UINT32       icm_method;
    const WCHAR *inf_name;
    const WCHAR *infsection;
    const WCHAR *installeddriver;
    UINT32       lasterror;
    UINT32       max_memory;
    UINT32       max_number;
    UINT32       max_refresh;
    UINT32       min_refresh;
    int          monochrome;
    const WCHAR *name;
    UINT16       number_planes;
    UINT32       number_pages;
    const WCHAR *pnpdevice_id;
    const struct array *power_caps;
    int          power_supported;
    UINT16       protocol_supported;
    UINT32       reserved_entries;
    UINT32       spec_version;
    const WCHAR *status;
    UINT16       status_info;
    const WCHAR *systemclass_name;
    const WCHAR *system_name;
    UINT32       system_entries;
    const WCHAR *time_reset;
    UINT16       videoarchitecture;
    UINT16       videomemorytype;
    UINT16       videomode;
    const WCHAR *videomodedescription;
    const WCHAR *videoprocessor;
};

struct record_volume
{
#ifdef __LIBERNT__
    int          automount;
    UINT64       blocksize;
    int          bootvolume;
    UINT64       capacity;
    const WCHAR *caption;
    int          compressed;
    const WCHAR *deviceid;
    int          dirtybitset;
    const WCHAR *driveletter;
    UINT32       drivetype;
    const WCHAR *filesystem;
    UINT64       freespace;
    int          indexingenabled;
    const WCHAR *label;
    UINT32       maximumfilenamelength;
    const WCHAR *name;
    int          pagefilepresent;
    int          quotasenabled;
    int          quotasincomplete;
    int          quotasrebuilding;
    UINT32       serialnumber;
    int          supportsdiskquotas;
    int          supportsfilebasedcompression;
    const WCHAR *systemname;
    int          systemvolume;
#else
    const WCHAR *deviceid;
    const WCHAR *driveletter;
#endif
};

struct record_winsat
{
    FLOAT        cpuscore;
    FLOAT        d3dscore;
    FLOAT        diskscrore;
    FLOAT        graphicsscore;
    FLOAT        memoryscore;
    const WCHAR *timetaken;
    UINT32       winsatassessmentstate;
    FLOAT        winsprlevel;
};
#pragma pack(pop)

static const struct record_associator data_associator[] =
{
    { L"Win32_DiskDriveToDiskPartition", L"Win32_DiskPartition", L"Win32_DiskDrive" },
    { L"Win32_LogicalDiskToPartition", L"Win32_LogicalDisk", L"Win32_DiskPartition" },
};
static const struct record_param data_param[] =
{
    { L"__SystemSecurity", L"GetSD", -1, L"ReturnValue", CIM_UINT32 },
    { L"__SystemSecurity", L"GetSD", -1, L"SD", CIM_UINT8|CIM_FLAG_ARRAY },
    { L"__SystemSecurity", L"SetSD", 1, L"SD", CIM_UINT8|CIM_FLAG_ARRAY },
    { L"__SystemSecurity", L"SetSD", -1, L"ReturnValue", CIM_UINT32 },
#ifdef __LIBERNT__
    { L"StdRegProv", L"CreateKey", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"CreateKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"CreateKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"DeleteKey", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"DeleteKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"DeleteKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"EnumKey", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"EnumKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"EnumKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"EnumKey", -1, L"sNames", CIM_STRING|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"EnumValues", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
#else
    { L"StdRegProv", L"CreateKey", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
    { L"StdRegProv", L"CreateKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"CreateKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"DeleteKey", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
    { L"StdRegProv", L"DeleteKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"DeleteKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"EnumKey", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
    { L"StdRegProv", L"EnumKey", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"EnumKey", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"EnumKey", -1, L"sNames", CIM_STRING|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"EnumValues", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
#endif
    { L"StdRegProv", L"EnumValues", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"EnumValues", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"EnumValues", -1, L"sNames", CIM_STRING|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"EnumValues", -1, L"Types", CIM_SINT32|CIM_FLAG_ARRAY },
#ifdef __LIBERNT__
    { L"StdRegProv", L"GetBinaryValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
#else
    { L"StdRegProv", L"GetBinaryValue", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
#endif
    { L"StdRegProv", L"GetBinaryValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetBinaryValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetBinaryValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetBinaryValue", -1, L"uValue", CIM_UINT8|CIM_FLAG_ARRAY },
#ifdef __LIBERNT__
    { L"StdRegProv", L"GetStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
#else
    { L"StdRegProv", L"GetStringValue", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
#endif
    { L"StdRegProv", L"GetStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetStringValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetStringValue", -1, L"sValue", CIM_STRING },
#ifdef __LIBERNT__
    { L"StdRegProv", L"SetStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
#else
    { L"StdRegProv", L"SetStringValue", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
#endif
    { L"StdRegProv", L"SetStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetStringValue", 1, L"sValue", CIM_STRING },
    { L"StdRegProv", L"SetStringValue", -1, L"ReturnValue", CIM_UINT32 },
#ifdef __LIBERNT__
    { L"StdRegProv", L"SetDWORDValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
#else
    { L"StdRegProv", L"SetDWORDValue", 1, L"hDefKey", CIM_SINT32, 0x80000002 },
#endif
    { L"StdRegProv", L"SetDWORDValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetDWORDValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetDWORDValue", 1, L"uValue", CIM_UINT32 },
    { L"StdRegProv", L"SetDWORDValue", -1, L"ReturnValue", CIM_UINT32 },
#ifdef __LIBERNT__
    { L"StdRegProv", L"DeleteValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"DeleteValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"DeleteValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"DeleteValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetDWORDValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"GetDWORDValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetDWORDValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetDWORDValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetDWORDValue", -1, L"uValue", CIM_UINT32 },
    { L"StdRegProv", L"GetQWORDValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"GetQWORDValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetQWORDValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetQWORDValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetQWORDValue", -1, L"uValue", CIM_UINT64 },
    { L"StdRegProv", L"GetMultiStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"GetMultiStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetMultiStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetMultiStringValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetMultiStringValue", -1, L"sValue", CIM_STRING|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"GetExpandedStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"GetExpandedStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"GetExpandedStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"GetExpandedStringValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"GetExpandedStringValue", -1, L"sValue", CIM_STRING },
    { L"StdRegProv", L"SetQWORDValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"SetQWORDValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetQWORDValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetQWORDValue", 1, L"uValue", CIM_UINT64 },
    { L"StdRegProv", L"SetQWORDValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"SetMultiStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"SetMultiStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetMultiStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetMultiStringValue", 1, L"sValue", CIM_STRING|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"SetMultiStringValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"SetExpandedStringValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"SetExpandedStringValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetExpandedStringValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetExpandedStringValue", 1, L"sValue", CIM_STRING },
    { L"StdRegProv", L"SetExpandedStringValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"SetBinaryValue", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"SetBinaryValue", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"SetBinaryValue", 1, L"sValueName", CIM_STRING },
    { L"StdRegProv", L"SetBinaryValue", 1, L"uValue", CIM_UINT8|CIM_FLAG_ARRAY },
    { L"StdRegProv", L"SetBinaryValue", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"CheckAccess", 1, L"hDefKey", CIM_UINT32, 0x80000002 },
    { L"StdRegProv", L"CheckAccess", 1, L"sSubKeyName", CIM_STRING },
    { L"StdRegProv", L"CheckAccess", 1, L"uRequired", CIM_UINT32, KEY_QUERY_VALUE | KEY_SET_VALUE },
    { L"StdRegProv", L"CheckAccess", -1, L"ReturnValue", CIM_UINT32 },
    { L"StdRegProv", L"CheckAccess", -1, L"bGranted", CIM_BOOLEAN },
#endif
    { L"SystemRestore", L"Disable", 1, L"Drive", CIM_STRING },
    { L"SystemRestore", L"Disable", -1, L"ReturnValue", CIM_UINT32 },
    { L"SystemRestore", L"Enable", 1, L"Drive", CIM_STRING },
    { L"SystemRestore", L"Enable", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Process", L"Create", 1, L"CommandLine", CIM_STRING },
    { L"Win32_Process", L"Create", 1, L"CurrentDirectory", CIM_STRING },
#ifdef __LIBERNT__
    { L"Win32_Process", L"Create", 1, L"ProcessStartupInformation", CIM_OBJECT },
#endif
    { L"Win32_Process", L"Create", -1, L"ProcessId", CIM_UINT32 },
    { L"Win32_Process", L"Create", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Process", L"GetOwner", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Process", L"GetOwner", -1, L"User", CIM_STRING },
    { L"Win32_Process", L"GetOwner", -1, L"Domain", CIM_STRING },
#ifdef __LIBERNT__
    { L"Win32_Process", L"GetOwnerSid", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Process", L"GetOwnerSid", -1, L"Sid", CIM_STRING },
    { L"Win32_Process", L"Terminate", 1, L"Reason", CIM_UINT32 },
    { L"Win32_Process", L"Terminate", -1, L"ReturnValue", CIM_UINT32 },
#endif
    { L"Win32_Service", L"PauseService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Service", L"ResumeService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Service", L"StartService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_Service", L"StopService", -1, L"ReturnValue", CIM_UINT32 },
#ifdef __LIBERNT__
    { L"Win32_SystemDriver", L"PauseService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_SystemDriver", L"ResumeService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_SystemDriver", L"StartService", -1, L"ReturnValue", CIM_UINT32 },
    { L"Win32_SystemDriver", L"StopService", -1, L"ReturnValue", CIM_UINT32 },
#endif
};

#define FLAVOR_ID (WBEM_FLAVOR_FLAG_PROPAGATE_TO_INSTANCE | WBEM_FLAVOR_NOT_OVERRIDABLE |\
                   WBEM_FLAVOR_ORIGIN_PROPAGATED)

static const struct record_physicalmedia data_physicalmedia[] =
{
    { L"WINEHDISK", L"\\\\.\\PHYSICALDRIVE0" }
};

static const struct record_qualifier data_qualifier[] =
{
    { L"__WIN32_PROCESS_GETOWNER_OUT", L"User", CIM_SINT32, FLAVOR_ID, L"ID", 0 },
    { L"__WIN32_PROCESS_GETOWNER_OUT", L"Domain", CIM_SINT32, FLAVOR_ID, L"ID", 1 }
};

static const struct record_quickfixengineering data_quickfixengineering[] =
{
    { L"http://winehq.org", L"Update", L"KB2670838", L"", L"22/2/2022" },
    { L"http://winehq.org", L"Update", L"KB3140245", L"", L"22/2/2022" },
};

static const struct record_softwarelicensingproduct data_softwarelicensingproduct[] =
{
    { L"55c92734-d682-4d71-983e-d6ec3f16059f", 0, 1, L"BEEF0" },
};

static const struct record_stdregprov data_stdregprov[] =
{
    {
        reg_create_key,
        reg_enum_key,
        reg_enum_values,
        reg_get_binaryvalue,
        reg_get_stringvalue,
        reg_set_stringvalue,
        reg_set_dwordvalue,
        reg_delete_key,
#ifdef __LIBERNT__
        reg_delete_value,
        reg_get_dwordvalue,
        reg_get_qwordvalue,
        reg_get_multistringvalue,
        reg_get_expandedstringvalue,
        reg_set_qwordvalue,
        reg_set_multistringvalue,
        reg_set_expandedstringvalue,
        reg_set_binaryvalue,
        reg_check_access,
#endif
    }
};

static const struct record_sysrestore data_sysrestore[] =
{
    { NULL, NULL, 0, 0, 0, sysrestore_create, sysrestore_disable, sysrestore_enable, sysrestore_get_last_status,
      sysrestore_restore }
};

static UINT16 systemenclosure_chassistypes[] =
{
    1,
};
static const struct array systemenclosure_chassistypes_array =
{
    sizeof(*systemenclosure_chassistypes),
    ARRAY_SIZE(systemenclosure_chassistypes),
    &systemenclosure_chassistypes
};
static const struct record_systemsecurity data_systemsecurity[] =
{
    { security_get_sd, security_set_sd }
};
static const struct record_winsat data_winsat[] =
{
    { 8.0f, 8.0f, 8.0f, 8.0f, 8.0f, L"MostRecentAssessment", 1 /* Valid */, 8.0f },
};

/* check if row matches condition and update status */
static BOOL match_row( const struct table *table, UINT row, const struct expr *cond, enum fill_status *status )
{
    LONGLONG val;
    UINT type;
#ifdef __LIBERNT__
    HRESULT hr;
#endif

    if (!cond)
    {
        *status = FILL_STATUS_UNFILTERED;
        return TRUE;
    }
#ifdef __LIBERNT__
    if ((hr = eval_cond( table, row, cond, &val, &type )) != S_OK)
    {
        *status = hr == WBEM_E_INVALID_QUERY ? FILL_STATUS_INVALID_QUERY : FILL_STATUS_FAILED;
#else
    if (eval_cond( table, row, cond, &val, &type ) != S_OK)
    {
        *status = FILL_STATUS_FAILED;
#endif
        return FALSE;
    }
    *status = FILL_STATUS_FILTERED;
    return val != 0;
}

static BOOL resize_table( struct table *table, UINT row_count, UINT row_size )
{
    if (!table->num_rows_allocated)
    {
        if (!(table->data = calloc( row_count, row_size ))) return FALSE;
        table->num_rows_allocated = row_count;
        return TRUE;
    }
    if (row_count > table->num_rows_allocated)
    {
        BYTE *data;
        UINT count = max( row_count, table->num_rows_allocated * 2 );
        if (!(data = realloc( table->data, count * row_size ))) return FALSE;
        memset( data + table->num_rows_allocated * row_size, 0, (count - table->num_rows_allocated) * row_size );
        table->data = data;
        table->num_rows_allocated = count;
    }
    return TRUE;
}

#pragma pack(push,1)
struct smbios_prologue
{
    BYTE  calling_method;
    BYTE  major_version;
    BYTE  minor_version;
    BYTE  revision;
    DWORD length;
};

enum smbios_type
{
    SMBIOS_TYPE_BIOS = 0,
    SMBIOS_TYPE_SYSTEM = 1,
    SMBIOS_TYPE_BASEBOARD = 2,
    SMBIOS_TYPE_CHASSIS = 3,
    SMBIOS_TYPE_PROCESSOR = 4,
    SMBIOS_TYPE_MEMARRAY = 16,
    SMBIOS_TYPE_MEMDEVICE = 17,
    SMBIOS_TYPE_BOOTINFO = 32,
    SMBIOS_TYPE_END = 127
};

struct smbios_header
{
    BYTE type;
    BYTE length;
    WORD handle;
};

struct smbios_baseboard
{
    struct smbios_header hdr;
    BYTE                 vendor;
    BYTE                 product;
    BYTE                 version;
    BYTE                 serial;
};

struct smbios_bios
{
    struct smbios_header hdr;
    BYTE                 vendor;
    BYTE                 version;
    WORD                 start;
    BYTE                 date;
    BYTE                 size;
    UINT64               characteristics;
    BYTE                 characteristics_ext[2];
    BYTE                 system_bios_major_release;
    BYTE                 system_bios_minor_release;
    BYTE                 ec_firmware_major_release;
    BYTE                 ec_firmware_minor_release;
};

struct smbios_chassis
{
    struct smbios_header hdr;
    BYTE                 vendor;
    BYTE                 type;
    BYTE                 version;
    BYTE                 serial;
    BYTE                 asset_tag;
};

struct smbios_system
{
    struct smbios_header hdr;
    BYTE                 vendor;
    BYTE                 product;
    BYTE                 version;
    BYTE                 serial;
    BYTE                 uuid[16];
    BYTE                 wakeup_type;
    BYTE                 sku;
    BYTE                 family;
};

struct smbios_memarray
{
    struct smbios_header hdr;
    BYTE                 location;
    BYTE                 use;
    BYTE                 error_correction;
#ifdef __LIBERNT__
    DWORD                maximum_capacity;
    WORD                 error_handle;
    WORD                 device_count;
    UINT64               extended_maximum_capacity;
#endif
};

struct smbios_processor
{
    struct smbios_header hdr;
    BYTE                 socket;
    BYTE                 type;
    BYTE                 family;
    BYTE                 vendor;
    ULONGLONG            id;
    BYTE                 version;
    BYTE                 voltage;
    WORD                 clock;
    WORD                 max_speed;
    WORD                 cur_speed;
    BYTE                 status;
    BYTE                 upgrade;
    WORD                 l1cache;
    WORD                 l2cache;
    WORD                 l3cache;
    BYTE                 serial;
    BYTE                 asset_tag;
    BYTE                 part_number;
    BYTE                 core_count;
    BYTE                 core_enabled;
    BYTE                 thread_count;
    WORD                 characteristics;
    WORD                 family2;
    WORD                 core_count2;
    WORD                 core_enabled2;
    WORD                 thread_count2;
};
struct smbios_memdevice
{
    struct smbios_header hdr;
    WORD                 array_handle;
    WORD                 error_handle;
    WORD                 total_width;
    WORD                 data_width;
    WORD                 size;
    BYTE                 form_factor;
    BYTE                 device_set;
    BYTE                 device_locator;
    BYTE                 bank_locator;
    BYTE                 memory_type;
    WORD                 type_detail;
    WORD                 speed;
    BYTE                 manufacturer;
    BYTE                 serial;
    BYTE                 asset_tag;
    BYTE                 part_number;
    BYTE                 attributes;
    DWORD                extended_size;
    WORD                 configured_speed;
    WORD                 min_voltage;
    WORD                 max_voltage;
    WORD                 configured_voltage;
};
#pragma pack(pop)

#define RSMB (('R' << 24) | ('S' << 16) | ('M' << 8) | 'B')

static const struct smbios_header *find_smbios_entry( enum smbios_type type, unsigned int index,
                                                      const char *buf, UINT len )
{
    const char *ptr, *start;
    const struct smbios_prologue *prologue;
    const struct smbios_header *hdr;

    if (len < sizeof(struct smbios_prologue)) return NULL;
    prologue = (const struct smbios_prologue *)buf;
    if (prologue->length > len - sizeof(*prologue) || prologue->length < sizeof(*hdr)) return NULL;

    start = (const char *)(prologue + 1);
    hdr = (const struct smbios_header *)start;

    for (;;)
    {
        if ((const char *)hdr - start >= prologue->length - sizeof(*hdr)) return NULL;

        if (!hdr->length)
        {
            WARN( "invalid entry\n" );
            return NULL;
        }

        if (hdr->type == type)
        {
            if ((const char *)hdr - start + hdr->length > prologue->length) return NULL;
            if (!index--) return hdr;
        }
        /* skip other entries and their strings */
        for (ptr = (const char *)hdr + hdr->length; ptr - buf < len && *ptr; ptr++)
        {
            for (; ptr - buf < len; ptr++) if (!*ptr) break;
        }
        if (ptr == (const char *)hdr + hdr->length) ptr++;
        hdr = (const struct smbios_header *)(ptr + 1);
    }
}

static WCHAR *get_smbios_string_by_id( BYTE id, const char *buf, UINT offset, UINT buflen )
{
    const char *ptr = buf + offset;
    UINT i = 0;

    if (!id || offset >= buflen) return NULL;
    for (ptr = buf + offset; ptr - buf < buflen && *ptr; ptr++)
    {
        if (++i == id) return heap_strdupAW( ptr );
        for (; ptr - buf < buflen; ptr++) if (!*ptr) break;
    }
    return NULL;
}

static WCHAR *get_smbios_string( enum smbios_type type, unsigned int index, size_t field_offset, const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    UINT offset;

    if (!(hdr = find_smbios_entry( type, index, buf, len ))) return NULL;

    if (field_offset + sizeof(BYTE) > hdr->length) return NULL;

    offset = (const char *)hdr - buf + hdr->length;
    return get_smbios_string_by_id( ((const BYTE *)hdr)[field_offset], buf, offset, len );
}

static WCHAR *get_reg_str( HKEY root, const WCHAR *path, const WCHAR *value )
{
    HKEY hkey = 0;
    DWORD size, type;
    WCHAR *ret = NULL;

    if (!RegOpenKeyExW( root, path, 0, KEY_READ, &hkey ) &&
        !RegQueryValueExW( hkey, value, NULL, &type, NULL, &size ) && type == REG_SZ &&
        (ret = malloc( size + sizeof(WCHAR) )))
    {
        size += sizeof(WCHAR);
        if (RegQueryValueExW( hkey, value, NULL, NULL, (BYTE *)ret, &size ))
        {
            free( ret );
            ret = NULL;
        }
    }
    if (hkey) RegCloseKey( hkey );
    return ret;
}

static WCHAR *get_baseboard_manufacturer( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BASEBOARD, 0, offsetof(struct smbios_baseboard, vendor), buf, len );
    if (!ret) return wcsdup( L"Intel Corporation" );
    return ret;
}

static WCHAR *get_baseboard_product( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BASEBOARD, 0, offsetof(struct smbios_baseboard, product), buf, len );
    if (!ret) return wcsdup( L"Base Board" );
    return ret;
}

static WCHAR *get_baseboard_serialnumber( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BASEBOARD, 0, offsetof(struct smbios_baseboard, serial), buf, len );
    if (!ret) return wcsdup( L"None" );
    return ret;
}

static WCHAR *get_baseboard_version( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BASEBOARD, 0, offsetof(struct smbios_baseboard, version), buf, len );
    if (!ret) return wcsdup( L"1.0" );
    return ret;
}

static enum fill_status fill_baseboard( struct table *table, const struct expr *cond )
{
    struct record_baseboard *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    char *buf;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_baseboard *)table->data;
    rec->manufacturer = get_baseboard_manufacturer( buf, len );
    rec->model        = L"Base Board";
    rec->name         = L"Base Board";
    rec->product      = get_baseboard_product( buf, len );
    rec->serialnumber = get_baseboard_serialnumber( buf, len );
    rec->tag          = L"Base Board";
    rec->version      = get_baseboard_version( buf, len );
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static UINT16 get_bios_smbiosmajorversion( const char *buf, UINT len )
{
    const struct smbios_prologue *prologue = (const struct smbios_prologue *)buf;
    if (len < sizeof(*prologue)) return 2;
    return prologue->major_version;
}

static UINT16 get_bios_smbiosminorversion( const char *buf, UINT len )
{
    const struct smbios_prologue *prologue = (const struct smbios_prologue *)buf;
    if (len < sizeof(*prologue)) return 0;
    return prologue->minor_version;
}
static WCHAR *get_bios_manufacturer( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BIOS, 0, offsetof(struct smbios_bios, vendor), buf, len );
    if (!ret) return wcsdup( L"The Wine Project" );
    return ret;
}

static WCHAR *convert_bios_date( const WCHAR *str )
{
    static const WCHAR fmtW[] = L"%04u%02u%02u000000.000000+000";
    UINT year, month, day, len = lstrlenW( str );
    const WCHAR *p = str, *q;
    WCHAR *ret;

    while (len && iswspace( *p )) { p++; len--; }
    while (len && iswspace( p[len - 1] )) { len--; }

    q = p;
    while (len && is_digit( *q )) { q++; len--; };
    if (q - p != 2 || !len || *q != '/') return NULL;
    month = (p[0] - '0') * 10 + p[1] - '0';

    p = ++q; len--;
    while (len && is_digit( *q )) { q++; len--; };
    if (q - p != 2 || !len || *q != '/') return NULL;
    day = (p[0] - '0') * 10 + p[1] - '0';

    p = ++q; len--;
    while (len && is_digit( *q )) { q++; len--; };
    if (q - p == 4) year = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0';
    else if (q - p == 2) year = 1900 + (p[0] - '0') * 10 + p[1] - '0';
    else return NULL;

    if (!(ret = malloc( sizeof(fmtW) ))) return NULL;
    swprintf( ret, ARRAY_SIZE(fmtW), fmtW, year, month, day );
    return ret;
}

static WCHAR *get_bios_releasedate( const char *buf, UINT len )
{
    WCHAR *ret, *date = get_smbios_string( SMBIOS_TYPE_BIOS, 0, offsetof(struct smbios_bios, date), buf, len );
    if (!date || !(ret = convert_bios_date( date ))) ret = wcsdup( L"20120608000000.000000+000" );
    free( date );
    return ret;
}

static WCHAR *get_bios_smbiosbiosversion( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_BIOS, 0, offsetof(struct smbios_bios, version), buf, len );
    if (!ret) return wcsdup( L"Wine" );
    return ret;
}

static BYTE get_bios_ec_firmware_major_release( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_bios *bios;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_BIOS, 0, buf, len ))) return 0xFF;

    bios = (const struct smbios_bios *)hdr;
    if (bios->hdr.length >= 0x18) return bios->ec_firmware_major_release;
    else return 0xFF;
}

static BYTE get_bios_ec_firmware_minor_release( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_bios *bios;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_BIOS, 0, buf, len ))) return 0xFF;

    bios = (const struct smbios_bios *)hdr;
    if (bios->hdr.length >= 0x18) return bios->ec_firmware_minor_release;
    else return 0xFF;
}

static BYTE get_bios_system_bios_major_release( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_bios *bios;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_BIOS, 0, buf, len ))) return 0xFF;

    bios = (const struct smbios_bios *)hdr;
    if (bios->hdr.length >= 0x18) return bios->system_bios_major_release;
    else return 0xFF;
}

static BYTE get_bios_system_bios_minor_release( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_bios *bios;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_BIOS, 0, buf, len ))) return 0xFF;

    bios = (const struct smbios_bios *)hdr;
    if (bios->hdr.length >= 0x18) return bios->system_bios_minor_release;
    else return 0xFF;
}

static struct array *get_bios_registry_versions( void )
{
    const WCHAR *key = L"HARDWARE\\DESCRIPTION\\System";
    const DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_MULTI_SZ;
    struct array *versions = NULL;
    WCHAR *buffer, *str, **values;
    DWORD type, size = 0;
    UINT i, count = 0;

    if (RegGetValueW( HKEY_LOCAL_MACHINE, key, L"SystemBiosVersion", flags, NULL, NULL, &size ) ||
        size < sizeof(WCHAR) || !(buffer = malloc( size ))) return NULL;

    if (RegGetValueW( HKEY_LOCAL_MACHINE, key, L"SystemBiosVersion", flags, &type, buffer, &size ))
        goto done;

    for (str = buffer; *str; str += wcslen( str ) + 1)
    {
        ++count;
        if (type == REG_SZ) break;
    }
    if (!count || !(versions = malloc( sizeof(*versions) ))) goto done;
    if (!(values = calloc( count, sizeof(*values) )))
    {
        free( versions );
        versions = NULL;
        goto done;
    }
    versions->count = count;
    versions->elem_size = sizeof(*values);
    versions->ptr = values;
    for (i = 0, str = buffer; i < count; ++i, str += wcslen( str ) + 1)
    {
        if (!(values[i] = wcsdup( str )))
        {
            destroy_array( versions, CIM_STRING );
            versions = NULL;
            break;
        }
    }

done:
    free( buffer );
    return versions;
}

static enum fill_status fill_bios( struct table *table, const struct expr *cond )
{
    struct record_bios *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    char *buf;
    const WCHAR *version;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_bios *)table->data;
    rec->biosversion            = get_bios_registry_versions();
    rec->description            = L"Default System BIOS";
    rec->ecmajorversion         = get_bios_ec_firmware_major_release( buf, len );
    rec->ecminorversion         = get_bios_ec_firmware_minor_release( buf, len );
    rec->manufacturer           = get_bios_manufacturer( buf, len );
    rec->name                   = L"Default System BIOS";
    rec->primarybios            = VARIANT_TRUE;
    rec->releasedate            = get_bios_releasedate( buf, len );
    rec->serialnumber           = L"Serial number";
    rec->smbiosbiosversion      = get_bios_smbiosbiosversion( buf, len );
    rec->smbiosmajorversion     = get_bios_smbiosmajorversion( buf, len );
    rec->smbiosminorversion     = get_bios_smbiosminorversion( buf, len );
    rec->smbiospresent          = find_smbios_entry( SMBIOS_TYPE_BIOS, 0, buf, len ) ? VARIANT_TRUE : VARIANT_FALSE;
    rec->status                 = L"OK";
#ifdef __LIBERNT__
    rec->softwareelementid      = rec->name;
    rec->softwareelementstate   = 3;
    rec->targetoperatingsystem  = 0;
#endif
    rec->systembiosmajorversion = get_bios_system_bios_major_release( buf, len );
    rec->systembiosminorversion = get_bios_system_bios_minor_release( buf, len );
    version = rec->biosversion ? ((WCHAR **)rec->biosversion->ptr)[0] : rec->smbiosbiosversion;
    rec->version                = wcsdup( version ? version : L"Default System BIOS" );
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

typedef struct
{
    BYTE    Used20CallingMethod;
    BYTE    MajorVersion;
    BYTE    MinorVersion;
    BYTE    Revision;
    DWORD   Length;
    BYTE    SMBIOSTableData[];
} RawSMBIOSData;

static struct array *get_rawbiosdata( char *buf, UINT len )
{
    struct array *ret;
    UINT8 *ptr;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( len )))
    {
        free( ret );
        return NULL;
    }
    memcpy( ptr, buf, len );
    ret->elem_size = sizeof(*ptr);
    ret->count     = len;
    ret->ptr       = ptr;
    return ret;
}

static enum fill_status fill_rawbiosdata( struct table *table, const struct expr *cond )
{
    struct record_rawsmbiostables *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    RawSMBIOSData *buf;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (len < sizeof(*buf) || !(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_rawsmbiostables *)table->data;
    rec->active = -1;
    rec->dmi_revision = buf->Revision;
    rec->instance_name = L"SMBiosData";
    rec->smbiosdata = get_rawbiosdata( (char *)buf + FIELD_OFFSET( RawSMBIOSData, SMBIOSTableData ), buf->Length );
    rec->size = rec->smbiosdata ? buf->Length : 0;
    rec->major_version = buf->MajorVersion;
    rec->minor_version = buf->MinorVersion;
    rec->used_20_calling_method = buf->Used20CallingMethod ? -1 : 0;

    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

#ifndef __LIBERNT__
static enum fill_status fill_cdromdrive( struct table *table, const struct expr *cond )
{
    WCHAR drive[3], root[] = L"A:\\";
    struct record_cdromdrive *rec;
    UINT i, row = 0, offset = 0;
    DWORD drives = GetLogicalDrives();
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (i = 0; i < 26; i++)
    {
        if (drives & (1 << i))
        {
            root[0] = 'A' + i;
            if (GetDriveTypeW( root ) != DRIVE_CDROM)
                continue;

            if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

            rec = (struct record_cdromdrive *)(table->data + offset);
            rec->device_id    = L"IDE\\CDROMWINE_CD-ROM_____________________________1.0_____\\5&3A2A5854&0&1.0.0";
            swprintf( drive, ARRAY_SIZE( drive ), L"%c:", 'A' + i );
            rec->drive        = wcsdup( drive );
            rec->mediatype    = L"CR-ROM";
            rec->name         = L"Wine CD_ROM ATA Device";
            rec->pnpdevice_id = L"IDE\\CDROMWINE_CD-ROM_____________________________1.0_____\\5&3A2A5854&0&1.0.0";
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

static UINT get_physical_processor_count( const char *buf, UINT len, UINT *num_logical )
{
    const struct smbios_header *hdr;
    const struct smbios_processor *proc;
    UINT thread_count = 0, package_count = 0;

    while ((hdr = find_smbios_entry( SMBIOS_TYPE_PROCESSOR, package_count, buf, len )))
    {
        proc = (const struct smbios_processor *)hdr;
#ifdef __LIBERNT__
        thread_count += (hdr->length >= sizeof(*proc)) ? proc->thread_count2 : proc->thread_count;
#else
        thread_count += proc->thread_count2;
#endif
        package_count++;
    }
#ifdef __LIBERNT__
    if (!package_count)
    {
        thread_count = NtCurrentTeb()->Peb->NumberOfProcessors;
        package_count = 1;
    }
#endif
    if (num_logical) *num_logical = thread_count;
    return package_count;
}

static UINT64 get_total_physical_memory(void)
{
    MEMORYSTATUSEX status;

    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx( &status )) return 1024 * 1024 * 1024;
    return status.ullTotalPhys;
}

static UINT64 get_available_physical_memory(void)
{
    MEMORYSTATUSEX status;

    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx( &status )) return 1024 * 1024 * 1024;
    return status.ullAvailPhys;
}

static UINT64 get_total_virtual_memory(void)
{
    MEMORYSTATUSEX status;

    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx( &status )) return 1024 * 1024 * 1024;
    return status.ullTotalPageFile;
}

static UINT64 get_available_virtual_memory(void)
{
    MEMORYSTATUSEX status;

    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx( &status )) return 1024 * 1024 * 1024;
    return status.ullAvailPageFile;
}

static WCHAR *get_computername(void)
{
    WCHAR *ret;
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;

    if (!(ret = malloc( size * sizeof(WCHAR) ))) return NULL;
    GetComputerNameW( ret, &size );
    return ret;
}

static const WCHAR *get_systemtype(void)
{
    SYSTEM_CPU_INFORMATION info;

    RtlGetNativeSystemInformation( SystemCpuInformation, &info, sizeof(info), NULL );
    switch (info.ProcessorArchitecture)
    {
    case PROCESSOR_ARCHITECTURE_ARM:   return L"ARM-based PC";
    case PROCESSOR_ARCHITECTURE_ARM64: return L"ARM64-based PC";
    case PROCESSOR_ARCHITECTURE_AMD64: return L"x64-based PC";
    default:                           return L"x86-based PC";
    }
}

static WCHAR *get_username(void)
{
    WCHAR *ret;
    DWORD compsize, usersize;
    DWORD size;

    compsize = 0;
    GetComputerNameW( NULL, &compsize );
    usersize = 0;
    GetUserNameW( NULL, &usersize );
    size = compsize + usersize; /* two null terminators account for the \ */
    if (!(ret = malloc( size * sizeof(WCHAR) ))) return NULL;
    GetComputerNameW( ret, &compsize );
    ret[compsize] = '\\';
    GetUserNameW( ret + compsize + 1, &usersize );
    return ret;
}

static WCHAR *get_compsysproduct_name( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, product), buf, len );
    if (!ret) return wcsdup( L"Wine" );
    return ret;
}

static WCHAR *get_compsysproduct_vendor( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, vendor), buf, len );
    if (!ret) return wcsdup( L"The Wine Project" );
    return ret;
}

static UINT16 get_compsys_pcsystemtype(void)
{
    const DWORD acpi = ('A' << 24) | ('C' << 16) | ('P' << 8) | 'I';
    const DWORD facp = ('P' << 24) | ('C' << 16) | ('A' << 8) | 'F';
    UINT16 ret = 0;
    UINT len;
    BYTE *buf;

    len = GetSystemFirmwareTable( acpi, facp, NULL, 0 );
    if (len <= 45 || !(buf = malloc( len ))) return 0;
    if (GetSystemFirmwareTable( acpi, facp, buf, len ) == len && buf[45] <= 8) ret = buf[45];
    free( buf );
    return ret;
}

static enum fill_status fill_compsys( struct table *table, const struct expr *cond )
{
    struct record_computersystem *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    char *buf;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_computersystem *)table->data;
    rec->description            = L"AT/AT COMPATIBLE";
    rec->domain                 = L"WORKGROUP";
#ifdef __LIBERNT__
    rec->partofdomain           = 0;
#endif
    rec->manufacturer           = get_compsysproduct_vendor( buf, len );
    rec->model                  = get_compsysproduct_name( buf, len );
    rec->name                   = get_computername();
    rec->num_processors         = get_physical_processor_count( buf, len, &rec->num_logical_processors );
    rec->pcsystemtype           = get_compsys_pcsystemtype();
    rec->systemfamily           = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, family), buf, len );
    rec->systemskunumber        = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, sku), buf, len );
    rec->systemtype             = get_systemtype();
    rec->total_physical_memory  = get_total_physical_memory();
    rec->username               = get_username();
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static WCHAR *get_compsysproduct_identifyingnumber( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, serial), buf, len );
    if (!ret) return wcsdup( L"0" );
    return ret;
}

static WCHAR *get_compsysproduct_uuid( const char *buf, UINT len )
{
    static const BYTE none[] = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    const struct smbios_header *hdr;
    const struct smbios_system *system;
    const BYTE *ptr;
    WCHAR *ret = NULL;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_SYSTEM, 0, buf, len )) || hdr->length < sizeof(*system)) goto done;
    system = (const struct smbios_system *)hdr;
    if (!memcmp( system->uuid, none, sizeof(none) ) || !(ret = malloc( 37 * sizeof(WCHAR) ))) goto done;

    ptr = system->uuid;
    swprintf( ret, 37, L"%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", ptr[0], ptr[1],
              ptr[2], ptr[3], ptr[4], ptr[5], ptr[6], ptr[7], ptr[8], ptr[9], ptr[10], ptr[11], ptr[12], ptr[13],
              ptr[14], ptr[15] );
done:
    if (!ret) ret = wcsdup( L"deaddead-dead-dead-dead-deaddeaddead" );
    return ret;
}

static WCHAR *get_compsysproduct_version( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_SYSTEM, 0, offsetof(struct smbios_system, version), buf, len );
    if (!ret) return wcsdup( L"1.0" );
    return ret;
}

static enum fill_status fill_compsysproduct( struct table *table, const struct expr *cond )
{
    struct record_computersystemproduct *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    char *buf;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_computersystemproduct *)table->data;
    rec->identifyingnumber = get_compsysproduct_identifyingnumber( buf, len );
    rec->name              = get_compsysproduct_name( buf, len );
    rec->uuid              = get_compsysproduct_uuid( buf, len );
    rec->vendor            = get_compsysproduct_vendor( buf, len );
    rec->version           = get_compsysproduct_version( buf, len );
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

struct dirstack
{
    WCHAR **dirs;
    UINT   *len_dirs;
    UINT    num_dirs;
    UINT    num_allocated;
};

static struct dirstack *alloc_dirstack( UINT size )
{
    struct dirstack *dirstack;

    if (!(dirstack = malloc( sizeof(*dirstack) ))) return NULL;
    if (!(dirstack->dirs = malloc( sizeof(WCHAR *) * size )))
    {
        free( dirstack );
        return NULL;
    }
    if (!(dirstack->len_dirs = malloc( sizeof(UINT) * size )))
    {
        free( dirstack->dirs );
        free( dirstack );
        return NULL;
    }
    dirstack->num_dirs = 0;
    dirstack->num_allocated = size;
    return dirstack;
}

static void clear_dirstack( struct dirstack *dirstack )
{
    UINT i;
    for (i = 0; i < dirstack->num_dirs; i++) free( dirstack->dirs[i] );
    dirstack->num_dirs = 0;
}

static void free_dirstack( struct dirstack *dirstack )
{
    clear_dirstack( dirstack );
    free( dirstack->dirs );
    free( dirstack->len_dirs );
    free( dirstack );
}

static BOOL push_dir( struct dirstack *dirstack, WCHAR *dir, UINT len )
{
    UINT size, i = dirstack->num_dirs;

    if (!dir) return FALSE;

    if (i == dirstack->num_allocated)
    {
        WCHAR **tmp;
        UINT *len_tmp;

#ifdef __LIBERNT__
        if (dirstack->num_allocated > UINT_MAX / 2) return FALSE;
        size = dirstack->num_allocated ? dirstack->num_allocated * 2 : 2;
        if ((size_t)size > ~(size_t)0 / sizeof(WCHAR *) ||
            (size_t)size > ~(size_t)0 / sizeof(UINT)) return FALSE;
        if (!(tmp = realloc( dirstack->dirs, (size_t)size * sizeof(WCHAR *) ))) return FALSE;
#else
        size = dirstack->num_allocated * 2;
        if (!(tmp = realloc( dirstack->dirs, size * sizeof(WCHAR *) ))) return FALSE;
#endif
        dirstack->dirs = tmp;
#ifdef __LIBERNT__
        if (!(len_tmp = realloc( dirstack->len_dirs, (size_t)size * sizeof(UINT) ))) return FALSE;
#else
        if (!(len_tmp = realloc( dirstack->len_dirs, size * sizeof(UINT) ))) return FALSE;
#endif
        dirstack->len_dirs = len_tmp;
        dirstack->num_allocated = size;
    }
    dirstack->dirs[i] = dir;
    dirstack->len_dirs[i] = len;
    dirstack->num_dirs++;
    return TRUE;
}

static WCHAR *pop_dir( struct dirstack *dirstack, UINT *len )
{
    if (!dirstack->num_dirs)
    {
        *len = 0;
        return NULL;
    }
    dirstack->num_dirs--;
    *len = dirstack->len_dirs[dirstack->num_dirs];
    return dirstack->dirs[dirstack->num_dirs];
}

static const WCHAR *peek_dir( struct dirstack *dirstack )
{
    if (!dirstack->num_dirs) return NULL;
    return dirstack->dirs[dirstack->num_dirs - 1];
}

static WCHAR *build_glob( WCHAR drive, const WCHAR *path, UINT len )
{
    UINT i = 0;
    WCHAR *ret;

    if (!(ret = malloc( (len + 6) * sizeof(WCHAR) ))) return NULL;
    ret[i++] = drive;
    ret[i++] = ':';
    ret[i++] = '\\';
    if (path && len)
    {
        memcpy( ret + i, path, len * sizeof(WCHAR) );
        i += len;
        ret[i++] = '\\';
    }
    ret[i++] = '*';
    ret[i] = 0;
    return ret;
}

#ifdef __LIBERNT__
static WCHAR *build_name( WCHAR drive, const WCHAR *path )
{
    UINT len = lstrlenW( path );
    WCHAR *ret;

    if (!(ret = malloc( (len + 4) * sizeof(WCHAR) ))) return NULL;
    ret[0] = drive;
    ret[1] = ':';
    ret[2] = '\\';
    memcpy( ret + 3, path, (len + 1) * sizeof(WCHAR) );
    return ret;
}

static WCHAR *build_dirname( const WCHAR *path, UINT *ret_len )
{
    const WCHAR *p = path, *start;
    UINT len;
    WCHAR *ret;

    if (!iswalpha( p[0] ) || p[1] != ':' || p[2] != '\\' || !p[3]) return NULL;
    start = path + 3;
    len = lstrlenW( start );
    p = start + len - 1;
    if (*p == '\\') return NULL;

    while (p >= start && *p != '\\') { len--; p--; };
    while (p >= start && *p == '\\') { len--; p--; };

    if (!(ret = malloc( (len + 1) * sizeof(WCHAR) ))) return NULL;
    memcpy( ret, start, len * sizeof(WCHAR) );
    ret[len] = 0;
    *ret_len = len;
    return ret;
}
#else
static WCHAR *build_name( WCHAR drive, const WCHAR *path )
{
    UINT i = 0, len = 0;
    const WCHAR *p;
    WCHAR *ret;

    for (p = path; *p; p++)
    {
        if (*p == '\\') len += 2;
        else len++;
    };
    if (!(ret = malloc( (len + 5) * sizeof(WCHAR) ))) return NULL;
    ret[i++] = drive;
    ret[i++] = ':';
    ret[i++] = '\\';
    ret[i++] = '\\';
    for (p = path; *p; p++)
    {
        if (*p != '\\') ret[i++] = *p;
        else
        {
            ret[i++] = '\\';
            ret[i++] = '\\';
        }
    }
    ret[i] = 0;
    return ret;
}

static WCHAR *build_dirname( const WCHAR *path, UINT *ret_len )
{
    const WCHAR *p = path, *start;
    UINT len, i;
    WCHAR *ret;

    if (!iswalpha( p[0] ) || p[1] != ':' || p[2] != '\\' || p[3] != '\\' || !p[4]) return NULL;
    start = path + 4;
    len = lstrlenW( start );
    p = start + len - 1;
    if (*p == '\\') return NULL;

    while (p >= start && *p != '\\') { len--; p--; };
    while (p >= start && *p == '\\') { len--; p--; };

    if (!(ret = malloc( (len + 1) * sizeof(WCHAR) ))) return NULL;
    for (i = 0, p = start; p < start + len; p++)
    {
        if (p[0] == '\\' && p[1] == '\\')
        {
            ret[i++] = '\\';
            p++;
        }
        else ret[i++] = *p;
    }
    ret[i] = 0;
    *ret_len = i;
    return ret;
}
#endif

static BOOL seen_dir( struct dirstack *dirstack, const WCHAR *path )
{
    UINT i;
    for (i = 0; i < dirstack->num_dirs; i++) if (!wcscmp( dirstack->dirs[i], path )) return TRUE;
    return FALSE;
}

/* optimize queries of the form WHERE Name='...' [OR Name='...']* */
static UINT seed_dirs( struct dirstack *dirstack, const struct expr *cond, WCHAR root, UINT *count )
{
    const struct expr *left, *right;

    if (!cond || cond->type != EXPR_COMPLEX) return *count = 0;

    left = cond->u.expr.left;
    right = cond->u.expr.right;
    if (cond->u.expr.op == OP_EQ)
    {
        UINT len;
        WCHAR *path;
        const WCHAR *str = NULL;

        if (left->type == EXPR_PROPVAL && right->type == EXPR_SVAL &&
            !wcscmp( left->u.propval->name, L"Name" ) &&
            towupper( right->u.sval[0] ) == towupper( root ))
        {
            str = right->u.sval;
        }
        else if (left->type == EXPR_SVAL && right->type == EXPR_PROPVAL &&
                 !wcscmp( right->u.propval->name, L"Name" ) &&
                 towupper( left->u.sval[0] ) == towupper( root ))
        {
            str = left->u.sval;
        }
        if (str && (path = build_dirname( str, &len )))
        {
            if (seen_dir( dirstack, path ))
            {
                free( path );
                return ++*count;
            }
            else if (push_dir( dirstack, path, len )) return ++*count;
            free( path );
            return *count = 0;
        }
    }
    else if (cond->u.expr.op == OP_OR)
    {
        UINT left_count = 0, right_count = 0;

        if (!(seed_dirs( dirstack, left, root, &left_count ))) return *count = 0;
        if (!(seed_dirs( dirstack, right, root, &right_count ))) return *count = 0;
        return *count += left_count + right_count;
    }
    return *count = 0;
}

static WCHAR *append_path( const WCHAR *path, const WCHAR *segment, UINT *len )
{
    UINT len_path = 0, len_segment = lstrlenW( segment );
    WCHAR *ret;

    *len = 0;
    if (path) len_path = lstrlenW( path );
    if (!(ret = malloc( (len_path + len_segment + 2) * sizeof(WCHAR) ))) return NULL;
    if (path && len_path)
    {
        memcpy( ret, path, len_path * sizeof(WCHAR) );
        ret[len_path] = '\\';
        *len += len_path + 1;
    }
    memcpy( ret + *len, segment, len_segment * sizeof(WCHAR) );
    *len += len_segment;
    ret[*len] = 0;
    return ret;
}

static WCHAR *get_file_version( const WCHAR *filename )
{
    VS_FIXEDFILEINFO *info;
    UINT size;
    DWORD len = 4 * 5 + ARRAY_SIZE( L"%u.%u.%u.%u" );
    void *block;
    WCHAR *ret;

    if (!(ret = malloc( len * sizeof(WCHAR) ))) return NULL;
    if (!(size = GetFileVersionInfoSizeW( filename, NULL )) || !(block = malloc( size )))
    {
        free( ret );
        return NULL;
    }
    if (!GetFileVersionInfoW( filename, 0, size, block ) ||
        !VerQueryValueW( block, L"\\", (void **)&info, &size ))
    {
        free( block );
        free( ret );
        return NULL;
    }
    swprintf( ret, len, L"%u.%u.%u.%u", info->dwFileVersionMS >> 16, info->dwFileVersionMS & 0xffff,
                                        info->dwFileVersionLS >> 16, info->dwFileVersionLS & 0xffff );
    free( block );
    return ret;
}

static enum fill_status fill_datafile( struct table *table, const struct expr *cond )
{
    struct record_datafile *rec;
    UINT i, len, row = 0, offset = 0, num_expected_rows;
    WCHAR *glob = NULL, *path = NULL, *new_path, root[] = L"A:\\";
    DWORD drives = GetLogicalDrives();
    WIN32_FIND_DATAW data;
    HANDLE handle;
    struct dirstack *dirstack;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 8, sizeof(*rec) )) return FILL_STATUS_FAILED;

    dirstack = alloc_dirstack(2);
#ifdef __LIBERNT__
    if (!dirstack) return FILL_STATUS_FAILED;
#endif

    for (i = 0; i < 26; i++)
    {
        if (!(drives & (1 << i))) continue;

        root[0] = 'A' + i;
        if (GetDriveTypeW( root ) != DRIVE_FIXED) continue;

        num_expected_rows = 0;
        if (!seed_dirs( dirstack, cond, root[0], &num_expected_rows )) clear_dirstack( dirstack );

        for (;;)
        {
            free( glob );
            free( path );
            path = pop_dir( dirstack, &len );
            if (!(glob = build_glob( root[0], path, len )))
            {
                status = FILL_STATUS_FAILED;
                goto done;
            }
            if ((handle = FindFirstFileW( glob, &data )) != INVALID_HANDLE_VALUE)
            {
                do
                {
                    if (!resize_table( table, row + 1, sizeof(*rec) ))
                    {
                        status = FILL_STATUS_FAILED;
                        FindClose( handle );
                        goto done;
                    }
                    if (!wcscmp( data.cFileName, L"." ) || !wcscmp( data.cFileName, L".." )) continue;

                    if (!(new_path = append_path( path, data.cFileName, &len )))
                    {
                        status = FILL_STATUS_FAILED;
                        FindClose( handle );
                        goto done;
                    }

                    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    {
                        if (push_dir( dirstack, new_path, len )) continue;
                        free( new_path );
                        FindClose( handle );
                        status = FILL_STATUS_FAILED;
                        goto done;
                    }
                    rec = (struct record_datafile *)(table->data + offset);
                    rec->name    = build_name( root[0], new_path );
                    rec->version = get_file_version( rec->name );
                    free( new_path );
                    if (!match_row( table, row, cond, &status ))
                    {
                        free_row_values( table, row );
                        continue;
                    }
                    else if (num_expected_rows && row == num_expected_rows - 1)
                    {
                        row++;
                        FindClose( handle );
                        status = FILL_STATUS_FILTERED;
                        goto done;
                    }
                    offset += sizeof(*rec);
                    row++;
                }
                while (FindNextFileW( handle, &data ));
                FindClose( handle );
            }
            if (!peek_dir( dirstack )) break;
        }
    }

done:
    free_dirstack( dirstack );
    free( glob );
    free( path );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static UINT32 get_pixelsperxlogicalinch(void)
{
    HDC hdc = GetDC( NULL );
    UINT32 ret;

    if (!hdc) return 96;
    ret = GetDeviceCaps( hdc, LOGPIXELSX );
    ReleaseDC( NULL, hdc );
    return ret;
}

static enum fill_status fill_desktopmonitor( struct table *table, const struct expr *cond )
{
    struct record_desktopmonitor *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    rec = (struct record_desktopmonitor *)table->data;
#ifdef __LIBERNT__
    rec->device_id             = L"DesktopMonitor1";
#endif
    rec->name                  = L"Generic Non-PnP Monitor";
    rec->pixelsperxlogicalinch = get_pixelsperxlogicalinch();
    rec->status                = L"OK";

    if (match_row( table, row, cond, &status )) row++;

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static enum fill_status fill_directory( struct table *table, const struct expr *cond )
{
    struct record_directory *rec;
    UINT i, len, row = 0, offset = 0, num_expected_rows;
    WCHAR *glob = NULL, *path = NULL, *new_path, root[] = L"A:\\";
    DWORD drives = GetLogicalDrives();
    WIN32_FIND_DATAW data;
    HANDLE handle;
    struct dirstack *dirstack;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 4, sizeof(*rec) )) return FILL_STATUS_FAILED;

    dirstack = alloc_dirstack(2);
#ifdef __LIBERNT__
    if (!dirstack) return FILL_STATUS_FAILED;
#endif

    for (i = 0; i < 26; i++)
    {
        if (!(drives & (1 << i))) continue;

        root[0] = 'A' + i;
        if (GetDriveTypeW( root ) != DRIVE_FIXED) continue;

        num_expected_rows = 0;
        if (!seed_dirs( dirstack, cond, root[0], &num_expected_rows )) clear_dirstack( dirstack );

        for (;;)
        {
            free( glob );
            free( path );
            path = pop_dir( dirstack, &len );
            if (!(glob = build_glob( root[0], path, len )))
            {
                status = FILL_STATUS_FAILED;
                goto done;
            }
            if ((handle = FindFirstFileW( glob, &data )) != INVALID_HANDLE_VALUE)
            {
                do
                {
                    if (!resize_table( table, row + 1, sizeof(*rec) ))
                    {
                        FindClose( handle );
                        status = FILL_STATUS_FAILED;
                        goto done;
                    }
                    if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                        !wcscmp( data.cFileName, L"." ) || !wcscmp( data.cFileName, L".." ))
                        continue;

                    if (!(new_path = append_path( path, data.cFileName, &len )))
                    {
                        FindClose( handle );
                        status = FILL_STATUS_FAILED;
                        goto done;
                    }

                    if (!(push_dir( dirstack, new_path, len )))
                    {
                        free( new_path );
                        FindClose( handle );
                        status = FILL_STATUS_FAILED;
                        goto done;
                    }
                    rec = (struct record_directory *)(table->data + offset);
                    rec->accessmask = FILE_ALL_ACCESS;
                    rec->name       = build_name( root[0], new_path );
#ifndef __LIBERNT__
                    free( new_path );
#endif
                    if (!match_row( table, row, cond, &status ))
                    {
                        free_row_values( table, row );
                        continue;
                    }
                    else if (num_expected_rows && row == num_expected_rows - 1)
                    {
                        row++;
                        FindClose( handle );
                        status = FILL_STATUS_FILTERED;
                        goto done;
                    }
                    offset += sizeof(*rec);
                    row++;
                }
                while (FindNextFileW( handle, &data ));
                FindClose( handle );
            }
            if (!peek_dir( dirstack )) break;
        }
    }

done:
    free_dirstack( dirstack );
    free( glob );
    free( path );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static UINT64 get_freespace( const WCHAR *dir, UINT64 *disksize )
{
    WCHAR root[] = L"\\\\.\\A:";
    ULARGE_INTEGER free, total;
    DISK_GEOMETRY_EX info;
    HANDLE handle;
    DWORD bytes_returned;

    free.QuadPart = 512 * 1024 * 1024;
    if (!GetDiskFreeSpaceExW( dir, NULL, &total, &free ))
    {
        *disksize = 0;
        root[4] = dir[0];
        handle = CreateFileW( root, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, 0 );
        if (handle != INVALID_HANDLE_VALUE)
        {
            if (DeviceIoControl( handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &info, sizeof(info), &bytes_returned, NULL ))
                *disksize = info.DiskSize.QuadPart;
            CloseHandle( handle );
        }
    }
    else
    {
        *disksize = total.QuadPart;
    }
    return free.QuadPart;
}
#ifndef __LIBERNT__
static WCHAR *get_diskdrive_serialnumber( WCHAR letter )
{
    WCHAR *ret = NULL;
    STORAGE_DEVICE_DESCRIPTOR *desc;
    HANDLE handle = INVALID_HANDLE_VALUE;
    STORAGE_PROPERTY_QUERY query = {0};
    WCHAR drive[7];
    DWORD size;

    swprintf( drive, ARRAY_SIZE(drive), L"\\\\.\\%c:", letter );
    handle = CreateFileW( drive, 0, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, 0 );
    if (handle == INVALID_HANDLE_VALUE) goto done;

    query.PropertyId = StorageDeviceProperty;
    query.QueryType  = PropertyStandardQuery;

    size = sizeof(*desc) + 256;
    for (;;)
    {
        if (!(desc = malloc( size ))) break;
        if (DeviceIoControl( handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), desc, size, NULL, NULL ))
        {
            if (desc->SerialNumberOffset) ret = heap_strdupAW( (const char *)desc + desc->SerialNumberOffset );
            free( desc );
            break;
        }
        size = desc->Size;
        free( desc );
        if (GetLastError() != ERROR_MORE_DATA) break;
    }

done:
    if (handle != INVALID_HANDLE_VALUE) CloseHandle( handle );
    if (!ret) ret = wcsdup( L"WINEHDISK" );
    return ret;
}
#endif

#ifdef __LIBERNT__
static WCHAR *get_device_registry_string( HDEVINFO devices, SP_DEVINFO_DATA *device, DWORD property );
static WCHAR *get_device_instance_id( HDEVINFO devices, SP_DEVINFO_DATA *device );
static SP_DEVICE_INTERFACE_DETAIL_DATA_W *get_device_interface_detail(
    HDEVINFO devices, SP_DEVICE_INTERFACE_DATA *interface_data, SP_DEVINFO_DATA *device_data );

#define MAX_PHYSICAL_DISKS 64

struct physical_disk
{
    DWORD number;
    WCHAR *model;
    WCHAR *pnpdevice_id;
    WCHAR *serialnumber;
    STORAGE_BUS_TYPE bus;
    BOOLEAN removable;
    UINT64 size;
    UINT32 heads;
    UINT64 cylinders;
    UINT32 sectors_per_track;
    UINT32 bytes_per_sector;
};

static WCHAR *get_storage_descriptor_string( const STORAGE_DEVICE_DESCRIPTOR *desc, DWORD size, DWORD offset );

static const GUID disk_interface_guid =
    { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

static STORAGE_DEVICE_DESCRIPTOR *get_storage_device_descriptor( HANDLE handle, DWORD *size )
{
    STORAGE_PROPERTY_QUERY query = {0};
    STORAGE_DESCRIPTOR_HEADER header;
    STORAGE_DEVICE_DESCRIPTOR *desc;
    DWORD bytes;

    query.PropertyId = StorageDeviceProperty;
    query.QueryType  = PropertyStandardQuery;
    if (!DeviceIoControl( handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &header, sizeof(header), &bytes, NULL ) ||
        header.Size < sizeof(*desc))
        return NULL;
    if (!(desc = malloc( header.Size ))) return NULL;
    if (!DeviceIoControl( handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), desc, header.Size, &bytes, NULL ) ||
        bytes < sizeof(*desc))
    {
        free( desc );
        return NULL;
    }
    *size = bytes;
    return desc;
}

static const WCHAR *get_diskdrive_interfacetype( STORAGE_BUS_TYPE bus )
{
    switch (bus)
    {
    case BusTypeAta:
    case BusTypeSata:
        return L"IDE";
    case BusTypeUsb:
        return L"USB";
    case BusType1394:
        return L"1394";
    default:
        return L"SCSI";
    }
}

static const WCHAR *get_diskdrive_mediatype( const struct physical_disk *disk )
{
    if (disk->bus == BusTypeUsb || disk->bus == BusType1394) return L"External hard disk media";
    if (disk->removable) return L"Removable Media";
    return L"Fixed hard disk media";
}

static int __cdecl compare_physical_disks( const void *a, const void *b )
{
    const struct physical_disk *disk1 = a, *disk2 = b;

    if (disk1->number < disk2->number) return -1;
    return disk1->number > disk2->number;
}

static UINT get_physical_disks( struct physical_disk *disks, UINT capacity )
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    SP_DEVICE_INTERFACE_DATA iface;
    STORAGE_DEVICE_DESCRIPTOR *desc;
    STORAGE_DEVICE_NUMBER number;
    DISK_GEOMETRY_EX geometry;
    SP_DEVINFO_DATA device;
    struct physical_disk *disk;
    HDEVINFO devices;
    HANDLE handle;
    DWORD bytes, size;
    UINT count = 0, i;

    devices = SetupDiGetClassDevsW( &disk_interface_guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE );
    if (devices == INVALID_HANDLE_VALUE) return 0;

    iface.cbSize = sizeof(iface);
    for (i = 0; count < capacity && SetupDiEnumDeviceInterfaces( devices, NULL, &disk_interface_guid, i, &iface ); i++)
    {
        device.cbSize = sizeof(device);
        if (!(detail = get_device_interface_detail( devices, &iface, &device ))) continue;
        handle = CreateFileW( detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
        free( detail );
        if (handle == INVALID_HANDLE_VALUE) continue;

        if (!DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &bytes, NULL ))
        {
            CloseHandle( handle );
            continue;
        }

        disk = &disks[count];
        memset( disk, 0, sizeof(*disk) );
        disk->number = number.DeviceNumber;
        disk->bus = BusTypeUnknown;
        disk->model = get_device_registry_string( devices, &device, SPDRP_FRIENDLYNAME );
        disk->pnpdevice_id = get_device_instance_id( devices, &device );

        if ((desc = get_storage_device_descriptor( handle, &size )))
        {
            disk->bus = desc->BusType;
            disk->removable = desc->RemovableMedia;
            disk->serialnumber = get_storage_descriptor_string( desc, size, desc->SerialNumberOffset );
            if (!disk->model) disk->model = get_storage_descriptor_string( desc, size, desc->ProductIdOffset );
            free( desc );
        }
        if (!disk->model) disk->model = get_device_registry_string( devices, &device, SPDRP_DEVICEDESC );

        if (DeviceIoControl( handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &geometry, sizeof(geometry), &bytes, NULL ))
        {
            disk->size = geometry.DiskSize.QuadPart;
            disk->heads = geometry.Geometry.TracksPerCylinder;
            disk->cylinders = geometry.Geometry.Cylinders.QuadPart;
            disk->sectors_per_track = geometry.Geometry.SectorsPerTrack;
            disk->bytes_per_sector = geometry.Geometry.BytesPerSector;
        }
        CloseHandle( handle );
        count++;
    }
    SetupDiDestroyDeviceInfoList( devices );

    qsort( disks, count, sizeof(*disks), compare_physical_disks );
    return count;
}

#ifdef __LIBERNT__
static void free_physical_disks( struct physical_disk *disks, UINT count )
{
    UINT i;

    for (i = 0; i < count; i++)
    {
        free( disks[i].model );
        free( disks[i].pnpdevice_id );
        free( disks[i].serialnumber );
    }
    free( disks );
}
#endif

static void get_disk_partition_info( UINT disk, UINT32 *partitions, UINT32 *signature );

static enum fill_status fill_diskdrive( struct table *table, const struct expr *cond )
{
    static const WCHAR fmtW[] = L"\\\\.\\PHYSICALDRIVE%u";
    WCHAR device_id[ARRAY_SIZE( fmtW ) + 10];
    struct physical_disk *disks;
    struct record_diskdrive *rec;
    UINT i, count, row = 0, offset = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!(disks = calloc( MAX_PHYSICAL_DISKS, sizeof(*disks) ))) return FILL_STATUS_FAILED;
    count = get_physical_disks( disks, MAX_PHYSICAL_DISKS );

    if (!resize_table( table, count ? count : 1, sizeof(*rec) ))
    {
        for (i = 0; i < count; i++)
        {
            free( disks[i].model );
            free( disks[i].pnpdevice_id );
            free( disks[i].serialnumber );
        }
        free( disks );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_diskdrive *)(table->data + offset);
        swprintf( device_id, ARRAY_SIZE( device_id ), fmtW, disks[i].number );
        rec->bytespersector    = disks[i].bytes_per_sector;
        rec->caption           = disks[i].model ? wcsdup( disks[i].model ) : NULL;
        rec->device_id         = wcsdup( device_id );
        rec->description       = L"Disk drive";
        rec->index             = disks[i].number;
        rec->interfacetype     = get_diskdrive_interfacetype( disks[i].bus );
        rec->manufacturer      = L"(Standard disk drives)";
        rec->medialoaded       = -1;
        rec->mediatype         = get_diskdrive_mediatype( &disks[i] );
        rec->model             = disks[i].model;
        rec->name              = wcsdup( device_id );
        rec->pnpdevice_id      = disks[i].pnpdevice_id;
        rec->sectorspertrack   = disks[i].sectors_per_track;
        rec->serialnumber      = disks[i].serialnumber;
        get_disk_partition_info( disks[i].number, &rec->partitions, &rec->signature );
        rec->size              = disks[i].cylinders * disks[i].heads * disks[i].sectors_per_track *
                                 disks[i].bytes_per_sector;
        rec->status            = L"OK";
        rec->totalcylinders    = disks[i].cylinders;
        rec->total_heads       = disks[i].heads;
        rec->totalsectors      = disks[i].cylinders * disks[i].heads * disks[i].sectors_per_track;
        rec->totaltracks       = disks[i].cylinders * disks[i].heads;
        rec->trackspercylinder = disks[i].heads;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    free( disks );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
static const GUID cdrom_interface_guid =
    { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

static WCHAR get_cdrom_drive_letter( const STORAGE_DEVICE_NUMBER *number )
{
    WCHAR path[] = L"\\\\.\\A:", root[] = L"A:\\";
    STORAGE_DEVICE_NUMBER drive_number;
    DWORD drives = GetLogicalDrives(), bytes;
    HANDLE handle;
    BOOL match;
    UINT i;

    for (i = 0; i < 26; i++)
    {
        if (!(drives & (1 << i))) continue;
        root[0] = path[4] = 'A' + i;
        if (GetDriveTypeW( root ) != DRIVE_CDROM) continue;
        handle = CreateFileW( path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
        if (handle == INVALID_HANDLE_VALUE) continue;
        match = DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &drive_number,
                                 sizeof(drive_number), &bytes, NULL ) &&
                drive_number.DeviceType == number->DeviceType &&
                drive_number.DeviceNumber == number->DeviceNumber;
        CloseHandle( handle );
        if (match) return 'A' + i;
    }
    return 0;
}

static enum fill_status fill_cdromdrive( struct table *table, const struct expr *cond )
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    SP_DEVICE_INTERFACE_DATA iface;
    STORAGE_DEVICE_NUMBER number;
    SP_DEVINFO_DATA device;
    struct record_cdromdrive *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    WCHAR drive[3], root[] = L"A:\\", letter;
    UINT i, row = 0, offset = 0;
    HDEVINFO devices;
    HANDLE handle;
    DWORD bytes;
    BOOL ok;

    devices = SetupDiGetClassDevsW( &cdrom_interface_guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;

    iface.cbSize = sizeof(iface);
    for (i = 0; SetupDiEnumDeviceInterfaces( devices, NULL, &cdrom_interface_guid, i, &iface ); i++)
    {
        device.cbSize = sizeof(device);
        if (!(detail = get_device_interface_detail( devices, &iface, &device ))) continue;
        handle = CreateFileW( detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
        free( detail );
        if (handle == INVALID_HANDLE_VALUE) continue;
        ok = DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &bytes, NULL );
        CloseHandle( handle );
        if (!ok) continue;

        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            SetupDiDestroyDeviceInfoList( devices );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_cdromdrive *)(table->data + offset);
        rec->description  = get_device_registry_string( devices, &device, SPDRP_DEVICEDESC );
        if (!(rec->name = get_device_registry_string( devices, &device, SPDRP_FRIENDLYNAME )) && rec->description)
            rec->name = wcsdup( rec->description );
        rec->caption      = rec->name ? wcsdup( rec->name ) : NULL;
        rec->device_id    = get_device_instance_id( devices, &device );
        if (rec->device_id) wcsupr( (WCHAR *)rec->device_id );
        rec->pnpdevice_id = rec->device_id ? wcsdup( rec->device_id ) : NULL;
        rec->manufacturer = get_device_registry_string( devices, &device, SPDRP_MFG );
        rec->medialoaded  = 0;
        rec->mediatype    = L"UNKNOWN";
        rec->drive        = NULL;
        rec->id           = NULL;
        if ((letter = get_cdrom_drive_letter( &number )))
        {
            swprintf( drive, ARRAY_SIZE( drive ), L"%c:", letter );
            rec->drive = wcsdup( drive );
            rec->id    = wcsdup( drive );
            root[0] = letter;
            if (GetVolumeInformationW( root, NULL, 0, NULL, NULL, NULL, NULL, 0 ))
                rec->medialoaded = -1;
        }
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    SetupDiDestroyDeviceInfoList( devices );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#else
static enum fill_status fill_diskdrive( struct table *table, const struct expr *cond )
{
    static const WCHAR fmtW[] = L"\\\\\\\\.\\\\PHYSICALDRIVE%u";
    WCHAR device_id[ARRAY_SIZE( fmtW ) + 10], root[] = L"A:\\";
    struct record_diskdrive *rec;
    UINT i, row = 0, offset = 0, index = 0, type;
    UINT64 size = 1024 * 1024 * 1024;
    DWORD drives = GetLogicalDrives();
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 2, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (i = 0; i < 26; i++)
    {
        if (drives & (1 << i))
        {
            root[0] = 'A' + i;
            type = GetDriveTypeW( root );
            if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
                continue;

            if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

            rec = (struct record_diskdrive *)(table->data + offset);
            rec->caption       = L"Wine Disk Drive";
            swprintf( device_id, ARRAY_SIZE( device_id ), fmtW, index );
            rec->device_id     = wcsdup( device_id );
            rec->index         = index++;
            rec->interfacetype = L"IDE";
            rec->manufacturer  = L"(Standard disk drives)";
            rec->mediatype     = (type == DRIVE_FIXED) ? L"Fixed hard disk" : L"Removable media";
            rec->model         = L"Wine Disk Drive";
            rec->pnpdevice_id  = L"IDE\\Disk\\VEN_WINE";
            rec->serialnumber  = get_diskdrive_serialnumber( root[0] );
            rec->signature     = 0;
            get_freespace( root, &size );
            rec->size          = size;
            rec->total_heads   = 255;
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

struct association
{
    WCHAR *ref;
    WCHAR *ref2;
};

static void free_associations( struct association *assoc, UINT count )
{
    UINT i;
    if (!assoc) return;
    for (i = 0; i < count; i++)
    {
        free( assoc[i].ref );
        free( assoc[i].ref2 );
    }
    free( assoc );
}

static struct association *get_diskdrivetodiskpartition_pairs( UINT *count )
{
    struct association *ret = NULL;
    struct query *query, *query2 = NULL;
    VARIANT val;
    HRESULT hr;
    UINT i;

    if (!(query = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) return NULL;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2, L"SELECT * FROM Win32_DiskDrive",
                           &query->view, &query->mem )) != S_OK) goto done;
    if ((hr = execute_view( query->view )) != S_OK) goto done;

    if (!(query2 = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) return FALSE;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2, L"SELECT * FROM Win32_DiskPartition",
                           &query2->view, &query2->mem )) != S_OK) goto done;
    if ((hr = execute_view( query2->view )) != S_OK) goto done;

#ifdef __LIBERNT__
    {
        UINT j, pairs = 0;

        if (!(ret = calloc( query2->view->result_count ? query2->view->result_count : 1, sizeof(*ret) ))) goto done;

        for (i = 0; i < query2->view->result_count; i++)
        {
            VARIANT disk_index, drive_index;
            BOOL match = FALSE;

            if (get_propval( query2->view, i, L"DiskIndex", &disk_index, NULL, NULL ) != S_OK) continue;
            for (j = 0; j < query->view->result_count && !match; j++)
            {
                if (get_propval( query->view, j, L"Index", &drive_index, NULL, NULL ) != S_OK) continue;
                match = (V_I4( &drive_index ) == V_I4( &disk_index ));
                VariantClear( &drive_index );
                if (!match) continue;

                if ((hr = get_propval( query->view, j, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
                ret[pairs].ref = wcsdup( V_BSTR(&val) );
                VariantClear( &val );
                if ((hr = get_propval( query2->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
                ret[pairs].ref2 = wcsdup( V_BSTR(&val) );
                VariantClear( &val );
                if (!ret[pairs].ref || !ret[pairs].ref2) goto done;
                pairs++;
            }
            VariantClear( &disk_index );
        }

        *count = pairs;
    }
#else
    if (!(ret = calloc( query->view->result_count, sizeof(*ret) ))) goto done;

    for (i = 0; i < query->view->result_count; i++)
    {
        if ((hr = get_propval( query->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
        if (!(ret[i].ref = wcsdup( V_BSTR(&val) ))) goto done;
        VariantClear( &val );

        if ((hr = get_propval( query2->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
        if (!(ret[i].ref2 = wcsdup( V_BSTR(&val) ))) goto done;
        VariantClear( &val );
    }

    *count = query->view->result_count;
#endif

done:
    if (!ret) free_associations( ret, query->view->result_count );
    free_query( query );
    free_query( query2 );
    return ret;
}

static enum fill_status fill_diskdrivetodiskpartition( struct table *table, const struct expr *cond )
{
    struct record_diskdrivetodiskpartition *rec;
    UINT i, row = 0, offset = 0, count = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    struct association *assoc;

    if (!(assoc = get_diskdrivetodiskpartition_pairs( &count ))) return FILL_STATUS_FAILED;
    if (!count)
    {
        free_associations( assoc, count );
        return FILL_STATUS_UNFILTERED;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free_associations( assoc, count );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_diskdrivetodiskpartition *)(table->data + offset);
        rec->antecedent = assoc[i].ref;
        rec->dependent  = assoc[i].ref2;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    free( assoc );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static WCHAR *get_filesystem( const WCHAR *root )
{
    WCHAR buffer[MAX_PATH + 1];

    if (GetVolumeInformationW( root, NULL, 0, NULL, NULL, NULL, buffer, MAX_PATH + 1 ))
        return wcsdup( buffer );
    return wcsdup( L"NTFS" );
}

#ifdef __LIBERNT__
struct wbemprox_partition_info_ex
{
    DWORD         PartitionStyle;
    LARGE_INTEGER StartingOffset;
    LARGE_INTEGER PartitionLength;
    DWORD         PartitionNumber;
    BOOLEAN       RewritePartition;
    BOOLEAN       IsServicePartition;
    union
    {
        struct
        {
            BYTE    PartitionType;
            BOOLEAN BootIndicator;
            BOOLEAN RecognizedPartition;
            DWORD   HiddenSectors;
            GUID    PartitionId;
        } Mbr;
        struct
        {
            GUID    PartitionType;
            GUID    PartitionId;
            DWORD64 Attributes;
            WCHAR   Name[36];
        } Gpt;
    };
};

struct wbemprox_drive_layout_ex
{
    DWORD PartitionStyle;
    DWORD PartitionCount;
    union
    {
        struct
        {
            DWORD Signature;
            DWORD CheckSum;
        } Mbr;
        struct
        {
            GUID          DiskId;
            LARGE_INTEGER StartingUsableOffset;
            LARGE_INTEGER UsableLength;
            DWORD         MaxPartitionCount;
        } Gpt;
    };
    struct wbemprox_partition_info_ex PartitionEntry[1];
};

#define WBEMPROX_PARTITION_STYLE_MBR 0
#define WBEMPROX_PARTITION_STYLE_GPT 1

struct wmi_partition
{
    DWORD        number;
    UINT64       offset;
    UINT64       size;
    const WCHAR *type;
    BOOL         bootable;
    BOOL         primary;
};

static const GUID partition_system_guid =
    { 0xc12a7328, 0xf81f, 0x11d2, { 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b } };
static const GUID partition_msft_reserved_guid =
    { 0xe3c9e316, 0x0b5c, 0x4db8, { 0x81, 0x7d, 0xf9, 0x2d, 0xf0, 0x02, 0x15, 0xae } };
static const GUID partition_basic_data_guid =
    { 0xebd0a0a2, 0xb9e5, 0x4433, { 0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7 } };
static const GUID partition_ldm_metadata_guid =
    { 0x5808c8aa, 0x7e8f, 0x42e0, { 0x85, 0xd2, 0xe1, 0xe9, 0x04, 0x34, 0xcf, 0xb3 } };
static const GUID partition_ldm_data_guid =
    { 0xaf9b60a0, 0x1431, 0x4f62, { 0xbc, 0x68, 0x33, 0x11, 0x71, 0x4a, 0x69, 0xad } };

static const WCHAR *get_mbr_partition_type( BYTE type )
{
    switch (type)
    {
    case PARTITION_FAT_12:          return L"12-bit FAT";
    case PARTITION_XENIX_1:         return L"Xenix Type 1";
    case PARTITION_XENIX_2:         return L"Xenix Type 2";
    case PARTITION_FAT_16:          return L"16-bit FAT";
    case PARTITION_EXTENDED:        return L"Extended Partition";
    case PARTITION_HUGE:            return L"MS-DOS V4 Huge";
    case PARTITION_IFS:             return L"Installable File System";
    case PARTITION_PREP:            return L"PowerPC Reference Platform";
    case PARTITION_UNIX:            return L"UNIX";
    case PARTITION_XINT13:          return L"Win95 w/Extended Int 13";
    case PARTITION_XINT13_EXTENDED: return L"Extended w/Extended Int 13";
    case PARTITION_LDM:             return L"Logical Disk Manager";
    default:                        return L"Unknown";
    }
}

static struct wbemprox_drive_layout_ex *get_drive_layout( HANDLE handle )
{
    struct wbemprox_drive_layout_ex *layout;
    DWORD size = sizeof(*layout) + 16 * sizeof(struct wbemprox_partition_info_ex), bytes;

    for (;;)
    {
        if (!(layout = malloc( size ))) return NULL;
        if (DeviceIoControl( handle, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, layout, size, &bytes, NULL )) return layout;
        free( layout );
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size > 64 * 1024) return NULL;
        size *= 2;
    }
}

static UINT get_wmi_partitions( UINT disk, struct wmi_partition *parts, UINT capacity )
{
    struct wbemprox_drive_layout_ex *layout;
    LARGE_INTEGER length;
    WCHAR path[32];
    HANDLE handle;
    DWORD bytes, i, entries;
    UINT count = 0;

    swprintf( path, ARRAY_SIZE( path ), L"\\\\.\\PhysicalDrive%u", disk );
    handle = CreateFileW( path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
    if (handle == INVALID_HANDLE_VALUE) return 0;

    layout = get_drive_layout( handle );

    if (layout && layout->PartitionStyle == WBEMPROX_PARTITION_STYLE_GPT)
    {
        for (i = 0; i < layout->PartitionCount && count < capacity; i++)
        {
            struct wbemprox_partition_info_ex *entry = &layout->PartitionEntry[i];
            const GUID *type = &entry->Gpt.PartitionType;
            static const GUID null_guid;

            if (IsEqualGUID( type, &null_guid ) || IsEqualGUID( type, &partition_msft_reserved_guid )) continue;
            parts[count].number   = entry->PartitionNumber;
            parts[count].offset   = entry->StartingOffset.QuadPart;
            parts[count].size     = entry->PartitionLength.QuadPart;
            parts[count].bootable = IsEqualGUID( type, &partition_system_guid );
            parts[count].primary  = TRUE;
            if (IsEqualGUID( type, &partition_system_guid ))           parts[count].type = L"GPT: System";
            else if (IsEqualGUID( type, &partition_basic_data_guid ))  parts[count].type = L"GPT: Basic Data";
            else if (IsEqualGUID( type, &partition_ldm_metadata_guid )) parts[count].type = L"GPT: Logical Disk Manager Metadata";
            else if (IsEqualGUID( type, &partition_ldm_data_guid ))    parts[count].type = L"GPT: Logical Disk Manager Data";
            else
            {
                parts[count].type    = L"GPT: Unknown";
                parts[count].primary = FALSE;
            }
            count++;
        }
    }
    else if (layout && layout->PartitionStyle == WBEMPROX_PARTITION_STYLE_MBR)
    {
        entries = layout->PartitionCount < 4 ? layout->PartitionCount : 4;
        for (i = 0; i < entries && count < capacity; i++)
        {
            struct wbemprox_partition_info_ex *entry = &layout->PartitionEntry[i];

            if (entry->Mbr.PartitionType == PARTITION_ENTRY_UNUSED || !entry->PartitionLength.QuadPart) continue;
            parts[count].number = entry->PartitionNumber;
            parts[count].offset = entry->StartingOffset.QuadPart;
            parts[count].size   = entry->PartitionLength.QuadPart;
            if (!entry->StartingOffset.QuadPart)
            {
                parts[count].type     = L"Unknown";
                parts[count].bootable = TRUE;
                parts[count].primary  = TRUE;
            }
            else
            {
                parts[count].type     = get_mbr_partition_type( entry->Mbr.PartitionType );
                parts[count].bootable = entry->Mbr.BootIndicator;
                parts[count].primary  = entry->Mbr.PartitionType != PARTITION_EXTENDED &&
                                        entry->Mbr.PartitionType != PARTITION_XINT13_EXTENDED;
            }
            count++;
        }
    }
    else if (capacity && DeviceIoControl( handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &length, sizeof(length), &bytes, NULL ) &&
             length.QuadPart)
    {
        parts[0].number   = 0;
        parts[0].offset   = 0;
        parts[0].size     = length.QuadPart;
        parts[0].type     = L"Unknown";
        parts[0].bootable = TRUE;
        parts[0].primary  = TRUE;
        count = 1;
    }

    free( layout );
    CloseHandle( handle );
    return count;
}

static void get_disk_partition_info( UINT disk, UINT32 *partitions, UINT32 *signature )
{
    struct wbemprox_drive_layout_ex *layout;
    struct wmi_partition *parts;
    WCHAR path[32];
    HANDLE handle;

    *partitions = 0;
    *signature = WBEMPROX_NULL_UINT32;

    if ((parts = malloc( 128 * sizeof(*parts) )))
    {
        *partitions = get_wmi_partitions( disk, parts, 128 );
        free( parts );
    }

    swprintf( path, ARRAY_SIZE( path ), L"\\\\.\\PhysicalDrive%u", disk );
    handle = CreateFileW( path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
    if (handle == INVALID_HANDLE_VALUE) return;

    if ((layout = get_drive_layout( handle )))
    {
        if (layout->PartitionStyle == WBEMPROX_PARTITION_STYLE_MBR) *signature = layout->Mbr.Signature;
        free( layout );
    }
    CloseHandle( handle );
}

static BOOL get_volume_partition_id( WCHAR letter, WCHAR *buf, UINT len )
{
    struct wmi_partition parts[128];
    STORAGE_DEVICE_NUMBER number;
    WCHAR volume[] = L"\\\\.\\A:";
    HANDLE handle;
    DWORD bytes;
    UINT i, count;
    BOOL ret;

    volume[4] = letter;
    handle = CreateFileW( volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
    if (handle == INVALID_HANDLE_VALUE) return FALSE;
    ret = DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &bytes, NULL );
    CloseHandle( handle );
    if (!ret) return FALSE;

    count = get_wmi_partitions( number.DeviceNumber, parts, ARRAY_SIZE( parts ) );
    for (i = 0; i < count; i++)
    {
        if (parts[i].number != number.PartitionNumber) continue;
        swprintf( buf, len, L"Disk #%u, Partition #%u", number.DeviceNumber, i );
        return TRUE;
    }
    return FALSE;
}

static enum fill_status fill_diskpartition( struct table *table, const struct expr *cond )
{
    struct wmi_partition parts[128];
    struct physical_disk *disks;
    struct record_diskpartition *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    WCHAR device_id[32];
    UINT d, i, ndisks, count, row = 0, offset = 0;

    if (!(disks = calloc( MAX_PHYSICAL_DISKS, sizeof(*disks) ))) return FILL_STATUS_FAILED;
    ndisks = get_physical_disks( disks, MAX_PHYSICAL_DISKS );

    for (d = 0; d < ndisks; d++)
    {
        count = get_wmi_partitions( disks[d].number, parts, ARRAY_SIZE( parts ) );
        for (i = 0; i < count; i++)
        {
            if (!resize_table( table, row + 1, sizeof(*rec) ))
            {
                free_physical_disks( disks, ndisks );
                return FILL_STATUS_FAILED;
            }

            swprintf( device_id, ARRAY_SIZE( device_id ), L"Disk #%u, Partition #%u", disks[d].number, i );
            rec = (struct record_diskpartition *)(table->data + offset);
            rec->blocksize        = disks[d].bytes_per_sector;
            rec->bootable         = parts[i].bootable ? -1 : 0;
            rec->bootpartition    = parts[i].bootable ? -1 : 0;
            rec->device_id        = wcsdup( device_id );
            rec->caption          = wcsdup( device_id );
            rec->description      = wcsdup( parts[i].type );
            rec->diskindex        = disks[d].number;
            rec->index            = i;
            rec->name             = wcsdup( device_id );
            rec->pnpdevice_id     = wcsdup( device_id );
            rec->numberofblocks   = parts[i].size / disks[d].bytes_per_sector;
            rec->primarypartition = parts[i].primary ? -1 : 0;
            rec->size             = parts[i].size;
            rec->startingoffset   = parts[i].offset;
            rec->type             = wcsdup( parts[i].type );
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    free_physical_disks( disks, ndisks );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#else
static enum fill_status fill_diskpartition( struct table *table, const struct expr *cond )
{
    WCHAR device_id[32], root[] = L"A:\\";
    struct record_diskpartition *rec;
    UINT i, row = 0, offset = 0, type, index = 0;
    UINT64 size = 1024 * 1024 * 1024;
    DWORD drives = GetLogicalDrives();
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 4, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (i = 0; i < 26; i++)
    {
        if (drives & (1 << i))
        {
            root[0] = 'A' + i;
            type = GetDriveTypeW( root );
            if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
                continue;

            if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

            rec = (struct record_diskpartition *)(table->data + offset);
            rec->bootable       = (i == 2) ? -1 : 0;
            rec->bootpartition  = (i == 2) ? -1 : 0;
#ifdef __LIBERNT__
            {
                WCHAR volume[] = L"\\\\.\\A:";
                STORAGE_DEVICE_NUMBER number;
                HANDLE handle;
                DWORD bytes;
                UINT disk = index, partition = 0;

                volume[4] = root[0];
                handle = CreateFileW( volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
                if (handle != INVALID_HANDLE_VALUE)
                {
                    if (DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &bytes, NULL ))
                    {
                        disk = number.DeviceNumber;
                        partition = number.PartitionNumber ? number.PartitionNumber - 1 : 0;
                    }
                    CloseHandle( handle );
                }
                index++;
                swprintf( device_id, ARRAY_SIZE( device_id ), L"Disk #%u, Partition #%u", disk, partition );
                rec->device_id      = wcsdup( device_id );
                rec->diskindex      = disk;
            }
#else
            swprintf( device_id, ARRAY_SIZE( device_id ), L"Disk #%u, Partition #0", index );
            rec->device_id      = wcsdup( device_id );
            rec->diskindex      = index++;
#endif
            rec->pnpdevice_id   = wcsdup( device_id );
            get_freespace( root, &size );
            rec->size           = size;
            rec->type           = get_filesystem( root );
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

static UINT32 get_bitsperpixel( UINT *hres, UINT *vres )
{
    HDC hdc = GetDC( NULL );
    UINT32 ret;

    if (!hdc) return 32;
    ret = GetDeviceCaps( hdc, BITSPIXEL );
    *hres = GetDeviceCaps( hdc, HORZRES );
    *vres = GetDeviceCaps( hdc, VERTRES );
    ReleaseDC( NULL, hdc );
    return ret;
}

static enum fill_status fill_displaycontrollerconfig( struct table *table, const struct expr *cond )
{
    struct record_displaycontrollerconfig *rec;
    UINT row = 0, hres = 1024, vres = 768;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    rec = (struct record_displaycontrollerconfig *)table->data;
    rec->bitsperpixel         = get_bitsperpixel( &hres, &vres );
    rec->caption              = L"VideoController1";
    rec->horizontalresolution = hres;
    rec->name                 = L"VideoController1";
    rec->verticalresolution   = vres;
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static WCHAR *get_ip4_string( DWORD addr )
{
    DWORD len = sizeof("ddd.ddd.ddd.ddd");
    WCHAR *ret;

    if (!(ret = malloc( len * sizeof(WCHAR) ))) return NULL;
    swprintf( ret, len, L"%u.%u.%u.%u", (addr >> 24) & 0xff, (addr >> 16) & 0xff, (addr >> 8) & 0xff, addr & 0xff );
    return ret;
}

static enum fill_status fill_ip4routetable( struct table *table, const struct expr *cond )
{
    struct record_ip4routetable *rec;
    UINT i, row = 0, offset = 0;
    ULONG size = 0;
    MIB_IPFORWARDTABLE *forwards;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (GetIpForwardTable( NULL, &size, TRUE ) != ERROR_INSUFFICIENT_BUFFER) return FILL_STATUS_FAILED;
    if (!(forwards = malloc( size ))) return FILL_STATUS_FAILED;
    if (GetIpForwardTable( forwards, &size, TRUE ))
    {
        free( forwards );
        return FILL_STATUS_FAILED;
    }
    if (!resize_table( table, max(forwards->dwNumEntries, 1), sizeof(*rec) ))
    {
        free( forwards );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < forwards->dwNumEntries; i++)
    {
        rec = (struct record_ip4routetable *)(table->data + offset);

        rec->destination    = get_ip4_string( ntohl(forwards->table[i].dwForwardDest) );
        rec->interfaceindex = forwards->table[i].dwForwardIfIndex;
        rec->nexthop        = get_ip4_string( ntohl(forwards->table[i].dwForwardNextHop) );

        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;

    free( forwards );
    return status;
}

static enum fill_status fill_localtime( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SYSTEMTIME time;
    struct record_localtime *rec;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    GetLocalTime( &time );

    rec = (struct record_localtime *)table->data;
    rec->day          = time.wDay;
    rec->dayofweek    = time.wDayOfWeek;
    rec->hour         = time.wHour;
    rec->milliseconds = time.wMilliseconds;
    rec->minute       = time.wMinute;
    rec->month        = time.wMonth;
    rec->quarter      = (time.wMonth - 1) / 3 + 1;
    rec->second       = time.wSecond;
    rec->weekinmonth  = (time.wDay - 1) / 7 + 1;
    rec->year         = time.wYear;

    if (match_row( table, 0, cond, &status )) table->num_rows++;

    TRACE("created %u rows\n", table->num_rows);
    return status;
}

#ifdef __LIBERNT__
static WCHAR *get_timezone_display( const WCHAR *key_name )
{
    WCHAR path[MAX_PATH], system_dir[MAX_PATH], buf[256];
    DWORD size = sizeof(buf);
    HKEY key;

    if (!key_name[0]) return NULL;
    if (!GetSystemDirectoryW( system_dir, ARRAY_SIZE( system_dir ) )) system_dir[0] = 0;
    swprintf( path, ARRAY_SIZE( path ), L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\%s", key_name );
    if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key )) return NULL;
    if (RegLoadMUIStringW( key, L"MUI_Display", buf, sizeof(buf), &size, 0, system_dir[0] ? system_dir : NULL ))
    {
        size = sizeof(buf);
        if (RegGetValueW( key, NULL, L"Display", RRF_RT_REG_SZ, NULL, buf, &size )) buf[0] = 0;
    }
    RegCloseKey( key );
    return buf[0] ? wcsdup( buf ) : NULL;
}

static enum fill_status fill_timezone( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    DYNAMIC_TIME_ZONE_INFORMATION tzi;
    struct record_timezone *rec;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;
    if (GetDynamicTimeZoneInformation( &tzi ) == TIME_ZONE_ID_INVALID) return FILL_STATUS_FAILED;

    rec = (struct record_timezone *)table->data;
    rec->bias                = -tzi.Bias;
    rec->caption             = get_timezone_display( tzi.TimeZoneKeyName );
    rec->daylightbias        = tzi.DaylightBias;
    rec->daylightday         = tzi.DaylightDate.wDay;
    rec->daylightdayofweek   = tzi.DaylightDate.wDayOfWeek;
    rec->daylighthour        = tzi.DaylightDate.wHour;
    rec->daylightmillisecond = tzi.DaylightDate.wMilliseconds;
    rec->daylightminute      = tzi.DaylightDate.wMinute;
    rec->daylightmonth       = tzi.DaylightDate.wMonth;
    rec->daylightname        = wcsdup( tzi.DaylightName );
    rec->daylightsecond      = tzi.DaylightDate.wSecond;
    rec->daylightyear        = tzi.DaylightDate.wYear;
    rec->description         = rec->caption ? wcsdup( rec->caption ) : NULL;
    rec->settingid           = NULL;
    rec->standardbias        = tzi.StandardBias;
    rec->standardday         = tzi.StandardDate.wDay;
    rec->standarddayofweek   = tzi.StandardDate.wDayOfWeek;
    rec->standardhour        = tzi.StandardDate.wHour;
    rec->standardmillisecond = tzi.StandardDate.wMilliseconds;
    rec->standardminute      = tzi.StandardDate.wMinute;
    rec->standardmonth       = tzi.StandardDate.wMonth;
    rec->standardname        = wcsdup( tzi.StandardName );
    rec->standardsecond      = tzi.StandardDate.wSecond;
    rec->standardyear        = tzi.StandardDate.wYear;

    if (!match_row( table, 0, cond, &status )) free_row_values( table, 0 );
    else table->num_rows = 1;

    TRACE("created %u rows\n", table->num_rows);
    return status;
}

static WCHAR *get_environment_caption( const WCHAR *user, const WCHAR *name )
{
    size_t len = wcslen( user ) + wcslen( name ) + 2;
    WCHAR *ret;

    if (!(ret = malloc( len * sizeof(WCHAR) ))) return NULL;
    swprintf( ret, len, L"%s\\%s", user, name );
    return ret;
}

static BOOL add_environment_rows( struct table *table, HKEY key, const WCHAR *user, BOOL system,
                                  const struct expr *cond, enum fill_status *status, UINT *row, UINT *offset )
{
    struct record_environment *rec;
    WCHAR name[1024], *value;
    DWORD index, name_len, type, size;
    LONG ret;

    for (index = 0;; index++)
    {
        name_len = ARRAY_SIZE( name );
        size = 0;
        ret = RegEnumValueW( key, index, name, &name_len, NULL, &type, NULL, &size );
        if (ret == ERROR_NO_MORE_ITEMS) break;
        if (ret != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
        if (!(value = malloc( size + sizeof(WCHAR) ))) return FALSE;
        name_len = ARRAY_SIZE( name );
        if (RegEnumValueW( key, index, name, &name_len, NULL, &type, (BYTE *)value, &size ))
        {
            free( value );
            continue;
        }
        value[size / sizeof(WCHAR)] = 0;

        if (!resize_table( table, *row + 1, sizeof(*rec) ))
        {
            free( value );
            return FALSE;
        }
        rec = (struct record_environment *)(table->data + *offset);
        rec->caption        = get_environment_caption( user, name );
        rec->description    = get_environment_caption( user, name );
        rec->installdate    = NULL;
        rec->name           = wcsdup( name );
        rec->status         = L"OK";
        rec->systemvariable = system ? -1 : 0;
        rec->username       = wcsdup( user );
        rec->variablevalue  = value;
        if (!match_row( table, *row, cond, status ))
        {
            free_row_values( table, *row );
            continue;
        }
        *offset += sizeof(*rec);
        (*row)++;
    }
    return TRUE;
}

static enum fill_status fill_environment( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    WCHAR sid_string[256], path[300], account[MAX_PATH], domain[MAX_PATH], user[2 * MAX_PATH + 2];
    DWORD index, len, account_len, domain_len;
    UINT row = 0, offset = 0;
    SID_NAME_USE use;
    HKEY key, profiles;
    PSID sid;

    if (!resize_table( table, 1, sizeof(struct record_environment) )) return FILL_STATUS_FAILED;

    if (!RegOpenKeyExW( HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", 0,
                        KEY_READ, &key ))
    {
        if (!add_environment_rows( table, key, L"<SYSTEM>", TRUE, cond, &status, &row, &offset ))
        {
            RegCloseKey( key );
            table->num_rows = row;
            return FILL_STATUS_FAILED;
        }
        RegCloseKey( key );
    }

    if (!RegOpenKeyExW( HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList", 0,
                        KEY_READ, &profiles ))
    {
        for (index = 0;; index++)
        {
            len = ARRAY_SIZE( sid_string );
            if (RegEnumKeyExW( profiles, index, sid_string, &len, NULL, NULL, NULL, NULL )) break;

            swprintf( path, ARRAY_SIZE( path ), L"%s\\Environment", sid_string );
            if (RegOpenKeyExW( HKEY_USERS, path, 0, KEY_READ, &key )) continue;
            if (!ConvertStringSidToSidW( sid_string, &sid ))
            {
                RegCloseKey( key );
                continue;
            }
            account_len = ARRAY_SIZE( account );
            domain_len = ARRAY_SIZE( domain );
            if (!LookupAccountSidW( NULL, sid, account, &account_len, domain, &domain_len, &use ))
            {
                LocalFree( sid );
                RegCloseKey( key );
                continue;
            }
            LocalFree( sid );
            if (domain[0]) swprintf( user, ARRAY_SIZE( user ), L"%s\\%s", domain, account );
            else wcscpy( user, account );

            if (!add_environment_rows( table, key, user, FALSE, cond, &status, &row, &offset ))
            {
                RegCloseKey( key );
                RegCloseKey( profiles );
                table->num_rows = row;
                return FILL_STATUS_FAILED;
            }
            RegCloseKey( key );
        }
        RegCloseKey( profiles );
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static WCHAR *get_startup_name( const WCHAR *file )
{
    const WCHAR *ext = wcsrchr( file, '.' );
    size_t len = ext ? ext - file : wcslen( file );
    WCHAR *ret;

    if (!(ret = malloc( (len + 1) * sizeof(WCHAR) ))) return NULL;
    memcpy( ret, file, len * sizeof(WCHAR) );
    ret[len] = 0;
    return ret;
}

static WCHAR *get_startup_link_command( const WCHAR *folder, const WCHAR *file )
{
    WCHAR path[MAX_PATH], target[MAX_PATH], args[1024], *ret = NULL;
    IPersistFile *persist;
    IShellLinkW *link;
    HRESULT hr, init;
    size_t len;

    if (swprintf( path, ARRAY_SIZE( path ), L"%s\\%s", folder, file ) < 0) return NULL;
    init = CoInitialize( NULL );
    if (SUCCEEDED(CoCreateInstance( &CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link )))
    {
        if (SUCCEEDED(IShellLinkW_QueryInterface( link, &IID_IPersistFile, (void **)&persist )))
        {
            hr = IPersistFile_Load( persist, path, STGM_READ );
            IPersistFile_Release( persist );
            if (SUCCEEDED(hr) && IShellLinkW_GetPath( link, target, ARRAY_SIZE( target ), NULL, 0 ) == S_OK)
            {
                if (FAILED(IShellLinkW_GetArguments( link, args, ARRAY_SIZE( args ) ))) args[0] = 0;
                len = wcslen( target ) + wcslen( args ) + 2;
                if ((ret = malloc( len * sizeof(WCHAR) ))) swprintf( ret, len, L"%s %s", target, args );
            }
        }
        IShellLinkW_Release( link );
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return ret;
}

static BOOL add_startup_row( struct table *table, WCHAR *name, WCHAR *command, const WCHAR *location,
                             const WCHAR *user, const WCHAR *usersid, const struct expr *cond,
                             enum fill_status *status, UINT *row, UINT *offset )
{
    struct record_startupcommand *rec;

    if (!resize_table( table, *row + 1, sizeof(*rec) ))
    {
        free( name );
        free( command );
        return FALSE;
    }
    rec = (struct record_startupcommand *)(table->data + *offset);
    rec->caption     = name ? wcsdup( name ) : NULL;
    rec->command     = command;
    rec->description = name ? wcsdup( name ) : NULL;
    rec->location    = wcsdup( location );
    rec->name        = name;
    rec->settingid   = NULL;
    rec->user        = wcsdup( user );
    rec->usersid     = usersid ? wcsdup( usersid ) : NULL;
    if (!match_row( table, *row, cond, status ))
    {
        free_row_values( table, *row );
        return TRUE;
    }
    *offset += sizeof(*rec);
    (*row)++;
    return TRUE;
}

static BOOL add_startup_folder_rows( struct table *table, const WCHAR *folder, BOOL resolve_links,
                                     const WCHAR *location, const WCHAR *user, const WCHAR *usersid,
                                     const struct expr *cond, enum fill_status *status, UINT *row, UINT *offset )
{
    WIN32_FIND_DATAW data;
    WCHAR pattern[MAX_PATH], *command, *ext;
    HANDLE find;
    BOOL ret = TRUE;

    if (swprintf( pattern, ARRAY_SIZE( pattern ), L"%s\\*", folder ) < 0) return TRUE;
    if ((find = FindFirstFileW( pattern, &data )) == INVALID_HANDLE_VALUE) return TRUE;
    do
    {
        if (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) continue;
        ext = wcsrchr( data.cFileName, '.' );
        command = NULL;
        if (resolve_links && ext && !wcsicmp( ext, L".lnk" ))
            command = get_startup_link_command( folder, data.cFileName );
        if (!command) command = wcsdup( data.cFileName );
        if (!(ret = add_startup_row( table, get_startup_name( data.cFileName ), command, location, user, usersid,
                                     cond, status, row, offset ))) break;
    } while (FindNextFileW( find, &data ));
    FindClose( find );
    return ret;
}

static BOOL add_startup_run_rows( struct table *table, HKEY root, const WCHAR *path, const WCHAR *location,
                                  const WCHAR *user, const WCHAR *usersid, const struct expr *cond,
                                  enum fill_status *status, UINT *row, UINT *offset )
{
    WCHAR name[16384], *command;
    DWORD index, name_len, type, size;
    HKEY key;
    LONG ret;

    if (RegOpenKeyExW( root, path, 0, KEY_READ | KEY_WOW64_64KEY, &key )) return TRUE;
    for (index = 0;; index++)
    {
        name_len = ARRAY_SIZE( name );
        size = 0;
        ret = RegEnumValueW( key, index, name, &name_len, NULL, &type, NULL, &size );
        if (ret == ERROR_NO_MORE_ITEMS) break;
        if (ret != ERROR_SUCCESS) continue;
        if (type != REG_SZ && type != REG_EXPAND_SZ && type != REG_MULTI_SZ) size = 0;
        if (!(command = calloc( 1, size + sizeof(WCHAR) )))
        {
            RegCloseKey( key );
            return FALSE;
        }
        if (size)
        {
            name_len = ARRAY_SIZE( name );
            if (RegEnumValueW( key, index, name, &name_len, NULL, NULL, (BYTE *)command, &size )) command[0] = 0;
            else command[size / sizeof(WCHAR)] = 0;
        }
        if (!add_startup_row( table, wcsdup( name ), command, location, user, usersid, cond, status, row, offset ))
        {
            RegCloseKey( key );
            return FALSE;
        }
    }
    RegCloseKey( key );
    return TRUE;
}

static enum fill_status fill_startupcommand( struct table *table, const struct expr *cond )
{
    static const WCHAR run_key[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
    static const WCHAR shell_folders[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders";
    enum fill_status status = FILL_STATUS_UNFILTERED;
    WCHAR sid_string[256], path[512], location[520], account[MAX_PATH], domain[MAX_PATH], user[2 * MAX_PATH + 2];
    DWORD index, len, account_len, domain_len;
    UINT row = 0, offset = 0;
    SID_NAME_USE use;
    WCHAR *folder;
    HKEY profiles;
    BOOL ok = TRUE;
    PSID sid;

    if (!resize_table( table, 1, sizeof(struct record_startupcommand) )) return FILL_STATUS_FAILED;

    if (!RegOpenKeyExW( HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList", 0,
                        KEY_READ, &profiles ))
    {
        for (index = 0; ok; index++)
        {
            len = ARRAY_SIZE( sid_string );
            if (RegEnumKeyExW( profiles, index, sid_string, &len, NULL, NULL, NULL, NULL )) break;

            user[0] = 0;
            if (ConvertStringSidToSidW( sid_string, &sid ))
            {
                account_len = ARRAY_SIZE( account );
                domain_len = ARRAY_SIZE( domain );
                if (LookupAccountSidW( NULL, sid, account, &account_len, domain, &domain_len, &use ))
                {
                    if (domain[0]) swprintf( user, ARRAY_SIZE( user ), L"%s\\%s", domain, account );
                    else wcscpy( user, account );
                }
                LocalFree( sid );
            }

            swprintf( path, ARRAY_SIZE( path ), L"%s\\%s", sid_string, shell_folders );
            if ((folder = get_reg_str( HKEY_USERS, path, L"Startup" )))
            {
                ok = add_startup_folder_rows( table, folder, FALSE, L"Startup", user, sid_string, cond, &status,
                                              &row, &offset );
                free( folder );
                if (!ok) break;
            }

            swprintf( path, ARRAY_SIZE( path ), L"%s\\%s", sid_string, run_key );
            swprintf( location, ARRAY_SIZE( location ), L"HKU\\%s", path );
            ok = add_startup_run_rows( table, HKEY_USERS, path, location, user, sid_string, cond, &status, &row,
                                       &offset );
        }
        RegCloseKey( profiles );
    }

    if (ok)
    {
        swprintf( path, ARRAY_SIZE( path ), L".DEFAULT\\%s", run_key );
        swprintf( location, ARRAY_SIZE( location ), L"HKU\\%s", path );
        ok = add_startup_run_rows( table, HKEY_USERS, path, location, L".DEFAULT", NULL, cond, &status, &row,
                                   &offset );
    }
    if (ok && (folder = get_reg_str( HKEY_LOCAL_MACHINE, shell_folders, L"Common Startup" )))
    {
        ok = add_startup_folder_rows( table, folder, TRUE, L"Common Startup", L"Public", NULL, cond, &status, &row,
                                      &offset );
        free( folder );
    }
    if (ok)
    {
        swprintf( location, ARRAY_SIZE( location ), L"HKLM\\%s", run_key );
        ok = add_startup_run_rows( table, HKEY_LOCAL_MACHINE, run_key, location, L"Public", NULL, cond, &status,
                                   &row, &offset );
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return ok ? status : FILL_STATUS_FAILED;
}

static WCHAR *get_account_sid_string( const WCHAR *account )
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    WCHAR domain[MAX_PATH], *str, *ret;
    DWORD sid_size = sizeof(sid), domain_size = ARRAY_SIZE( domain );
    SID_NAME_USE use;

    if (!LookupAccountNameW( NULL, account, sid, &sid_size, domain, &domain_size, &use )) return NULL;
    if (!ConvertSidToStringSidW( sid, &str )) return NULL;
    ret = wcsdup( str );
    LocalFree( str );
    return ret;
}

static int __cdecl compare_user_record( const void *a, const void *b )
{
    return wcsicmp( ((const struct record_useraccount *)a)->name, ((const struct record_useraccount *)b)->name );
}

static enum fill_status fill_useraccount( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    struct record_useraccount *rec;
    USER_INFO_2 *users;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], caption[MAX_COMPUTERNAME_LENGTH + UNLEN + 2];
    DWORD size, read, total, resume = 0, i, flags;
    NET_API_STATUS ret;
    UINT row = 0, offset = 0;

    size = ARRAY_SIZE( computer );
    if (!GetComputerNameW( computer, &size )) return FILL_STATUS_FAILED;
    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    do
    {
        users = NULL;
        read = total = 0;
        ret = NetUserEnum( NULL, 2, FILTER_NORMAL_ACCOUNT, (BYTE **)&users, MAX_PREFERRED_LENGTH, &read, &total,
                           &resume );
        if (ret != NERR_Success && ret != ERROR_MORE_DATA)
        {
            if (users) NetApiBufferFree( users );
            break;
        }

        for (i = 0; i < read; i++)
        {
            if (!resize_table( table, row + 1, sizeof(*rec) ))
            {
                NetApiBufferFree( users );
                table->num_rows = row;
                return FILL_STATUS_FAILED;
            }

            flags = users[i].usri2_flags;
            swprintf( caption, ARRAY_SIZE( caption ), L"%s\\%s", computer, users[i].usri2_name );

            rec = (struct record_useraccount *)(table->data + offset);
            rec->accounttype        = flags & UF_ACCOUNT_TYPE_MASK;
            rec->caption            = wcsdup( caption );
            rec->description        = wcsdup( users[i].usri2_comment ? users[i].usri2_comment : L"" );
            rec->disabled           = (flags & UF_ACCOUNTDISABLE) ? -1 : 0;
            rec->domain             = wcsdup( computer );
            rec->fullname           = wcsdup( users[i].usri2_full_name ? users[i].usri2_full_name : L"" );
            rec->installdate        = NULL;
            rec->localaccount       = -1;
            rec->lockout            = (flags & UF_LOCKOUT) ? -1 : 0;
            rec->name               = wcsdup( users[i].usri2_name );
            rec->passwordchangeable = (flags & UF_PASSWD_CANT_CHANGE) ? 0 : -1;
            rec->passwordexpires    = (flags & UF_DONT_EXPIRE_PASSWD) ? 0 : -1;
            rec->passwordrequired   = (flags & UF_PASSWD_NOTREQD) ? 0 : -1;
            rec->sid                = get_account_sid_string( caption );
            rec->sidtype            = SidTypeUser;
            rec->status             = (flags & UF_ACCOUNTDISABLE) ? L"Degraded" : L"OK";
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
        NetApiBufferFree( users );
    }
    while (ret == ERROR_MORE_DATA);

    qsort( table->data, row, sizeof(*rec), compare_user_record );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

static WCHAR *get_volumename( const WCHAR *root )
{
    WCHAR buf[MAX_PATH + 1] = {0};
    GetVolumeInformationW( root, buf, ARRAY_SIZE( buf ), NULL, NULL, NULL, NULL, 0 );
    return wcsdup( buf );
}
static WCHAR *get_volumeserialnumber( const WCHAR *root )
{
    DWORD serial = 0;
    WCHAR buffer[9];

    GetVolumeInformationW( root, NULL, 0, &serial, NULL, NULL, NULL, 0 );
    swprintf( buffer, ARRAY_SIZE( buffer ), L"%08X", serial );
    return wcsdup( buffer );
}

static enum fill_status fill_logicaldisk( struct table *table, const struct expr *cond )
{
    WCHAR device_id[3], root[] = L"A:\\";
    struct record_logicaldisk *rec;
    UINT i, row = 0, offset = 0, type;
    UINT64 size = 1024 * 1024 * 1024;
    DWORD drives = GetLogicalDrives();
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 4, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (i = 0; i < 26; i++)
    {
        if (drives & (1 << i))
        {
            root[0] = 'A' + i;
            type = GetDriveTypeW( root );
            if (type != DRIVE_FIXED && type != DRIVE_CDROM && type != DRIVE_REMOVABLE)
                continue;

            if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

            rec = (struct record_logicaldisk *)(table->data + offset);
            swprintf( device_id, ARRAY_SIZE( device_id ), L"%c:", 'A' + i );
            rec->caption            = wcsdup( device_id );
            rec->device_id          = wcsdup( device_id );
            rec->drivetype          = type;
#ifdef __LIBERNT__
            if (type != DRIVE_FIXED &&
                !GetVolumeInformationW( root, NULL, 0, NULL, NULL, NULL, NULL, 0 ))
            {
                rec->filesystem         = NULL;
                rec->freespace          = ~0ull;
                rec->name               = wcsdup( device_id );
                rec->size               = ~0ull;
                rec->volumename         = NULL;
                rec->volumeserialnumber = NULL;
            }
            else
            {
                rec->filesystem         = get_filesystem( root );
                rec->freespace          = get_freespace( root, &size );
                rec->name               = wcsdup( device_id );
                rec->size               = size;
                rec->volumename         = get_volumename( root );
                rec->volumeserialnumber = get_volumeserialnumber( root );
            }
#else
            rec->filesystem         = get_filesystem( root );
            rec->freespace          = get_freespace( root, &size );
            rec->name               = wcsdup( device_id );
            rec->size               = size;
            rec->volumename         = get_volumename( root );
            rec->volumeserialnumber = get_volumeserialnumber( root );
#endif
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

#ifdef __LIBERNT__
static struct association *get_logicaldisktopartition_pairs( UINT *count )
{
    struct association *ret = NULL;
    struct query *query, *query2 = NULL;
    WCHAR partition_id[32];
    VARIANT val, id;
    HRESULT hr;
    UINT i, j, pairs = 0;

    if (!(query = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) return NULL;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2, L"SELECT * FROM Win32_DiskPartition",
                           &query->view, &query->mem )) != S_OK) goto done;
    if ((hr = execute_view( query->view )) != S_OK) goto done;

    if (!(query2 = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) goto done;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2,
                           L"SELECT * FROM Win32_LogicalDisk WHERE DriveType=2 OR DriveType=3", &query2->view,
                           &query2->mem )) != S_OK) goto done;
    if ((hr = execute_view( query2->view )) != S_OK) goto done;

    if (!(ret = calloc( query2->view->result_count ? query2->view->result_count : 1, sizeof(*ret) ))) goto done;

    for (i = 0; i < query2->view->result_count; i++)
    {
        if (get_propval( query2->view, i, L"DeviceID", &id, NULL, NULL ) != S_OK) continue;
        if (V_VT( &id ) != VT_BSTR || !V_BSTR( &id ) || !V_BSTR( &id )[0] ||
            !get_volume_partition_id( V_BSTR( &id )[0], partition_id, ARRAY_SIZE( partition_id ) ))
        {
            VariantClear( &id );
            continue;
        }
        VariantClear( &id );

        for (j = 0; j < query->view->result_count; j++)
        {
            BOOL match;

            if (get_propval( query->view, j, L"DeviceID", &id, NULL, NULL ) != S_OK) continue;
            match = V_VT( &id ) == VT_BSTR && V_BSTR( &id ) && !wcscmp( V_BSTR( &id ), partition_id );
            VariantClear( &id );
            if (!match) continue;

            if ((hr = get_propval( query->view, j, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
            ret[pairs].ref = wcsdup( V_BSTR(&val) );
            VariantClear( &val );
            if ((hr = get_propval( query2->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
            ret[pairs].ref2 = wcsdup( V_BSTR(&val) );
            VariantClear( &val );
            if (!ret[pairs].ref || !ret[pairs].ref2) goto done;
            pairs++;
            break;
        }
    }

    *count = pairs;
    free_query( query );
    free_query( query2 );
    return ret;

done:
    if (ret) free_associations( ret, query2 ? query2->view->result_count : 0 );
    free_query( query );
    free_query( query2 );
    return NULL;
}
#else
static struct association *get_logicaldisktopartition_pairs( UINT *count )
{
    struct association *ret = NULL;
    struct query *query, *query2 = NULL;
    VARIANT val;
    HRESULT hr;
    UINT i;

    if (!(query = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) return NULL;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2, L"SELECT * FROM Win32_DiskPartition",
                           &query->view, &query->mem )) != S_OK) goto done;
    if ((hr = execute_view( query->view )) != S_OK) goto done;

    if (!(query2 = create_query( WBEMPROX_NAMESPACE_CIMV2 ))) return FALSE;
    if ((hr = parse_query( WBEMPROX_NAMESPACE_CIMV2,
                           L"SELECT * FROM Win32_LogicalDisk WHERE DriveType=2 OR DriveType=3", &query2->view,
                           &query2->mem )) != S_OK) goto done;
    if ((hr = execute_view( query2->view )) != S_OK) goto done;

    if (!(ret = calloc( query->view->result_count, sizeof(*ret) ))) goto done;

    /* assume fixed and removable disks are enumerated in the same order as partitions */
    for (i = 0; i < query->view->result_count; i++)
    {
        if ((hr = get_propval( query->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
        if (!(ret[i].ref = wcsdup( V_BSTR(&val) ))) goto done;
        VariantClear( &val );

        if ((hr = get_propval( query2->view, i, L"__PATH", &val, NULL, NULL )) != S_OK) goto done;
        if (!(ret[i].ref2 = wcsdup( V_BSTR(&val) ))) goto done;
        VariantClear( &val );
    }

    *count = query->view->result_count;

done:
    if (!ret) free_associations( ret, query->view->result_count );
    free_query( query );
    free_query( query2 );
    return ret;
}
#endif

static enum fill_status fill_logicaldisktopartition( struct table *table, const struct expr *cond )
{
    struct record_logicaldisktopartition *rec;
    UINT i, row = 0, offset = 0, count = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    struct association *assoc;

    if (!(assoc = get_logicaldisktopartition_pairs( &count ))) return FILL_STATUS_FAILED;
    if (!count)
    {
        free_associations( assoc, count );
        return FILL_STATUS_UNFILTERED;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free_associations( assoc, count );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_logicaldisktopartition *)(table->data + offset);
        rec->antecedent = assoc[i].ref;
        rec->dependent  = assoc[i].ref2;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    free( assoc );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static UINT16 get_connection_status( IF_OPER_STATUS status )
{
    switch (status)
    {
    case IfOperStatusDown:
        return 0; /* Disconnected */
    case IfOperStatusUp:
        return 2; /* Connected */
    default:
        ERR("unhandled status %u\n", status);
        break;
    }
    return 0;
}
static WCHAR *get_mac_address( const BYTE *addr, DWORD len )
{
    WCHAR *ret;
    if (len != 6 || !(ret = malloc( 18 * sizeof(WCHAR) ))) return NULL;
#ifdef __LIBERNT__
    swprintf( ret, 18, L"%02X:%02X:%02X:%02X:%02X:%02X", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5] );
#else
    swprintf( ret, 18, L"%02x:%02x:%02x:%02x:%02x:%02x", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5] );
#endif
    return ret;
}
static const WCHAR *get_adaptertype( DWORD type, int *id, int *physical )
{
    switch (type)
    {
    case IF_TYPE_ETHERNET_CSMACD:
        *id = 0;
        *physical = -1;
        return L"Ethernet 802.3";

    case IF_TYPE_IEEE80211:
        *id = 9;
        *physical = -1;
        return L"Wireless";

    case IF_TYPE_IEEE1394:
        *id = 13;
        *physical = -1;
        return L"1394";

    case IF_TYPE_TUNNEL:
        *id = 15;
        *physical = 0;
        return L"Tunnel";

    default:
        *id = -1;
        *physical = 0;
        return NULL;
    }
}

#define GUID_SIZE 39
static WCHAR *guid_to_str( const GUID *ptr )
{
    WCHAR *ret;
    if (!(ret = malloc( GUID_SIZE * sizeof(WCHAR) ))) return NULL;
    swprintf( ret, GUID_SIZE, L"{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
              ptr->Data1, ptr->Data2, ptr->Data3, ptr->Data4[0], ptr->Data4[1], ptr->Data4[2],
              ptr->Data4[3], ptr->Data4[4], ptr->Data4[5], ptr->Data4[6], ptr->Data4[7] );
    return ret;
}

static WCHAR *get_networkadapter_guid( const IF_LUID *luid )
{
    GUID guid;
    if (ConvertInterfaceLuidToGuid( luid, &guid )) return NULL;
    return guid_to_str( &guid );
}

static IP_ADAPTER_ADDRESSES *get_network_adapters(void)
{
    ULONG err, size = 4096;
    IP_ADAPTER_ADDRESSES *tmp, *ret;

    if (!(ret = malloc( size ))) return NULL;
    err = GetAdaptersAddresses( AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS, NULL, ret, &size );
    while (err == ERROR_BUFFER_OVERFLOW)
    {
        if (!(tmp = realloc( ret, size ))) break;
        ret = tmp;
        err = GetAdaptersAddresses( AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS, NULL, ret, &size );
    }
    if (err == ERROR_SUCCESS) return ret;
    free( ret );
    return NULL;
}

#ifdef __LIBERNT__
static void get_networkadapter_device( const char *adapter_name, const WCHAR **pnpdevice_id,
                                       const WCHAR **manufacturer, const WCHAR **servicename )
{
    WCHAR path[160], *instance_id;
    SP_DEVINFO_DATA device;
    HDEVINFO devices;

    *pnpdevice_id = *manufacturer = *servicename = NULL;

    swprintf( path, ARRAY_SIZE( path ),
              L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\%S\\Connection",
              adapter_name );
    if (!(instance_id = get_reg_str( HKEY_LOCAL_MACHINE, path, L"PnpInstanceID" ))) return;
    *pnpdevice_id = instance_id;

    devices = SetupDiCreateDeviceInfoList( NULL, NULL );
    if (devices == INVALID_HANDLE_VALUE) return;
    device.cbSize = sizeof(device);
    if (SetupDiOpenDeviceInfoW( devices, instance_id, NULL, 0, &device ))
    {
        *manufacturer = get_device_registry_string( devices, &device, SPDRP_MFG );
        *servicename = get_device_registry_string( devices, &device, SPDRP_SERVICE );
    }
    SetupDiDestroyDeviceInfoList( devices );
}

static WCHAR *get_dhcp_server( const IP_ADAPTER_INFO *info, DWORD index )
{
    for (; info; info = info->Next)
    {
        if (info->Index != index) continue;
        if (!info->DhcpEnabled || !info->DhcpServer.IpAddress.String[0]) return NULL;
        return heap_strdupAW( info->DhcpServer.IpAddress.String );
    }
    return NULL;
}

static IP_ADAPTER_INFO *get_adapters_info(void)
{
    IP_ADAPTER_INFO *info = NULL;
    ULONG size = 0;
    DWORD ret;

    for (;;)
    {
        ret = GetAdaptersInfo( info, &size );
        if (ret == ERROR_SUCCESS) return info;
        free( info );
        info = NULL;
        if (ret != ERROR_BUFFER_OVERFLOW || !(info = malloc( size ))) return NULL;
    }
}
#endif

static enum fill_status fill_networkadapter( struct table *table, const struct expr *cond )
{
    WCHAR device_id[11];
    struct record_networkadapter *rec;
    IP_ADAPTER_ADDRESSES *aa, *buffer;
    UINT row = 0, offset = 0, count = 0;
    int adaptertypeid, physical;
    UINT16 connection_status;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!(buffer = get_network_adapters())) return FILL_STATUS_FAILED;

    for (aa = buffer; aa; aa = aa->Next)
    {
        if (aa->IfType != IF_TYPE_SOFTWARE_LOOPBACK) count++;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( buffer );
        return FILL_STATUS_FAILED;
    }
    for (aa = buffer; aa; aa = aa->Next)
    {
        if (aa->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;

        connection_status = get_connection_status( aa->OperStatus );

        rec = (struct record_networkadapter *)(table->data + offset);
        swprintf( device_id, ARRAY_SIZE( device_id ), L"%u", aa->IfIndex );
        rec->adaptertype          = get_adaptertype( aa->IfType, &adaptertypeid, &physical );
        rec->adaptertypeid        = adaptertypeid;
        rec->description          = wcsdup( aa->Description );
        rec->device_id            = wcsdup( device_id );
        rec->guid                 = get_networkadapter_guid( &aa->Luid );
        rec->index                = aa->IfIndex;
        rec->interface_index      = aa->IfIndex;
        rec->mac_address          = get_mac_address( aa->PhysicalAddress, aa->PhysicalAddressLength );
#ifdef __LIBERNT__
        get_networkadapter_device( aa->AdapterName, &rec->pnpdevice_id, &rec->manufacturer, &rec->servicename );
        rec->name                 = wcsdup( aa->Description );
        rec->netconnection_id     = wcsdup( aa->FriendlyName );
        rec->netenabled           = connection_status ? -1 : 0;
        rec->netconnection_status = connection_status;
        rec->physicaladapter      = physical;
        rec->productname          = wcsdup( aa->Description );
        rec->speed                = aa->TransmitLinkSpeed;
#else
        rec->manufacturer         = L"The Wine Project";
        rec->name                 = wcsdup( aa->FriendlyName );
        rec->netenabled           = connection_status ? -1 : 0;
        rec->netconnection_status = connection_status;
        rec->physicaladapter      = physical;
        rec->pnpdevice_id         = L"PCI\\VEN_8086&DEV_100E&SUBSYS_001E8086&REV_02\\3&267A616A&1&18";
        rec->servicename          = wcsdup( aa->FriendlyName );
        rec->speed                = 1000000;
#endif
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;

    free( buffer );
    return status;
}

static WCHAR *get_dnshostname( IP_ADAPTER_UNICAST_ADDRESS *addr )
{
    const SOCKET_ADDRESS *sa = &addr->Address;
    WCHAR buf[NI_MAXHOST];

    if (!addr) return NULL;
    if (GetNameInfoW( sa->lpSockaddr, sa->iSockaddrLength, buf, ARRAY_SIZE( buf ), NULL,
                      0, NI_NAMEREQD )) return NULL;
    return wcsdup( buf );
}
static struct array *get_defaultipgateway( IP_ADAPTER_GATEWAY_ADDRESS *list )
{
    IP_ADAPTER_GATEWAY_ADDRESS *gateway;
    struct array *ret;
    ULONG buflen, i = 0, count = 0;
    WCHAR **ptr, buf[54]; /* max IPv6 address length */

    if (!list) return NULL;
    for (gateway = list; gateway; gateway = gateway->Next) count++;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( sizeof(*ptr) * count )))
    {
        free( ret );
        return NULL;
    }
    for (gateway = list; gateway; gateway = gateway->Next)
    {
        buflen = ARRAY_SIZE( buf );
        if (WSAAddressToStringW( gateway->Address.lpSockaddr, gateway->Address.iSockaddrLength,
                                 NULL, buf, &buflen) || !(ptr[i++] = wcsdup( buf )))
        {
            for (; i > 0; i--) free( ptr[i - 1] );
            free( ptr );
            free( ret );
            return NULL;
        }
    }
    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;
}
static struct array *get_dnsserversearchorder( IP_ADAPTER_DNS_SERVER_ADDRESS *list )
{
    IP_ADAPTER_DNS_SERVER_ADDRESS *server;
    struct array *ret;
    ULONG buflen, i = 0, count = 0;
    WCHAR **ptr, *p, buf[54]; /* max IPv6 address length */

    if (!list) return NULL;
    for (server = list; server; server = server->Next) count++;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( sizeof(*ptr) * count )))
    {
        free( ret );
        return NULL;
    }
    for (server = list; server; server = server->Next)
    {
        buflen = ARRAY_SIZE( buf );
        if (WSAAddressToStringW( server->Address.lpSockaddr, server->Address.iSockaddrLength,
                                 NULL, buf, &buflen) || !(ptr[i++] = wcsdup( buf )))
        {
            for (; i > 0; i--) free( ptr[i - 1] );
            free( ptr );
            free( ret );
            return NULL;
        }
        if ((p = wcsrchr( ptr[i - 1], ':' ))) *p = 0;
    }
    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;
}
static struct array *get_ipaddress( IP_ADAPTER_UNICAST_ADDRESS_LH *list )
{
    IP_ADAPTER_UNICAST_ADDRESS_LH *address;
    struct array *ret;
    ULONG buflen, i = 0, count = 0;
    WCHAR **ptr, buf[54]; /* max IPv6 address length */

    if (!list) return NULL;
    for (address = list; address; address = address->Next) count++;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( sizeof(*ptr) * count )))
    {
        free( ret );
        return NULL;
    }
    for (address = list; address; address = address->Next)
    {
        if (address->Address.lpSockaddr->sa_family != AF_INET)
            continue;
        buflen = ARRAY_SIZE( buf );
        if (WSAAddressToStringW( address->Address.lpSockaddr, address->Address.iSockaddrLength,
                                 NULL, buf, &buflen ) || !(ptr[i++] = wcsdup( buf )))
            goto error;
    }

    for (address = list; address; address = address->Next)
    {
        if (address->Address.lpSockaddr->sa_family != AF_INET6)
            continue;
        buflen = ARRAY_SIZE( buf );
        if (WSAAddressToStringW( address->Address.lpSockaddr, address->Address.iSockaddrLength,
                                 NULL, buf, &buflen ) || !(ptr[i++] = wcsdup( buf )))
            goto error;
    }

    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;

error:
    for (; i > 0; i--) free( ptr[i - 1] );
    free( ptr );
    free( ret );
    return NULL;
}
static struct array *get_ipsubnet( IP_ADAPTER_UNICAST_ADDRESS_LH *list )
{
    IP_ADAPTER_UNICAST_ADDRESS_LH *address;
    struct array *ret;
    ULONG i = 0, count = 0;
    WCHAR **ptr;

    if (!list) return NULL;
    for (address = list; address; address = address->Next) count++;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( sizeof(*ptr) * count )))
    {
        free( ret );
        return NULL;
    }
    for (address = list; address; address = address->Next)
    {
        if (address->Address.lpSockaddr->sa_family == AF_INET)
        {
            WCHAR buf[INET_ADDRSTRLEN];
            SOCKADDR_IN addr;
            ULONG buflen = ARRAY_SIZE( buf );

            memset( &addr, 0, sizeof(addr) );
            addr.sin_family = AF_INET;
            if (ConvertLengthToIpv4Mask( address->OnLinkPrefixLength, &addr.sin_addr.S_un.S_addr ) != NO_ERROR
                    || WSAAddressToStringW( (SOCKADDR*)&addr, sizeof(addr), NULL, buf, &buflen))
                ptr[i] = NULL;
            else
                ptr[i] = wcsdup( buf );
        }
        else
        {
            WCHAR buf[11];
            swprintf( buf, ARRAY_SIZE( buf ), L"%u", address->OnLinkPrefixLength );
            ptr[i] = wcsdup( buf );
        }
        if (!ptr[i++])
        {
            for (; i > 0; i--) free( ptr[i - 1] );
            free( ptr );
            free( ret );
            return NULL;
        }
    }
    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;
}
static WCHAR *get_settingid( UINT32 index )
{
    GUID guid;
    memset( &guid, 0, sizeof(guid) );
    guid.Data1 = index;
    return guid_to_str( &guid );
}

static enum fill_status fill_networkadapterconfig( struct table *table, const struct expr *cond )
{
    struct record_networkadapterconfig *rec;
    IP_ADAPTER_ADDRESSES *aa, *buffer;
    UINT row = 0, offset = 0, count = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;
#ifdef __LIBERNT__
    IP_ADAPTER_INFO *info;
#endif

    if (!(buffer = get_network_adapters())) return FILL_STATUS_FAILED;

    for (aa = buffer; aa; aa = aa->Next)
    {
        if (aa->IfType != IF_TYPE_SOFTWARE_LOOPBACK) count++;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( buffer );
        return FILL_STATUS_FAILED;
    }
#ifdef __LIBERNT__
    info = get_adapters_info();
#endif
    for (aa = buffer; aa; aa = aa->Next)
    {
        if (aa->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;

        rec = (struct record_networkadapterconfig *)(table->data + offset);
        rec->defaultipgateway     = get_defaultipgateway( aa->FirstGatewayAddress );
        rec->description          = wcsdup( aa->Description );
#ifdef __LIBERNT__
        rec->dhcpenabled          = (aa->Flags & IP_ADAPTER_DHCP_ENABLED) ? -1 : 0;
        rec->dhcpserver           = get_dhcp_server( info, aa->IfIndex );
#else
        rec->dhcpenabled          = -1;
#endif
        rec->dnsdomain            = L"";
        rec->dnshostname          = get_dnshostname( aa->FirstUnicastAddress );
        rec->dnsserversearchorder = get_dnsserversearchorder( aa->FirstDnsServerAddress );
        rec->index                = aa->IfIndex;
#ifdef __LIBERNT__
        rec->interface_index      = aa->IfIndex;
        rec->ipaddress            = get_ipaddress( aa->FirstUnicastAddress );
        rec->ipconnectionmetric   = aa->Ipv4Metric;
#else
        rec->ipaddress            = get_ipaddress( aa->FirstUnicastAddress );
        rec->ipconnectionmetric   = 20;
#endif
        rec->ipenabled            = -1;
        rec->ipsubnet             = get_ipsubnet( aa->FirstUnicastAddress );
        rec->mac_address          = get_mac_address( aa->PhysicalAddress, aa->PhysicalAddressLength );
        rec->settingid            = get_settingid( rec->index );
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;

#ifdef __LIBERNT__
    free( info );
#endif
    free( buffer );
    return status;
}

static UINT16 smbios_to_cim_form_factor( BYTE form_factor )
{
    static const UINT16 map[] =
    {
        0,  /* 0x00 */
        1,  /* 0x01 Other */
        0,  /* 0x02 Unknown */
        7,  /* 0x03 SIMM */
        2,  /* 0x04 SIP */
        0,  /* 0x05 Chip */
        3,  /* 0x06 DIP */
        4,  /* 0x07 ZIP */
        6,  /* 0x08 Proprietary Card */
        8,  /* 0x09 DIMM */
        9,  /* 0x0a TSOP */
        0,  /* 0x0b Row of chips */
        11, /* 0x0c RIMM */
        12, /* 0x0d SODIMM */
        13, /* 0x0e SRIMM */
    };
    return form_factor < ARRAY_SIZE(map) ? map[form_factor] : 0;
}

static UINT16 smbios_to_cim_memory_type( BYTE type )
{
    static const UINT16 map[] =
    {
        0,  /* 0x00 */
        1,  /* 0x01 Other */
        0,  /* 0x02 Unknown */
        2,  /* 0x03 DRAM */
        6,  /* 0x04 EDRAM */
        7,  /* 0x05 VRAM */
        8,  /* 0x06 SRAM */
        9,  /* 0x07 RAM */
        10, /* 0x08 ROM */
        11, /* 0x09 Flash */
        12, /* 0x0a EEPROM */
        13, /* 0x0b FEPROM */
        14, /* 0x0c EPROM */
        15, /* 0x0d CDRAM */
        16, /* 0x0e 3DRAM */
        17, /* 0x0f SDRAM */
        18, /* 0x10 SGRAM */
        19, /* 0x11 RDRAM */
        20, /* 0x12 DDR */
        21, /* 0x13 DDR2 */
        22, /* 0x14 DDR2 FB-DIMM */
        0,  /* 0x15 */
        0,  /* 0x16 */
        0,  /* 0x17 */
        24, /* 0x18 DDR3 */
        25, /* 0x19 FBD2 */
    };
    return type < ARRAY_SIZE(map) ? map[type] : 0;
}

static UINT64 get_memdevice_capacity( const struct smbios_memdevice *dev )
{
    if (dev->hdr.length < offsetof(struct smbios_memdevice, form_factor) || !dev->size || dev->size == 0xffff) return 0;
    if (dev->size == 0x7fff && dev->hdr.length >= offsetof(struct smbios_memdevice, configured_speed))
        return (UINT64)(dev->extended_size & 0x7fffffff) << 20;
    if (dev->size & 0x8000) return (UINT64)(dev->size & 0x7fff) << 10;
    return (UINT64)dev->size << 20;
}

#define MEMDEV_FIELD(dev, field) \
    ((dev)->hdr.length >= offsetof(struct smbios_memdevice, field) + sizeof((dev)->field) ? (dev)->field : 0)

static enum fill_status fill_physicalmemory( struct table *table, const struct expr *cond )
{
    struct record_physicalmemory *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    const struct smbios_memdevice *dev;
    UINT row = 0, index, count = 0, len, offset;
    char *buf;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!len)
    {
        table->num_rows = 0;
        return status;
    }
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    while (find_smbios_entry( SMBIOS_TYPE_MEMDEVICE, count, buf, len )) count++;
    if (!resize_table( table, max( count, 1 ), sizeof(*rec) ))
    {
        free( buf );
        return FILL_STATUS_FAILED;
    }

    for (index = 0; index < count; index++)
    {
        WCHAR tag[32];

        dev = (const struct smbios_memdevice *)find_smbios_entry( SMBIOS_TYPE_MEMDEVICE, index, buf, len );
        if (!get_memdevice_capacity( dev )) continue;
        offset = (const char *)dev - buf + dev->hdr.length;
        swprintf( tag, ARRAY_SIZE(tag), L"Physical Memory %u", index );

        rec = (struct record_physicalmemory *)(table->data + row * sizeof(*rec));
        rec->attributes           = MEMDEV_FIELD( dev, attributes ) & 0x0f;
        rec->banklabel            = get_smbios_string_by_id( MEMDEV_FIELD( dev, bank_locator ), buf, offset, len );
#ifdef __LIBERNT__
        if (!rec->banklabel) rec->banklabel = wcsdup( L"" );
#endif
        rec->capacity             = get_memdevice_capacity( dev );
        rec->caption              = L"Physical Memory";
        rec->configuredclockspeed = MEMDEV_FIELD( dev, configured_speed );
        rec->configuredvoltage    = MEMDEV_FIELD( dev, configured_voltage );
        rec->datawidth            = MEMDEV_FIELD( dev, data_width );
        rec->devicelocator        = get_smbios_string_by_id( MEMDEV_FIELD( dev, device_locator ), buf, offset, len );
        rec->formfactor           = smbios_to_cim_form_factor( MEMDEV_FIELD( dev, form_factor ) );
        rec->manufacturer         = get_smbios_string_by_id( MEMDEV_FIELD( dev, manufacturer ), buf, offset, len );
        rec->maxvoltage           = MEMDEV_FIELD( dev, max_voltage );
        rec->memorytype           = smbios_to_cim_memory_type( MEMDEV_FIELD( dev, memory_type ) );
        rec->minvoltage           = MEMDEV_FIELD( dev, min_voltage );
        rec->partnumber           = get_smbios_string_by_id( MEMDEV_FIELD( dev, part_number ), buf, offset, len );
        rec->serial               = get_smbios_string_by_id( MEMDEV_FIELD( dev, serial ), buf, offset, len );
        rec->smbiosmemorytype     = MEMDEV_FIELD( dev, memory_type );
        rec->speed                = MEMDEV_FIELD( dev, speed );
        rec->tag                  = wcsdup( tag );
        rec->totalwidth           = MEMDEV_FIELD( dev, total_width );
        rec->typedetail           = MEMDEV_FIELD( dev, type_detail );
        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else row++;
    }

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

struct wbemprox_pagefile_information
{
    ULONG          NextEntryOffset;
    ULONG          TotalSize;
    ULONG          TotalInUse;
    ULONG          PeakUsage;
    UNICODE_STRING PageFileName;
};

static UINT32 pages_to_mb( ULONG pages )
{
    SYSTEM_INFO info;

    GetSystemInfo( &info );
    return (UINT32)(((ULONGLONG)pages * info.dwPageSize) >> 20);
}

static enum fill_status fill_pagefileusage( struct table *table, const struct expr *cond )
{
    struct record_pagefileusage *rec;
    struct wbemprox_pagefile_information *entry;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    ULONG size = 0x1000, count = 0, offset;
    UINT row = 0;
    NTSTATUS ret;
    BYTE *buf;

    for (;;)
    {
        ULONG needed = 0;

        if (!(buf = malloc( size ))) return FILL_STATUS_FAILED;
        ret = NtQuerySystemInformation( 18 /* SystemPageFileInformation */, buf, size, &needed );
        if (ret != STATUS_INFO_LENGTH_MISMATCH)
        {
            size = ret ? 0 : needed;
            break;
        }
        free( buf );
        size = needed > size ? needed : size * 2;
    }
    if (ret || !size)
    {
        free( buf );
        table->num_rows = 0;
        return ret ? FILL_STATUS_FAILED : status;
    }

    for (offset = 0;;)
    {
        entry = (struct wbemprox_pagefile_information *)(buf + offset);
        count++;
        if (!entry->NextEntryOffset) break;
        offset += entry->NextEntryOffset;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( buf );
        return FILL_STATUS_FAILED;
    }

    for (offset = 0;;)
    {
        WCHAR *name;
        UINT chars;

        entry = (struct wbemprox_pagefile_information *)(buf + offset);
        chars = entry->PageFileName.Length / sizeof(WCHAR);
        if ((name = malloc( (chars + 1) * sizeof(WCHAR) )))
        {
            const WCHAR *src = entry->PageFileName.Buffer;

            if (chars >= 4 && !wcsncmp( src, L"\\??\\", 4 ))
            {
                src += 4;
                chars -= 4;
            }
            memcpy( name, src, chars * sizeof(WCHAR) );
            name[chars] = 0;
        }
        rec = (struct record_pagefileusage *)(table->data + row * sizeof(*rec));
        rec->allocatedbasesize = pages_to_mb( entry->TotalSize );
        rec->currentusage      = pages_to_mb( entry->TotalInUse );
        rec->name              = name;
        rec->peakusage         = pages_to_mb( entry->PeakUsage );
        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else row++;
        if (!entry->NextEntryOffset) break;
        offset += entry->NextEntryOffset;
    }
    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

#ifdef __LIBERNT__
static enum fill_status fill_physicalmemoryarray( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    const struct smbios_memarray *array;
    struct record_physicalmemoryarray *rec;
    UINT len, index = 0, row = 0;
    WCHAR tag[40];
    char *buf;

    table->num_rows = 0;
    if (!(len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 ))) return status;
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    if (GetSystemFirmwareTable( RSMB, 0, buf, len ) != len)
    {
        free( buf );
        return FILL_STATUS_FAILED;
    }

    while ((array = (const struct smbios_memarray *)find_smbios_entry( SMBIOS_TYPE_MEMARRAY, index++, buf, len )))
    {
        if (array->hdr.length < offsetof(struct smbios_memarray, extended_maximum_capacity)) continue;
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            free( buf );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_physicalmemoryarray *)(table->data + row * sizeof(*rec));
        rec->caption = rec->name = L"Physical Memory Array";
        swprintf( tag, ARRAY_SIZE(tag), L"Physical Memory Array %u", row );
        rec->tag = wcsdup( tag );
        rec->memoryerrorcorrection = array->error_correction;
        if (array->maximum_capacity == 0x80000000)
        {
            /* Windows 11 returns the extended SMBIOS value in bytes, despite the WMI qualifier. */
            rec->max_capacity = 0;
            rec->max_capacity_ex = array->hdr.length >= sizeof(*array) ? array->extended_maximum_capacity : 0;
        }
        else
            rec->max_capacity_ex = rec->max_capacity = array->maximum_capacity;

        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else row++;
    }
    free( buf );
    table->num_rows = row;
    return status;
}
#else
static UINT16 get_physicalmemoryarray_errorcorrection(void)
{
    const struct smbios_header *hdr;
    UINT16 ret = 2;
    UINT len;
    char *buf;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return ret;
    GetSystemFirmwareTable( RSMB, 0, buf, len );
    hdr = find_smbios_entry( SMBIOS_TYPE_MEMARRAY, 0, buf, len );
    if (hdr && hdr->length > offsetof(struct smbios_memarray, error_correction))
        ret = ((const struct smbios_memarray *)hdr)->error_correction;
    free( buf );
    return ret;
}

static enum fill_status fill_physicalmemoryarray( struct table *table, const struct expr *cond )
{
    struct record_physicalmemoryarray *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0;
    UINT64 max_capacity;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    max_capacity = get_total_physical_memory();

    rec = (struct record_physicalmemoryarray *)table->data;
    rec->caption              = L"Physical Memory Array";
    rec->max_capacity         = max_capacity > 0x400000 ? 0x400000 : max_capacity;
    rec->max_capacity_ex      = max_capacity;
    rec->memoryerrorcorrection = get_physicalmemoryarray_errorcorrection();
    rec->name                 = L"Physical Memory Array";
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

static WCHAR *get_reg_value( HKEY key, const WCHAR *value )
{
    DWORD size, type;
    WCHAR *ret;

    if (RegQueryValueExW( key, value, NULL, &type, NULL, &size ) || type != REG_SZ) return NULL;
    size += sizeof(WCHAR);
    if ((ret = malloc( size )))
    {
        if (RegQueryValueExW( key, value, NULL, NULL, (BYTE *)ret, &size ))
        {
            free( ret );
            ret = NULL;
        }
    }
    return ret;
}

static WCHAR *build_pnp_device_id( const WCHAR *class, const WCHAR *product, const WCHAR *instance )
{
    static const WCHAR fmt[] = L"%s\\%s\\%s";
    int len = wcslen(class) + 1 + wcslen(product) + 1 + wcslen(instance) + 1 + ARRAY_SIZE(fmt);
    WCHAR *ret = malloc( len * sizeof(WCHAR) );
    if (ret) swprintf( ret, len, fmt, class, product, instance );
    return ret;
}

#ifdef __LIBERNT__
static void get_pnp_class( HKEY key, struct record_pnpentity *entity )
{
    WCHAR text[MAX_GUID_STRING_LEN], name[MAX_CLASS_NAME_LEN];
    DWORD size = sizeof(text);
    GUID guid;

    entity->class_guid = NULL;
    entity->pnp_class = NULL;
    if (RegGetValueW( key, NULL, L"ClassGUID", RRF_RT_REG_SZ, NULL, text, &size )) return;
    entity->class_guid = wcsdup( wcslwr( text ) );
    if (SUCCEEDED(IIDFromString( text, &guid )) && SetupDiClassNameFromGuidW( &guid, name, ARRAY_SIZE(name), NULL ))
        entity->pnp_class = wcsdup( name );
}
#endif

static struct record_pnpentity *get_pnp_entities( UINT *count )
{
    WCHAR class[MAX_PATH], product[MAX_PATH], instance[MAX_PATH];
    DWORD nb_allocated = 16, i = 0, idx_enum = 0, idx_class = 0, idx_product = 0;
    HKEY key_enum, key_class, key_product, key_instance;
    struct record_pnpentity *ret, *tmp;
    LONG res;

    if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, L"System\\CurrentControlSet\\Enum", 0, KEY_ENUMERATE_SUB_KEYS, &key_enum ))
        return NULL;
    if (!(ret = malloc( nb_allocated * sizeof(*ret) )))
    {
        RegCloseKey( key_enum );
        return NULL;
    }

    while (RegEnumKeyW( key_enum, idx_enum++, class, ARRAY_SIZE(class) ) != ERROR_NO_MORE_ITEMS)
    {
        if (!RegOpenKeyExW( key_enum, class, 0, KEY_ENUMERATE_SUB_KEYS, &key_class ))
        {
            while ((res = RegEnumKeyW( key_class, idx_class++, product, ARRAY_SIZE(product) )) != ERROR_NO_MORE_ITEMS)
            {
                if (!RegOpenKeyExW( key_class, product, 0, KEY_ENUMERATE_SUB_KEYS, &key_product ))
                {
                    while (RegEnumKeyW( key_product, idx_product++, instance, ARRAY_SIZE(instance) ) != ERROR_NO_MORE_ITEMS)
                    {
                        if (!RegOpenKeyExW( key_product, instance, 0, KEY_READ, &key_instance ))
                        {
#ifdef __LIBERNT__
                            if (!(ret[i].caption = get_reg_value( key_instance, L"FriendlyName" )))
                                ret[i].caption = get_reg_value( key_instance, L"DeviceDesc" );
                            get_pnp_class( key_instance, &ret[i] );
#else
                            ret[i].caption = get_reg_value( key_instance, L"DeviceDesc" );
                            ret[i].class_guid = wcslwr( get_reg_value( key_instance, L"ClassGUID" ) );
#endif
                            ret[i].device_id = wcsupr( build_pnp_device_id( class, product, instance ) );
#ifdef __LIBERNT__
                            ret[i].description = get_reg_value( key_instance, L"DeviceDesc" );
                            ret[i].manufacturer = get_reg_value( key_instance, L"Mfg" );
                            ret[i].name = ret[i].caption ? wcsdup( ret[i].caption ) : NULL;
                            ret[i].pnp_device_id = ret[i].device_id ? wcsdup( ret[i].device_id ) : NULL;
#else
                            ret[i].manufacturer = L"The Wine Project";
                            ret[i].name = get_reg_value( key_instance, L"DeviceDesc" );
#endif
                            ret[i].service = get_reg_value( key_instance, L"Service" );
                            RegCloseKey( key_instance );
                            if (++i >= nb_allocated)
                            {
                                nb_allocated *= 2;
                                if ((tmp = realloc( ret, nb_allocated * sizeof(*ret) ))) ret = tmp;
                                else
                                {
                                    while (--i)
                                    {
                                        free( (void *)ret[i].caption );
                                        free( (void *)ret[i].class_guid );
                                        free( (void *)ret[i].device_id );
#ifdef __LIBERNT__
                                        free( (void *)ret[i].description );
                                        free( (void *)ret[i].manufacturer );
                                        free( (void *)ret[i].pnp_class );
                                        free( (void *)ret[i].pnp_device_id );
#endif
                                        free( (void *)ret[i].name );
                                        free( (void *)ret[i].service );
                                    }
                                    goto done;
                                }
                            }
                        }
                    }
                    RegCloseKey( key_product );
                    idx_product = 0;
                }
            }
            RegCloseKey( key_class );
            idx_class = 0;
        }
    }

done:
    RegCloseKey( key_enum );
    if (!i)
    {
        free( ret );
        ret = NULL;
    }
    *count = i;
    return ret;
}

static enum fill_status fill_pnpentity( struct table *table, const struct expr *cond )
{
    struct record_pnpentity *rec, *entities;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT offset = 0, row = 0, count = 0, i;

    if (!(entities = get_pnp_entities( &count ))) return FILL_STATUS_FAILED;
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( entities );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_pnpentity *)(table->data + offset);
        rec->caption      = entities[i].caption;
        rec->class_guid   = entities[i].class_guid;
        rec->device_id    = entities[i].device_id;
#ifdef __LIBERNT__
        rec->description  = entities[i].description;
#endif
        rec->manufacturer = entities[i].manufacturer;
        rec->name         = entities[i].name;
#ifdef __LIBERNT__
        rec->pnp_class     = entities[i].pnp_class;
        rec->pnp_device_id = entities[i].pnp_device_id;
#endif
        rec->service      = entities[i].service;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;

    free( entities );
    return status;
}

static enum fill_status fill_printer( struct table *table, const struct expr *cond )
{
    struct record_printer *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    PRINTER_INFO_2W *info;
    DWORD i, offset = 0, count = 0, size = 0;
    UINT num_rows = 0;
    WCHAR id[20];

    EnumPrintersW( PRINTER_ENUM_LOCAL, NULL, 2, NULL, 0, &size, &count );
    if (!count) return FILL_STATUS_UNFILTERED;

    if (!(info = malloc( size ))) return FILL_STATUS_FAILED;
    if (!EnumPrintersW( PRINTER_ENUM_LOCAL, NULL, 2, (BYTE *)info, size, &size, &count ))
    {
        free( info );
        return FILL_STATUS_FAILED;
    }
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( info );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_printer *)(table->data + offset);
        rec->attributes           = info[i].Attributes;
        swprintf( id, ARRAY_SIZE( id ), L"Printer%u", i );
        rec->device_id            = wcsdup( id );
        rec->drivername           = wcsdup( info[i].pDriverName );
        rec->horizontalresolution = info[i].pDevMode->dmPrintQuality;
        rec->local                = -1;
        rec->location             = wcsdup( info[i].pLocation );
        rec->name                 = wcsdup( info[i].pPrinterName );
        rec->portname             = wcsdup( info[i].pPortName );
        if (!match_row( table, i, cond, &status ))
        {
            free_row_values( table, i );
            continue;
        }
        offset += sizeof(*rec);
        num_rows++;
    }
    TRACE("created %u rows\n", num_rows);
    table->num_rows = num_rows;

    free( info );
    return status;
}

#ifdef __LIBERNT__
static WCHAR *get_oscaption( OSVERSIONINFOEXW * );
static WCHAR *get_osname( const WCHAR * );
static WCHAR *get_osversion( OSVERSIONINFOEXW * );

#endif
static WCHAR *get_cmdline( DWORD process_id )
{
#ifdef __LIBERNT__
    UNICODE_STRING *info = NULL;
    ULONG size = 0;
    WCHAR *ret = NULL;
    HANDLE process;
    NTSTATUS status;

    if (process_id == GetCurrentProcessId()) return wcsdup( GetCommandLineW() );
    if (!(process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id ))) return NULL;
    status = NtQueryInformationProcess( process, ProcessCommandLineInformation, NULL, 0, &size );
    if (status == STATUS_INFO_LENGTH_MISMATCH && size >= sizeof(*info) && (info = malloc( size )))
    {
        status = NtQueryInformationProcess( process, ProcessCommandLineInformation, info, size, NULL );
        if (!status && (ret = malloc( info->Length + sizeof(WCHAR) )))
        {
            memcpy( ret, info->Buffer, info->Length );
            ret[info->Length / sizeof(WCHAR)] = 0;
        }
        free( info );
    }
    CloseHandle( process );
    return ret;
#else
    if (process_id == GetCurrentProcessId()) return wcsdup( GetCommandLineW() );
    return NULL; /* FIXME handle different process case */
#endif
}

static WCHAR *get_executablepath( DWORD process_id )
{
    DWORD size = MAX_PATH;
    HANDLE process = OpenProcess( PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, process_id );
    WCHAR *executable_path;

    if (!process) return NULL;

    for (;;)
    {
        if (!(executable_path = malloc( (size + 1) * sizeof(WCHAR) ))) break;
        executable_path[0] = 0;
        if (QueryFullProcessImageNameW( process, 0, executable_path, &size )) break;
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) break;
        free( executable_path );
        size *= 2;
    }

    CloseHandle( process );
#ifdef __LIBERNT__
    if (executable_path && !executable_path[0])
    {
        free( executable_path );
        return NULL;
    }
#endif
    return executable_path;
}

static enum fill_status fill_process( struct table *table, const struct expr *cond )
{
#ifdef __LIBERNT__
    struct record_process *rec;
    WMI_PROCESS *processes, *process;
    enum fill_status status = FILL_STATUS_FAILED;
    RTL_OSVERSIONINFOEXW ver;
    WCHAR handle[11], *caption, *osname;
    ULONG i, count;
    UINT row = 0, offset = 0;

    if (!(processes = WmiListProcesses( &count ))) return FILL_STATUS_FAILED;

    ver.dwOSVersionInfoSize = sizeof(ver);
    RtlGetVersion( &ver );
    caption = get_oscaption( &ver );
    osname = caption ? get_osname( caption ) : NULL;
    if (!resize_table( table, count, sizeof(*rec) )) goto done;

    status = FILL_STATUS_UNFILTERED;
    for (i = 0; i < count; i++)
    {
        process = &processes[i];
        swprintf( handle, ARRAY_SIZE( handle ), L"%u", process->Id );

        rec = (struct record_process *)(table->data + offset);
        rec->caption                    = wcsdup( process->Name );
        rec->commandline                = get_cmdline( process->Id );
        rec->creationclassname          = L"Win32_Process";
        rec->creationdate               = WmiFormatTime( process->CreationTime );
        rec->cscreationclassname        = L"Win32_ComputerSystem";
        rec->csname                     = get_computername();
        rec->description                = wcsdup( process->Name );
        rec->executablepath             = get_executablepath( process->Id );
        rec->executionstate             = WBEMPROX_NULL_UINT16;
        rec->handle                     = wcsdup( handle );
        rec->handlecount                = process->Handles;
        rec->installdate                = NULL;
        rec->kernelmodetime             = process->KernelTime;
        rec->maximumworkingsetsize      = process->MaximumWorkingSetSize;
        rec->minimumworkingsetsize      = process->MinimumWorkingSetSize;
        rec->name                       = wcsdup( process->Name );
        rec->oscreationclassname        = L"Win32_OperatingSystem";
        rec->osname                     = osname ? wcsdup( osname ) : NULL;
        rec->otheroperationcount        = process->OtherOperationCount;
        rec->othertransfercount         = process->OtherTransferCount;
        rec->pagefaults                 = process->PageFaults;
        rec->pagefileusage              = process->PageFileUsage;
        rec->parentprocessid            = process->ParentId;
        rec->peakpagefileusage          = process->PeakPageFileUsage;
        rec->peakvirtualsize            = process->PeakVirtualSize;
        rec->peakworkingsetsize         = process->PeakWorkingSetSize;
        rec->priority                   = process->Priority;
        rec->privatepagecount           = process->PrivatePageCount;
        rec->processid                  = process->Id;
        rec->quotanonpagedpoolusage     = process->QuotaNonPagedPoolUsage;
        rec->quotapagedpoolusage        = process->QuotaPagedPoolUsage;
        rec->quotapeaknonpagedpoolusage = process->QuotaPeakNonPagedPoolUsage;
        rec->quotapeakpagedpoolusage    = process->QuotaPeakPagedPoolUsage;
        rec->readoperationcount         = process->ReadOperationCount;
        rec->readtransfercount          = process->ReadTransferCount;
        rec->sessionid                  = process->SessionId;
        rec->status                     = NULL;
        rec->terminationdate            = NULL;
        rec->threadcount                = process->Threads;
        rec->usermodetime               = process->UserTime;
        rec->virtualsize                = process->VirtualSize;
        rec->windowsversion             = get_osversion( &ver );
        rec->workingsetsize             = process->WorkingSetSize;
        rec->writeoperationcount        = process->WriteOperationCount;
        rec->writetransfercount         = process->WriteTransferCount;
        /* methods */
        rec->create                     = process_create;
        rec->get_owner                  = process_get_owner;
        rec->get_owner_sid              = process_get_owner_sid;
        rec->terminate                  = process_terminate;
#else
    WCHAR handle[11];
    struct record_process *rec;
    PROCESSENTRY32W entry;
    HANDLE snap;
    enum fill_status status = FILL_STATUS_FAILED;
    UINT row = 0, offset = 0;

    snap = CreateToolhelp32Snapshot( TH32CS_SNAPPROCESS, 0 );
    if (snap == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;

    entry.dwSize = sizeof(entry);
    if (!Process32FirstW( snap, &entry )) goto done;
    if (!resize_table( table, 8, sizeof(*rec) )) goto done;

    do
    {
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            status = FILL_STATUS_FAILED;
            goto done;
        }

        rec = (struct record_process *)(table->data + offset);
        rec->caption        = wcsdup( entry.szExeFile );
        rec->commandline    = get_cmdline( entry.th32ProcessID );
        rec->description    = wcsdup( entry.szExeFile );
        rec->executablepath = get_executablepath( entry.th32ProcessID  );
        swprintf( handle, ARRAY_SIZE( handle ), L"%u", entry.th32ProcessID );
        rec->handle         = wcsdup( handle );
        rec->name           = wcsdup( entry.szExeFile );
        rec->process_id     = entry.th32ProcessID;
        rec->pprocess_id    = entry.th32ParentProcessID;
        rec->thread_count   = entry.cntThreads;
        /* methods */
        rec->create         = process_create;
        rec->get_owner      = process_get_owner;
#endif
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
#ifdef __LIBERNT__
    }
#else
    } while (Process32NextW( snap, &entry ));
#endif

    TRACE("created %u rows\n", row);
    table->num_rows = row;

done:
#ifdef __LIBERNT__
    free( osname );
    free( caption );
    WmiFreeProcesses( processes, count );
#else
    CloseHandle( snap );
#endif
    return status;
}

static WCHAR *get_processor_manufacturer( UINT index, const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_PROCESSOR, index, offsetof(struct smbios_processor, vendor), buf, len );
    if (!ret) ret = wcsdup( L"Unknown" );
    return ret;
}
static const WCHAR *get_osarchitecture(void)
{
    SYSTEM_CPU_INFORMATION info;

    RtlGetNativeSystemInformation( SystemCpuInformation, &info, sizeof(info), NULL );
    switch (info.ProcessorArchitecture)
    {
    case PROCESSOR_ARCHITECTURE_INTEL:
    case PROCESSOR_ARCHITECTURE_ARM:
        return L"32-bit";
    default:
        return L"64-bit";
    }
}
static WCHAR *get_processor_caption( UINT index )
{
    WCHAR name[64];
    swprintf( name, ARRAY_SIZE(name), L"Hardware\\Description\\System\\CentralProcessor\\%u", index );
    return get_reg_str( HKEY_LOCAL_MACHINE, name, L"Identifier" );
}
static WCHAR *get_processor_name( UINT index, const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_PROCESSOR, index, offsetof(struct smbios_processor, version), buf, len );
    if (!ret) ret = wcsdup( L"Unknown CPU" );
    return ret;
}
static UINT get_processor_currentclockspeed( UINT index )
{
    PROCESSOR_POWER_INFORMATION *info;
    UINT ret = 1000, size = NtCurrentTeb()->Peb->NumberOfProcessors * sizeof(PROCESSOR_POWER_INFORMATION);
    NTSTATUS status;

    if ((info = malloc( size )))
    {
        status = NtPowerInformation( ProcessorInformation, NULL, 0, info, size );
        if (!status) ret = info[index].CurrentMhz;
        free( info );
    }
    return ret;
}
static UINT get_processor_maxclockspeed( UINT index )
{
    PROCESSOR_POWER_INFORMATION *info;
    UINT ret = 1000, size = NtCurrentTeb()->Peb->NumberOfProcessors * sizeof(PROCESSOR_POWER_INFORMATION);
    NTSTATUS status;

    if ((info = malloc( size )))
    {
        status = NtPowerInformation( ProcessorInformation, NULL, 0, info, size );
        if (!status) ret = info[index].MaxMhz;
        free( info );
    }
    return ret;
}

static enum fill_status fill_cache_memory( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *info;
    UINT i, idx, offset = 0, row_count = 0;
    struct record_cache_memory *rec;
    ULONG64 cache_size[16] = { 0 };
    char *buffer = NULL;
    DWORD size = 1024;
    WCHAR str[64];

    while (1)
    {
#ifdef __LIBERNT__
        char *new_buffer = realloc( buffer, size );
        if (!new_buffer)
        {
            free( buffer );
            return FILL_STATUS_FAILED;
        }
        buffer = new_buffer;
#else
        buffer = realloc( buffer, size );
#endif
        if (GetLogicalProcessorInformationEx( RelationCache, (void *)buffer, &size )) break;
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        {
            free( buffer );
            return FILL_STATUS_FAILED;
        }
    }

    info = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)buffer;
    while ((char *)info != buffer + size)
    {
        if (info->Cache.Level < ARRAY_SIZE(cache_size) && info->Cache.CacheSize)
        {
            if (!cache_size[info->Cache.Level]) ++row_count;
            cache_size[info->Cache.Level] += info->Cache.CacheSize;
        }
        info = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)((char *)info + info->Size);
    }

    if (!resize_table( table, row_count, sizeof(*rec) ))
    {
        free( buffer );
        return FILL_STATUS_FAILED;
    }

    row_count = 0;
    idx = 0;
    for (i = 0; i < ARRAY_SIZE(cache_size); ++i)
    {
        if (!cache_size[i]) continue;
        rec = (struct record_cache_memory *)(table->data + offset);
        rec->block_size = 1024;
        rec->cache_speed = 1;
        rec->cache_type = 5;
        rec->installed_size = cache_size[i] / rec->block_size;
        rec->level = i + 2;
        rec->max_cache_size = rec->installed_size;
        rec->number_of_blocks = rec->installed_size;
        swprintf( str, ARRAY_SIZE(str), L"Cache Memory %u", idx );
        rec->device_id = wcsdup( str );
        rec->status = L"OK";
        if (!match_row( table, idx, cond, &status ))
        {
            free_row_values( table, idx );
            ++idx;
            continue;
        }
        offset += sizeof(*rec);
        ++idx;
        ++row_count;
    }
    TRACE("created %u rows\n", row_count);
    table->num_rows = row_count;
    free( buffer );
    return status;
}

#ifdef __LIBERNT__
static WCHAR *get_processor_reg_str( const WCHAR *value, const WCHAR *fallback )
{
    WCHAR *ret = get_reg_str( HKEY_LOCAL_MACHINE, L"Hardware\\Description\\System\\CentralProcessor\\0", value );
    if (!ret) ret = wcsdup( fallback );
    return ret;
}

static UINT get_processor_core_count(void)
{
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *buffer, *entry;
    DWORD size = 0, offset;
    UINT cores = 0;

    if (GetLogicalProcessorInformationEx( RelationProcessorCore, NULL, &size ) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !(buffer = malloc( size )))
        return NtCurrentTeb()->Peb->NumberOfProcessors;

    if (GetLogicalProcessorInformationEx( RelationProcessorCore, buffer, &size ))
    {
        for (offset = 0; offset < size; offset += entry->Size)
        {
            entry = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)((char *)buffer + offset);
            if (entry->Relationship == RelationProcessorCore) cores++;
        }
    }
    free( buffer );
    return cores ? cores : NtCurrentTeb()->Peb->NumberOfProcessors;
}

static enum fill_status fill_processor_without_smbios( struct table *table, const struct expr *cond,
                                                       const SYSTEM_CPU_INFORMATION *info, const WCHAR *version )
{
    struct record_processor *rec = (struct record_processor *)table->data;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    rec->addresswidth           = wcscmp( get_osarchitecture(), L"64-bit" ) ? 32 : 64;
    rec->architecture           = info->ProcessorArchitecture;
    rec->caption                = get_processor_caption( 0 );
    rec->cpu_status             = 1;
    rec->currentclockspeed      = get_processor_currentclockspeed( 0 );
    rec->datawidth              = rec->addresswidth;
    rec->description            = get_processor_caption( 0 );
    rec->device_id              = wcsdup( L"CPU0" );
    rec->family                 = 2;
    rec->level                  = info->ProcessorLevel;
    rec->manufacturer           = get_processor_reg_str( L"VendorIdentifier", L"Unknown" );
    rec->maxclockspeed          = get_processor_maxclockspeed( 0 );
    rec->name                   = get_processor_reg_str( L"ProcessorNameString", L"Unknown CPU" );
    rec->num_cores              = get_processor_core_count();
    rec->num_logical_processors = NtCurrentTeb()->Peb->NumberOfProcessors;
    rec->processor_id           = wcsdup( L"0000000000000000" );
    rec->processortype          = 3;
    rec->revision               = info->ProcessorRevision;
    rec->status                 = L"OK";
    rec->unique_id              = NULL;
    rec->version                = wcsdup( version );

    table->num_rows = 0;
    if (!match_row( table, 0, cond, &status ))
    {
        free_row_values( table, 0 );
        return status;
    }
    table->num_rows = 1;
    return status;
}
#endif

static enum fill_status fill_processor( struct table *table, const struct expr *cond )
{
    WCHAR device_id[14], processor_id[17], version[50];
    const struct smbios_header *hdr;
    const struct smbios_processor *proc;
    struct record_processor *rec;
    UINT i, len, offset = 0, num_rows = 0, num_packages;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SYSTEM_CPU_INFORMATION info;
    char *buf;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    num_packages = get_physical_processor_count( buf, len, NULL );

    if (!resize_table( table, num_packages, sizeof(*rec) ))
    {
        free( buf );
        return FILL_STATUS_FAILED;
    }

    RtlGetNativeSystemInformation( SystemCpuInformation, &info, sizeof(info), NULL );
    swprintf( version, ARRAY_SIZE(version), L"Model %u, Stepping %u",
              HIBYTE(info.ProcessorRevision), LOBYTE(info.ProcessorRevision) );

#ifdef __LIBERNT__
    if (!find_smbios_entry( SMBIOS_TYPE_PROCESSOR, 0, buf, len ))
    {
        free( buf );
        return fill_processor_without_smbios( table, cond, &info, version );
    }
#endif

    for (i = 0; i < num_packages; i++)
    {
#ifdef __LIBERNT__
        if (!(hdr = find_smbios_entry( SMBIOS_TYPE_PROCESSOR, i, buf, len )) ||
            hdr->length < FIELD_OFFSET(struct smbios_processor, family2))
#else
        if (!(hdr = find_smbios_entry( SMBIOS_TYPE_PROCESSOR, i, buf, len )) || hdr->length < sizeof(*proc))
#endif
            continue;
        proc = (const struct smbios_processor *)hdr;

        rec = (struct record_processor *)(table->data + offset);
        rec->addresswidth           = (proc->characteristics & 4) ? 64 : 32;
        rec->architecture           = info.ProcessorArchitecture;
        rec->caption                = get_processor_caption( i );
#ifdef __LIBERNT__
        rec->cpu_status             = proc->status & 7;
        rec->status                 = L"OK";
#else
        rec->cpu_status             = proc->status;
#endif
        rec->currentclockspeed      = get_processor_currentclockspeed( i );
        rec->datawidth              = rec->addresswidth;
        rec->description            = get_processor_caption( i );
        swprintf( device_id, ARRAY_SIZE( device_id ), L"CPU%u", i );
        rec->device_id              = wcsdup( device_id );
        rec->family                 = proc->family;
        rec->level                  = info.ProcessorLevel;
        rec->manufacturer           = get_processor_manufacturer( i, buf, len );
        rec->maxclockspeed          = get_processor_maxclockspeed( i );
        rec->name                   = get_processor_name( i, buf, len );
#ifdef __LIBERNT__
        rec->num_cores              = (hdr->length >= sizeof(*proc)) ? proc->core_count2 : proc->core_count;
        rec->num_logical_processors = (hdr->length >= sizeof(*proc)) ? proc->thread_count2 : proc->thread_count;
#else
        rec->num_cores              = proc->core_count2;
        rec->num_logical_processors = proc->thread_count2;
#endif
        swprintf( processor_id, ARRAY_SIZE( processor_id ), L"%016I64X", proc->id );
        rec->processor_id           = wcsdup( processor_id );
        rec->processortype          = proc->type;
        rec->revision               = info.ProcessorRevision;
        rec->version                = wcsdup( version );
        if (!match_row( table, i, cond, &status ))
        {
            free_row_values( table, i );
            continue;
        }
        offset += sizeof(*rec);
        num_rows++;
    }

    free( buf );

    TRACE("created %u rows\n", num_rows);
    table->num_rows = num_rows;
    return status;
}

static INT16 get_currenttimezone(void)
{
    TIME_ZONE_INFORMATION info;
    DWORD status = GetTimeZoneInformation( &info );
    if (status == TIME_ZONE_ID_INVALID) return 0;
    if (status == TIME_ZONE_ID_DAYLIGHT) return -(info.Bias + info.DaylightBias);
    return -(info.Bias + info.StandardBias);
}

static WCHAR *get_lastbootuptime(void)
{
    SYSTEM_TIMEOFDAY_INFORMATION ti;
    TIME_FIELDS tf;
    WCHAR *ret;

    if (!(ret = malloc( 26 * sizeof(WCHAR) ))) return NULL;

    NtQuerySystemInformation( SystemTimeOfDayInformation, &ti, sizeof(ti), NULL );
    RtlTimeToTimeFields( &ti.BootTime, &tf );
    swprintf( ret, 26, L"%04u%02u%02u%02u%02u%02u.%06u+000", tf.Year, tf.Month, tf.Day, tf.Hour, tf.Minute,
              tf.Second, tf.Milliseconds * 1000 );
    return ret;
}
static WCHAR *get_localdatetime(void)
{
#ifdef __LIBERNT__
    ULARGE_INTEGER time;
    FILETIME ft;

    GetSystemTimeAsFileTime( &ft );
    time.u.LowPart = ft.dwLowDateTime;
    time.u.HighPart = ft.dwHighDateTime;
    return WmiFormatTime( time.QuadPart );
#else
    TIME_ZONE_INFORMATION tzi;
    SYSTEMTIME st;
    WCHAR *ret;
    DWORD Status;
    LONG Bias;

    Status = GetTimeZoneInformation(&tzi);

    if(Status == TIME_ZONE_ID_INVALID) return NULL;
    Bias = tzi.Bias;
    if(Status == TIME_ZONE_ID_DAYLIGHT)
        Bias+= tzi.DaylightBias;
    else
        Bias+= tzi.StandardBias;
    if (!(ret = malloc( 26 * sizeof(WCHAR) ))) return NULL;

    GetLocalTime(&st);
    swprintf( ret, 26, L"%04u%02u%02u%02u%02u%02u.%06u%+03d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
              st.wSecond, st.wMilliseconds * 1000, -Bias );
    return ret;
#endif
}
static WCHAR *get_systemdirectory(void)
{
    void *redir;
    WCHAR *ret;

    if (!(ret = malloc( MAX_PATH * sizeof(WCHAR) ))) return NULL;
    Wow64DisableWow64FsRedirection( &redir );
    GetSystemDirectoryW( ret, MAX_PATH );
    Wow64RevertWow64FsRedirection( redir );
    return ret;
}
static WCHAR *get_systemdrive(void)
{
    WCHAR *ret = malloc( 3 * sizeof(WCHAR) ); /* "c:" */
    if (ret && GetEnvironmentVariableW( L"SystemDrive", ret, 3 )) return ret;
    free( ret );
    return NULL;
}
static WCHAR *get_codeset(void)
{
    WCHAR *ret = malloc( 11 * sizeof(WCHAR) );
    if (ret) swprintf( ret, 11, L"%u", GetACP() );
    return ret;
}
static WCHAR *get_countrycode(void)
{
    WCHAR *ret = malloc( 6 * sizeof(WCHAR) );
    if (ret) GetLocaleInfoW( LOCALE_SYSTEM_DEFAULT, LOCALE_ICOUNTRY, ret, 6 );
    return ret;
}
static WCHAR *get_locale(void)
{
    WCHAR *ret = malloc( 5 * sizeof(WCHAR) );
    if (ret) GetLocaleInfoW( LOCALE_SYSTEM_DEFAULT, LOCALE_ILANGUAGE, ret, 5 );
    return ret;
}

static WCHAR *get_organization(void)
{
    return get_reg_str( HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion",
                        L"RegisteredOrganization" );
}

static WCHAR *get_osbuildnumber( OSVERSIONINFOEXW *ver )
{
    WCHAR *ret = malloc( 11 * sizeof(WCHAR) );
    if (ret) swprintf( ret, 11, L"%u", ver->dwBuildNumber );
    return ret;
}

static WCHAR *get_osbuildtype(void)
{
    return get_reg_str( HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentType" );
}

static WCHAR *get_oscaption( OSVERSIONINFOEXW *ver )
{
    static const WCHAR windowsW[] = L"Microsoft Windows ";
    static const WCHAR win2000W[] = L"2000 Professional";
    static const WCHAR win2003W[] = L"Server 2003 Standard Edition";
    static const WCHAR winxpW[] = L"XP Professional";
    static const WCHAR winxp64W[] = L"XP Professional x64 Edition";
    static const WCHAR vistaW[] = L"Vista Ultimate";
    static const WCHAR win2008W[] = L"Server 2008 Standard";
    static const WCHAR win7W[] = L"7 Professional";
    static const WCHAR win2008r2W[] = L"Server 2008 R2 Standard";
    static const WCHAR win8W[] = L"8 Pro";
    static const WCHAR win81W[] = L"8.1 Pro";
    static const WCHAR win10W[] = L"10 Pro";
    static const WCHAR win11W[] = L"11 Pro";
    int len = ARRAY_SIZE( windowsW ) - 1;
    WCHAR *ret;

    if (!(ret = malloc( len * sizeof(WCHAR) + sizeof(win2003W) ))) return NULL;
    memcpy( ret, windowsW, sizeof(windowsW) );
    if (ver->dwMajorVersion == 10 && ver->dwMinorVersion == 0)
    {
        if (ver->dwBuildNumber >= 22000) memcpy( ret + len, win11W, sizeof(win11W) );
        else memcpy( ret + len, win10W, sizeof(win10W) );
    }
    else if (ver->dwMajorVersion == 6 && ver->dwMinorVersion == 3) memcpy( ret + len, win81W, sizeof(win81W) );
    else if (ver->dwMajorVersion == 6 && ver->dwMinorVersion == 2) memcpy( ret + len, win8W, sizeof(win8W) );
    else if (ver->dwMajorVersion == 6 && ver->dwMinorVersion == 1)
    {
        if (ver->wProductType == VER_NT_WORKSTATION) memcpy( ret + len, win7W, sizeof(win7W) );
        else memcpy( ret + len, win2008r2W, sizeof(win2008r2W) );
    }
    else if (ver->dwMajorVersion == 6 && ver->dwMinorVersion == 0)
    {
        if (ver->wProductType == VER_NT_WORKSTATION) memcpy( ret + len, vistaW, sizeof(vistaW) );
        else memcpy( ret + len, win2008W, sizeof(win2008W) );
    }
    else if (ver->dwMajorVersion == 5 && ver->dwMinorVersion == 2)
    {
        if (ver->wProductType == VER_NT_WORKSTATION) memcpy( ret + len, winxp64W, sizeof(winxp64W) );
        else memcpy( ret + len, win2003W, sizeof(win2003W) );
    }
    else if (ver->dwMajorVersion == 5 && ver->dwMinorVersion == 1) memcpy( ret + len, winxpW, sizeof(winxpW) );
    else memcpy( ret + len, win2000W, sizeof(win2000W) );
    return ret;
}

static WCHAR *get_osname( const WCHAR *caption )
{
    static const WCHAR partitionW[] = L"|C:\\WINDOWS|\\Device\\Harddisk0\\Partition1";
    int len = lstrlenW( caption );
    WCHAR *ret;

    if (!(ret = malloc( len * sizeof(WCHAR) + sizeof(partitionW) ))) return NULL;
    memcpy( ret, caption, len * sizeof(WCHAR) );
    memcpy( ret + len, partitionW, sizeof(partitionW) );
    return ret;
}

static WCHAR *get_osserialnumber(void)
{
    WCHAR *ret = get_reg_str( HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId" );
    if (!ret) ret = wcsdup( L"12345-OEM-1234567-12345" );
    return ret;
}

static WCHAR *get_osversion( OSVERSIONINFOEXW *ver )
{
    WCHAR *ret = malloc( 33 * sizeof(WCHAR) );
    if (ret) swprintf( ret, 33, L"%u.%u.%u", ver->dwMajorVersion, ver->dwMinorVersion, ver->dwBuildNumber );
    return ret;
}

static DWORD get_operatingsystemsku(void)
{
    DWORD ret = PRODUCT_UNDEFINED;
    GetProductInfo( 6, 0, 0, 0, &ret );
    return ret;
}

static WCHAR *get_registereduser(void)
{
    return get_reg_str( HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion", L"RegisteredOwner" );
}

static WCHAR *get_windowsdirectory(void)
{
    WCHAR dir[MAX_PATH];
    if (!GetWindowsDirectoryW( dir, ARRAY_SIZE(dir) )) return NULL;
    return wcsdup( dir );
}

static WCHAR *get_osinstalldate(void)
{
    HANDLE handle = CreateFileW( L"c:\\", GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS, NULL );
    if (handle != INVALID_HANDLE_VALUE)
    {
        FILETIME ft = { 0 };
        WCHAR *ret;

        GetFileTime( handle, &ft, NULL, NULL );
        CloseHandle( handle );
        if ((ret = malloc( 26 * sizeof(WCHAR) )))
        {
            SYSTEMTIME st = { 0 };
            FileTimeToSystemTime( &ft, &st );
            swprintf( ret, 26, L"%04u%02u%02u%02u%02u%02u.%06u+000", st.wYear, st.wMonth, st.wDay, st.wHour,
                      st.wMinute, st.wSecond, st.wMilliseconds * 1000 );
            return ret;
        }
    }
    return wcsdup( L"20230101000000.000000+000" );
}

static enum fill_status fill_operatingsystem( struct table *table, const struct expr *cond )
{
    struct record_operatingsystem *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    RTL_OSVERSIONINFOEXW ver;
    UINT row = 0;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    ver.dwOSVersionInfoSize = sizeof(ver);
    RtlGetVersion( &ver );

    rec = (struct record_operatingsystem *)table->data;
    rec->bootdevice             = L"\\Device\\HarddiskVolume1";
    rec->buildnumber            = get_osbuildnumber( &ver );
    rec->buildtype              = get_osbuildtype();
    rec->caption                = get_oscaption( &ver );
    rec->codeset                = get_codeset();
    rec->countrycode            = get_countrycode();
    rec->csdversion             = ver.szCSDVersion[0] ? wcsdup( ver.szCSDVersion ) : NULL;
    rec->csname                 = get_computername();
    rec->currenttimezone        = get_currenttimezone();
    rec->freephysicalmemory     = get_available_physical_memory() / 1024;
    rec->freevirtualmemory      = get_available_virtual_memory() / 1024;
    rec->installdate            = get_osinstalldate();
    rec->lastbootuptime         = get_lastbootuptime();
    rec->localdatetime          = get_localdatetime();
    rec->locale                 = get_locale();
#ifdef __LIBERNT__
    rec->manufacturer           = L"Microsoft Corporation";
#else
    rec->manufacturer           = L"The Wine Project";
#endif
    rec->name                   = get_osname( rec->caption );
    rec->operatingsystemsku     = get_operatingsystemsku();
    rec->organization           = get_organization();
    rec->osarchitecture         = get_osarchitecture();
    rec->oslanguage             = GetSystemDefaultLangID();
    rec->osproductsuite         = 2461140; /* Windows XP Professional  */
    rec->ostype                 = 18;      /* WINNT */
    rec->primary                = -1;
    rec->producttype            = 1;
    rec->registereduser         = get_registereduser();
    rec->serialnumber           = get_osserialnumber();
    rec->servicepackmajor       = ver.wServicePackMajor;
    rec->servicepackminor       = ver.wServicePackMinor;
    rec->status                 = L"OK";
    rec->suitemask              = 272;     /* Single User + Terminal */
    rec->systemdirectory        = get_systemdirectory();
    rec->systemdrive            = get_systemdrive();
    rec->totalvirtualmemorysize = get_total_virtual_memory() / 1024;
    rec->totalvisiblememorysize = get_total_physical_memory() / 1024;
    rec->version                = get_osversion( &ver );
    rec->windowsdirectory       = get_windowsdirectory();
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

#ifdef __LIBERNT__
static enum fill_status fill_dependentservice( struct table *table, const struct expr *cond )
{
    struct record_dependentservice *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    ULONG i, count;
    UINT row = 0, offset = 0;
    WMI_PAIR *pairs;

    if (!(pairs = WmiListServiceDependencies( &count ))) return FILL_STATUS_FAILED;
    if (count && !resize_table( table, count, sizeof(*rec) ))
    {
        WmiFreePairs( pairs, count );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_dependentservice *)(table->data + offset);
        rec->antecedent = pairs[i].First;
        rec->dependent = pairs[i].Second;
        rec->typeofdependency = WBEMPROX_NULL_UINT16;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    free( pairs );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static enum fill_status fill_networkadaptersetting( struct table *table, const struct expr *cond )
{
    struct record_networkadaptersetting *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    ULONG i, count;
    UINT row = 0, offset = 0;
    WMI_PAIR *pairs;

    if (!(pairs = WmiListAdapterSettings( &count ))) return FILL_STATUS_FAILED;
    if (count && !resize_table( table, count, sizeof(*rec) ))
    {
        WmiFreePairs( pairs, count );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_networkadaptersetting *)(table->data + offset);
        rec->element = pairs[i].First;
        rec->setting = pairs[i].Second;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    free( pairs );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
#else
static const WCHAR *get_service_type( DWORD type )
{
    if (type & SERVICE_KERNEL_DRIVER)            return L"Kernel Driver";
    else if (type & SERVICE_FILE_SYSTEM_DRIVER)  return L"File System Driver";
    else if (type & SERVICE_WIN32_OWN_PROCESS)   return L"Own Process";
    else if (type & SERVICE_WIN32_SHARE_PROCESS) return L"Share Process";
    else ERR( "unhandled type %#lx\n", type );
    return NULL;
}
static const WCHAR *get_service_state( DWORD state )
{
    switch (state)
    {
    case SERVICE_STOPPED:       return L"Stopped";
    case SERVICE_START_PENDING: return L"Start Pending";
    case SERVICE_STOP_PENDING:  return L"Stop Pending";
    case SERVICE_RUNNING:       return L"Running";
    default:
        ERR( "unknown state %lu\n", state );
        return L"Unknown";
    }
}
static const WCHAR *get_service_startmode( DWORD mode )
{
    switch (mode)
    {
    case SERVICE_BOOT_START:   return L"Boot";
    case SERVICE_SYSTEM_START: return L"System";
    case SERVICE_AUTO_START:   return L"Auto";
    case SERVICE_DEMAND_START: return L"Manual";
    case SERVICE_DISABLED:     return L"Disabled";
    default:
        ERR( "unknown mode %#lx\n", mode );
        return L"Unknown";
    }
}
static QUERY_SERVICE_CONFIGW *query_service_config( SC_HANDLE manager, const WCHAR *name )
{
    QUERY_SERVICE_CONFIGW *config = NULL;
    SC_HANDLE service;
    DWORD size;

    if (!(service = OpenServiceW( manager, name, SERVICE_QUERY_CONFIG ))) return NULL;
    QueryServiceConfigW( service, NULL, 0, &size );
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) goto done;
    if (!(config = malloc( size ))) goto done;
    if (QueryServiceConfigW( service, config, size, &size )) goto done;
    free( config );
    config = NULL;

done:
    CloseServiceHandle( service );
    return config;
#endif
}

static enum fill_status fill_service( struct table *table, const struct expr *cond )
{
    struct record_service *rec;
#ifdef __LIBERNT__
    const WMI_SERVICE *service;
    WMI_SERVICE *services;
    enum fill_status status = FILL_STATUS_FAILED;
    ULONG i, count;
    UINT row = 0, offset = 0;

    if (!(services = WmiListServices( FALSE, &count ))) return FILL_STATUS_FAILED;
    if (!resize_table( table, count, sizeof(*rec) )) goto done;

    status = FILL_STATUS_UNFILTERED;
    for (i = 0; i < count; i++)
    {
        service = &services[i];
        rec = (struct record_service *)(table->data + offset);
        rec->acceptpause             = service->AcceptPause ? -1 : 0;
        rec->acceptstop              = service->AcceptStop ? -1 : 0;
        rec->caption                 = wcsdup( service->DisplayName );
        rec->checkpoint              = service->CheckPoint;
        rec->creationclassname       = L"Win32_Service";
        rec->delayedautostart        = service->Delayed ? -1 : 0;
        rec->description             = service->Description ? wcsdup( service->Description ) : NULL;
        rec->desktopinteract         = service->Interactive ? -1 : 0;
        rec->displayname             = wcsdup( service->DisplayName );
        rec->errorcontrol            = service->ErrorControl;
        rec->exitcode                = service->ExitCode;
        rec->installdate             = NULL;
        rec->name                    = wcsdup( service->Name );
        rec->pathname                = service->Path ? wcsdup( service->Path ) : NULL;
        rec->processid               = service->ProcessId;
        rec->servicespecificexitcode = service->SpecificExitCode;
        rec->servicetype             = service->Type;
        rec->started                 = service->Started ? -1 : 0;
        rec->startmode               = service->StartMode;
        rec->startname               = service->Account ? wcsdup( service->Account ) : NULL;
        rec->state                   = service->State;
        rec->status                  = L"OK";
        rec->systemcreationclassname = L"Win32_ComputerSystem";
        rec->systemname              = get_computername();
        rec->tagid                   = service->TagId;
        rec->waithint                = service->WaitHint;
        rec->pause_service           = service_pause_service;
        rec->resume_service          = service_resume_service;
        rec->start_service           = service_start_service;
        rec->stop_service            = service_stop_service;
        if (!match_row( table, row, cond, &status ))
#else
    SC_HANDLE manager;
    ENUM_SERVICE_STATUS_PROCESSW *tmp, *services = NULL;
    SERVICE_STATUS_PROCESS *status;
    WCHAR sysnameW[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = ARRAY_SIZE( sysnameW ), needed, count;
    UINT i, row = 0, offset = 0, size = 256;
    enum fill_status fill_status = FILL_STATUS_FAILED;
    BOOL ret;

    if (!(manager = OpenSCManagerW( NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE ))) return FILL_STATUS_FAILED;
    if (!(services = malloc( size ))) goto done;

    ret = EnumServicesStatusExW( manager, SC_ENUM_PROCESS_INFO, SERVICE_TYPE_ALL,
                                 SERVICE_STATE_ALL, (BYTE *)services, size, &needed,
                                 &count, NULL, NULL );
    if (!ret)
    {
        if (GetLastError() != ERROR_MORE_DATA) goto done;
#ifdef __LIBERNT__
        size += needed;
#else
        size = needed;
#endif
        if (!(tmp = realloc( services, size ))) goto done;
        services = tmp;
        ret = EnumServicesStatusExW( manager, SC_ENUM_PROCESS_INFO, SERVICE_TYPE_ALL,
                                     SERVICE_STATE_ALL, (BYTE *)services, size, &needed,
                                     &count, NULL, NULL );
        if (!ret) goto done;
    }
    if (!resize_table( table, count, sizeof(*rec) )) goto done;

    GetComputerNameW( sysnameW, &len );
    fill_status = FILL_STATUS_UNFILTERED;

    for (i = 0; i < count; i++)
    {
        QUERY_SERVICE_CONFIGW *config;

        if (!(config = query_service_config( manager, services[i].lpServiceName ))) continue;

        status = &services[i].ServiceStatusProcess;
        rec = (struct record_service *)(table->data + offset);
        rec->accept_pause   = (status->dwControlsAccepted & SERVICE_ACCEPT_PAUSE_CONTINUE) ? -1 : 0;
        rec->accept_stop    = (status->dwControlsAccepted & SERVICE_ACCEPT_STOP) ? -1 : 0;
        rec->displayname    = wcsdup( services[i].lpDisplayName );
        rec->name           = wcsdup( services[i].lpServiceName );
        rec->process_id     = status->dwProcessId;
        rec->servicetype    = get_service_type( status->dwServiceType );
        rec->startmode      = get_service_startmode( config->dwStartType );
        rec->state          = get_service_state( status->dwCurrentState );
        rec->systemname     = wcsdup( sysnameW );
        rec->pause_service  = service_pause_service;
        rec->resume_service = service_resume_service;
        rec->start_service  = service_start_service;
        rec->stop_service   = service_stop_service;
        free( config );
        if (!match_row( table, row, cond, &fill_status ))
#endif
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;

done:
#ifdef __LIBERNT__
    WmiFreeServices( services, count );
    return status;
}

static enum fill_status fill_systemdriver( struct table *table, const struct expr *cond )
{
    struct record_systemdriver *rec;
    const WMI_SERVICE *service;
    WMI_SERVICE *services;
    enum fill_status status = FILL_STATUS_FAILED;
    ULONG i, count;
    UINT row = 0, offset = 0;

    if (!(services = WmiListServices( TRUE, &count ))) return FILL_STATUS_FAILED;
    if (!resize_table( table, count, sizeof(*rec) )) goto done;

    status = FILL_STATUS_UNFILTERED;
    for (i = 0; i < count; i++)
    {
        service = &services[i];
        rec = (struct record_systemdriver *)(table->data + offset);
        rec->acceptpause             = service->AcceptPause ? -1 : 0;
        rec->acceptstop              = service->AcceptStop ? -1 : 0;
        rec->caption                 = wcsdup( service->DisplayName );
        rec->creationclassname       = L"Win32_SystemDriver";
        rec->description             = service->Description ? wcsdup( service->Description ) : NULL;
        rec->desktopinteract         = service->Interactive ? -1 : 0;
        rec->displayname             = wcsdup( service->DisplayName );
        rec->errorcontrol            = service->ErrorControl;
        rec->exitcode                = service->ExitCode;
        rec->installdate             = NULL;
        rec->name                    = wcsdup( service->Name );
        rec->pathname                = service->Path ? wcsdup( service->Path ) : NULL;
        rec->servicespecificexitcode = service->SpecificExitCode;
        rec->servicetype             = service->Type;
        rec->started                 = service->Started ? -1 : 0;
        rec->startmode               = service->StartMode;
        rec->startname               = service->Account ? wcsdup( service->Account ) : NULL;
        rec->state                   = service->State;
        rec->status                  = L"OK";
        rec->systemcreationclassname = L"Win32_ComputerSystem";
        rec->systemname              = get_computername();
        rec->tagid                   = service->TagId;
        rec->pause_service           = service_pause_service;
        rec->resume_service          = service_resume_service;
        rec->start_service           = service_start_service;
        rec->stop_service            = service_stop_service;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;

done:
    WmiFreeServices( services, count );
    return status;
#else
    CloseServiceHandle( manager );
    free( services );
    return fill_status;
#endif
}

static WCHAR *get_accountname( LSA_TRANSLATED_NAME *name )
{
    if (!name || !name->Name.Buffer) return NULL;
    return wcsdup( name->Name.Buffer );
}
static struct array *get_binaryrepresentation( PSID sid, UINT len )
{
    struct array *ret;
    UINT8 *ptr;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( len )))
    {
        free( ret );
        return NULL;
    }
    memcpy( ptr, sid, len );
    ret->elem_size = sizeof(*ptr);
    ret->count     = len;
    ret->ptr       = ptr;
    return ret;
}
static WCHAR *get_referenceddomainname( LSA_REFERENCED_DOMAIN_LIST *domain )
{
    if (!domain || !domain->Domains || !domain->Domains->Name.Buffer) return NULL;
    return wcsdup( domain->Domains->Name.Buffer );
}
static const WCHAR *find_sid_str( const struct expr *cond )
{
    const struct expr *left, *right;
    const WCHAR *ret = NULL;

    if (!cond || cond->type != EXPR_COMPLEX || cond->u.expr.op != OP_EQ) return NULL;

    left = cond->u.expr.left;
    right = cond->u.expr.right;
    if (left->type == EXPR_PROPVAL && right->type == EXPR_SVAL && !wcsicmp( left->u.propval->name, L"SID" ))
    {
        ret = right->u.sval;
    }
    else if (left->type == EXPR_SVAL && right->type == EXPR_PROPVAL && !wcsicmp( right->u.propval->name, L"SID" ))
    {
        ret = left->u.sval;
    }
    return ret;
}

static enum fill_status fill_sid( struct table *table, const struct expr *cond )
{
    PSID sid;
    LSA_REFERENCED_DOMAIN_LIST *domain;
    LSA_TRANSLATED_NAME *name;
    LSA_HANDLE handle;
    LSA_OBJECT_ATTRIBUTES attrs;
    const WCHAR *str;
    struct record_sid *rec;
    UINT len;
    NTSTATUS status;

    if (!(str = find_sid_str( cond ))) return FILL_STATUS_FAILED;
    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    if (!ConvertStringSidToSidW( str, &sid )) return FILL_STATUS_FAILED;
    len = GetLengthSid( sid );

    memset( &attrs, 0, sizeof(attrs) );
    attrs.Length = sizeof(attrs);
    if (LsaOpenPolicy( NULL, &attrs, POLICY_ALL_ACCESS, &handle ))
    {
        LocalFree( sid );
        return FILL_STATUS_FAILED;
    }
    if ((status = LsaLookupSids( handle, 1, &sid, &domain, &name )))
    {
        LocalFree( sid );
        LsaClose( handle );
        if (status == STATUS_NONE_MAPPED || status == STATUS_SOME_NOT_MAPPED)
            LsaFreeMemory( domain );
        return FILL_STATUS_FAILED;
    }

    rec = (struct record_sid *)table->data;
    rec->accountname            = get_accountname( name );
    rec->binaryrepresentation   = get_binaryrepresentation( sid, len );
    rec->referenceddomainname   = get_referenceddomainname( domain );
    rec->sid                    = wcsdup( str );
    rec->sidlength              = len;

    TRACE("created 1 row\n");
    table->num_rows = 1;

    LsaFreeMemory( domain );
    LsaFreeMemory( name );
    LocalFree( sid );
    LsaClose( handle );
    return FILL_STATUS_FILTERED;
}

static WCHAR *get_systemenclosure_manufacturer( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_CHASSIS, 0, offsetof(struct smbios_chassis, vendor), buf, len );
    if (!ret) return wcsdup( L"Wine" );
    return ret;
}

static int get_systemenclosure_lockpresent( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_chassis *chassis;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_CHASSIS, 0, buf, len )) || hdr->length < sizeof(*chassis)) return 0;

    chassis = (const struct smbios_chassis *)hdr;
    return (chassis->type & 0x80) ? -1 : 0;
}

static struct array *dup_array( const struct array *src )
{
    struct array *dst;
    if (!(dst = malloc( sizeof(*dst) ))) return NULL;
    if (!(dst->ptr = malloc( src->count * src->elem_size )))
    {
        free( dst );
        return NULL;
    }
    memcpy( dst->ptr, src->ptr, src->count * src->elem_size );
    dst->elem_size = src->elem_size;
    dst->count     = src->count;
    return dst;
}

static struct array *get_systemenclosure_chassistypes( const char *buf, UINT len )
{
    const struct smbios_header *hdr;
    const struct smbios_chassis *chassis;
    struct array *ret = NULL;
    UINT16 *types;

    if (!(hdr = find_smbios_entry( SMBIOS_TYPE_CHASSIS, 0, buf, len )) || hdr->length < sizeof(*chassis)) goto done;
    chassis = (const struct smbios_chassis *)hdr;

    if (!(ret = malloc( sizeof(*ret) ))) goto done;
    if (!(types = malloc( sizeof(*types) )))
    {
        free( ret );
        return NULL;
    }
    types[0] = chassis->type & ~0x80;

    ret->elem_size = sizeof(*types);
    ret->count     = 1;
    ret->ptr       = types;

done:
    if (!ret) ret = dup_array( &systemenclosure_chassistypes_array );
    return ret;
}

static WCHAR *get_systemenclosure_serialnumber( const char *buf, UINT len )
{
    WCHAR *ret = get_smbios_string( SMBIOS_TYPE_CHASSIS, 0, offsetof(struct smbios_chassis, serial), buf, len );
    if (!ret) return wcsdup( L"0" );
    return ret;
}

static enum fill_status fill_systemenclosure( struct table *table, const struct expr *cond )
{
    struct record_systemenclosure *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, len;
    char *buf;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    len = GetSystemFirmwareTable( RSMB, 0, NULL, 0 );
    if (!(buf = malloc( len ))) return FILL_STATUS_FAILED;
    GetSystemFirmwareTable( RSMB, 0, buf, len );

    rec = (struct record_systemenclosure *)table->data;
    rec->caption      = L"System Enclosure";
    rec->chassistypes = get_systemenclosure_chassistypes( buf, len );
    rec->description  = L"System Enclosure";
    rec->lockpresent  = get_systemenclosure_lockpresent( buf, len );
    rec->manufacturer = get_systemenclosure_manufacturer( buf, len );
    rec->name         = L"System Enclosure";
    rec->smbiosassettag = get_smbios_string( SMBIOS_TYPE_CHASSIS, 0, offsetof(struct smbios_chassis, asset_tag), buf, len );
    rec->serial_number = get_systemenclosure_serialnumber( buf, len );
    rec->tag          = L"System Enclosure 0";
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static DWORD get_reg_value_dword( HKEY key, const WCHAR *value )
{
    DWORD type, ret, size = sizeof(ret);
#ifdef __LIBERNT__
    if (RegQueryValueExW( key, value, NULL, &type, (BYTE *)&ret, &size ) ||
        (type != REG_DWORD && (type != REG_BINARY || size != sizeof(ret)))) return 0;
#else
    if (RegQueryValueExW( key, value, NULL, &type, (BYTE *)&ret, &size ) || type != REG_DWORD) return 0;
#endif
    return ret;
}

struct display_adapter
{
    WCHAR *driver_date;
    WCHAR *driver_desc;
    WCHAR *driver_version;
    WCHAR *pnpdevice_id;
    WCHAR *dac_type;
    DWORD  memory_size;
};

static WCHAR *get_string_devprop( HDEVINFO set, SP_DEVINFO_DATA *dev_info, const DEVPROPKEY *key )
{
    DEVPROPTYPE type;
    DWORD size;
    WCHAR *str;

    if (SetupDiGetDevicePropertyW( set, dev_info, key, &type, NULL, 0, &size, 0 ) || GetLastError() != ERROR_INSUFFICIENT_BUFFER) return NULL;
    if (type != DEVPROP_TYPE_STRING && type != DEVPROP_TYPE_STRING_LIST) return NULL;
    if (!(str = malloc( size ))) return NULL;
    if (!SetupDiGetDevicePropertyW( set, dev_info, key, &type, (BYTE *)str, size, NULL, 0 ))
    {
        free(str);
        return NULL;
    }

    return str;
}

static struct display_adapter *get_display_adapters( UINT *count )
{
    static const WCHAR *class_prefix = L"System\\CurrentControlSet\\Control\\Class\\";
    DWORD nb_allocated = 2, i = 0, idx_devinfo = 0;
    struct display_adapter *ret, *tmp;
    HDEVINFO devs;
    SP_DEVINFO_DATA dev_info = { .cbSize = sizeof(SP_DEVINFO_DATA) };

    if (!(ret = malloc( nb_allocated * sizeof(*ret) ))) return NULL;

#ifdef __LIBERNT__
    if ((devs = SetupDiGetClassDevsW( &GUID_DEVCLASS_DISPLAY, NULL, NULL, DIGCF_PRESENT )) == INVALID_HANDLE_VALUE)
    {
        free( ret );
        return NULL;
    }
#else
    if ((devs = SetupDiGetClassDevsW( &GUID_DEVCLASS_DISPLAY, NULL, NULL, DIGCF_PRESENT )) == INVALID_HANDLE_VALUE) return NULL;
#endif

    while(SetupDiEnumDeviceInfo( devs, idx_devinfo++, &dev_info ))
    {
        WCHAR *driver, *instance_id;
        UINT key_len;
        WCHAR *key_path;
        HKEY key_instance;
        DWORD size;

        SetupDiGetDeviceInstanceIdW( devs, &dev_info, NULL, 0, &size );
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) continue;
        if (!(instance_id = malloc( size * sizeof(*instance_id) ))) continue;
        if (!SetupDiGetDeviceInstanceIdW( devs, &dev_info, instance_id, size, NULL ))
        {
            free( instance_id );
            continue;
        }
        if (!(driver = get_string_devprop( devs, &dev_info, &DEVPKEY_Device_Driver )))
        {
            free( instance_id );
            continue;
        }

        key_len = wcslen( class_prefix ) + wcslen( driver ) + 1;
        if (!(key_path = calloc( sizeof(WCHAR), key_len )))
        {
            free( driver );
            free( instance_id );
            continue;
        }

        swprintf( key_path, key_len, L"%s%s", class_prefix, driver );
        free( driver );

        if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, key_path, 0, KEY_QUERY_VALUE, &key_instance ))
        {
            free( instance_id );
            free( key_path );
            continue;
        }

        free( key_path );

        ret[i].driver_date = get_reg_value( key_instance, L"DriverDate" );
        ret[i].driver_desc = get_reg_value( key_instance, L"DriverDesc" );
        ret[i].driver_version = get_reg_value( key_instance, L"DriverVersion" );
        ret[i].pnpdevice_id = instance_id;
        ret[i].dac_type = get_reg_value( key_instance, L"HardwareInformation.DacType" );
        ret[i].memory_size = get_reg_value_dword( key_instance, L"HardwareInformation.MemorySize" );
        if (++i >= nb_allocated)
        {
            nb_allocated *= 2;
            if ((tmp = realloc( ret, nb_allocated * sizeof(*ret) ))) ret = tmp;
            else
            {
                while (--i)
                {
                    free( ret[i].driver_date );
                    free( ret[i].driver_desc );
                    free( ret[i].driver_version );
                    free( ret[i].pnpdevice_id );
                    free( ret[i].dac_type );
                }
                RegCloseKey( key_instance );
                goto done;
            }
        }
        RegCloseKey( key_instance );
    }

done:
    SetupDiDestroyDeviceInfoList( devs );
    if (!i)
    {
        free( ret );
        ret = NULL;
    }
    *count = i;
    return ret;
}

#define HW_VENDOR_AMD    0x1002
#define HW_VENDOR_NVIDIA 0x10de
#define HW_VENDOR_INTEL  0x8086
#define HW_VENDOR_WINE   0x0000

static DWORD get_adapter_vendor_id( const WCHAR *desc )
{
    if (!desc) return HW_VENDOR_WINE;
    if (wcsstr( desc, L"AMD" )) return HW_VENDOR_AMD;
    if (wcsstr( desc, L"NVIDIA" )) return HW_VENDOR_NVIDIA;
    if (wcsstr( desc, L"Intel" )) return HW_VENDOR_INTEL;
    return HW_VENDOR_WINE;
}

static const WCHAR *get_videocontroller_installeddriver( const WCHAR *desc )
{
    DWORD vendor_id = get_adapter_vendor_id( desc );
    if (vendor_id == HW_VENDOR_AMD) return L"aticfx32.dll";
    if (vendor_id == HW_VENDOR_NVIDIA) return L"nvd3dum.dll";
    if (vendor_id == HW_VENDOR_INTEL) return L"igdudim32.dll";
    return L"wine.dll";
}

static const WCHAR *convert_driverdate( const WCHAR *date )
{
    static const WCHAR fmtW[] = L"%04u%02u%02u000000.000000-000";
    UINT len = ARRAY_SIZE(fmtW), year, month, day;
    WCHAR *ret;

    if (!date) return NULL;
    if (swscanf( date, L"%02u-%02u-%04u", &month, &day, &year ) != 3) return NULL;
    if (!(ret = malloc( len * sizeof(WCHAR) ))) return NULL;
    swprintf( ret, len, fmtW, year, month, day );
    return ret;
}

static enum fill_status fill_videocontroller( struct table *table, const struct expr *cond )
{
    struct record_videocontroller *rec;
    struct display_adapter *adapters;
    UINT count, i, offset = 0, row = 0, hres = 1024, vres = 768;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    WCHAR mode[44], device_id[32];

#ifdef __LIBERNT__
    if (!(adapters = get_display_adapters( &count )))
    {
        table->num_rows = 0;
        return status;
    }
#else
    if (!(adapters = get_display_adapters( &count ))) return FILL_STATUS_FAILED;
#endif
    if (!resize_table( table, count, sizeof(*rec) ))
    {
        free( adapters );
        return FILL_STATUS_FAILED;
    }

    for (i = 0; i < count; i++)
    {
        rec = (struct record_videocontroller *)(table->data + offset);
        rec->adapter_compatibility = L"(Standard display types)";
        rec->adapter_dactype       = adapters[i].dac_type;
        rec->adapter_ram           = adapters[i].memory_size;
        rec->availability          = 3; /* Running or Full Power */
        rec->caption               = adapters[i].driver_desc;
        rec->current_bitsperpixel  = get_bitsperpixel( &hres, &vres );
        rec->current_horizontalres = hres;
        rec->current_scanmode      = 2; /* Unknown */
        rec->current_verticalres   = vres;
        rec->description           = wcsdup( rec->caption );
        swprintf( device_id, ARRAY_SIZE( device_id ), L"VideoController%u", i + 1 );
        rec->device_id             = wcsdup( device_id );
        rec->driverdate            = convert_driverdate( adapters[i].driver_date );
        free( adapters[i].driver_date );
        rec->driverversion         = adapters[i].driver_version;
        rec->installeddriver       = get_videocontroller_installeddriver( adapters[i].driver_desc );
        rec->name                  = wcsdup( rec->caption );
        rec->pnpdevice_id          = adapters[i].pnpdevice_id;
        rec->status                = L"OK";
        rec->videoarchitecture     = 2; /* Unknown */
        rec->videomemorytype       = 2; /* Unknown */
        swprintf( mode, ARRAY_SIZE( mode ), L"%u x %u x %I64u colors", hres, vres, (UINT64)1 << rec->current_bitsperpixel );
        rec->videomodedescription  = wcsdup( mode );
        rec->videoprocessor        = wcsdup( rec->caption );
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;

    free( adapters );
    return status;
}

static WCHAR *get_volume_driveletter( const WCHAR *volume )
{
    DWORD len = 0;
    WCHAR *ret;

    if (!GetVolumePathNamesForVolumeNameW( volume, NULL, 0, &len ) && GetLastError() != ERROR_MORE_DATA) return NULL;
    if (!(ret = malloc( len * sizeof(WCHAR) ))) return NULL;
    if (!GetVolumePathNamesForVolumeNameW( volume, ret, len, &len ) || !wcschr( ret, ':' ))
    {
        free( ret );
        return NULL;
    }
    wcschr( ret, ':' )[1] = 0;
    return ret;
}

#ifdef __LIBERNT__
struct wbemprox_fs_control_information
{
    LARGE_INTEGER FreeSpaceStartFiltering;
    LARGE_INTEGER FreeSpaceThreshold;
    LARGE_INTEGER FreeSpaceStopFiltering;
    LARGE_INTEGER DefaultQuotaThreshold;
    LARGE_INTEGER DefaultQuotaLimit;
    ULONG         FileSystemControlFlags;
};

#define WBEMPROX_FILE_VC_QUOTA_MASK        0x00000003
#define WBEMPROX_FILE_VC_QUOTAS_INCOMPLETE 0x00000100
#define WBEMPROX_FILE_VC_QUOTAS_REBUILDING 0x00000200
#define WBEMPROX_VOLUME_IS_DIRTY           0x00000001

static BOOL get_volume_nt_name( const WCHAR *volume, WCHAR *buf, DWORD len )
{
    WCHAR name[MAX_PATH];
    size_t count = wcslen( volume );

    if (count < 6 || count >= ARRAY_SIZE( name ) || wcsncmp( volume, L"\\\\?\\", 4 )) return FALSE;
    memcpy( name, volume + 4, (count - 4) * sizeof(WCHAR) );
    name[count - 4] = 0;
    if (name[count - 5] == '\\') name[count - 5] = 0;
    return QueryDosDeviceW( name, buf, len ) != 0;
}

static int get_volume_dirty( const WCHAR *volume )
{
    WCHAR name[MAX_PATH];
    size_t count = wcslen( volume );
    ULONG flags = 0;
    DWORD bytes;
    HANDLE handle;
    BOOL ret;

    if (!count || count >= ARRAY_SIZE( name )) return WBEMPROX_NULL_BOOLEAN;
    wcscpy( name, volume );
    if (name[count - 1] == '\\') name[count - 1] = 0;
    handle = CreateFileW( name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
    if (handle == INVALID_HANDLE_VALUE) return WBEMPROX_NULL_BOOLEAN;
    ret = DeviceIoControl( handle, FSCTL_IS_VOLUME_DIRTY, NULL, 0, &flags, sizeof(flags), &bytes, NULL );
    CloseHandle( handle );
    if (!ret) return WBEMPROX_NULL_BOOLEAN;
    return (flags & WBEMPROX_VOLUME_IS_DIRTY) ? -1 : 0;
}

static void get_volume_quota_state( const WCHAR *volume, struct record_volume *rec )
{
    struct wbemprox_fs_control_information info;
    IO_STATUS_BLOCK io;
    HANDLE handle;
    NTSTATUS status;

    handle = CreateFileW( volume, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL );
    if (handle == INVALID_HANDLE_VALUE) return;
    status = NtQueryVolumeInformationFile( handle, &io, &info, sizeof(info), FileFsControlInformation );
    CloseHandle( handle );
    if (status) return;
    rec->quotasenabled    = (info.FileSystemControlFlags & WBEMPROX_FILE_VC_QUOTA_MASK) ? -1 : 0;
    rec->quotasincomplete = (info.FileSystemControlFlags & WBEMPROX_FILE_VC_QUOTAS_INCOMPLETE) ? -1 : 0;
    rec->quotasrebuilding = (info.FileSystemControlFlags & WBEMPROX_FILE_VC_QUOTAS_REBUILDING) ? -1 : 0;
}

static void fill_volume_filesystem( struct record_volume *rec, const WCHAR *volume, const WCHAR *boot_volume,
                                    const WCHAR *system_partition )
{
    WCHAR fs[MAX_PATH], label[MAX_PATH], file[MAX_PATH], nt_name[MAX_PATH];
    DWORD serial, max_length, flags, sectors, bytes, free_clusters, clusters, attrs;
    ULARGE_INTEGER total, free;

    rec->blocksize = rec->capacity = rec->freespace = ~0ull;
    rec->bootvolume = rec->compressed = rec->dirtybitset = rec->indexingenabled = WBEMPROX_NULL_BOOLEAN;
    rec->pagefilepresent = rec->quotasenabled = rec->quotasincomplete = rec->quotasrebuilding = WBEMPROX_NULL_BOOLEAN;
    rec->supportsdiskquotas = rec->supportsfilebasedcompression = rec->systemvolume = WBEMPROX_NULL_BOOLEAN;
    rec->maximumfilenamelength = rec->serialnumber = WBEMPROX_NULL_UINT32;
    rec->filesystem = rec->label = NULL;

    if (!GetVolumeInformationW( volume, label, ARRAY_SIZE( label ), &serial, &max_length, &flags, fs, ARRAY_SIZE( fs ) ) ||
        !fs[0] || !wcsicmp( fs, L"RAW" ))
        return;

    rec->filesystem            = wcsdup( fs );
    rec->label                 = wcsdup( label );
    rec->serialnumber          = serial;
    rec->maximumfilenamelength = max_length;
    if (GetDiskFreeSpaceExW( volume, NULL, &total, &free ))
    {
        rec->capacity  = total.QuadPart;
        rec->freespace = free.QuadPart;
    }
    if (GetDiskFreeSpaceW( volume, &sectors, &bytes, &free_clusters, &clusters ))
        rec->blocksize = (UINT64)sectors * bytes;
    rec->bootvolume   = !wcsicmp( volume, boot_volume ) ? -1 : 0;
    rec->systemvolume = (system_partition[0] && get_volume_nt_name( volume, nt_name, ARRAY_SIZE( nt_name ) ) &&
                         !wcsicmp( nt_name, system_partition )) ? -1 : 0;
    swprintf( file, ARRAY_SIZE( file ), L"%spagefile.sys", volume );
    rec->pagefilepresent              = GetFileAttributesW( file ) != INVALID_FILE_ATTRIBUTES ? -1 : 0;
    rec->dirtybitset                  = get_volume_dirty( volume );
    rec->supportsdiskquotas           = (flags & FILE_VOLUME_QUOTAS) ? -1 : 0;
    rec->supportsfilebasedcompression = (flags & FILE_FILE_COMPRESSION) ? -1 : 0;

    attrs = GetFileAttributesW( volume );
    if ((flags & FILE_FILE_COMPRESSION) && attrs != INVALID_FILE_ATTRIBUTES)
        rec->compressed = (attrs & FILE_ATTRIBUTE_COMPRESSED) ? -1 : 0;
    if (flags & FILE_VOLUME_QUOTAS)
    {
        if (attrs != INVALID_FILE_ATTRIBUTES)
            rec->indexingenabled = (attrs & FILE_ATTRIBUTE_NOT_CONTENT_INDEXED) ? 0 : -1;
        get_volume_quota_state( volume, rec );
    }
}

static enum fill_status fill_volume( struct table *table, const struct expr *cond )
{
    struct record_volume *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, offset = 0;
    WCHAR path[MAX_PATH], root[MAX_PATH], boot_volume[MAX_PATH], system_partition[MAX_PATH];
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size;
    HANDLE handle;

    if (!resize_table( table, 2, sizeof(*rec) )) return FILL_STATUS_FAILED;

    size = ARRAY_SIZE( computer );
    if (!GetComputerNameW( computer, &size )) computer[0] = 0;
    if (!GetWindowsDirectoryW( path, ARRAY_SIZE( path ) ) || !GetVolumePathNameW( path, root, ARRAY_SIZE( root ) ) ||
        !GetVolumeNameForVolumeMountPointW( root, boot_volume, ARRAY_SIZE( boot_volume ) ))
        boot_volume[0] = 0;
    size = sizeof( system_partition );
    if (RegGetValueW( HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", L"SystemPartition", RRF_RT_REG_SZ, NULL,
                      system_partition, &size ))
        system_partition[0] = 0;

    handle = FindFirstVolumeW( path, ARRAY_SIZE(path) );
    while (handle != INVALID_HANDLE_VALUE)
    {
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            FindVolumeClose( handle );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_volume *)(table->data + offset);
        rec->automount   = -1;
        rec->deviceid    = wcsdup( path );
        rec->driveletter = get_volume_driveletter( path );
        if (rec->driveletter)
        {
            swprintf( root, ARRAY_SIZE( root ), L"%s\\", rec->driveletter );
            rec->caption = wcsdup( root );
        }
        else
            rec->caption = wcsdup( path );
        rec->name       = wcsdup( rec->caption );
        rec->drivetype  = GetDriveTypeW( path );
        rec->systemname = wcsdup( computer );
        fill_volume_filesystem( rec, path, boot_volume, system_partition );

        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else
        {
            offset += sizeof(*rec);
            row++;
        }

        if (!FindNextVolumeW( handle, path, ARRAY_SIZE(path) ))
        {
            FindVolumeClose( handle );
            handle = INVALID_HANDLE_VALUE;
        }
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#else
static enum fill_status fill_volume( struct table *table, const struct expr *cond )
{
    struct record_volume *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT row = 0, offset = 0;
    WCHAR path[MAX_PATH];
    HANDLE handle;

    if (!resize_table( table, 2, sizeof(*rec) )) return FILL_STATUS_FAILED;

    handle = FindFirstVolumeW( path, ARRAY_SIZE(path) );
    while (handle != INVALID_HANDLE_VALUE)
    {
        if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

        rec = (struct record_volume *)(table->data + offset);
        rec->deviceid    = wcsdup( path );
        rec->driveletter = get_volume_driveletter( path );

        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else
        {
            offset += sizeof(*rec);
            row++;
        }

        if (!FindNextVolumeW( handle, path, ARRAY_SIZE(path) ))
        {
            FindVolumeClose( handle );
            handle = INVALID_HANDLE_VALUE;
        }
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

#define MAX_THERMAL_ZONE_COUNT 32
#define MAX_FAN_COUNT          32

struct thermal_zone_data
{
    WCHAR *name;
    ULONG current_temperature;
    ULONG passive_trip_point;
};

struct fan_data
{
    WCHAR *name;
    WCHAR *pnp_device_id;
    ULONG control;
    ULONG speed;
    BOOL status_valid;
};

static WCHAR *get_device_registry_string( HDEVINFO devices, SP_DEVINFO_DATA *device,
                                          DWORD property )
{
    DWORD type = REG_NONE, size = 0;
    WCHAR *ret;

    if (SetupDiGetDeviceRegistryPropertyW( devices, device, property, &type, NULL, 0, &size ) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        (type != REG_SZ && type != REG_MULTI_SZ))
        return NULL;
    if (!(ret = malloc( size ))) return NULL;
    if (!SetupDiGetDeviceRegistryPropertyW( devices, device, property, &type, (BYTE *)ret, size, NULL ))
    {
        free( ret );
        return NULL;
    }
    return ret;
}

static WCHAR *get_device_instance_id( HDEVINFO devices, SP_DEVINFO_DATA *device )
{
    DWORD size = 0;
    WCHAR *ret;

    SetupDiGetDeviceInstanceIdW( devices, device, NULL, 0, &size );
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return NULL;
    if (!(ret = malloc( size * sizeof(*ret) ))) return NULL;
    if (!SetupDiGetDeviceInstanceIdW( devices, device, ret, size, NULL ))
    {
        free( ret );
        return NULL;
    }
    return ret;
}

static WCHAR *get_device_name( HDEVINFO devices, SP_DEVINFO_DATA *device,
                               const WCHAR *fallback, UINT index )
{
    WCHAR *ret, name[64];

    if ((ret = get_device_registry_string( devices, device, SPDRP_FRIENDLYNAME ))) return ret;
    if ((ret = get_device_registry_string( devices, device, SPDRP_DEVICEDESC ))) return ret;
    swprintf( name, ARRAY_SIZE(name), L"%s %u", fallback, index );
    return wcsdup( name );
}

static SP_DEVICE_INTERFACE_DETAIL_DATA_W *get_device_interface_detail(
    HDEVINFO devices, SP_DEVICE_INTERFACE_DATA *interface_data, SP_DEVINFO_DATA *device_data )
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    DWORD size;

    SetupDiGetDeviceInterfaceDetailW( devices, interface_data, NULL, 0, &size, NULL );
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
        return NULL;
    if (!(detail = malloc( size ))) return NULL;
    detail->cbSize = sizeof(*detail);
    if (!SetupDiGetDeviceInterfaceDetailW( devices, interface_data, detail, size, NULL, device_data ))
    {
        free( detail );
        return NULL;
    }
    return detail;
}

static UINT get_thermal_zones( struct thermal_zone_data *zones, UINT capacity )
{
    SP_DEVICE_INTERFACE_DATA interface_data = { .cbSize = sizeof(interface_data) };
    HDEVINFO devices;
    UINT count = 0, index;

    devices = SetupDiGetClassDevsW( &GUID_DEVICE_THERMAL_ZONE, NULL, NULL,
                                    DIGCF_PRESENT | DIGCF_DEVICEINTERFACE );
    if (devices == INVALID_HANDLE_VALUE) return 0;

    for (index = 0; count < capacity; index++)
    {
        SP_DEVINFO_DATA device_data = { .cbSize = sizeof(device_data) };
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
        THERMAL_INFORMATION info;
        ULONG stamp = (ULONG)-1;
        DWORD returned;
        HANDLE handle;

        if (!SetupDiEnumDeviceInterfaces( devices, NULL, &GUID_DEVICE_THERMAL_ZONE,
                                          index, &interface_data ))
            break;
        if (!(detail = get_device_interface_detail( devices, &interface_data, &device_data ))) continue;
        handle = CreateFileW( detail->DevicePath, GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
        free( detail );
        if (handle == INVALID_HANDLE_VALUE) continue;

        memset( &info, 0, sizeof(info) );
        returned = 0;
        if (DeviceIoControl( handle, IOCTL_THERMAL_QUERY_INFORMATION,
                             &stamp, sizeof(stamp), &info, sizeof(info),
                             &returned, NULL ) &&
            returned >= FIELD_OFFSET(THERMAL_INFORMATION, ActiveTripPoint) &&
            info.CurrentTemperature != (ULONG)-1)
        {
            zones[count].name = get_device_name( devices, &device_data,
                                                 L"Thermal Zone", index );
            zones[count].current_temperature = info.CurrentTemperature;
            zones[count].passive_trip_point = info.PassiveTripPoint;
            count++;
        }
        CloseHandle( handle );
    }

    SetupDiDestroyDeviceInfoList( devices );
    return count;
}

static BOOL get_acpi_integer( const ACPI_EVAL_OUTPUT_BUFFER *output, DWORD returned,
                              UINT index, ULONG *value )
{
    const ACPI_METHOD_ARGUMENT *argument;
    const BYTE *end;
    UINT current;

    if (returned < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) ||
        output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE ||
        output->Length < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) ||
        output->Length > returned)
        return FALSE;

    argument = output->Argument;
    end = (const BYTE *)output + output->Length;
    if (output->Count == 1)
    {
        if ((const BYTE *)argument > end ||
            end - (const BYTE *)argument < FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) ||
            argument->Type != ACPI_METHOD_ARGUMENT_PACKAGE ||
            argument->DataLength > end - argument->Data)
            return FALSE;
        end = argument->Data + argument->DataLength;
        argument = (const ACPI_METHOD_ARGUMENT *)argument->Data;
    }
    else if (index >= output->Count) return FALSE;

    for (current = 0; current <= index; current++)
    {
        SIZE_T length;

        if ((const BYTE *)argument > end ||
            end - (const BYTE *)argument < FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data))
            return FALSE;
        length = ACPI_METHOD_ARGUMENT_LENGTH( argument->DataLength );
        if (length > end - (const BYTE *)argument) return FALSE;
        if (current == index)
        {
            if (argument->Type != ACPI_METHOD_ARGUMENT_INTEGER ||
                argument->DataLength < sizeof(ULONG))
                return FALSE;
            *value = argument->Argument;
            return TRUE;
        }
        argument = (const ACPI_METHOD_ARGUMENT *)((const BYTE *)argument + length);
    }
    return FALSE;
}

static BOOL get_fan_status( HANDLE handle, ULONG *control, ULONG *speed )
{
    ACPI_EVAL_INPUT_BUFFER input;
    BYTE output_buffer[256];
    ACPI_EVAL_OUTPUT_BUFFER *output = (ACPI_EVAL_OUTPUT_BUFFER *)output_buffer;
    DWORD returned;

    memset( &input, 0, sizeof(input) );
    memset( output_buffer, 0, sizeof(output_buffer) );
    input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    memcpy( input.MethodName, "_FST", sizeof(input.MethodName) );
    if (!DeviceIoControl( handle, IOCTL_ACPI_EVAL_METHOD, &input, sizeof(input),
                          output, sizeof(output_buffer), &returned, NULL ))
        return FALSE;
    return get_acpi_integer( output, returned, 1, control ) &&
           get_acpi_integer( output, returned, 2, speed );
}

static UINT get_fans( struct fan_data *fans, UINT capacity )
{
    SP_DEVICE_INTERFACE_DATA interface_data = { .cbSize = sizeof(interface_data) };
    HDEVINFO devices;
    UINT count = 0, index;

    devices = SetupDiGetClassDevsW( &GUID_DEVICE_FAN, NULL, NULL,
                                    DIGCF_PRESENT | DIGCF_DEVICEINTERFACE );
    if (devices == INVALID_HANDLE_VALUE) return 0;

    for (index = 0; count < capacity; index++)
    {
        SP_DEVINFO_DATA device_data = { .cbSize = sizeof(device_data) };
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
        HANDLE handle;

        if (!SetupDiEnumDeviceInterfaces( devices, NULL, &GUID_DEVICE_FAN,
                                          index, &interface_data ))
            break;
        if (!(detail = get_device_interface_detail( devices, &interface_data, &device_data ))) continue;
        handle = CreateFileW( detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
        free( detail );

        fans[count].name = get_device_name( devices, &device_data, L"ACPI Fan", index );
        fans[count].pnp_device_id = get_device_instance_id( devices, &device_data );
        if (!fans[count].name)
        {
            free( fans[count].pnp_device_id );
            fans[count].pnp_device_id = NULL;
            if (handle != INVALID_HANDLE_VALUE) CloseHandle( handle );
            continue;
        }
        fans[count].control = (ULONG)-1;
        fans[count].speed = (ULONG)-1;
        if (handle != INVALID_HANDLE_VALUE)
        {
            fans[count].status_valid = get_fan_status( handle, &fans[count].control,
                                                       &fans[count].speed );
            CloseHandle( handle );
        }
        count++;
    }

    SetupDiDestroyDeviceInfoList( devices );
    return count;
}

static enum fill_status fill_fan( struct table *table, const struct expr *cond )
{
    struct fan_data fans[MAX_FAN_COUNT] = {0};
    struct record_fan *rec;
    WCHAR text[64];
    UINT count, i, offset = 0, row = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!(count = get_fans( fans, ARRAY_SIZE(fans) )))
    {
        table->num_rows = 0;
        return status;
    }
    if (!resize_table( table, count, sizeof(*rec) )) goto failed;

    for (i = 0; i < count; i++)
    {
        rec = (struct record_fan *)(table->data + offset);
        rec->active_cooling = -1;
        rec->availability = 3; /* Running or Full Power */
        rec->caption = fans[i].name;
        fans[i].name = NULL;
        rec->creation_class_name = L"Win32_Fan";
        rec->description = wcsdup( rec->caption );
        if (fans[i].status_valid && fans[i].speed != (ULONG)-1)
            rec->desired_speed = fans[i].speed;
        if (fans[i].pnp_device_id)
            rec->device_id = wcsdup( fans[i].pnp_device_id );
        else
        {
            swprintf( text, ARRAY_SIZE(text), L"Fan%u", i );
            rec->device_id = wcsdup( text );
        }
        rec->name = wcsdup( rec->caption );
        rec->pnp_device_id = fans[i].pnp_device_id;
        fans[i].pnp_device_id = NULL;
        rec->status = fans[i].status_valid ? L"OK" : L"Unknown";
        rec->status_info = fans[i].status_valid && fans[i].control == 0 ? 4 : 3;
        rec->system_class_name = L"Win32_ComputerSystem";
        rec->system_name = get_computername();
        rec->variable_speed = fans[i].status_valid && fans[i].control != (ULONG)-1;

        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    for (i = 0; i < count; i++)
    {
        free( fans[i].name );
        free( fans[i].pnp_device_id );
    }
    return status;

failed:
    for (i = 0; i < count; i++)
    {
        free( fans[i].name );
        free( fans[i].pnp_device_id );
    }
    return FILL_STATUS_FAILED;
}

static enum fill_status fill_thermalzoneinformation( struct table *table,
                                                     const struct expr *cond )
{
    struct thermal_zone_data zones[MAX_THERMAL_ZONE_COUNT] = {0};
    struct record_thermalzoneinformation *rec;
    LARGE_INTEGER counter, frequency;
    ULARGE_INTEGER system_time;
    FILETIME file_time;
    WCHAR name[32];
    UINT count, i, offset = 0, row = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!(count = get_thermal_zones( zones, ARRAY_SIZE(zones) )))
    {
        table->num_rows = 0;
        return status;
    }
    if (!resize_table( table, count, sizeof(*rec) )) goto failed;

    QueryPerformanceFrequency( &frequency );
    QueryPerformanceCounter( &counter );
    GetSystemTimeAsFileTime( &file_time );
    system_time.LowPart = file_time.dwLowDateTime;
    system_time.HighPart = file_time.dwHighDateTime;

    for (i = 0; i < count; i++)
    {
        rec = (struct record_thermalzoneinformation *)(table->data + offset);
        rec->caption = L"Thermal Zone Information";
        rec->description = L"Thermal Zone Information";
        rec->frequency_object = frequency.QuadPart;
        rec->frequency_perftime = frequency.QuadPart;
        rec->frequency_sys100ns = 10000000;
        rec->high_precision_temperature = zones[i].current_temperature;
        if (zones[i].name)
        {
            rec->name = zones[i].name;
            zones[i].name = NULL;
        }
        else
        {
            swprintf( name, ARRAY_SIZE(name), L"ThermalZone%u", i );
            rec->name = wcsdup( name );
        }
        rec->percent_passive_limit = 100;
        rec->temperature = (zones[i].current_temperature + 5) / 10;
        if (zones[i].passive_trip_point != (ULONG)-1 &&
            zones[i].current_temperature >= zones[i].passive_trip_point)
            rec->throttle_reasons = 1;
        rec->timestamp_object = counter.QuadPart;
        rec->timestamp_perftime = counter.QuadPart;
        rec->timestamp_sys100ns = system_time.QuadPart;

        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    for (i = 0; i < count; i++) free( zones[i].name );
    return status;

failed:
    for (i = 0; i < count; i++) free( zones[i].name );
    return FILL_STATUS_FAILED;
}

#ifdef __LIBERNT__
static enum fill_status fill_sounddevice( struct table *table, const struct expr *cond )
{
    struct record_sounddevice *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SP_DEVINFO_DATA device;
    ULONG dev_status, problem;
    UINT i, row = 0, offset = 0;
    HDEVINFO devices;
    WCHAR *name;

    devices = SetupDiGetClassDevsW( &GUID_DEVCLASS_MEDIA, NULL, NULL, DIGCF_PRESENT );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;

    device.cbSize = sizeof(device);
    for (i = 0; SetupDiEnumDeviceInfo( devices, i, &device ); i++)
    {
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            SetupDiDestroyDeviceInfoList( devices );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_sounddevice *)(table->data + offset);
        rec->description = get_device_registry_string( devices, &device, SPDRP_DEVICEDESC );
        if (!(name = get_device_registry_string( devices, &device, SPDRP_FRIENDLYNAME )) && rec->description)
            name = wcsdup( rec->description );
        rec->name         = name;
        rec->caption      = name ? wcsdup( name ) : NULL;
        rec->productname  = name ? wcsdup( name ) : NULL;
        rec->deviceid     = get_device_instance_id( devices, &device );
        if (rec->deviceid) wcsupr( (WCHAR *)rec->deviceid );
        rec->pnpdeviceid  = rec->deviceid ? wcsdup( rec->deviceid ) : NULL;
        rec->manufacturer = get_device_registry_string( devices, &device, SPDRP_MFG );
        if (CM_Get_DevNode_Status( &dev_status, &problem, device.DevInst, 0 ) == CR_SUCCESS && problem)
            rec->status = L"Error";
        else
            rec->status = L"OK";
        rec->statusinfo = 3;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    SetupDiDestroyDeviceInfoList( devices );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static UINT32 get_max_baud_rate( const COMMPROP *prop )
{
    static const struct { DWORD flag; UINT32 rate; } rates[] =
    {
        { BAUD_128K, 128000 }, { BAUD_115200, 115200 }, { BAUD_57600, 57600 }, { BAUD_56K, 56000 },
        { BAUD_38400, 38400 }, { BAUD_19200, 19200 }, { BAUD_14400, 14400 }, { BAUD_9600, 9600 },
        { BAUD_7200, 7200 }, { BAUD_4800, 4800 }, { BAUD_2400, 2400 }, { BAUD_1800, 1800 }, { BAUD_1200, 1200 },
        { BAUD_600, 600 }, { BAUD_300, 300 }, { BAUD_150, 150 }, { BAUD_134_5, 134 }, { BAUD_110, 110 },
        { BAUD_075, 75 },
    };
    DWORD flags = prop->dwMaxBaud == BAUD_USER ? prop->dwSettableBaud : prop->dwMaxBaud;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(rates); i++) if (flags & rates[i].flag) return rates[i].rate;
    return WBEMPROX_NULL_UINT32;
}

static const WCHAR *get_serial_provider_type( DWORD type )
{
    switch (type)
    {
    case PST_RS232:          return L"RS232 Serial Port";
    case PST_PARALLELPORT:   return L"Parallel Port";
    case PST_RS422:          return L"RS422 Port";
    case PST_RS423:          return L"RS423 Port";
    case PST_RS449:          return L"RS449 Port";
    case PST_MODEM:          return L"Modem Device";
    case PST_FAX:            return L"FAX Device";
    case PST_SCANNER:        return L"Scanner Device";
    case PST_NETWORK_BRIDGE: return L"Network Bridge";
    case PST_LAT:            return L"LAT Protocol";
    case PST_TCPIP_TELNET:   return L"TCP/IP TelNet";
    case PST_X25:            return L"X.25";
    default:                 return L"Unspecified";
    }
}

/* A port that another program holds open cannot be asked: its capabilities are left out. */
static void fill_serialport_capabilities( struct record_serialport *rec, const WCHAR *port )
{
    COMMPROP prop = { sizeof(prop) };
    WCHAR path[32];
    HANDLE file;
    BOOL ret;

    swprintf( path, ARRAY_SIZE(path), L"\\\\.\\%s", port );
    file = CreateFileW( path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL );
    ret = file != INVALID_HANDLE_VALUE && GetCommProperties( file, &prop );
    if (file != INVALID_HANDLE_VALUE) CloseHandle( file );
    if (!ret)
    {
        rec->binary                    = WBEMPROX_NULL_BOOLEAN;
        rec->max_baud_rate             = WBEMPROX_NULL_UINT32;
        rec->max_input_buffer          = WBEMPROX_NULL_UINT32;
        rec->max_output_buffer         = WBEMPROX_NULL_UINT32;
        rec->settable_baud             = WBEMPROX_NULL_BOOLEAN;
        rec->settable_databits         = WBEMPROX_NULL_BOOLEAN;
        rec->settable_flow             = WBEMPROX_NULL_BOOLEAN;
        rec->settable_parity           = WBEMPROX_NULL_BOOLEAN;
        rec->settable_parity_check     = WBEMPROX_NULL_BOOLEAN;
        rec->settable_rlsd             = WBEMPROX_NULL_BOOLEAN;
        rec->settable_stopbits         = WBEMPROX_NULL_BOOLEAN;
        rec->supports_16bit            = WBEMPROX_NULL_BOOLEAN;
        rec->supports_dtrdsr           = WBEMPROX_NULL_BOOLEAN;
        rec->supports_elapsed_timeouts = WBEMPROX_NULL_BOOLEAN;
        rec->supports_int_timeouts     = WBEMPROX_NULL_BOOLEAN;
        rec->supports_parity_check     = WBEMPROX_NULL_BOOLEAN;
        rec->supports_rlsd             = WBEMPROX_NULL_BOOLEAN;
        rec->supports_rtscts           = WBEMPROX_NULL_BOOLEAN;
        rec->supports_special_chars    = WBEMPROX_NULL_BOOLEAN;
        rec->supports_xonxoff          = WBEMPROX_NULL_BOOLEAN;
        rec->supports_xonxoffset       = WBEMPROX_NULL_BOOLEAN;
        return;
    }
    rec->binary                    = -1;
    rec->max_baud_rate             = get_max_baud_rate( &prop );
    rec->max_input_buffer          = prop.dwMaxRxQueue;
    rec->max_output_buffer         = prop.dwMaxTxQueue;
    rec->provider_type             = get_serial_provider_type( prop.dwProvSubType );
    rec->settable_baud             = (prop.dwSettableParams & SP_BAUD) ? -1 : 0;
    rec->settable_databits         = (prop.dwSettableParams & SP_DATABITS) ? -1 : 0;
    rec->settable_flow             = (prop.dwSettableParams & SP_HANDSHAKING) ? -1 : 0;
    rec->settable_parity           = (prop.dwSettableParams & SP_PARITY) ? -1 : 0;
    rec->settable_parity_check     = (prop.dwSettableParams & SP_PARITY_CHECK) ? -1 : 0;
    rec->settable_rlsd             = (prop.dwSettableParams & SP_RLSD) ? -1 : 0;
    rec->settable_stopbits         = (prop.dwSettableParams & SP_STOPBITS) ? -1 : 0;
    rec->supports_16bit            = (prop.dwProvCapabilities & PCF_16BITMODE) ? -1 : 0;
    rec->supports_dtrdsr           = (prop.dwProvCapabilities & PCF_DTRDSR) ? -1 : 0;
    rec->supports_elapsed_timeouts = (prop.dwProvCapabilities & PCF_TOTALTIMEOUTS) ? -1 : 0;
    rec->supports_int_timeouts     = (prop.dwProvCapabilities & PCF_INTTIMEOUTS) ? -1 : 0;
    rec->supports_parity_check     = (prop.dwProvCapabilities & PCF_PARITY_CHECK) ? -1 : 0;
    rec->supports_rlsd             = (prop.dwProvCapabilities & PCF_RLSD) ? -1 : 0;
    rec->supports_rtscts           = (prop.dwProvCapabilities & PCF_RTSCTS) ? -1 : 0;
    rec->supports_special_chars    = (prop.dwProvCapabilities & PCF_SPECIALCHARS) ? -1 : 0;
    rec->supports_xonxoff          = (prop.dwProvCapabilities & PCF_XONXOFF) ? -1 : 0;
    rec->supports_xonxoffset       = (prop.dwProvCapabilities & PCF_SETXCHAR) ? -1 : 0;
}

static WCHAR *get_serial_port_name( HDEVINFO devices, SP_DEVINFO_DATA *device )
{
    WCHAR name[16] = L"";
    DWORD size = sizeof(name) - sizeof(WCHAR), type;
    HKEY key;
    LSTATUS err;

    key = SetupDiOpenDevRegKey( devices, device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE );
    if (key == INVALID_HANDLE_VALUE) return NULL;
    err = RegQueryValueExW( key, L"PortName", NULL, &type, (BYTE *)name, &size );
    RegCloseKey( key );
    return !err && type == REG_SZ && !wcsnicmp( name, L"COM", 3 ) ? wcsdup( name ) : NULL;
}

static enum fill_status fill_serialport( struct table *table, const struct expr *cond )
{
    static const UINT16 power_capabilities[] = { 1 /* Not Supported */ };
    static const struct array power_array = { sizeof(power_capabilities[0]), ARRAY_SIZE(power_capabilities), (void *)power_capabilities };
    struct record_serialport *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SP_DEVINFO_DATA device;
    ULONG dev_status, problem;
    UINT i, row = 0, offset = 0;
    HDEVINFO devices;
    WCHAR *port;

    devices = SetupDiGetClassDevsW( &GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;

    device.cbSize = sizeof(device);
    for (i = 0; SetupDiEnumDeviceInfo( devices, i, &device ); i++)
    {
        if (!(port = get_serial_port_name( devices, &device ))) continue;
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            free( port );
            SetupDiDestroyDeviceInfoList( devices );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_serialport *)(table->data + offset);
        memset( rec, 0, sizeof(*rec) );
        if (CM_Get_DevNode_Status( &dev_status, &problem, device.DevInst, 0 ) != CR_SUCCESS) problem = 0;
        rec->availability        = 2; /* Unknown */
        rec->config_error        = problem;
        rec->creation_class_name = L"Win32_SerialPort";
        rec->device_id           = port;
        if (!(rec->description = get_device_registry_string( devices, &device, SPDRP_DEVICEDESC )))
            rec->description = wcsdup( L"" );
        if (!(rec->name = get_device_registry_string( devices, &device, SPDRP_FRIENDLYNAME )) && rec->description)
            rec->name = wcsdup( rec->description );
        rec->caption             = rec->name ? wcsdup( rec->name ) : NULL;
        rec->error_cleared       = WBEMPROX_NULL_BOOLEAN;
        rec->last_error          = WBEMPROX_NULL_UINT32;
        rec->max_controlled      = WBEMPROX_NULL_UINT32;
        rec->auto_discovered     = -1;
        rec->pnp_device_id       = get_device_instance_id( devices, &device );
        rec->power_capabilities  = &power_array;
        rec->protocol            = WBEMPROX_NULL_UINT16;
        rec->status              = problem ? L"Error" : L"OK";
        rec->status_info         = 3; /* Enabled */
        rec->system_class_name   = L"Win32_ComputerSystem";
        rec->system_name         = get_computername();
        fill_serialport_capabilities( rec, port );
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    SetupDiDestroyDeviceInfoList( devices );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static BOOL is_usb_child( DEVINST device )
{
    WCHAR class_guid[MAX_GUID_STRING_LEN];
    ULONG size = sizeof(class_guid);
    DEVINST parent;
    GUID class;

    /* A hub or a composite device hangs off a hub or the host controller, the controller itself does not. */
    return CM_Get_Parent( &parent, device, 0 ) == CR_SUCCESS &&
           CM_Get_DevNode_Registry_PropertyW( parent, CM_DRP_CLASSGUID, NULL, class_guid, &size, 0 ) == CR_SUCCESS &&
           SUCCEEDED(CLSIDFromString( class_guid, &class )) && IsEqualGUID( &class, &GUID_DEVCLASS_USB );
}

/* The battery interface excludes AC adapters in the battery setup class.
 * Query the tagged pack, never project the system aggregate onto every row. */
static void read_battery( struct record_battery *rec, const WCHAR *path )
{
    BATTERY_QUERY_INFORMATION query = {0};
    BATTERY_WAIT_STATUS wait = {0};
    BATTERY_INFORMATION info;
    BATTERY_STATUS state;
    DWORD size, timeout = 0;
    HANDLE file;

    rec->battery_status = rec->charge = WBEMPROX_NULL_UINT16;
    rec->design_capacity = rec->full_capacity = WBEMPROX_NULL_UINT32;
    file = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL );
    if (file == INVALID_HANDLE_VALUE) return;

    if (!DeviceIoControl( file, IOCTL_BATTERY_QUERY_TAG, &timeout, sizeof(timeout),
                          &query.BatteryTag, sizeof(query.BatteryTag), &size, NULL ) ||
        size != sizeof(query.BatteryTag) || !query.BatteryTag) goto done;

    query.InformationLevel = BatteryInformation;
    if (!DeviceIoControl( file, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof(query),
                          &info, sizeof(info), &size, NULL ) || size < sizeof(info)) goto done;

    if (!(info.Capabilities & BATTERY_CAPACITY_RELATIVE))
    {
        rec->design_capacity = info.DesignedCapacity;
        rec->full_capacity = info.FullChargedCapacity;
    }
    wait.BatteryTag = query.BatteryTag;
    if (!DeviceIoControl( file, IOCTL_BATTERY_QUERY_STATUS, &wait, sizeof(wait),
                          &state, sizeof(state), &size, NULL ) || size < sizeof(state)) goto done;

    if (info.FullChargedCapacity && info.FullChargedCapacity != BATTERY_UNKNOWN_CAPACITY &&
        state.Capacity != BATTERY_UNKNOWN_CAPACITY)
        rec->charge = min( 100, (UINT64)state.Capacity * 100 / info.FullChargedCapacity );
    if (state.PowerState & BATTERY_CHARGING) rec->battery_status = 6;
    else if (state.PowerState & BATTERY_CRITICAL) rec->battery_status = 5;
    else if (state.PowerState & BATTERY_DISCHARGING) rec->battery_status = 1;
    else if (rec->charge == 100) rec->battery_status = 3;
    else if (state.PowerState & BATTERY_POWER_ON_LINE) rec->battery_status = 2;

done:
    CloseHandle( file );
}

static enum fill_status fill_device_class( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SP_DEVICE_INTERFACE_DATA iface = {sizeof(iface)};
    SP_DEVINFO_DATA dev = {sizeof(dev)};
    const GUID *class;
    HDEVINFO devices;
    UINT i, row = 0, size = sizeof(struct record_device_class);
    DWORD flags = DIGCF_PRESENT;

    if (!wcsicmp( table->name, L"Win32_Keyboard" )) class = &GUID_DEVCLASS_KEYBOARD;
    else if (!wcsicmp( table->name, L"Win32_PointingDevice" )) class = &GUID_DEVCLASS_MOUSE;
    else if (!wcsicmp( table->name, L"Win32_SCSIController" )) class = &GUID_DEVCLASS_SCSIADAPTER;
    else if (!wcsicmp( table->name, L"Win32_USBController" )) class = &GUID_DEVCLASS_USB;
    else
    {
        class = &GUID_DEVICE_BATTERY;
        flags |= DIGCF_DEVICEINTERFACE;
        size = sizeof(struct record_battery);
    }

    devices = SetupDiGetClassDevsW( class, NULL, NULL, flags );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;
    for (i = 0; ; ++i)
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = NULL;
        struct record_device_class *rec;
        ULONG dev_status, problem;
        WCHAR *name, *id;

        if (flags & DIGCF_DEVICEINTERFACE)
        {
            if (!SetupDiEnumDeviceInterfaces( devices, NULL, class, i, &iface )) break;
            if (!(detail = get_device_interface_detail( devices, &iface, &dev ))) continue;
        }
        else
        {
            if (!SetupDiEnumDeviceInfo( devices, i, &dev )) break;
            if (class == &GUID_DEVCLASS_USB && is_usb_child( dev.DevInst )) continue;
        }

        id = get_device_instance_id( devices, &dev );
        if (!id || !resize_table( table, row + 1, size ))
        {
            free( detail );
            free( id );
            status = FILL_STATUS_FAILED;
            break;
        }

        rec = (struct record_device_class *)(table->data + row * size);
        memset( rec, 0, size );
        rec->device_id = id;
        rec->pnp_device_id = wcsdup( id );
        rec->creation_class = table->name;
        rec->system_class = L"Win32_ComputerSystem";
        rec->system_name = get_computername();
        rec->description = get_device_registry_string( devices, &dev, SPDRP_DEVICEDESC );
        if (!(name = get_device_registry_string( devices, &dev, SPDRP_FRIENDLYNAME )) && rec->description)
            name = wcsdup( rec->description );
        rec->name = name;
        rec->caption = name ? wcsdup( name ) : NULL;
        rec->error = WBEMPROX_NULL_UINT32;
        if (CM_Get_DevNode_Status( &dev_status, &problem, dev.DevInst, 0 ) == CR_SUCCESS)
        {
            rec->error = problem;
            rec->status = problem ? L"Error" : L"OK";
        }
        if (detail)
        {
            read_battery( (struct record_battery *)rec, detail->DevicePath );
            free( detail );
        }
        if (match_row( table, row, cond, &status )) row++;
        else free_row_values( table, row );
    }
    SetupDiDestroyDeviceInfoList( devices );
    table->num_rows = row;
    return status;
}

static WCHAR *usb_device_reference( const WCHAR *class, const WCHAR *id )
{
    static const WCHAR format[] = L"\\\\%s\\ROOT\\CIMV2:%s.DeviceID=\"%s\"";
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], escaped[2 * MAX_DEVICE_ID_LEN], *path;
    DWORD count = ARRAY_SIZE(computer);
    UINT i, j;
    SIZE_T size;

    if (!GetComputerNameW( computer, &count )) return NULL;
    for (i = j = 0; id[i]; ++i)
    {
        if (j + 2 >= ARRAY_SIZE(escaped)) return NULL;
        if (id[i] == '\\' || id[i] == '"') escaped[j++] = '\\';
        escaped[j++] = id[i];
    }
    escaped[j] = 0;
    size = ARRAY_SIZE(format) + count + wcslen(class) + j;
    if ((path = malloc( size * sizeof(WCHAR) )))
        swprintf( path, size, format, computer, class, escaped );
    return path;
}

static enum fill_status fill_usbcontrollerdevice( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SP_DEVINFO_DATA dev = {sizeof(dev)};
    WCHAR id[MAX_DEVICE_ID_LEN], controller[MAX_DEVICE_ID_LEN];
    HDEVINFO devices;
    UINT i, row = 0;

    devices = SetupDiGetClassDevsW( NULL, L"USB", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;
    for (i = 0; SetupDiEnumDeviceInfo( devices, i, &dev ); ++i)
    {
        struct record_usbcontrollerdevice *rec;
        DEVINST node = dev.DevInst, parent;
        UINT depth;

        if (!SetupDiGetDeviceInstanceIdW( devices, &dev, id, ARRAY_SIZE(id), NULL )) continue;
        /* Follow hubs and composite parents to the controller on this bus. */
        for (depth = 0; depth < 64; ++depth)
        {
            if (CM_Get_Parent( &parent, node, 0 ) != CR_SUCCESS || parent == node) break;
            if (CM_Get_Device_IDW( parent, controller, ARRAY_SIZE(controller), 0 ) != CR_SUCCESS) break;
            if (!wcsnicmp( controller, L"USB\\", 4 ))
            {
                node = parent;
                continue;
            }
            if (!is_usb_child( node ) || is_usb_child( parent )) break;

            if (!resize_table( table, row + 1, sizeof(*rec) ))
            {
                status = FILL_STATUS_FAILED;
                break;
            }
            rec = (struct record_usbcontrollerdevice *)(table->data + row * sizeof(*rec));
            rec->antecedent = usb_device_reference( L"Win32_USBController", controller );
            rec->dependent = usb_device_reference( L"Win32_PnPEntity", id );
            if (!rec->antecedent || !rec->dependent)
            {
                free_row_values( table, row );
                status = FILL_STATUS_FAILED;
            }
            else if (match_row( table, row, cond, &status )) row++;
            else free_row_values( table, row );
            break;
        }
        if (status == FILL_STATUS_FAILED) break;
    }
    SetupDiDestroyDeviceInfoList( devices );
    table->num_rows = row;
    return status;
}

static enum fill_status fill_usbhub( struct table *table, const struct expr *cond )
{
    struct record_usbhub *rec;
    enum fill_status status = FILL_STATUS_UNFILTERED;
    SP_DEVINFO_DATA device;
    ULONG dev_status, problem;
    UINT i, row = 0, offset = 0;
    HDEVINFO devices;
    WCHAR *name;

    devices = SetupDiGetClassDevsW( &GUID_DEVCLASS_USB, NULL, NULL, DIGCF_PRESENT );
    if (devices == INVALID_HANDLE_VALUE) return FILL_STATUS_FAILED;

    device.cbSize = sizeof(device);
    for (i = 0; SetupDiEnumDeviceInfo( devices, i, &device ); i++)
    {
        if (!is_usb_child( device.DevInst )) continue;
        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            SetupDiDestroyDeviceInfoList( devices );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_usbhub *)(table->data + offset);
        memset( rec, 0, sizeof(*rec) );
        if (CM_Get_DevNode_Status( &dev_status, &problem, device.DevInst, 0 ) != CR_SUCCESS) problem = 0;
        rec->availability        = WBEMPROX_NULL_UINT16;
        rec->class_code          = WBEMPROX_NULL_UINT8;
        rec->config_error        = problem;
        rec->creation_class_name = L"Win32_USBHub";
        rec->config_value        = WBEMPROX_NULL_UINT8;
        rec->description         = get_device_registry_string( devices, &device, SPDRP_DEVICEDESC );
        rec->device_id           = get_device_instance_id( devices, &device );
        rec->error_cleared       = WBEMPROX_NULL_BOOLEAN;
        rec->gang_switched       = WBEMPROX_NULL_BOOLEAN;
        rec->last_error          = WBEMPROX_NULL_UINT32;
        if (!(name = get_device_registry_string( devices, &device, SPDRP_FRIENDLYNAME )) && rec->description)
            name = wcsdup( rec->description );
        rec->name                = name;
        rec->caption             = name ? wcsdup( name ) : NULL;
        rec->num_configs         = WBEMPROX_NULL_UINT8;
        rec->num_ports           = WBEMPROX_NULL_UINT8;
        rec->pnp_device_id       = rec->device_id ? wcsdup( rec->device_id ) : NULL;
        rec->power_supported     = WBEMPROX_NULL_BOOLEAN;
        rec->protocol_code       = WBEMPROX_NULL_UINT8;
        rec->status              = problem ? L"Error" : L"OK";
        rec->status_info         = WBEMPROX_NULL_UINT16;
        rec->subclass_code       = WBEMPROX_NULL_UINT8;
        rec->system_class_name   = L"Win32_ComputerSystem";
        rec->system_name         = get_computername();
        rec->usb_version         = WBEMPROX_NULL_UINT16;
        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    SetupDiDestroyDeviceInfoList( devices );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#else
static enum fill_status fill_sounddevice( struct table *table, const struct expr *cond )
{
    struct record_sounddevice *rec;
    UINT row = 0;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

    rec = (struct record_sounddevice *)table->data;
    rec->caption = L"Wine Audio Device";
    rec->deviceid = L"HDAUDIO\\FUNC_01&VEN_0000&DEV_0000&SUBSYS_00000000&REV_0000\\0&DEADBEEF&0&DEAD";
    rec->manufacturer = L"The Wine Project";
    rec->name = L"Wine Audio Device";
    rec->pnpdeviceid = rec->deviceid;
    rec->productname = L"Wine Audio Device";
    rec->status = L"OK";
    rec->statusinfo = 3;
    if (!match_row( table, row, cond, &status )) free_row_values( table, row );
    else row++;

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

#define C(c) sizeof(c)/sizeof(c[0]), c
#define D(d) sizeof(d)/sizeof(d[0]), 0, (BYTE *)d
static struct table cimv2_builtin_classes[] =
{
    { L"__ASSOCIATORS", C(col_associator), D(data_associator) },
    { L"__PARAMETERS", C(col_param), D(data_param) },
    { L"__QUALIFIERS", C(col_qualifier), D(data_qualifier) },
    { L"__SystemSecurity", C(col_systemsecurity), D(data_systemsecurity) },
    { L"CIM_DataFile", C(col_datafile), 0, 0, NULL, fill_datafile },
#ifndef __LIBERNT__
    { L"CIM_LogicalDisk", C(col_logicaldisk), 0, 0, NULL, fill_logicaldisk },
    { L"CIM_Processor", C(col_processor), 0, 0, NULL, fill_processor },
#endif
    { L"SoftwareLicensingProduct", C(col_softwarelicensingproduct), D(data_softwarelicensingproduct) },
    { L"StdRegProv", C(col_stdregprov), D(data_stdregprov) },
    { L"SystemRestore", C(col_sysrestore), D(data_sysrestore) },
    { L"Win32_BIOS", C(col_bios), 0, 0, NULL, fill_bios },
    { L"Win32_BaseBoard", C(col_baseboard), 0, 0, NULL, fill_baseboard },
    { L"Win32_CacheMemory", C(col_cache_memory), 0, 0, NULL, fill_cache_memory },
    { L"Win32_CDROMDrive", C(col_cdromdrive), 0, 0, NULL, fill_cdromdrive },
    { L"Win32_ComputerSystem", C(col_compsys), 0, 0, NULL, fill_compsys },
    { L"Win32_ComputerSystemProduct", C(col_compsysproduct), 0, 0, NULL, fill_compsysproduct },
#ifdef __LIBERNT__
    { L"Win32_DependentService", C(col_dependentservice), 0, 0, NULL, fill_dependentservice },
#endif
    { L"Win32_DesktopMonitor", C(col_desktopmonitor), 0, 0, NULL, fill_desktopmonitor },
    { L"Win32_Directory", C(col_directory), 0, 0, NULL, fill_directory },
    { L"Win32_DiskDrive", C(col_diskdrive), 0, 0, NULL, fill_diskdrive },
    { L"Win32_DiskDriveToDiskPartition", C(col_diskdrivetodiskpartition), 0, 0, NULL, fill_diskdrivetodiskpartition },
    { L"Win32_DiskPartition", C(col_diskpartition), 0, 0, NULL, fill_diskpartition },
#ifdef __LIBERNT__
    { L"Win32_Environment", C(col_environment), 0, 0, NULL, fill_environment },
#endif
    { L"Win32_DisplayControllerConfiguration", C(col_displaycontrollerconfig), 0, 0, NULL, fill_displaycontrollerconfig },
    { L"Win32_Fan", C(col_fan), 0, 0, NULL, fill_fan },
    { L"Win32_IP4RouteTable", C(col_ip4routetable), 0, 0, NULL, fill_ip4routetable },
    { L"Win32_LocalTime", C(col_localtime), 0, 0, NULL, fill_localtime },
    { L"Win32_LogicalDisk", C(col_logicaldisk), 0, 0, NULL, fill_logicaldisk },
    { L"Win32_LogicalDiskToPartition", C(col_logicaldisktopartition), 0, 0, NULL, fill_logicaldisktopartition },
    { L"Win32_NetworkAdapter", C(col_networkadapter), 0, 0, NULL, fill_networkadapter },
    { L"Win32_NetworkAdapterConfiguration", C(col_networkadapterconfig), 0, 0, NULL, fill_networkadapterconfig },
#ifdef __LIBERNT__
    { L"Win32_NetworkAdapterSetting", C(col_networkadaptersetting), 0, 0, NULL, fill_networkadaptersetting },
#endif
    { L"Win32_OperatingSystem", C(col_operatingsystem), 0, 0, NULL, fill_operatingsystem },
    { L"Win32_PageFileUsage", C(col_pagefileusage), 0, 0, NULL, fill_pagefileusage },
    { L"Win32_PerfRawData_Counters_ThermalZoneInformation", C(col_thermalzoneinformation), 0, 0, NULL, fill_thermalzoneinformation },
    { L"Win32_PhysicalMedia", C(col_physicalmedia), D(data_physicalmedia) },
    { L"Win32_PhysicalMemory", C(col_physicalmemory), 0, 0, NULL, fill_physicalmemory },
    { L"Win32_PhysicalMemoryArray", C(col_physicalmemoryarray), 0, 0, NULL, fill_physicalmemoryarray },
    { L"Win32_PnPEntity", C(col_pnpentity), 0, 0, NULL, fill_pnpentity },
    { L"Win32_Printer", C(col_printer), 0, 0, NULL, fill_printer },
    { L"Win32_Process", C(col_process), 0, 0, NULL, fill_process },
#ifdef __LIBERNT__
    { L"Win32_ProcessStartup", C(col_processstartup), 0, 0, NULL, NULL },
#endif
    { L"Win32_Processor", C(col_processor), 0, 0, NULL, fill_processor },
    { L"Win32_QuickFixEngineering", C(col_quickfixengineering), D(data_quickfixengineering) },
    { L"Win32_SID", C(col_sid), 0, 0, NULL, fill_sid },
#ifdef __LIBERNT__
    { L"Win32_SerialPort", C(col_serialport), 0, 0, NULL, fill_serialport },
#endif
    { L"Win32_Service", C(col_service), 0, 0, NULL, fill_service },
    { L"Win32_SoundDevice", C(col_sounddevice), 0, 0, NULL, fill_sounddevice },
#ifdef __LIBERNT__
    { L"Win32_StartupCommand", C(col_startupcommand), 0, 0, NULL, fill_startupcommand },
#endif
#ifdef __LIBERNT__
    { L"Win32_SystemDriver", C(col_systemdriver), 0, 0, NULL, fill_systemdriver },
#endif
    { L"Win32_SystemEnclosure", C(col_systemenclosure), 0, 0, NULL, fill_systemenclosure },
#ifdef __LIBERNT__
    { L"Win32_TimeZone", C(col_timezone), 0, 0, NULL, fill_timezone },
    { L"Win32_Battery", C(col_battery), 0, 0, NULL, fill_device_class },
    { L"Win32_Keyboard", C(col_device_class), 0, 0, NULL, fill_device_class },
    { L"Win32_PointingDevice", C(col_device_class), 0, 0, NULL, fill_device_class },
    { L"Win32_SCSIController", C(col_device_class), 0, 0, NULL, fill_device_class },
    { L"Win32_USBController", C(col_device_class), 0, 0, NULL, fill_device_class },
    { L"Win32_USBControllerDevice", C(col_usbcontrollerdevice), 0, 0, NULL, fill_usbcontrollerdevice },
    { L"Win32_USBHub", C(col_usbhub), 0, 0, NULL, fill_usbhub },
    { L"Win32_UserAccount", C(col_useraccount), 0, 0, NULL, fill_useraccount },
#endif
    { L"Win32_VideoController", C(col_videocontroller), 0, 0, NULL, fill_videocontroller },
    { L"Win32_Volume", C(col_volume), 0, 0, NULL, fill_volume },
    { L"Win32_WinSAT", C(col_winsat), D(data_winsat) },
};

#ifdef __LIBERNT__
static const struct column col_wmimonitoranalogvideoinputparams[] =
{
    { L"Active",                    CIM_BOOLEAN },
    { L"CompositeSyncSupported",    CIM_UINT8 },
    { L"InstanceName",              CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SeparateSyncsSupported",    CIM_UINT8 },
    { L"SerrationOfVsyncRequired",  CIM_UINT8 },
    { L"SetupExpected",             CIM_UINT8 },
    { L"SignalLevelStandard",       CIM_UINT8 },
    { L"SyncOnGreenVideoSupported", CIM_UINT8 },
};
static const struct column col_wmimonitorbasicdisplayparams[] =
{
    { L"Active",                        CIM_BOOLEAN },
    { L"DisplayTransferCharacteristic", CIM_UINT8 },
    { L"InstanceName",                  CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"MaxHorizontalImageSize",        CIM_UINT8 },
    { L"MaxVerticalImageSize",          CIM_UINT8 },
    { L"VideoInputType",                CIM_UINT8 },
};
static const struct column col_wmimonitorconnectionparams[] =
{
    { L"Active",                CIM_BOOLEAN },
    { L"InstanceName",          CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"VideoOutputTechnology", CIM_UINT32 },
};
static const struct column col_wmimonitordigitalvideoinputparams[] =
{
    { L"Active",            CIM_BOOLEAN },
    { L"InstanceName",      CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"IsDFP1xCompatible", CIM_BOOLEAN },
};
static const struct column col_wmimonitorid[] =
{
    { L"Active",                 CIM_BOOLEAN },
    { L"InstanceName",           CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ManufacturerName",       CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"ProductCodeID",          CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"SerialNumberID",         CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"UserFriendlyName",       CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"UserFriendlyNameLength", CIM_UINT16 },
    { L"WeekOfManufacture",      CIM_UINT8 },
    { L"YearOfManufacture",      CIM_UINT16 },
};

static const struct column col_msacpi_thermalzonetemperature[] =
{
    { L"Active",               CIM_BOOLEAN },
    { L"InstanceName",         CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ThermalStamp",         CIM_UINT32 },
    { L"ThermalConstant1",     CIM_UINT32 },
    { L"ThermalConstant2",     CIM_UINT32 },
    { L"Reserved",             CIM_UINT32 },
    { L"SamplingPeriod",       CIM_UINT32 },
    { L"CurrentTemperature",   CIM_UINT32 },
    { L"PassiveTripPoint",     CIM_UINT32 },
    { L"CriticalTripPoint",    CIM_UINT32 },
    { L"ActiveTripPointCount", CIM_UINT32 },
    { L"ActiveTripPoint",      CIM_UINT32|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
};

#pragma pack(push,1)
struct record_wmimonitoranalogvideoinputparams
{
    int          active;
    UINT8        composite_sync_supported;
    const WCHAR *instance_name;
    UINT8        separate_syncs_supported;
    UINT8        serration_of_vsync_required;
    UINT8        setup_expected;
    UINT8        signal_level_standard;
    UINT8        sync_on_green_video_supported;
};
struct record_wmimonitorbasicdisplayparams
{
    int          active;
    UINT8        display_transfer_characteristic;
    const WCHAR *instance_name;
    UINT8        max_horizontal_image_size;
    UINT8        max_vertical_image_size;
    UINT8        video_input_type;
};
struct record_wmimonitorconnectionparams
{
    int          active;
    const WCHAR *instance_name;
    UINT32       video_output_technology;
};
struct record_wmimonitordigitalvideoinputparams
{
    int          active;
    const WCHAR *instance_name;
    int          is_dfp1x_compatible;
};
struct record_wmimonitorid
{
    int                 active;
    const WCHAR        *instance_name;
    const struct array *manufacturer_name;
    const struct array *product_code_id;
    const struct array *serial_number_id;
    const struct array *user_friendly_name;
    UINT16              user_friendly_name_length;
    UINT8               week_of_manufacture;
    UINT16              year_of_manufacture;
};

struct record_msacpi_thermalzonetemperature
{
    int                 active;
    const WCHAR        *instance_name;
    UINT32              thermal_stamp;
    UINT32              thermal_constant1;
    UINT32              thermal_constant2;
    UINT32              reserved;
    UINT32              sampling_period;
    UINT32              current_temperature;
    UINT32              passive_trip_point;
    UINT32              critical_trip_point;
    UINT32              active_trip_point_count;
    const struct array *active_trip_point;
};
#pragma pack(pop)

struct wmi_instance
{
    WCHAR      *name;
    const BYTE *data;
    ULONG       size;
};

static BYTE *query_wmi_block( const GUID *guid, ULONG *size )
{
    WMIHANDLE handle;
    BYTE *buf = NULL;

    *size = 0;
    if (WmiOpenBlock( (GUID *)guid, WMIGUID_QUERY, &handle )) return NULL;
    if (WmiQueryAllDataW( handle, size, NULL ) == ERROR_INSUFFICIENT_BUFFER && *size && (buf = malloc( *size )))
    {
        if (WmiQueryAllDataW( handle, size, buf ))
        {
            free( buf );
            buf = NULL;
        }
    }
    WmiCloseBlock( handle );
    return buf;
}

static BOOL get_wmi_instance( const WNODE_ALL_DATA *node, UINT index, struct wmi_instance *instance )
{
    ULONG total = node->WnodeHeader.BufferSize, data_offset, data_size, name_offset;
    USHORT name_len;

    if (node->WnodeHeader.Flags & WNODE_FLAG_FIXED_INSTANCE_SIZE)
    {
        data_offset = node->DataBlockOffset + index * ((node->FixedInstanceSize + 7) & ~7);
        data_size = node->FixedInstanceSize;
    }
    else
    {
        if (FIELD_OFFSET( WNODE_ALL_DATA, OffsetInstanceDataAndLength[index + 1] ) > total) return FALSE;
        data_offset = node->OffsetInstanceDataAndLength[index].OffsetInstanceData;
        data_size = node->OffsetInstanceDataAndLength[index].LengthInstanceData;
    }
    if (data_offset > total || data_size > total - data_offset) return FALSE;
    if (!node->OffsetInstanceNameOffsets || node->OffsetInstanceNameOffsets > total ||
        (index + 1) * sizeof(ULONG) > total - node->OffsetInstanceNameOffsets) return FALSE;
    name_offset = ((const ULONG *)((const BYTE *)node + node->OffsetInstanceNameOffsets))[index];
    if (name_offset > total - sizeof(USHORT)) return FALSE;
    name_len = *(const USHORT *)((const BYTE *)node + name_offset);
    if (name_len > total - name_offset - sizeof(USHORT)) return FALSE;
    if (!(instance->name = malloc( name_len + sizeof(WCHAR) ))) return FALSE;
    memcpy( instance->name, (const BYTE *)node + name_offset + sizeof(USHORT), name_len );
    instance->name[name_len / sizeof(WCHAR)] = 0;
    instance->data = (const BYTE *)node + data_offset;
    instance->size = data_size;
    return TRUE;
}

static UINT get_wmi_instances( const BYTE *buf, ULONG size, struct wmi_instance **ret )
{
    struct wmi_instance *instances = NULL, *tmp, instance;
    const WNODE_ALL_DATA *node;
    ULONG offset = 0;
    UINT count = 0, i;

    while (offset <= size && size - offset >= sizeof(WNODE_ALL_DATA))
    {
        node = (const WNODE_ALL_DATA *)(buf + offset);
        if (node->WnodeHeader.BufferSize > size - offset) break;
        for (i = 0; i < node->InstanceCount && get_wmi_instance( node, i, &instance ); i++)
        {
            if (!(tmp = realloc( instances, (count + 1) * sizeof(*instances) )))
            {
                free( instance.name );
                break;
            }
            instances = tmp;
            instances[count++] = instance;
        }
        if (!node->WnodeHeader.Linkage) break;
        offset += node->WnodeHeader.Linkage;
    }
    *ret = instances;
    return count;
}

static struct array *get_wmi_uint16_array( const USHORT *src, UINT count )
{
    struct array *ret;
    UINT16 *ptr;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( count ? count * sizeof(*ptr) : 1 )))
    {
        free( ret );
        return NULL;
    }
    memcpy( ptr, src, count * sizeof(*ptr) );
    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;
}

static struct array *get_wmi_uint32_array( const ULONG *src, UINT count )
{
    struct array *ret;
    UINT32 *ptr;

    if (!(ret = malloc( sizeof(*ret) ))) return NULL;
    if (!(ptr = malloc( count ? count * sizeof(*ptr) : 1 )))
    {
        free( ret );
        return NULL;
    }
    memcpy( ptr, src, count * sizeof(*ptr) );
    ret->elem_size = sizeof(*ptr);
    ret->count     = count;
    ret->ptr       = ptr;
    return ret;
}

static enum fill_status fill_wmi_block( struct table *table, const struct expr *cond, const GUID *guid, ULONG min_size,
                                        UINT record_size, void (*fill_record)( BYTE *, const struct wmi_instance * ) )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    struct wmi_instance *instances;
    UINT row = 0, count, i;
    ULONG size;
    BYTE *buf;

    if (!(buf = query_wmi_block( guid, &size )))
    {
        table->num_rows = 0;
        return status;
    }
    count = get_wmi_instances( buf, size, &instances );
    if (!resize_table( table, count, record_size ))
    {
        for (i = 0; i < count; i++) free( instances[i].name );
        free( instances );
        free( buf );
        return FILL_STATUS_FAILED;
    }
    for (i = 0; i < count; i++)
    {
        if (instances[i].size < min_size)
        {
            free( instances[i].name );
            continue;
        }
        fill_record( table->data + row * record_size, &instances[i] );
        if (!match_row( table, row, cond, &status )) free_row_values( table, row );
        else row++;
    }
    free( instances );
    free( buf );

    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}

static void fill_record_wmimonitoranalogvideoinputparams( BYTE *data, const struct wmi_instance *instance )
{
    struct record_wmimonitoranalogvideoinputparams *rec = (struct record_wmimonitoranalogvideoinputparams *)data;
    const WmiMonitorAnalogVideoInputParams *params = (const WmiMonitorAnalogVideoInputParams *)instance->data;

    rec->active                        = -1;
    rec->composite_sync_supported      = params->CompositeSyncSupported;
    rec->instance_name                 = instance->name;
    rec->separate_syncs_supported      = params->SeparateSyncsSupported;
    rec->serration_of_vsync_required   = params->SerrationOfVsyncRequired;
    rec->setup_expected                = params->SetupExpected;
    rec->signal_level_standard         = params->SignalLevelStandard;
    rec->sync_on_green_video_supported = params->SyncOnGreenVideoSupported;
}

static enum fill_status fill_wmimonitoranalogvideoinputparams( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &WmiMonitorAnalogVideoInputParams_GUID, WmiMonitorAnalogVideoInputParams_SIZE,
                           sizeof(struct record_wmimonitoranalogvideoinputparams),
                           fill_record_wmimonitoranalogvideoinputparams );
}

static void fill_record_wmimonitorbasicdisplayparams( BYTE *data, const struct wmi_instance *instance )
{
    struct record_wmimonitorbasicdisplayparams *rec = (struct record_wmimonitorbasicdisplayparams *)data;
    const WmiMonitorBasicDisplayParams *params = (const WmiMonitorBasicDisplayParams *)instance->data;

    rec->active                          = -1;
    rec->display_transfer_characteristic = params->DisplayTransferCharacteristic;
    rec->instance_name                   = instance->name;
    rec->max_horizontal_image_size       = params->MaxHorizontalImageSize;
    rec->max_vertical_image_size         = params->MaxVerticalImageSize;
    rec->video_input_type                = params->VideoInputType;
}

static enum fill_status fill_wmimonitorbasicdisplayparams( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &WmiMonitorBasicDisplayParams_GUID, WmiMonitorBasicDisplayParams_SIZE,
                           sizeof(struct record_wmimonitorbasicdisplayparams), fill_record_wmimonitorbasicdisplayparams );
}

static void fill_record_wmimonitorconnectionparams( BYTE *data, const struct wmi_instance *instance )
{
    struct record_wmimonitorconnectionparams *rec = (struct record_wmimonitorconnectionparams *)data;

    rec->active                  = -1;
    rec->instance_name           = instance->name;
    rec->video_output_technology = ((const WmiMonitorConnectionParams *)instance->data)->VideoOutputTechnology;
}

static enum fill_status fill_wmimonitorconnectionparams( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &WmiMonitorConnectionParams_GUID, WmiMonitorConnectionParams_SIZE,
                           sizeof(struct record_wmimonitorconnectionparams), fill_record_wmimonitorconnectionparams );
}

static void fill_record_wmimonitordigitalvideoinputparams( BYTE *data, const struct wmi_instance *instance )
{
    struct record_wmimonitordigitalvideoinputparams *rec = (struct record_wmimonitordigitalvideoinputparams *)data;

    rec->active              = -1;
    rec->instance_name       = instance->name;
    rec->is_dfp1x_compatible = ((const WmiMonitorDigitalVideoInputParams *)instance->data)->IsDFP1xCompatible ? -1 : 0;
}

static enum fill_status fill_wmimonitordigitalvideoinputparams( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &WmiMonitorDigitalVideoInputParams_GUID, WmiMonitorDigitalVideoInputParams_SIZE,
                           sizeof(struct record_wmimonitordigitalvideoinputparams),
                           fill_record_wmimonitordigitalvideoinputparams );
}

static void fill_record_wmimonitorid( BYTE *data, const struct wmi_instance *instance )
{
    struct record_wmimonitorid *rec = (struct record_wmimonitorid *)data;
    const WmiMonitorID *id = (const WmiMonitorID *)instance->data;
    UINT name_len = min( id->UserFriendlyNameLength,
                         (instance->size - FIELD_OFFSET( WmiMonitorID, UserFriendlyName )) / sizeof(USHORT) );

    rec->active                    = -1;
    rec->instance_name             = instance->name;
    rec->manufacturer_name         = get_wmi_uint16_array( id->ManufacturerName, ARRAY_SIZE(id->ManufacturerName) );
    rec->product_code_id           = get_wmi_uint16_array( id->ProductCodeID, ARRAY_SIZE(id->ProductCodeID) );
    rec->serial_number_id          = get_wmi_uint16_array( id->SerialNumberID, ARRAY_SIZE(id->SerialNumberID) );
    rec->user_friendly_name        = get_wmi_uint16_array( id->UserFriendlyName, name_len );
    rec->user_friendly_name_length = id->UserFriendlyNameLength;
    rec->week_of_manufacture       = id->WeekOfManufacture;
    rec->year_of_manufacture       = id->YearOfManufacture;
}

static enum fill_status fill_wmimonitorid( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &WmiMonitorID_GUID, FIELD_OFFSET( WmiMonitorID, UserFriendlyName ),
                           sizeof(struct record_wmimonitorid), fill_record_wmimonitorid );
}

static void fill_record_msacpi_thermalzonetemperature( BYTE *data, const struct wmi_instance *instance )
{
    struct record_msacpi_thermalzonetemperature *rec = (struct record_msacpi_thermalzonetemperature *)data;
    const MSAcpi_ThermalZoneTemperature *temperature = (const MSAcpi_ThermalZoneTemperature *)instance->data;

    rec->active                  = -1;
    rec->instance_name           = instance->name;
    rec->thermal_stamp           = temperature->ThermalStamp;
    rec->thermal_constant1       = temperature->ThermalConstant1;
    rec->thermal_constant2       = temperature->ThermalConstant2;
    rec->reserved                = temperature->Reserved;
    rec->sampling_period         = temperature->SamplingPeriod;
    rec->current_temperature     = temperature->CurrentTemperature;
    rec->passive_trip_point      = temperature->PassiveTripPoint;
    rec->critical_trip_point     = temperature->CriticalTripPoint;
    rec->active_trip_point_count = temperature->ActiveTripPointCount;
    rec->active_trip_point       = get_wmi_uint32_array( temperature->ActiveTripPoint, ARRAY_SIZE(temperature->ActiveTripPoint) );
}

static enum fill_status fill_msacpi_thermalzonetemperature( struct table *table, const struct expr *cond )
{
    return fill_wmi_block( table, cond, &MSAcpi_ThermalZoneTemperature_GUID, MSAcpi_ThermalZoneTemperature_SIZE,
                           sizeof(struct record_msacpi_thermalzonetemperature), fill_record_msacpi_thermalzonetemperature );
}
#endif

static struct table wmi_builtin_classes[] =
{
    { L"MSSMBios_RawSMBiosTables", C(col_rawsmbiostables), 0, 0, NULL, fill_rawbiosdata },
#ifdef __LIBERNT__
    { L"WmiMonitorAnalogVideoInputParams", C(col_wmimonitoranalogvideoinputparams), 0, 0, NULL, fill_wmimonitoranalogvideoinputparams },
    { L"WmiMonitorBasicDisplayParams", C(col_wmimonitorbasicdisplayparams), 0, 0, NULL, fill_wmimonitorbasicdisplayparams },
    { L"WmiMonitorConnectionParams", C(col_wmimonitorconnectionparams), 0, 0, NULL, fill_wmimonitorconnectionparams },
    { L"WmiMonitorDigitalVideoInputParams", C(col_wmimonitordigitalvideoinputparams), 0, 0, NULL, fill_wmimonitordigitalvideoinputparams },
    { L"WmiMonitorID", C(col_wmimonitorid), 0, 0, NULL, fill_wmimonitorid },
    { L"MSAcpi_ThermalZoneTemperature", C(col_msacpi_thermalzonetemperature), 0, 0, NULL, fill_msacpi_thermalzonetemperature },
#endif
};

#ifdef __LIBERNT__
static WCHAR *get_storage_descriptor_string( const STORAGE_DEVICE_DESCRIPTOR *desc, DWORD size, DWORD offset )
{
    const char *start, *end, *limit;
    WCHAR *ret;
    int len;

    if (!offset || offset >= size) return NULL;
    start = (const char *)desc + offset;
    limit = (const char *)desc + size;
    end = start;
    while (end < limit && *end) end++;
    while (start < end && *start == ' ') start++;
    while (end > start && end[-1] == ' ') end--;
    if (start == end) return NULL;

    len = MultiByteToWideChar( CP_ACP, 0, start, end - start, NULL, 0 );
    if (len <= 0 || !(ret = malloc( (len + 1) * sizeof(WCHAR) ))) return NULL;
    MultiByteToWideChar( CP_ACP, 0, start, end - start, ret, len );
    ret[len] = 0;
    return ret;
}

static WCHAR *get_disk_layout_id( HANDLE handle )
{
    union
    {
        DRIVE_LAYOUT_INFORMATION layout;
        BYTE buffer[4096];
    } info;
    STORAGE_DEVICE_NUMBER number;
    GUID id = {0};
    WCHAR *ret;
    DWORD returned;

    if (DeviceIoControl( handle, IOCTL_DISK_GET_DRIVE_LAYOUT, NULL, 0, &info, sizeof(info), &returned, NULL ) &&
        info.layout.Signature)
        id.Data1 = info.layout.Signature;
    else if (DeviceIoControl( handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &returned, NULL ))
    {
        id.Data1 = number.DeviceNumber;
        id.Data2 = (USHORT)number.DeviceType;
    }
    else return NULL;
    if (!(ret = malloc( 39 * sizeof(WCHAR) ))) return NULL;
    swprintf( ret, 39, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", id.Data1, id.Data2, id.Data3,
              id.Data4[0], id.Data4[1], id.Data4[2], id.Data4[3], id.Data4[4], id.Data4[5], id.Data4[6], id.Data4[7] );
    return ret;
}

static BOOL query_storage_property( HANDLE handle, STORAGE_PROPERTY_ID id, void *buffer, DWORD size )
{
    STORAGE_PROPERTY_QUERY query;
    DWORD returned;

    memset( &query, 0, sizeof(query) );
    query.PropertyId = id;
    query.QueryType = PropertyStandardQuery;
    return DeviceIoControl( handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer, size, &returned, NULL ) &&
           returned != 0;
}

static enum fill_status fill_msft_phys_disk( struct table *table, const struct expr *cond )
{
    static UINT16 operational_status[] = { 2 };
    static struct array operational_status_array =
    {
        .elem_size = sizeof(*operational_status),
        .count = ARRAY_SIZE(operational_status),
        .ptr = &operational_status,
    };
    static UINT16 supported_usages[] = { 1, 2, 3, 4, 5 };
    static struct array supported_usages_array =
    {
        .elem_size = sizeof(*supported_usages),
        .count = ARRAY_SIZE(supported_usages),
        .ptr = supported_usages,
    };
    union
    {
        STORAGE_DEVICE_DESCRIPTOR desc;
        BYTE buffer[1024];
    } device;
    DEVICE_SEEK_PENALTY_DESCRIPTOR seek_penalty;
    DISK_GEOMETRY_EX geometry;
    WCHAR path[32], device_id[10];
    struct record_msft_phys_disk *rec;
    UINT row = 0, offset = 0, index;
    DWORD returned;
    HANDLE handle;
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 2, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (index = 0; index < 64; index++)
    {
        swprintf( path, ARRAY_SIZE( path ), L"\\\\.\\PhysicalDrive%u", index );
        handle = CreateFileW( path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
        if (handle == INVALID_HANDLE_VALUE) continue;

        memset( &device, 0, sizeof(device) );
        if (!query_storage_property( handle, StorageDeviceProperty, &device, sizeof(device) ) ||
            !DeviceIoControl( handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &geometry, sizeof(geometry), &returned, NULL ))
        {
            CloseHandle( handle );
            continue;
        }

        if (!resize_table( table, row + 1, sizeof(*rec) ))
        {
            CloseHandle( handle );
            return FILL_STATUS_FAILED;
        }

        rec = (struct record_msft_phys_disk *)(table->data + offset);
        memset( rec, 0, sizeof(*rec) );
        rec->size                   = geometry.DiskSize.QuadPart;
        rec->allocated_size         = rec->size;
        rec->bus_type               = device.desc.BusType;
        swprintf( device_id, ARRAY_SIZE( device_id ), L"%u", index );
        rec->device_id              = wcsdup( device_id );
        rec->firmware_version       = get_storage_descriptor_string( &device.desc, sizeof(device), device.desc.ProductRevisionOffset );
        if (!rec->firmware_version) rec->firmware_version = wcsdup( L"" );
        rec->model                  = get_storage_descriptor_string( &device.desc, sizeof(device), device.desc.ProductIdOffset );
        rec->friendly_name          = rec->model ? wcsdup( rec->model ) : NULL;
        rec->serial_number          = get_storage_descriptor_string( &device.desc, sizeof(device), device.desc.SerialNumberOffset );
        rec->unique_id              = rec->serial_number ? wcsdup( rec->serial_number ) : get_disk_layout_id( handle );
        rec->health_status          = 0;
        rec->media_type             = 0;
        if (query_storage_property( handle, StorageDeviceSeekPenaltyProperty, &seek_penalty, sizeof(seek_penalty) ))
            rec->media_type         = seek_penalty.IncursSeekPenalty ? 3 : 4;
        rec->logical_sector_size    = geometry.Geometry.BytesPerSector;
        rec->physical_sector_size   = geometry.Geometry.BytesPerSector;
        rec->operational_status     = dup_array( &operational_status_array );
        rec->supported_usages       = dup_array( &supported_usages_array );
        rec->unique_id_format       = 0;
        rec->usage                  = 1;
        CloseHandle( handle );

        if (!match_row( table, row, cond, &status ))
        {
            free_row_values( table, row );
            continue;
        }
        offset += sizeof(*rec);
        row++;
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#else
static enum fill_status fill_msft_phys_disk( struct table *table, const struct expr *cond )
{
    static UINT16 operational_status[] = { 2 };
    static struct array operational_status_array =
    {
        .elem_size = sizeof(*operational_status),
        .count = ARRAY_SIZE(operational_status),
        .ptr = &operational_status,
    };
    static UINT16 supported_usages[] = { 1, 2, 3, 4, 5 };
    static struct array supported_usages_array =
    {
        .elem_size = sizeof(*supported_usages),
        .count = ARRAY_SIZE(supported_usages),
        .ptr = supported_usages,
    };
    WCHAR device_id[10], root[] = L"A:\\";
    struct record_msft_phys_disk *rec;
    UINT i, row = 0, offset = 0, index = 0, type;
    UINT64 size;
    DWORD drives = GetLogicalDrives();
    enum fill_status status = FILL_STATUS_UNFILTERED;

    if (!resize_table( table, 2, sizeof(*rec) )) return FILL_STATUS_FAILED;

    for (i = 0; i < 26; i++)
    {
        if (drives & (1 << i))
        {
            root[0] = 'A' + i;
            type = GetDriveTypeW( root );
            if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;

            if (!resize_table( table, row + 1, sizeof(*rec) )) return FILL_STATUS_FAILED;

            get_freespace( root, &size );
            rec = (struct record_msft_phys_disk *)(table->data + offset);
            rec->allocated_size         = size;
            rec->bus_type               = type == DRIVE_FIXED ? 17 /* NVME */: 1 /* USB */;
            rec->can_pool               = -1;
            swprintf( device_id, ARRAY_SIZE( device_id ), L"%d", index );
            rec->device_id              = wcsdup( device_id );
            rec->firmware_version       = L"1234";
            rec->friendly_name          = L"Wine disk";
            rec->health_status          = 0; /* Healthy */
            rec->logical_sector_size    = 512;
            rec->media_type             = 4; /* SSD */
            rec->model                  = wcsdup( L"Wine disk" );
            rec->operational_status     = dup_array( &operational_status_array );
            rec->physical_location      = L"Integrated : Bus 0 : Device 0 : Function 0 : Adapter 0 : Port 0";
            rec->physical_sector_size   = 4096;
            rec->serial_number          = get_diskdrive_serialnumber( root[0] );
            rec->size                   = size;
            rec->supported_usages       = dup_array( &supported_usages_array );
            rec->unique_id              = wcsdup( rec->serial_number );
            rec->unique_id_format       = 0; /* Vendor specific */
            rec->usage                  = 1; /* Auto select */
            ++index;
            if (!match_row( table, row, cond, &status ))
            {
                free_row_values( table, row );
                continue;
            }
            offset += sizeof(*rec);
            row++;
        }
    }
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

#ifdef __LIBERNT__
static const struct record_param data_storage_param[] =
{
    { L"MSFT_DiskImage", L"Dismount", -1, L"DiskImage", CIM_OBJECT },
    { L"MSFT_DiskImage", L"Dismount", -1, L"ReturnValue", CIM_UINT32 },
    { L"MSFT_DiskImage", L"Mount", 1, L"Access", CIM_UINT16 },
    { L"MSFT_DiskImage", L"Mount", 1, L"NoDriveLetter", CIM_BOOLEAN },
    { L"MSFT_DiskImage", L"Mount", -1, L"DiskImage", CIM_OBJECT },
    { L"MSFT_DiskImage", L"Mount", -1, L"ReturnValue", CIM_UINT32 },
};

static const struct record_qualifier data_storage_qualifier[] =
{
    { L"MSFT_DiskImage", L"ImagePath", CIM_BOOLEAN, FLAVOR_ID, L"key", 0, NULL, -1 },
    { L"MSFT_DiskImage", L"StorageType", CIM_BOOLEAN, FLAVOR_ID, L"key", 0, NULL, -1 },
};

static BOOL diskimage_cond_key( const struct expr *cond, const WCHAR **path, UINT32 *storage_type )
{
    const struct expr *left, *right;

    if (!cond || cond->type != EXPR_COMPLEX) return FALSE;
    left = cond->u.expr.left;
    right = cond->u.expr.right;
    if (cond->u.expr.op == OP_AND)
    {
        BOOL found = diskimage_cond_key( left, path, storage_type );
        return diskimage_cond_key( right, path, storage_type ) || found;
    }
    if (cond->u.expr.op != OP_EQ) return FALSE;
    if (left->type != EXPR_PROPVAL)
    {
        const struct expr *swap = left;
        left = right;
        right = swap;
    }
    if (left->type != EXPR_PROPVAL) return FALSE;
    if (!wcsicmp( left->u.propval->name, L"ImagePath" ) && right->type == EXPR_SVAL)
    {
        *path = right->u.sval;
        return TRUE;
    }
    if (!wcsicmp( left->u.propval->name, L"StorageType" ) && right->type == EXPR_IVAL)
        *storage_type = right->u.ival;
    return FALSE;
}

static BOOL diskimage_add_row( struct table *table, UINT *row, const struct expr *cond, const WCHAR *path,
                               UINT32 storage_type, BOOL keyed, enum fill_status *status )
{
    struct record_msft_diskimage *rec;
    struct diskimage_state state;
    BOOL known = diskimage_query( path, storage_type, &state );

    if (!known && !keyed) return TRUE;
    if (!resize_table( table, *row + 1, sizeof(*rec) ))
    {
        free( state.device_path );
        return FALSE;
    }
    rec = (struct record_msft_diskimage *)(table->data + *row * sizeof(*rec));
    if (!known)
    {
        state.attached = FALSE;
        state.block_size = state.file_size = state.logical_sector_size = state.size = ~0ull;
        state.number = WBEMPROX_NULL_UINT32;
    }
    rec->attached            = !known ? WBEMPROX_NULL_BOOLEAN : state.attached ? -1 : 0;
    rec->block_size          = state.block_size;
    rec->device_path         = state.device_path;
    rec->file_size           = state.file_size;
    rec->image_path          = wcsdup( path );
    rec->logical_sector_size = state.logical_sector_size;
    rec->number              = state.number;
    rec->size                = state.size;
    rec->storage_type        = storage_type;
    rec->dismount            = diskimage_dismount;
    rec->mount               = diskimage_mount;
    if (!match_row( table, *row, cond, status )) free_row_values( table, *row );
    else ++*row;
    return TRUE;
}

static enum fill_status fill_msft_diskimage( struct table *table, const struct expr *cond )
{
    enum fill_status status = FILL_STATUS_UNFILTERED;
    UINT32 storage_type = DISKIMAGE_STORAGE_UNKNOWN;
    const WCHAR *path = NULL;
    WCHAR *paths = NULL, *item;
    ULONG size = 0;
    UINT row = 0;

    if (!resize_table( table, 1, sizeof(struct record_msft_diskimage) )) return FILL_STATUS_FAILED;
    if (diskimage_cond_key( cond, &path, &storage_type ) && path)
    {
        if (storage_type == DISKIMAGE_STORAGE_UNKNOWN) storage_type = diskimage_type_from_path( path );
        if (!diskimage_add_row( table, &row, cond, path, storage_type, TRUE, &status )) status = FILL_STATUS_FAILED;
    }
    else if (GetAllAttachedVirtualDiskPhysicalPaths( &size, NULL ) == ERROR_INSUFFICIENT_BUFFER && size &&
             (paths = calloc( 1, size + sizeof(WCHAR) )) &&
             !GetAllAttachedVirtualDiskPhysicalPaths( &size, paths ))
    {
        for (item = paths; *item; item += wcslen( item ) + 1)
        {
            if (!diskimage_add_row( table, &row, cond, item, diskimage_type_from_path( item ), FALSE, &status ))
            {
                status = FILL_STATUS_FAILED;
                break;
            }
        }
    }
    free( paths );
    TRACE("created %u rows\n", row);
    table->num_rows = row;
    return status;
}
#endif

static struct table win_storage_builtin_classes[] =
{
#ifdef __LIBERNT__
    { L"MSFT_DiskImage", C(col_msft_diskimage), 0, 0, NULL, fill_msft_diskimage },
#endif
    { L"MSFT_PhysicalDisk", C(col_msft_phys_disk), 0, 0, NULL, fill_msft_phys_disk },
#ifdef __LIBERNT__
    { L"__PARAMETERS", C(col_param), D(data_storage_param) },
    { L"__QUALIFIERS", C(col_qualifier), D(data_storage_qualifier) },
#endif
};

#undef C
#undef D

static const struct
{
    const WCHAR  *name;
    struct table *tables;
    unsigned int  table_count;
}
builtin_namespaces[WBEMPROX_NAMESPACE_LAST] =
{
    {L"cimv2", cimv2_builtin_classes, ARRAY_SIZE(cimv2_builtin_classes)},
    {L"Microsoft\\Windows\\Storage", win_storage_builtin_classes, ARRAY_SIZE(win_storage_builtin_classes)},
#ifdef __LIBERNT__
    {L"StandardCimv2", WmiNetClasses, WMI_NET_CLASS_COUNT},
#else
    {L"StandardCimv2", NULL, 0},
#endif
    {L"wmi", wmi_builtin_classes, ARRAY_SIZE(wmi_builtin_classes)},
};

void init_table_list( void )
{
    static struct list tables[WBEMPROX_NAMESPACE_LAST];
    UINT ns, i;

    for (ns = 0; ns < ARRAY_SIZE(builtin_namespaces); ns++)
    {
        list_init( &tables[ns] );
        for (i = 0; i < builtin_namespaces[ns].table_count; i++)
            list_add_tail( &tables[ns], &builtin_namespaces[ns].tables[i].entry );
        table_list[ns] = &tables[ns];
    }
}

void free_dynamic_tables( void )
{
    UINT ns;

    for (ns = 0; ns < ARRAY_SIZE(builtin_namespaces); ns++)
    {
        struct table *table, *next;

        LIST_FOR_EACH_ENTRY_SAFE( table, next, table_list[ns], struct table, entry )
        {
            if (table->flags & TABLE_FLAG_DYNAMIC)
            {
                list_remove( &table->entry );
                release_table( table );
            }
        }
    }
}

enum wbm_namespace get_namespace_from_string( const WCHAR *namespace )
{
    unsigned int i;

    if (!wcsicmp( namespace, L"default" )) return WBEMPROX_NAMESPACE_CIMV2;

    for (i = 0; i < WBEMPROX_NAMESPACE_LAST; ++i)
        if (!wcsicmp( namespace, builtin_namespaces[i].name )) return i;

    return WBEMPROX_NAMESPACE_LAST;
}
