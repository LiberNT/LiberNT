/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The route to a USB device and the transaction translator it is reached through
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define NONE 0xFFFF
#define DEPTH 8

typedef struct _NODE
{
    ULONG Speed;
    USHORT Port;
} NODE;

/* From the port of the root hub down to the device; the hub in tier n has the address 10 + n */
static const struct
{
    const char *Name;
    NODE Nodes[DEPTH];
    ULONG Count;
    ULONG RootTts;
    ULONG Route;
    USHORT RootPort;
    USHORT TtHub;
    USHORT TtPort;
} Cases[] =
{
    { "high speed at the root", { { UsbHighSpeed, 4 } }, 1, 0, 0, 4, NONE, 0 },
    { "full speed at the root", { { UsbFullSpeed, 2 } }, 1, 0, 0, 2, NONE, 0 },
    { "full speed at a root hub with a translator", { { UsbFullSpeed, 2 } }, 1, 1, 0, 2, USBPORT_INTEGRATED_TT_HUB_ADDRESS, 2 },
    { "high speed at a root hub with a translator", { { UsbHighSpeed, 2 } }, 1, 1, 0, 2, NONE, 0 },
    { "high speed below a hub", { { UsbHighSpeed, 4 }, { UsbHighSpeed, 3 } }, 2, 0, 0x3, 4, NONE, 0 },
    { "low speed below a high speed hub", { { UsbHighSpeed, 4 }, { UsbLowSpeed, 3 } }, 2, 0, 0x3, 4, 10, 3 },
    { "full speed below two hubs", { { UsbHighSpeed, 1 }, { UsbHighSpeed, 2 }, { UsbFullSpeed, 7 } }, 3, 0, 0x72, 1, 11, 7 },
    { "a translator above a full speed hub", { { UsbHighSpeed, 1 }, { UsbFullSpeed, 2 }, { UsbLowSpeed, 7 } }, 3, 1, 0x72, 1, 10, 2 },
    { "a full speed hub at the root", { { UsbFullSpeed, 6 }, { UsbLowSpeed, 7 } }, 2, 0, 0x7, 6, NONE, 0 },
    { "a full speed hub at a translating root", { { UsbFullSpeed, 6 }, { UsbLowSpeed, 7 } }, 2, 1, 0x7, 6, USBPORT_INTEGRATED_TT_HUB_ADDRESS, 6 },
    { "a port above 15", { { UsbSuperSpeed, 1 }, { UsbSuperSpeed, 20 } }, 2, 0, 0xF, 1, NONE, 0 },
    { "five hubs", { { UsbSuperSpeed, 9 }, { UsbSuperSpeed, 1 }, { UsbSuperSpeed, 2 }, { UsbSuperSpeed, 3 }, { UsbSuperSpeed, 4 }, { UsbSuperSpeed, 5 } },
      6, 0, 0x54321, 9, NONE, 0 },
    { "too many hubs", { { UsbSuperSpeed, 9 }, { UsbSuperSpeed, 1 }, { UsbSuperSpeed, 2 }, { UsbSuperSpeed, 3 }, { UsbSuperSpeed, 4 }, { UsbSuperSpeed, 5 }, { UsbSuperSpeed, 6 } },
      7, 0, 0x65432, 9, NONE, 0 },
};

int main(void)
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    USBPORT_DEVICE_HANDLE Devices[DEPTH + 1];
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        memset(Devices, 0, sizeof(Devices));
        Devices[0].IsRootHub = TRUE;
        Devices[0].DeviceSpeed = UsbHighSpeed;
        Devices[0].TtCount = Cases[i].RootTts;
        for (j = 0; j < Cases[i].Count; j++)
        {
            Devices[j + 1].HubDeviceHandle = &Devices[j];
            Devices[j + 1].DeviceSpeed = Cases[i].Nodes[j].Speed;
            Devices[j + 1].PortNumber = Cases[i].Nodes[j].Port;
            Devices[j + 1].DeviceAddress = 10 + j;
        }
        memset(&Properties, 0xCC, sizeof(Properties));
        USBPORT_ComputeTopologyProperties(&Devices[Cases[i].Count], &Properties);
        HOST_CHECK_MSG(Properties.RouteString == Cases[i].Route && Properties.RootPortNumber == Cases[i].RootPort,
                       "%s: route 0x%x from port %u", Cases[i].Name, (unsigned)Properties.RouteString, Properties.RootPortNumber);
        HOST_CHECK_MSG(Properties.TtHubAddr == Cases[i].TtHub && Properties.TtPortNumber == Cases[i].TtPort,
                       "%s: translator %u, port %u", Cases[i].Name, Properties.TtHubAddr, Properties.TtPortNumber);
    }

    memset(&Properties, 0xCC, sizeof(Properties));
    USBPORT_ComputeTopologyProperties(&Devices[0], &Properties);
    HOST_CHECK(!Properties.RouteString && !Properties.RootPortNumber && Properties.TtHubAddr == NONE && !Properties.TtPortNumber);
    return HOST_CHECK_DONE();
}
