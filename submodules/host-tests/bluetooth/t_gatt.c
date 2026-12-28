/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the ATT client and HID notification path with a scripted GATT peer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "drivers/bluetooth/bthmini/gatt.c"
#include <hostrt.h>

static BTHMINI_DEVICE Dev;
static BTHMINI_REMOTE Remote;
static UCHAR Frame[16];
static ULONG Reports, Discoveries, Disconnects;

VOID BthFormatAddress(BTH_ADDR Address, PWCHAR Buffer)
{
    Buffer[0] = 0;
}

NTSTATUS BthOpenParameters(PCWSTR Subkey, PCWSTR Leaf, PHANDLE Key)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS BthL2capSendLe(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Peer, USHORT Cid, const UCHAR *Data, ULONG Length)
{
    if (Cid != 4 || !Length || Length > sizeof(Frame))
        HostFail("bad ATT request");
    RtlCopyMemory(Frame, Data, Length);
    if (Data[0] == 0x10)
        Discoveries++;
    return STATUS_SUCCESS;
}

NTSTATUS BthLeConnect(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Peer)
{
    return STATUS_DEVICE_NOT_CONNECTED;
}

VOID BthLeDisconnect(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Peer)
{
    Disconnects++;
}

static VOID NTAPI Report(PVOID Context, USHORT Handle, const UCHAR *Data, ULONG Length)
{
    if (Context != &Remote || Handle != 3 || Length != 2 || Data[0] != 25 || Data[1] != 4)
        HostFail("bad report");
    Reports++;
}

int main(void)
{
    static const UCHAR Mtu[] = { 3, 64, 0 };
    static const UCHAR Services[] = { 0x11, 6, 1, 0, 4, 0, 0x12, 0x18, 5, 0, 0xff, 0xff, 1, 0x18 };
    static const UCHAR End[] = { 1, 8, 1, 0, 0x0a };
    static const UCHAR Characteristics[] = { 9, 7, 2, 0, 0x10, 3, 0, 0x4d, 0x2a };
    static const UCHAR ServiceChanged[] = { 9, 7, 6, 0, 0x20, 7, 0, 5, 0x2a };
    static const UCHAR Descriptors[] = { 5, 1, 4, 0, 2, 0x29 };
    static const UCHAR Last[] = { 1, 4, 8, 0, 0x0a };
    static const UCHAR Denied[] = { 1, 0x12, 4, 0, 3 };
    static const UCHAR Written[] = { 0x13 };
    static const UCHAR Notification[] = { 0x1b, 3, 0, 25, 4 };
    static const UCHAR Changed[] = { 0x1d, 7, 0, 1, 0, 0xff, 0xff };
    BTHMINI_GATT_REQUEST Request = {0};
    PBTHMINI_GATT State;

    InitializeListHead(&Dev.Remotes);
    InsertTailList(&Dev.Remotes, &Remote.Link);
    Remote.HasLeKey = Remote.LeConnected = Remote.LeEncrypted = TRUE;
    BthGattLinkReady(&Dev, &Remote);
    State = Remote.Gatt;
    HOST_CHECK(State && Frame[0] == 2 && State->PendingOpcode == 2);
    BthGattReceive(&Dev, &Remote, Mtu, sizeof(Mtu));
    HOST_CHECK(State->Mtu == 64 && Frame[0] == 0x10 && Frame[5] == 0 && Frame[6] == 0x28);
    BthGattReceive(&Dev, &Remote, Services, sizeof(Services));
    HOST_CHECK(State->ServiceCount == 2 && BthGattIsShort(&State->Services[0].Info.ServiceUuid, 0x1812));
    BthGattReceive(&Dev, &Remote, End, sizeof(End));
    BthGattReceive(&Dev, &Remote, End, sizeof(End));
    HOST_CHECK(Frame[0] == 8 && Frame[5] == 3 && Frame[6] == 0x28);
    BthGattReceive(&Dev, &Remote, Characteristics, sizeof(Characteristics));
    BthGattReceive(&Dev, &Remote, End, sizeof(End));
    BthGattReceive(&Dev, &Remote, ServiceChanged, sizeof(ServiceChanged));
    BthGattReceive(&Dev, &Remote, End, sizeof(End));
    HOST_CHECK(State->CharacteristicCount == 2 && Frame[0] == 4 && Frame[1] == 4);
    Request.Operation = BthMiniGattSubscribe;
    Request.Handle = 3;
    Request.NotifyContext = &Remote;
    Request.Notify = Report;
    BthGattReceive(&Dev, &Remote, Descriptors, sizeof(Descriptors));
    Remote.HasLeKey = FALSE;
    BthGattReceive(&Dev, &Remote, Last, sizeof(Last));
    Remote.HasLeKey = TRUE;
    HOST_CHECK(State->Discovered && State->DescriptorCount == 1);
    State->DescriptorCount = 0;
    HOST_CHECK(!NT_SUCCESS(BthGattInternal(&Dev, &Remote, 1, NULL, &Request)));
    BthGattReceive(&Dev, &Remote, Notification, sizeof(Notification));
    HOST_CHECK(Reports == 0);
    Reports = 0;
    State->DescriptorCount = 1;
    HOST_CHECK(BthGattInternal(&Dev, &Remote, 1, NULL, &Request) == STATUS_PENDING);
    HOST_CHECK(Frame[0] == 0x12 && Frame[1] == 4 && Frame[3] == 1 && Frame[4] == 0);
    BthGattReceive(&Dev, &Remote, Denied, sizeof(Denied));
    BthGattReceive(&Dev, &Remote, Notification, sizeof(Notification));
    HOST_CHECK(!Reports);
    Reports = 0;
    HOST_CHECK(BthGattInternal(&Dev, &Remote, 1, NULL, &Request) == STATUS_PENDING);
    BthGattReceive(&Dev, &Remote, Written, sizeof(Written));
    BthGattReceive(&Dev, &Remote, Notification, sizeof(Notification));
    HOST_CHECK(Reports == 1);
    BthGattUnsubscribe(State, 3, &Remote);
    BthGattReceive(&Dev, &Remote, Notification, sizeof(Notification));
    HOST_CHECK(Reports == 1);
    BthGattReceive(&Dev, &Remote, Changed, sizeof(Changed));
    HOST_CHECK(Frame[0] == 0x1e && Discoveries == 2 && State->Phase == GattServices);
    HostSetInterruptTime(State->Deadline * 10000);
    BthGattTick(&Dev);
    HOST_CHECK(!State->Ready && !State->PendingOpcode && Disconnects == 1);
    BthGattFree(&Remote);
    HOST_CHECK(!Remote.Gatt);
    return HOST_CHECK_DONE();
}
