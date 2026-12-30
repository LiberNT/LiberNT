/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the power data the Plug and Play manager makes of the capabilities of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include "IoPowerData.h"

typedef struct _TEST_POWER_DATA
{
    ULONG PD_Size;
    DEVICE_POWER_STATE PD_MostRecentPowerState;
    ULONG PD_Capabilities;
    ULONG PD_D1Latency;
    ULONG PD_D2Latency;
    ULONG PD_D3Latency;
    DEVICE_POWER_STATE PD_PowerStateMapping[PowerSystemMaximum];
    SYSTEM_POWER_STATE PD_DeepestSystemWake;
} TEST_POWER_DATA;

/* A started device of the Plug and Play manager, the driver finds it by the name of its device object */
static
BOOL
FindDevice(
    _Out_ DEVINST *Device,
    _Out_writes_bytes_(Size) PWSTR Name,
    _In_ ULONG Size)
{
    static WCHAR List[0x8000];
    ULONG Status, Problem, Length;
    PCWSTR Id;

    if (CM_Get_Device_ID_ListW(L"ROOT", List, RTL_NUMBER_OF(List),
                               CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS)
    {
        return FALSE;
    }

    for (Id = List; *Id; Id += wcslen(Id) + 1)
    {
        Length = Size;
        if (CM_Locate_DevNodeW(Device, (DEVINSTID_W)Id, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
            CM_Get_DevNode_Status(&Status, &Problem, *Device, 0) == CR_SUCCESS &&
            (Status & (DN_STARTED | DN_HAS_PROBLEM)) == DN_STARTED &&
            CM_Get_DevNode_Registry_PropertyW(*Device, CM_DRP_PHYSICAL_DEVICE_OBJECT_NAME, NULL, Name, &Length, 0) == CR_SUCCESS &&
            Name[0])
        {
            trace("Test device %ls, %ls\n", Id, Name);
            return TRUE;
        }
    }
    return FALSE;
}

/* States are D0 to D3, or - for none, in S0 to S5 */
typedef struct _POWER_DATA_CASE
{
    BOOLEAN DeviceD1, DeviceD2;
    UCHAR WakeFrom;
    BOOLEAN WarmEject;
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake;
    PCSTR States;
    ULONG Capabilities;
    SYSTEM_POWER_STATE DeepestWake;
} POWER_DATA_CASE;

static const POWER_DATA_CASE Cases[] =
{
    /* What the stack declares */
    { FALSE, FALSE, 0x0, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "033333", 0x009, PowerSystemUnspecified },
    { TRUE, FALSE, 0x0, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "033333", 0x00B, PowerSystemUnspecified },
    { FALSE, TRUE, 0x0, TRUE, PowerSystemUnspecified, PowerDeviceUnspecified, "033333", 0x10D, PowerSystemUnspecified },
    { FALSE, FALSE, 0x1, FALSE, PowerSystemWorking, PowerDeviceUnspecified, "033333", 0x019, PowerSystemWorking },
    { FALSE, FALSE, 0x2, FALSE, PowerSystemWorking, PowerDeviceUnspecified, "033333", 0x039, PowerSystemWorking },
    { FALSE, FALSE, 0x4, FALSE, PowerSystemWorking, PowerDeviceUnspecified, "033333", 0x059, PowerSystemWorking },
    { FALSE, FALSE, 0x8, FALSE, PowerSystemWorking, PowerDeviceUnspecified, "033333", 0x099, PowerSystemWorking },

    /* The deepest state it wakes from */
    { FALSE, FALSE, 0x0, FALSE, PowerSystemWorking, PowerDeviceD0, "033333", 0x019, PowerSystemWorking },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemWorking, PowerDeviceD1, "033333", 0x03B, PowerSystemWorking },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemWorking, PowerDeviceD2, "033333", 0x05D, PowerSystemWorking },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemWorking, PowerDeviceD3, "033333", 0x099, PowerSystemWorking },

    /* The state it has in the deepest sleep it ends */
    { FALSE, FALSE, 0x0, FALSE, PowerSystemSleeping1, PowerDeviceUnspecified, "003333", 0x019, PowerSystemSleeping1 },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemSleeping2, PowerDeviceUnspecified, "031333", 0x02B, PowerSystemSleeping2 },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemSleeping3, PowerDeviceUnspecified, "033233", 0x04D, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemHibernate, PowerDeviceUnspecified, "033233", 0x089, PowerSystemHibernate },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemShutdown, PowerDeviceUnspecified, "033332", 0x04D, PowerSystemShutdown },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemSleeping3, PowerDeviceUnspecified, "033-33", 0x009, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemMaximum, PowerDeviceUnspecified, "033333", 0x009, PowerSystemMaximum },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemSleeping3, PowerDeviceD3, "033233", 0x0CD, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x1, FALSE, PowerSystemSleeping3, PowerDeviceD1, "033233", 0x07F, PowerSystemSleeping3 },

    /* It wakes but names no sleep: S3 as soon as it can signal from its state in S1 */
    { FALSE, FALSE, 0x8, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "033333", 0x089, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x0, FALSE, PowerSystemUnspecified, PowerDeviceD3, "033333", 0x089, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x4, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "033333", 0x049, PowerSystemUnspecified },
    { FALSE, FALSE, 0x4, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "023333", 0x049, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x4, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "032222", 0x049, PowerSystemUnspecified },
    { FALSE, FALSE, 0x2, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "003333", 0x029, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x5, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "013333", 0x059, PowerSystemSleeping3 },
    { FALSE, FALSE, 0x1, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "0-----", 0x019, PowerSystemUnspecified },
    { FALSE, FALSE, 0x8, FALSE, PowerSystemUnspecified, PowerDeviceUnspecified, "0-3333", 0x089, PowerSystemUnspecified },
};

static
VOID
TestCase(
    _In_ DEVINST Device,
    _In_ ULONG Number)
{
    const POWER_DATA_CASE *Case = &Cases[Number];
    POWER_DATA_ANSWER Answer = { 0 };
    TEST_POWER_DATA Data = { 0 };
    ULONG Size = sizeof(Data), State;
    DWORD Length = 0;

    Answer.DeviceD1 = Case->DeviceD1;
    Answer.DeviceD2 = Case->DeviceD2;
    Answer.WakeFrom = Case->WakeFrom;
    Answer.WarmEject = Case->WarmEject;
    Answer.SystemWake = Case->SystemWake;
    Answer.DeviceWake = Case->DeviceWake;
    for (State = PowerSystemWorking; State < PowerSystemMaximum; State++)
    {
        if (Case->States[State - PowerSystemWorking] != '-')
            Answer.DeviceState[State] = PowerDeviceD0 + Case->States[State - PowerSystemWorking] - '0';
    }
    Answer.Latency[0] = Number + 1;
    Answer.Latency[1] = Number + 100;
    Answer.Latency[2] = Number + 1000;
    ok_eq_int(KmtSendBufferToDriver(IOCTL_POWER_DATA_ANSWER, &Answer, sizeof(Answer), &Length), ERROR_SUCCESS);

    ok_eq_int(CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_DEVICE_POWER_DATA, NULL, &Data, &Size, 0), CR_SUCCESS);
    ok_eq_ulong(Data.PD_Size, (ULONG)sizeof(Data));
    ok_eq_int(Data.PD_MostRecentPowerState, PowerDeviceD0);
    ok(Data.PD_Capabilities == Case->Capabilities, "case %lu: capabilities 0x%lx, expected 0x%lx\n", Number,
       Data.PD_Capabilities, Case->Capabilities);
    ok(Data.PD_DeepestSystemWake == Case->DeepestWake, "case %lu: wakes from %d, expected %d\n", Number,
       Data.PD_DeepestSystemWake, Case->DeepestWake);
    ok(!memcmp(Data.PD_PowerStateMapping, Answer.DeviceState, sizeof(Answer.DeviceState)), "case %lu: other device states\n",
       Number);
    ok(Data.PD_D1Latency == Answer.Latency[0] && Data.PD_D2Latency == Answer.Latency[1] &&
       Data.PD_D3Latency == Answer.Latency[2], "case %lu: latencies %lu %lu %lu\n", Number, Data.PD_D1Latency,
       Data.PD_D2Latency, Data.PD_D3Latency);
}

START_TEST(IoPowerData)
{
    WCHAR Name[128];
    DEVINST Device;
    DWORD Error;
    ULONG Case;

    if (!FindDevice(&Device, Name, sizeof(Name)))
    {
        skip(FALSE, "No started device\n");
        return;
    }

    Error = KmtLoadAndOpenDriver(L"IoPowerData", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Error = KmtSendWStringToDriver(IOCTL_POWER_DATA_ATTACH, Name);
    ok_eq_int(Error, ERROR_SUCCESS);
    for (Case = 0; !Error && Case < RTL_NUMBER_OF(Cases); Case++)
        TestCase(Device, Case);

    ok_eq_int(KmtSendToDriver(IOCTL_POWER_DATA_DETACH), ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}
