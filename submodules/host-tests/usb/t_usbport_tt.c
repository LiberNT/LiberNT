/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The transaction translators of a high speed bus: which device uses which one, the bus time they take, their end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

#define TT_TIME (TOTAL_USB11_BUS_BANDWIDTH / 10) /* the time of a frame that a translator without periodic pipes takes */

static const PIPE Keyboard[] = { { USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 8 } };

static ULONG FreeTime;
static ULONG UsesBefore;

static VOID Prepare(VOID)
{
    StartBus(USB_MINIPORT_FLAGS_USB2, TOTAL_USB20_BUS_BANDWIDTH);
    FreeTime = Extension->Bandwidth[0];
    Calls[0] = 0;
}

static VOID CheckTime(ULONG Translators, const char *Name)
{
    ULONG i;

    for (i = 0; i < 32 && Extension->Bandwidth[i] == FreeTime - Translators * TT_TIME; i++)
        ;
    HOST_CHECK_MSG(i == 32, "%s: frame %u has %u bit times free, not %u", Name, (unsigned)i, (unsigned)Extension->Bandwidth[i % 32],
                   (unsigned)(FreeTime - Translators * TT_TIME));
}

static PUSB2_TT_EXTENSION TtOf(PUSBPORT_DEVICE_HANDLE Hub, ULONG Number)
{
    PLIST_ENTRY Entry;

    for (Entry = Hub->TtList.Flink; Entry != &Hub->TtList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, USB2_TT_EXTENSION, Link)->TtNumber == Number)
            return CONTAINING_RECORD(Entry, USB2_TT_EXTENSION, Link);
    }
    return NULL;
}

static VOID CheckTt(PUSBPORT_DEVICE_HANDLE Hub, USHORT Port, PUSBPORT_DEVICE_HANDLE TtHub, ULONG Number, USHORT TtPort, const char *Name)
{
    PUSBPORT_DEVICE_HANDLE FoundHub = (PVOID)1;
    USHORT FoundPort = Port;
    PUSB2_TT_EXTENSION Tt = USBPORT_GetTt(&Fdo, Hub, &FoundPort, &FoundHub);

    if (!TtHub)
    {
        HOST_CHECK_MSG(!Tt && !FoundHub, "%s: translator %u, hub %p", Name, Tt ? Tt->TtNumber : 0, (void *)FoundHub);
        return;
    }
    HOST_CHECK_MSG(Tt && Tt == TtOf(TtHub, Number) && FoundHub == TtHub && FoundPort == TtPort, "%s: translator %u of %u, port %u", Name,
                   Tt ? Tt->TtNumber : 0, FoundHub && Tt ? FoundHub->DeviceAddress : 0, FoundPort);
}

static VOID TestChoice(VOID)
{
    PUSBPORT_DEVICE_HANDLE Single, Multi, Slow, Slower, None;

    Prepare();
    Single = Attach(Root, 1, UsbHighSpeed);
    Multi = Attach(Single, 4, UsbHighSpeed);
    None = Attach(Root, 2, UsbHighSpeed);
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Single, 1) == STATUS_SUCCESS && USBPORT_Initialize20Hub(&Fdo, Multi, 7) == STATUS_SUCCESS);
    Slow = Attach(Multi, 5, UsbFullSpeed);
    Slower = Attach(Slow, 2, UsbFullSpeed);
    HOST_CHECK(Slow->TtExtension == TtOf(Multi, 5) && Slower->TtExtension == TtOf(Multi, 5));

    CheckTt(Single, 3, Single, 1, 3, "a hub with one translator");
    CheckTt(Multi, 7, Multi, 7, 7, "a hub with a translator for every port");
    CheckTt(Multi, 8, NULL, 0, 0, "a port that the hub does not have");
    CheckTt(Slow, 4, Multi, 5, 5, "behind a full speed hub");
    CheckTt(Slower, 1, Multi, 5, 5, "behind two full speed hubs");
    CheckTt(None, 1, NULL, 0, 0, "a high speed device without translators");
    CheckTt(Root, 1, NULL, 0, 0, "a root hub with companion controllers");
    CheckTime(8, "eight translators");

    USBPORT_RemoveDevice(&Fdo, Slow, 0);
    CheckTt(Slower, 1, NULL, 0, 0, "behind a hub that is gone");
    USBPORT_RemoveDevice(&Fdo, Slower, 0);
    USBPORT_RemoveDevice(&Fdo, Multi, 0);
    CheckTime(1, "one hub is gone");
    USBPORT_RemoveDevice(&Fdo, None, 0);
    USBPORT_RemoveDevice(&Fdo, Single, 0);
    Settle();
    CheckTime(0, "all hubs are gone");
    HOST_CHECK_MSG(!PoolBlocks, "%d blocks of memory are left", (int)PoolBlocks);
}

static VOID TestRootHub(VOID)
{
    PUSBPORT_DEVICE_HANDLE Device;
    ULONG i;

    Prepare();
    Extension->RootHubPdo = &RootHubPdo;
    HOST_CHECK(USBPORT_InitializeRootHubTts(&Fdo, Root, 3) == STATUS_SUCCESS && Root->TtCount == 3 && CountList(&Root->TtList) == 3);
    for (i = 1; i <= 3; i++)
    {
        HOST_CHECK(TtOf(Root, i) && TtOf(Root, i)->DeviceAddress == USBPORT_INTEGRATED_TT_HUB_ADDRESS);
        HOST_CHECK(TtOf(Root, i)->RootHubPdo == &RootHubPdo);
        CheckTt(Root, i, Root, i, i, "a port of a root hub with translators");
    }
    CheckTime(3, "the root hub");

    /* The hub driver starts every hub, these translators are not its business */
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Root, 1) == STATUS_SUCCESS && Root->TtCount == 3 && CountList(&Root->TtList) == 3);
    Device = Attach(Root, 2, UsbLowSpeed);
    HOST_CHECK(Device->TtExtension == TtOf(Root, 2));
    USBPORT_RemoveDevice(&Fdo, Device, 0);
    Settle();
    CheckTime(3, "the root hub");

    /* The memory ends before the last port */
    Prepare();
    HostPoolFailAfter = 2;
    HOST_CHECK(USBPORT_InitializeRootHubTts(&Fdo, Root, 4) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(CountList(&Root->TtList) == 2 && Root->TtCount == 2, "%u of %u translators", (unsigned)CountList(&Root->TtList), (unsigned)Root->TtCount);
    CheckTime(2, "a part of the translators");
}

/* The hub driver stops and starts a hub without a reset */
static VOID TestSecondStart(VOID)
{
    PUSBPORT_DEVICE_HANDLE Hub, Device, Later;
    PUSBPORT_INTERFACE_HANDLE Handle;
    PUSB2_TT_EXTENSION Used;
    ULONG i;

    Prepare();
    Hub = Attach(Root, 1, UsbHighSpeed);
    UsesBefore = SemaphoreUses;
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 4) == STATUS_SUCCESS);
    HOST_CHECK_MSG(SemaphoreUses == UsesBefore + 1 && IsSemaphoreFree, "the bus time is changed without DeviceSemaphore");
    CheckTime(4, "the first start");
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 4) == STATUS_SUCCESS);
        HOST_CHECK_MSG(CountList(&Hub->TtList) == 4 && Hub->TtCount == 4, "start %u: the hub has %u translators", (unsigned)i + 2, (unsigned)CountList(&Hub->TtList));
        CheckTime(4, "another start");
    }
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 1) == STATUS_SUCCESS && Hub->TtCount == 1 && CountList(&Hub->TtList) == 1);
    CheckTime(1, "a start with one translator");

    /* A device behind the hub goes on with the translator that it has */
    Device = Attach(Hub, 3, UsbLowSpeed);
    Handle = AddInterface(Device, 0, 0, Keyboard, 1);
    Used = Device->TtExtension;
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 1) == STATUS_SUCCESS);
    HOST_CHECK(CountList(&Hub->TtList) == 1 && Used != TtOf(Hub, 1) && Handle->PipeHandle[0].Endpoint->TtExtension == Used);
    HOST_CHECK(CountList(&Used->EndpointList) == 2);
    Later = Attach(Hub, 2, UsbFullSpeed);
    HOST_CHECK(Later->TtExtension == TtOf(Hub, 1));
    USBPORT_RemoveDevice(&Fdo, Device, 0);
    Settle();
    CheckTime(1, "the last device of an old translator is gone");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    HOST_CHECK(CountList(&Later->TtExtension->EndpointList) == 1);
    CheckTime(1, "the hub is gone before its device");
    USBPORT_RemoveDevice(&Fdo, Later, 0);
    Settle();
    CheckTime(0, "all are gone");
    HOST_CHECK_MSG(!PoolBlocks && CountAddresses() == 1, "%d blocks of memory are left", (int)PoolBlocks);
    CheckLockOrder();
}

static VOID TestFailure(VOID)
{
    PUSBPORT_DEVICE_HANDLE Hub;
    USBPORT_DEVICE_HANDLE Unknown;
    NTSTATUS Status;

    Prepare();
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, NULL, 1) == STATUS_INVALID_PARAMETER);

    memset(&Unknown, 0, sizeof(Unknown));
    InitializeListHead(&Unknown.TtList);
    Status = USBPORT_Initialize20Hub(&Fdo, &Unknown, 2);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_CONNECTED && IsListEmpty(&Unknown.TtList), "a hub that is not on the bus gets %u translators: 0x%x",
                   (unsigned)CountList(&Unknown.TtList), (unsigned)Status);
    CheckTime(0, "a hub that is not on the bus");

    Prepare();
    Hub = Attach(Root, 1, UsbHighSpeed);
    HostPoolFailAfter = 2;
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 4) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK(CountList(&Hub->TtList) == 2 && Hub->TtCount == 4 && IsSemaphoreFree);
    CheckTime(2, "a part of the translators");
    CheckTt(Hub, 2, Hub, 2, 2, "a port that has a translator");
    CheckTt(Hub, 3, NULL, 0, 0, "a port without a translator");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    Settle();
    CheckTime(0, "the hub is gone");
    HOST_CHECK(!PoolBlocks);
}

static VOID (*const Tests[])(VOID) = { TestChoice, TestRootHub, TestSecondStart, TestFailure };

/* With a number only that test runs */
int main(int argc, char **argv)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    return HOST_CHECK_DONE();
}
