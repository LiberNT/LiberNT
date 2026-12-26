/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Checks NdisMRegisterScatterGatherDma and the scatter/gather lists NDIS builds for a miniport
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include "NdisSgDma.h"

/* Whether the device has the ID among its hardware or compatible IDs */
static BOOL NdisSgDeviceMatches(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PCWSTR HardwareId)
{
    static const DWORD Properties[] = { SPDRP_HARDWAREID, SPDRP_COMPATIBLEIDS };
    WCHAR Ids[512];
    DWORD Property;
    PWSTR Id;

    for (Property = 0; Property < RTL_NUMBER_OF(Properties); ++Property)
    {
        ZeroMemory(Ids, sizeof(Ids));
        if (!SetupDiGetDeviceRegistryPropertyW(Devices, Device, Properties[Property], NULL, (PBYTE)Ids,
                                               sizeof(Ids) - sizeof(WCHAR), NULL))
            continue;
        for (Id = Ids; *Id; Id += wcslen(Id) + 1)
        {
            if (!_wcsicmp(Id, HardwareId))
                return TRUE;
        }
    }
    return FALSE;
}

/* Finds the first present PCI device with the ID */
static BOOL NdisSgFindDevice(HDEVINFO Devices, PCWSTR HardwareId, PSP_DEVINFO_DATA Device)
{
    DWORD Index;

    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, Device); ++Index)
    {
        if (NdisSgDeviceMatches(Devices, Device, HardwareId))
            return TRUE;
    }
    return FALSE;
}

static BOOL NdisSgDevicePresent(PCWSTR HardwareId)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices;
    BOOL Found;

    Devices = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return FALSE;
    Found = NdisSgFindDevice(Devices, HardwareId, &Device);
    SetupDiDestroyDeviceInfoList(Devices);
    return Found;
}

/* Returns the problem code of the device, MAXULONG when it has no devnode status */
static ULONG NdisSgDeviceProblem(PCWSTR HardwareId)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    ULONG Status = 0, Problem = MAXULONG, CurrentProblem = 0;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return MAXULONG;
    if (NdisSgFindDevice(Devices, HardwareId, &Device) &&
        CM_Get_DevNode_Status(&Status, &CurrentProblem, Device.DevInst, 0) == CR_SUCCESS)
    {
        Problem = (Status & DN_HAS_PROBLEM) ? CurrentProblem : 0;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Problem;
}

/* Disables and enables the device: a device left with a resource conflict needs a restart that a reinstall does not
 * give it */
static VOID NdisSgRestartDevice(PCWSTR HardwareId)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    if (NdisSgFindDevice(Devices, HardwareId, &Device))
    {
        ok(CM_Disable_DevNode(Device.DevInst, CM_DISABLE_UI_NOT_OK) == CR_SUCCESS, "Disabling the %ls device failed\n", HardwareId);
        ok(CM_Enable_DevNode(Device.DevInst, 0) == CR_SUCCESS, "Enabling the %ls device failed\n", HardwareId);
    }
    SetupDiDestroyDeviceInfoList(Devices);
}

static BOOL NdisSgRead(HKEY Key, PCWSTR Name, PULONG Value)
{
    DWORD Size = sizeof(*Value), Type = 0;

    return RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Value, &Size) == ERROR_SUCCESS && Type == REG_DWORD;
}

START_TEST(NdisSgDma)
{
    WCHAR InfPath[MAX_PATH];
    ULONG Done = 0, Value, Size, Required;
    BOOL Reboot = FALSE;
    PWSTR Filename;
    HKEY Key = NULL;
    DWORD Length, Start;
    ULONG i;

    if (skip(NdisSgDevicePresent(NDISSG_HARDWARE_ID), "No %ls device to bind the test miniport to\n", NDISSG_HARDWARE_ID))
        return;
    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = Length && Length < RTL_NUMBER_OF(InfPath) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_ndissg.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot build the INF path\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_ndissg.inf");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Installing the test miniport failed: %lu\n", GetLastError());

    Start = GetTickCount();
    do
    {
        if (!Key)
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, KEY_QUERY_VALUE, &Key);
        if (Key && NdisSgRead(Key, L"Done", &Done) && Done)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Done == 1, "The test miniport did not report its results\n");
    if (!Key || Done != 1)
    {
        if (Key)
            RegCloseKey(Key);
        return;
    }

    ok(NdisSgRead(Key, L"Registration", &Value) && Value == STATUS_SUCCESS, "Registration attributes: %#lx\n", Value);
    for (i = 0; i < NDISSG_MAPPING_COUNT; ++i)
    {
        Value = Size = Required = 0;
        ok(NdisSgRead(Key, NdisSgStatusNames[i], &Value) && Value == STATUS_SUCCESS,
           "Mapping %lu: NdisMRegisterScatterGatherDma returned %#lx\n", NdisSgMappings[i], Value);
        ok(NdisSgRead(Key, NdisSgSizeNames[i], &Size), "Mapping %lu: no size recorded\n", NdisSgMappings[i]);
        ok(NdisSgRead(Key, NdisSgRequiredNames[i], &Required), "Mapping %lu: no required size recorded\n", NdisSgMappings[i]);
        ok(Size != NDISSG_UNSET, "Mapping %lu: ScatterGatherListSize was not set\n", NdisSgMappings[i]);
        ok(Size >= Required, "Mapping %lu: ScatterGatherListSize %lu, a list needs %lu\n", NdisSgMappings[i], Size, Required);
        trace("Mapping %lu: ScatterGatherListSize %lu, list needs %lu\n", NdisSgMappings[i], Size, Required);
    }

    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"AsyncStatus", &Value) && Value == STATUS_PENDING, "NdisMAllocateSharedMemoryAsync returned %#lx\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"AsyncCompleted", &Value) && Value == 1, "The shared memory request did not complete\n");
    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"AsyncIrql", &Value) && Value == 0, "The request completed at IRQL %lu\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"AsyncAdapterContext", &Value) && Value == 1, "Wrong adapter context in the completion\n");
    Value = 0;
    ok(NdisSgRead(Key, L"AsyncContext", &Value) && Value == 1, "Wrong request context in the completion\n");
    Value = 0;
    ok(NdisSgRead(Key, L"AsyncLength", &Value) && Value == NDISSG_ASYNC_LENGTH, "The request completed with %lu bytes\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"AsyncAddress", &Value) && Value == 1, "The request completed without memory\n");

    Value = 0;
    if (!skip(!NdisSgRead(Key, L"NoHighMemory", &Value) || !Value, "No memory above 4 GB to map\n"))
    {
        for (i = 0; i < NDISSG_WIDTH_COUNT; ++i)
        {
            ULONG Status = NDISSG_UNSET, SharedHigh = NDISSG_UNSET, ListStatus = NDISSG_UNSET, Elements = 0;
            ULONG ListLength = 0, Reachable = NDISSG_UNSET, Matches = NDISSG_UNSET, Direct = NDISSG_UNSET;
            ULONG Bits = NdisSgWidthFlags[i] ? 64 : 32;

            NdisSgRead(Key, NdisSgWidthNames[i][0], &Status);
            NdisSgRead(Key, NdisSgWidthNames[i][1], &SharedHigh);
            NdisSgRead(Key, NdisSgWidthNames[i][2], &ListStatus);
            NdisSgRead(Key, NdisSgWidthNames[i][3], &Elements);
            NdisSgRead(Key, NdisSgWidthNames[i][4], &ListLength);
            NdisSgRead(Key, NdisSgWidthNames[i][5], &Reachable);
            NdisSgRead(Key, NdisSgWidthNames[i][6], &Matches);
            NdisSgRead(Key, NdisSgWidthNames[i][7], &Direct);
            ok(Status == STATUS_SUCCESS, "%lu-bit: NdisMRegisterScatterGatherDma returned %#lx\n", Bits, Status);
            ok(ListStatus == STATUS_SUCCESS, "%lu-bit: NdisMAllocateNetBufferSGList returned %#lx\n", Bits, ListStatus);
            ok(Elements >= 1, "%lu-bit: %lu list elements\n", Bits, Elements);
            ok(ListLength == NDISSG_HIGH_LENGTH, "%lu-bit: the list covers %lu bytes\n", Bits, ListLength);
            ok(Matches == 1, "%lu-bit: the list does not hold the buffer's bytes (%#lx)\n", Bits, Matches);
            if (NdisSgWidthFlags[i])
            {
                ok(Direct == 1, "64-bit: the list does not point at the buffer (%#lx)\n", Direct);
            }
            else
            {
                ok(SharedHigh == 0, "32-bit: shared memory above 4 GB (%#lx)\n", SharedHigh);
                ok(Reachable == 1, "32-bit: the list reaches above 4 GB (%#lx)\n", Reachable);
                ok(Direct == 0, "32-bit: the list points at the buffer above 4 GB (%#lx)\n", Direct);
            }
        }
    }
    RegCloseKey(Key);
}

START_TEST(NdisCheckForHang)
{
    WCHAR InfPath[MAX_PATH];
    ULONG Irql = NDISSG_UNSET, One = 1, Zero = 0, Done = 0;
    BOOL Reboot = FALSE, Found = FALSE;
    PWSTR Filename;
    HKEY Key = NULL;
    DWORD Length, Start;

    if (skip(NdisSgDevicePresent(NDISSG_HARDWARE_ID), "No %ls device to bind the test miniport to\n", NDISSG_HARDWARE_ID))
        return;
    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = Length && Length < RTL_NUMBER_OF(InfPath) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_ndissg.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot build the INF path\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_ndissg.inf");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);
    ok(RegCreateKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, NULL, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS,
       "Cannot create the parameters key\n");
    if (!Key)
        return;
    RegSetValueExW(Key, L"HangCheck", 0, REG_DWORD, (PBYTE)&One, sizeof(One));

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Installing the test miniport failed: %lu\n", GetLastError());

    Start = GetTickCount();
    do
    {
        Found = NdisSgRead(Key, L"HangIrql", &Irql);
        if (Found)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Found, "MiniportCheckForHangEx was not called\n");
    if (Found)
        ok(Irql == 0, "MiniportCheckForHangEx ran at IRQL %lu, expected PASSIVE_LEVEL\n", Irql);

    RegSetValueExW(Key, L"HangCheck", 0, REG_DWORD, (PBYTE)&Zero, sizeof(Zero));
    RegDeleteValueW(Key, L"Done");
    Reboot = TRUE;
    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Reinstalling the test miniport failed: %lu\n", GetLastError());
    ok(!Reboot, "Reinstalling the started test miniport needs a reboot\n");
    Start = GetTickCount();
    do
    {
        if (NdisSgRead(Key, L"Done", &Done) && Done)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Done == 1, "The started test miniport was not restarted by the reinstall\n");
    RegCloseKey(Key);
}

/* Binds the test miniport to the device, which registers its message interrupt when the device starts, and returns the key of its results */
static HKEY NdisSgInstallMessageMiniport(PCWSTR HardwareId, ULONG MessageBlock, ULONG MessageOnly, ULONG MessageHold, BOOL ExpectStart)
{
    WCHAR InfPath[MAX_PATH];
    ULONG One = 1, Done = 0;
    BOOL Reboot = FALSE;
    PWSTR Filename;
    HKEY Key = NULL;
    DWORD Length, Start;

    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = Length && Length < RTL_NUMBER_OF(InfPath) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_ndissg.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot build the INF path\n");
        return NULL;
    }
    wcscpy(Filename + 1, L"kmtest_ndissg.inf");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);
    ok(RegCreateKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, NULL, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS,
       "Cannot create the parameters key\n");
    if (!Key)
        return NULL;
    RegSetValueExW(Key, L"MessageDpc", 0, REG_DWORD, (PBYTE)&One, sizeof(One));
    if (MessageBlock != 0)
        RegSetValueExW(Key, L"MessageBlock", 0, REG_DWORD, (PBYTE)&MessageBlock, sizeof(MessageBlock));
    if (MessageOnly != 0)
        RegSetValueExW(Key, L"MessageOnly", 0, REG_DWORD, (PBYTE)&MessageOnly, sizeof(MessageOnly));
    if (MessageHold != 0)
        RegSetValueExW(Key, L"MessageHold", 0, REG_DWORD, (PBYTE)&MessageHold, sizeof(MessageHold));

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareId, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Installing the test miniport failed: %lu\n", GetLastError());
    if (!ExpectStart)
        return Key;
    Start = GetTickCount();
    do
    {
        if (NdisSgRead(Key, L"Done", &Done) && Done)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Done == 1, "The test miniport did not report its results\n");
    return Key;
}

/* NdisMQueueDpc keeps one DPC per message and processor: two messages queued on one processor both run */
/* Once connected, the MSI capability is enabled for as many messages as were given (log2), holds message 0's address
 * and data, and masks none of them */
static VOID NdisSgCheckMsi(HKEY Key, ULONG Count)
{
    ULONG Value;

    Value = 0;
    ok(NdisSgRead(Key, L"HwMsiEnabled", &Value) && Value == 1, "MSI is not enabled (%lu)\n", Value);
    Value = 7;
    ok(NdisSgRead(Key, L"HwMsiMme", &Value) && Count != 0 && (1UL << Value) == Count,
       "MSI is enabled for %lu messages, %lu were given\n", 1UL << (Value & 7), Count);
    Value = 0;
    ok(NdisSgRead(Key, L"HwMsiMatch", &Value) && Value == 1, "The MSI address and data are not those of message 0\n");
    Value = MAXULONG;
    ok(NdisSgRead(Key, L"HwMsiMasked", &Value) && Value == 0, "Connected MSI messages are masked (%#lx)\n", Value);
}

/* Once connected, the MSI-X table holds each message's address and data, unmasked, and the function is enabled and
 * not masked; NdisMConfigMSIXTableEntry masks, unmasks and remaps one entry and refuses an entry past the table, a
 * message past the connected ones and an unknown operation; disconnecting leaves the table and the enable as they are */
static VOID NdisSgCheckMsix(HKEY Key)
{
    ULONG Value, Count = 0;

    NdisSgRead(Key, L"MessageCount", &Count);
    Value = 0;
    ok(NdisSgRead(Key, L"HwMsixEnabled", &Value) && Value == 1, "MSI-X is not enabled (%lu)\n", Value);
    Value = 1;
    ok(NdisSgRead(Key, L"HwMsixFunctionMask", &Value) && Value == 0, "The MSI-X function is masked\n");
    Value = 0;
    ok(NdisSgRead(Key, L"HwMsixMapped", &Value) && Value == 1, "The MSI-X table could not be mapped\n");
    Value = 0;
    ok(NdisSgRead(Key, L"HwMsixMatch", &Value) && Value == Count, "%lu of %lu MSI-X entries hold their message\n", Value,
       Count);
    Value = MAXULONG;
    ok(NdisSgRead(Key, L"HwMsixMasked", &Value) && Value == 0, "%lu connected MSI-X entries are masked\n", Value);
    Value = 0;
    ok(!NdisSgRead(Key, L"HwMsiEnabled", &Value) || Value == 0, "MSI is enabled beside MSI-X\n");
    Value = MAXULONG;
    ok(NdisSgRead(Key, L"HwMsixMaskedAfter", &Value) && Value == 0, "The disconnect masked %lu MSI-X entries\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"HwMsixEnabledAfter", &Value) && Value == 1, "The disconnect disabled MSI-X\n");
    {
        static const struct { PCWSTR Name; ULONG Expected; } Config[] = {
            { L"CfgMaskStatus", STATUS_SUCCESS }, { L"CfgMasked", 1 }, { L"CfgUnmaskStatus", STATUS_SUCCESS },
            { L"CfgUnmasked", 1 }, { L"CfgSetStatus", STATUS_SUCCESS }, { L"CfgSetMatch", 1 },
            { L"CfgRestoreStatus", STATUS_SUCCESS }, { L"CfgRestoreMatch", 1 },
            { L"CfgMaskPastTable", STATUS_INVALID_PARAMETER }, { L"CfgSetPastMessages", STATUS_INVALID_PARAMETER },
            { L"CfgBadOperation", STATUS_INVALID_PARAMETER } };
        ULONG Index;

        for (Index = 0; Index < RTL_NUMBER_OF(Config); ++Index)
        {
            Value = MAXULONG;
            ok(NdisSgRead(Key, Config[Index].Name, &Value) && Value == Config[Index].Expected,
               "NdisMConfigMSIXTableEntry: %ls is %#lx, expected %#lx\n", Config[Index].Name, Value, Config[Index].Expected);
        }
    }
}

START_TEST(NdisMessageDpc)
{
    ULONG Value;
    HKEY Key;

    if (skip(NdisSgDevicePresent(NDISSG_MESSAGE_HARDWARE_ID), "No %ls device to bind the test miniport to\n",
             NDISSG_MESSAGE_HARDWARE_ID))
        return;
    Key = NdisSgInstallMessageMiniport(NDISSG_MESSAGE_HARDWARE_ID, 0, 0, 0, TRUE);
    if (!Key)
        return;

    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"MessageRegister", &Value) && Value == STATUS_SUCCESS, "NdisMRegisterInterruptEx returned %#lx\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageType", &Value) && Value == NDISSG_CONNECT_MESSAGE_BASED, "Interrupt type %lu\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageCount", &Value) && Value >= 2, "%lu messages\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageQueueDpc", &Value), "The test miniport did not look NdisMQueueDpc up\n");
#if defined(_M_IX86) || defined(_M_AMD64)
    ok(Value == 1, "NDIS does not export NdisMQueueDpc\n");
#endif
    if (!skip(Value != 0, "NDIS does not export NdisMQueueDpc on this architecture\n"))
    {
        Value = 0;
        ok(NdisSgRead(Key, L"MessageFirst", &Value) && Value == 1, "The DPC of message 0 was not scheduled (%lu)\n", Value);
        Value = 0;
        ok(NdisSgRead(Key, L"MessageSecond", &Value) && Value == 1, "The DPC of message 1 was not scheduled (%lu)\n", Value);
        Value = 0;
        ok(NdisSgRead(Key, L"MessageDpcs", &Value) && Value == 3, "The DPCs of messages %#lx ran, expected 0x3\n", Value);
    }
    NdisSgCheckMsix(Key);
    RegCloseKey(Key);
}

/* The messages of a multi-message MSI capability share its one address register: all go to message 0's processor */
START_TEST(NdisMessageBlock)
{
    ULONG Value, Count, Descriptors;
    HKEY Key;

    if (skip(NdisSgDevicePresent(NDISSG_BLOCK_HARDWARE_ID), "No %ls device to bind the test miniport to\n",
             NDISSG_BLOCK_HARDWARE_ID))
        return;
    Key = NdisSgInstallMessageMiniport(NDISSG_BLOCK_HARDWARE_ID, 0, 0, 0, TRUE);
    if (!Key)
        return;

    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"MessageRegister", &Value) && Value == STATUS_SUCCESS, "NdisMRegisterInterruptEx returned %#lx\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageType", &Value) && Value == NDISSG_CONNECT_MESSAGE_BASED, "Interrupt type %lu\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageCount", &Value) && Value >= 2, "%lu messages\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageShared", &Value) && Value == 7, "The messages share %#lx, expected 0x7\n", Value);
    Value = Count = Descriptors = 0;
    NdisSgRead(Key, L"MessageCount", &Count);
    ok(NdisSgRead(Key, L"MessageRawDescriptors", &Descriptors) && Descriptors == 1,
       "The block has %lu raw message descriptors, expected 1\n", Descriptors);
    ok(NdisSgRead(Key, L"MessageRawCount", &Value) && Value == Count, "The raw descriptor has %lu messages, expected %lu\n", Value, Count);
    NdisSgCheckMsi(Key, Count);
    RegCloseKey(Key);
}

/* A block of messages that cannot be allocated is not cut down to one message: the line-based alternative is
 * taken, and without one the device does not start */
START_TEST(NdisMessageFallback)
{
    ULONG Value, Lines;
    HKEY Key;

    if (skip(NdisSgDevicePresent(NDISSG_BLOCK_HARDWARE_ID), "No %ls device to bind the test miniport to\n",
             NDISSG_BLOCK_HARDWARE_ID))
        return;
    Key = NdisSgInstallMessageMiniport(NDISSG_BLOCK_HARDWARE_ID, 32, 0, 0, TRUE);
    if (!Key)
        return;
    Value = 0;
    ok(NdisSgRead(Key, L"MessageFiltered", &Value) && Value != 0, "No message requirement was filtered (%lu)\n", Value);
    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"MessageRegister", &Value) && Value == STATUS_SUCCESS, "NdisMRegisterInterruptEx returned %#lx\n", Value);
    Value = 0;
    ok(NdisSgRead(Key, L"MessageType", &Value) && Value == NDISSG_CONNECT_LINE_BASED, "Interrupt type %lu\n", Value);
    Value = NDISSG_UNSET;
    ok(NdisSgRead(Key, L"MessageCount", &Value) && Value == 0, "%lu messages, expected none\n", Value);
    RegCloseKey(Key);

    Key = NdisSgInstallMessageMiniport(NDISSG_BLOCK_HARDWARE_ID, 32, 1, 0, FALSE);
    if (!Key)
        return;
    Value = 0;
    ok(NdisSgRead(Key, L"MessageOnlyLists", &Value) && Value != 0, "No alternative list kept a message interrupt (%lu)\n", Value);
    Value = Lines = 0;
    NdisSgRead(Key, L"MessageLists", &Value);
    NdisSgRead(Key, L"MessageLineDropped", &Lines);
    trace("%lu alternative lists, %lu line interrupts dropped\n", Value, Lines);
    Value = NdisSgDeviceProblem(NDISSG_BLOCK_HARDWARE_ID);
    ok(Value == CM_PROB_NORMAL_CONFLICT, "The device has problem %lu, expected %u\n", Value, CM_PROB_NORMAL_CONFLICT);
    Value = 0;
    ok(!NdisSgRead(Key, L"Done", &Value) || Value == 0, "The test miniport was initialized\n");
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);

    NdisSgRestartDevice(NDISSG_BLOCK_HARDWARE_ID);
    Value = NdisSgDeviceProblem(NDISSG_BLOCK_HARDWARE_ID);
    ok(Value != CM_PROB_NORMAL_CONFLICT, "The restarted device still has a resource conflict\n");
}

/* The number of present PCI devices with the ID */
static ULONG NdisSgDeviceCount(PCWSTR HardwareId)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices;
    ULONG Count = 0;
    DWORD Index;

    Devices = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return 0;
    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); ++Index)
        Count += NdisSgDeviceMatches(Devices, &Device, HardwareId) ? 1 : 0;
    SetupDiDestroyDeviceInfoList(Devices);
    return Count;
}

/* Controllers that keep their MSI blocks started: a block takes one raw token whatever its number of messages, and
 * a controller whose block no longer fits among the free vectors is given one message */
START_TEST(NdisMessageHold)
{
    WCHAR Name[32] = { 0 };
    ULONG Adapters = 0, Expected, Index, Type, Msi, Block = 0, Count[NDISSG_HOLD_COUNT] = { 0 }, Vector[2] = { 0, 0 };
    HKEY Key;

    Expected = NdisSgDeviceCount(NDISSG_BLOCK_HARDWARE_ID);
    if (skip(Expected >= 2 && Expected <= NDISSG_HOLD_COUNT, "%lu %ls devices, need 2 to %u\n", Expected,
             NDISSG_BLOCK_HARDWARE_ID, NDISSG_HOLD_COUNT))
        return;
    Key = NdisSgInstallMessageMiniport(NDISSG_BLOCK_HARDWARE_ID, 0, 0, 1, FALSE);
    if (!Key)
        return;

    for (Index = 0; Index < NDISSG_HOLD_COUNT; ++Index)
    {
        Type = 0;
        _snwprintf(Name, RTL_NUMBER_OF(Name) - 1, L"HoldType%02lu", Index);
        if (!NdisSgRead(Key, Name, &Type))
            break;
        ++Adapters;
        ok(Type == NDISSG_CONNECT_MESSAGE_BASED, "Adapter %lu: interrupt type %lu\n", Index, Type);
        _snwprintf(Name, RTL_NUMBER_OF(Name) - 1, L"HoldCount%02lu", Index);
        NdisSgRead(Key, Name, &Count[Index]);
        if (Count[Index] > Block)
            Block = Count[Index];
        _snwprintf(Name, RTL_NUMBER_OF(Name) - 1, L"HoldMsi%02lu", Index);
        Msi = 0;
        NdisSgRead(Key, Name, &Msi);
        ok((Msi & 3) == 3 && (1UL << (Msi >> 4)) == Count[Index],
           "Adapter %lu: MSI enable %lu, address and data %lu, enabled for %lu messages, %lu were given\n", Index, Msi & 1,
           (Msi >> 1) & 1, 1UL << ((Msi >> 4) & 7), Count[Index]);
        if (Index < RTL_NUMBER_OF(Vector))
        {
            _snwprintf(Name, RTL_NUMBER_OF(Name) - 1, L"HoldRawVector%02lu", Index);
            NdisSgRead(Key, Name, &Vector[Index]);
        }
        trace("adapter %lu: type %lu, %lu messages\n", Index, Type, Count[Index]);
    }
    for (Index = 0; Index < Adapters; ++Index)
        ok(Count[Index] == Block || Count[Index] == 1, "Adapter %lu: %lu messages, expected %lu or 1\n", Index,
           Count[Index], Block);
    ok(Adapters == Expected, "%lu adapters hold their messages, expected %lu\n", Adapters, Expected);
    ok(Block >= 2, "The first block has %lu messages\n", Block);
    ok(Vector[0] - Vector[1] == 1 || Vector[1] - Vector[0] == 1,
       "The raw tokens %#lx and %#lx of the first two blocks are not adjacent\n", Vector[0], Vector[1]);
    RegCloseKey(Key);
}
