/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the Bluetooth pairing state machine with a scripted HCI and L2CAP peer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "drivers/bluetooth/bthmini/radio.c"
#include "drivers/bluetooth/bthmini/conn.c"
#include "drivers/bluetooth/bthmini/le.c"
#include "drivers/bluetooth/bthmini/smp.c"
#include <hostrt.h>
#include <hostwdf.h>

static BTHMINI_DEVICE Dev;
static BTH_ADDR Peer;
static BTH_DEVICE_INFO Bond;

static NTSTATUS NTAPI Output(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, size_t Size, PVOID *Buffer, size_t *Length)
{
    *Buffer = &Bond;
    return STATUS_SUCCESS;
}
static NTSTATUS Result;
static ULONG Completed, Ready, Paired, Disconnects;
static USHORT Command;
static UCHAR Parameters[255], Frame[65], Resolving[39], Accepted[7];
static BOOLEAN FailStore, FailSend, Cancelled;

static BOOLEAN NTAPI IsCanceled(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request)
{
    return Cancelled;
}
static const UCHAR Advertising[] = { 0x3e, 12, 2, 1, 0, 1, 1, 2, 3, 4, 5, 0x41, 0, 0 };
static const UCHAR Connection[] = { 0x3e, 19, 1, 0, 9, 0, 0, 1, 1, 2, 3, 4, 5, 0x41, 24, 0, 0, 0, 0xf4, 1, 0 };
static const UCHAR Encrypted[] = { 8, 4, 0, 9, 0, 1 };

static PDEVICE_OBJECT NTAPI Physical(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device)
{
    return (PDEVICE_OBJECT)&Dev;
}

static NTSTATUS NTAPI Input(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, size_t Size, PVOID *Buffer, size_t *Length)
{
    *Buffer = &Peer;
    return STATUS_SUCCESS;
}

static VOID NTAPI Complete(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, NTSTATUS Status)
{
    Completed++;
    Result = Status;
}

static VOID NTAPI CompleteInfo(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, NTSTATUS Status, ULONG_PTR Bytes)
{
    if (Bytes != sizeof(Bond))
        HostFail("bad pairing response length");
    Complete(Globals, Request, Status);
}

NTSTATUS NTAPI IoReportTargetDeviceChangeAsynchronous(PDEVICE_OBJECT Pdo, PVOID Data,
                                                      PDEVICE_CHANGE_COMPLETE_CALLBACK Callback, PVOID Context)
{
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI BCryptGenRandom(BCRYPT_ALG_HANDLE Algorithm, PUCHAR Buffer, ULONG Length, ULONG Flags)
{
    RtlFillMemory(Buffer, Length, 0x37);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes,
                           ULONG Index, PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    *Key = (HANDLE)&Dev;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    return FailStore ? STATUS_DISK_FULL : STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key)
{
    return STATUS_SUCCESS;
}

NTSTATUS BthHciQueueCommand(PBTHMINI_DEVICE Device, USHORT Opcode, const UCHAR *Data, UCHAR Length)
{
    if (FailSend && Opcode == HCI_CREATE_CONNECTION)
        return STATUS_INSUFFICIENT_RESOURCES;
    Command = Opcode;
    if (Length)
        RtlCopyMemory(Parameters, Data, Length);
    if (Opcode == 0x2027 && Length == sizeof(Resolving))
        RtlCopyMemory(Resolving, Data, Length);
    if (Opcode == 0x2011 && Length == sizeof(Accepted))
        RtlCopyMemory(Accepted, Data, Length);
    if (Opcode == HCI_DISCONNECT)
        Disconnects++;
    return STATUS_SUCCESS;
}

NTSTATUS BthL2capSendLe(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote, USHORT Cid, const UCHAR *Data, ULONG Length)
{
    if (FailSend)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Frame, Data, Length);
    return STATUS_SUCCESS;
}

BOOLEAN BthGattConnectionParameters(PBTHMINI_REMOTE Remote, PBTHMINI_LE_PARAMETERS Settings)
{
    return FALSE;
}

VOID BthGattLinkReady(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote) { Ready++; }
VOID BthGattPaired(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote) { Paired++; }
VOID BthGattLinkDown(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote, NTSTATUS Status) {}
VOID BthGattTick(PBTHMINI_DEVICE Device) {}
VOID BthGattFree(PBTHMINI_REMOTE Remote) {}

static PBTHMINI_REMOTE Begin(BOOLEAN Extended)
{
    PBTHMINI_REMOTE Remote;

    RtlZeroMemory(&Bond, sizeof(Bond));
    RtlZeroMemory(&Dev, sizeof(Dev));
    InitializeListHead(&Dev.Remotes);
    Dev.LeEnabled = Dev.Discovering = TRUE;
    Dev.LeExtendedScan = Extended;
    Completed = Ready = Paired = Disconnects = 0;
    Command = 0;
    FailStore = FALSE;
    Result = STATUS_PENDING;
    HostSetInterruptTime(0);
    BthLeEvent(&Dev, Advertising, sizeof(Advertising));
    Remote = BthRadioFindRemote(&Dev, BthReadAddress(Advertising + 6));
    if (!Remote)
        HostFail("missing advertiser");
    HOST_CHECK(Remote->LeAddressType == 1);
    Peer = RtlUlonglongByteSwap(Remote->Address) >> 16;
    HOST_CHECK(BthConnStartAuthentication(&Dev, (WDFREQUEST)&Peer) == STATUS_PENDING);
    HOST_CHECK(Command == (Extended ? 0x2043 : 0x200d));
    HOST_CHECK(Parameters[Extended ? 2 : 5] == 1);
    HOST_CHECK(!memcmp(Parameters + (Extended ? 3 : 6), Advertising + 6, 6));
    return Remote;
}

static PBTHMINI_REMOTE Link(VOID)
{
    PBTHMINI_REMOTE Remote = Begin(TRUE);
    BthLeEvent(&Dev, Connection, sizeof(Connection));
    HOST_CHECK(Frame[0] == 1 && (Frame[3] & 9) == 9 && Frame[4] == 16 && Frame[6] == 3);
    if (!Remote->Smp)
        HostFail("security did not start");
    HOST_CHECK(Remote->LeConnected && !Completed && !Ready);
    return Remote;
}

static VOID Timeouts(VOID)
{
    static const UCHAR Confirm[17] = { 3 };
    static const UCHAR NeedsDisplay[] = { 2, 2, 0, 5, 16, 0, 1 };
    PBTHMINI_REMOTE Remote = Begin(FALSE);

    HostSetInterruptTime(15000ULL * 10000);
    BthLeTick(&Dev);
    HOST_CHECK(Command == 0x200e);
    HostSetInterruptTime(30000ULL * 10000);
    BthLeTick(&Dev);
    HOST_CHECK(Completed == 1 && Result == STATUS_IO_TIMEOUT);
    HOST_CHECK(!Remote->LeConnecting && !Dev.LeConnectPending);
    BthRadioFreeRemotes(&Dev);
    HOST_CHECK(!Dev.LeConnectPending && !Dev.LeInitiator && !Dev.LeConnectCancelled);

    Remote = Begin(FALSE);
    Cancelled = TRUE;
    BthSmpTick(&Dev);
    Cancelled = FALSE;
    BthLeEvent(&Dev, Connection, sizeof(Connection));
    HOST_CHECK(Completed == 1 && Result == STATUS_CANCELLED && Disconnects == 1 && !Remote->LeConnected && !Ready);
    BthRadioFreeRemotes(&Dev);

    Remote = Link();
    BthLeFrame(&Dev, Remote, 6, NeedsDisplay, sizeof(NeedsDisplay));
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(Result) && Frame[0] == 5 && Frame[1] == 1 && Disconnects == 1);
    BthRadioFreeRemotes(&Dev);

    Remote = Link();
    Remote->Smp->State = SmpWaitEncryption;
    Remote->Smp->ExpectedKeys = 1;
    HostSetInterruptTime(25000ULL * 10000);
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    HostSetInterruptTime(30000ULL * 10000);
    BthSmpTick(&Dev);
    HOST_CHECK(Completed == 1 && Result == STATUS_IO_TIMEOUT && Disconnects == 1 && !Paired);
    BthRadioFreeRemotes(&Dev);

    Remote = Link();
    Remote->Smp->State = SmpWaitConfirm;
    HostSetInterruptTime(25000ULL * 10000);
    BthLeFrame(&Dev, Remote, 6, Confirm, sizeof(Confirm));
    HOST_CHECK(Frame[0] == 4);
    HostSetInterruptTime(54999ULL * 10000);
    BthSmpTick(&Dev);
    HOST_CHECK(!Completed && !Disconnects);
    HostSetInterruptTime(55000ULL * 10000);
    BthSmpTick(&Dev);
    HOST_CHECK(Completed == 1 && Result == STATUS_IO_TIMEOUT && Disconnects == 1);
    HOST_CHECK(!Ready && !Paired);
    BthRadioFreeRemotes(&Dev);
}

static VOID Legacy(BOOLEAN StoreError)
{
    static const UCHAR Response[] = { 2, 3, 0, 1, 16, 0, 1 };
    static const UCHAR Random[17] = { 4, 2 };
    static const UCHAR Ltk[17] = { 6, 43 };
    static const UCHAR Id[11] = { 7, 5, 6, 7 };
    UCHAR Confirm[17] = { 3 }, Local[6] = {0};
    PBTHMINI_REMOTE Remote = Link();

    BthLeFrame(&Dev, Remote, 6, Response, sizeof(Response));
    if (!Remote->Smp)
        HostFail("legacy pairing stopped before confirm");
    HOST_CHECK(Frame[0] == 3 && Remote->Smp->Method == SMP_METHOD_JUST_WORKS);
    BthSmpC1(Remote->Smp->Tk, Random + 1, Remote->Smp, 0, Local, 1, Advertising + 6, Confirm + 1);
    BthLeFrame(&Dev, Remote, 6, Confirm, sizeof(Confirm));
    BthLeFrame(&Dev, Remote, 6, Random, sizeof(Random));
    HOST_CHECK(Command == 0x2019 && !Completed);
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    BthLeFrame(&Dev, Remote, 6, Ltk, sizeof(Ltk));
    HOST_CHECK(!Completed && !Paired);
    FailStore = StoreError;
    BthLeFrame(&Dev, Remote, 6, Id, sizeof(Id));
    HOST_CHECK(Completed == 1 && Result == (StoreError ? STATUS_DISK_FULL : STATUS_SUCCESS));
    HOST_CHECK(Remote->HasLeKey == !StoreError && Paired == !StoreError);
    HOST_CHECK(!!(Remote->Flags & BDIF_LE_PAIRED) == !StoreError);
    if (!StoreError)
    {
        Remote->LeEncrypted = FALSE;
        BthSmpLinkUp(&Dev, Remote);
        HOST_CHECK(Command == 0x2019 && Parameters[10] == 5 && Parameters[11] == 6);
        HOST_CHECK(Parameters[2] == 7 && Parameters[12] == 43 && !Ready);
        BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
        HOST_CHECK(Ready == 1 && !Remote->Smp);
    }
    BthRadioFreeRemotes(&Dev);
}

static VOID EarlyKeys(VOID)
{
    static const UCHAR Ltk[17] = { 6, 43 };
    static const UCHAR Id[11] = { 7, 5, 6, 7 };
    static const UCHAR Irk[17] = { 8, 1 };
    static const UCHAR Identity[] = { 9, 1, 6, 5, 4, 3, 2, 0xc1 };
    PBTHMINI_REMOTE Remote = Link();

    Remote->Smp->State = SmpWaitEncryption;
    Remote->Smp->KeySize = 16;
    Remote->Smp->ExpectedKeys = SMP_DIST_ENC | SMP_DIST_ID;
    BthLeFrame(&Dev, Remote, 6, Ltk, sizeof(Ltk));
    BthLeFrame(&Dev, Remote, 6, Id, sizeof(Id));
    HOST_CHECK(!Completed && !Paired && !Disconnects && !Remote->HasLeKey);
    if (Completed)
    {
        BthRadioFreeRemotes(&Dev);
        return;
    }
    BthLeFrame(&Dev, Remote, 6, Irk, sizeof(Irk));
    BthLeFrame(&Dev, Remote, 6, Identity, sizeof(Identity));
    HOST_CHECK(!Completed && !Paired && !Disconnects && !Remote->HasLeKey);
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    HOST_CHECK(Completed == 1 && Result == STATUS_SUCCESS && Paired == 1 && !Disconnects);
    HOST_CHECK(Remote->HasLeKey && Remote->LeLtk[0] == 43 && Remote->LeEdiv == 0x605);
    HOST_CHECK(Remote->Address == BthReadAddress(Identity + 2) && Remote->HasLeIrk);
    BthRadioFreeRemotes(&Dev);
}

static VOID Secure(BOOLEAN StoreError)
{
    static const UCHAR Response[] = { 2, 3, 0, 9, 16, 0, 3 };
    static const UCHAR Random[17] = { 4, 7 };
    static const UCHAR Irk[17] = { 8, 1 };
    static const UCHAR Identity[] = { 9, 1, 6, 5, 4, 3, 2, 0xc1 };
    static const UCHAR Directed[] = { 0x3e, 12, 2, 1, 1, 3, 6, 5, 4, 3, 2, 0xc1, 0, 0 };
    static const UCHAR Reconnected[] = { 0x3e, 31, 10, 0, 9, 0, 0, 3, 6, 5, 4, 3, 2, 0xc1, 0, 0, 0, 0, 0, 0,
                                         7, 8, 9, 10, 11, 0x40, 24, 0, 0, 0, 0xf4, 1, 0 };
    static const UCHAR InvalidUpdate[] = { 0x12, 5, 8, 0, 12, 0, 6, 0, 0, 0, 20, 0 };
    static const UCHAR Update[] = { 0x12, 4, 8, 0, 6, 0, 12, 0, 0, 0, 20, 0 };
    static const UCHAR Security[] = { 0xb, 9 };
    UCHAR Public[65] = { 12 }, Confirm[17] = { 3 }, Check[17] = { 13 };
    UCHAR Local[7] = {0}, Address[7], Io[] = { 9, 0, 3 }, R[16] = {0};
    PBTHMINI_REMOTE Remote = Link();
    PBTHMINI_SMP Smp = Remote->Smp;

    BthLeFrame(&Dev, Remote, 6, Security, sizeof(Security));
    HOST_CHECK(Remote->Smp == Smp && Frame[0] == 1);
    BthLeFrame(&Dev, Remote, 6, Response, sizeof(Response));
    if (Remote->Smp != Smp)
        HostFail("secure pairing stopped before public key exchange");
    HOST_CHECK(Frame[0] == 12 && Smp->Method == SMP_METHOD_JUST_WORKS);
    BthSmpReverse(Public + 1, BthP256Gx, 32);
    BthSmpReverse(Public + 33, BthP256Gy, 32);
    BthLeFrame(&Dev, Remote, 6, Public, sizeof(Public));
    HOST_CHECK(Remote->Smp == Smp && Smp->State == SmpWaitConfirm);
    if (Remote->Smp != Smp)
    {
        BthRadioFreeRemotes(&Dev);
        return;
    }
    BthSmpF4(Public + 1, Smp->LocalPublic, Random + 1, 0, Confirm + 1);
    BthLeFrame(&Dev, Remote, 6, Confirm, sizeof(Confirm));
    BthLeFrame(&Dev, Remote, 6, Random, sizeof(Random));
    HOST_CHECK(Frame[0] == 13 && Remote->Smp == Smp);
    if (Remote->Smp != Smp)
    {
        BthRadioFreeRemotes(&Dev);
        return;
    }
    BthSmpAddress(Address, 1, Advertising + 6);
    BthSmpF6(Smp->MacKey, Random + 1, Smp->LocalRandom, R, Io, Address, Local, Check + 1);
    BthLeFrame(&Dev, Remote, 6, Check, sizeof(Check));
    HOST_CHECK(Command == 0x2019 && !Completed);
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    BthLeFrame(&Dev, Remote, 6, Irk, sizeof(Irk));
    HOST_CHECK(!Completed && !Remote->HasLeKey);
    FailStore = StoreError;
    BthLeFrame(&Dev, Remote, 6, Identity, sizeof(Identity));
    if (StoreError)
    {
        HOST_CHECK(Result == STATUS_DISK_FULL && Completed == 1 && !Paired);
        HOST_CHECK(Remote->Address == BthReadAddress(Advertising + 6) && !Remote->HasLeIrk);
        BthRadioFreeRemotes(&Dev);
        return;
    }
    HOST_CHECK(Result == STATUS_SUCCESS && Completed == 1 && Paired == 1);
    HOST_CHECK(Remote->Address == BthReadAddress(Identity + 2) && Remote->HasLeIrk);
    HOST_CHECK(Bond.address == Remote->Address && (Bond.flags & BDIF_LE_PAIRED));
    BthLeFrame(&Dev, Remote, 5, Update, sizeof(Update));
    HOST_CHECK(Frame[0] == 0x13 && Frame[1] == 4 && Frame[4] == 0 && Command == 0x2013);
    Command = 0;
    BthLeFrame(&Dev, Remote, 5, InvalidUpdate, sizeof(InvalidUpdate));
    HOST_CHECK(Frame[0] == 0x13 && Frame[1] == 5 && Frame[4] == 1 && !Command);
    Remote->LeConnected = Remote->LeEncrypted = FALSE;
    Remote->Flags &= ~(BDIF_LE_CONNECTED | BDIF_LE_CONNECTABLE);
    Dev.LeAcceptListSize = Dev.LeResolvingListSize = 1;
    Dev.LePrivacy = TRUE;
    BthLeTick(&Dev);
    HOST_CHECK(Command == 0x2043 && Parameters[0] == 1 && Dev.LeInitiator == LE_INITIATOR_ACCEPT_LIST);
    HOST_CHECK(!memcmp(Resolving, Identity + 1, 7) && !memcmp(Resolving + 7, Irk + 1, 16));
    HOST_CHECK(!memcmp(Accepted, Identity + 1, 7));
    BthLeEvent(&Dev, Directed, sizeof(Directed));
    HOST_CHECK((Remote->Flags & BDIF_LE_CONNECTABLE) && Dev.RemoteCount == 1);
    BthLeEvent(&Dev, Reconnected, sizeof(Reconnected));
    HOST_CHECK(Remote->LeConnected && Remote->LeAddressType == 1 && Dev.RemoteCount == 1);
    HOST_CHECK(Command == 0x2019 && !memcmp(Parameters + 12, Remote->LeLtk, 16) && !Ready);
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    HOST_CHECK(Ready == 1 && Remote->LeEncrypted && !Remote->Smp);
    BthRadioFreeRemotes(&Dev);
}

static VOID Incomplete(VOID)
{
    static const UCHAR EncryptionOff[] = { 8, 4, 0, 9, 0, 0 };
    static const UCHAR NoBond[] = { 2, 3, 0, 8, 16, 0, 0 };
    static const UCHAR Id[11] = { 7 };
    static const UCHAR Ltk[17] = { 6 };
    PBTHMINI_REMOTE Remote = Link();

    BthLeFrame(&Dev, Remote, 6, NoBond, sizeof(NoBond));
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(Result) && !Paired);
    BthRadioFreeRemotes(&Dev);
    Remote = Link();
    Remote->Smp->State = SmpWaitEncryption;
    Remote->Smp->ExpectedKeys = 1;
    BthLeFrame(&Dev, Remote, 6, Ltk, sizeof(Ltk));
    HOST_CHECK(!Completed && !Ready);
    BthLeLinkEvent(&Dev, EncryptionOff, sizeof(EncryptionOff));
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(Result) && !Ready && !Paired && !Remote->HasLeKey);
    BthRadioFreeRemotes(&Dev);
    Remote = Link();
    Remote->Smp->State = SmpWaitEncryption;
    Remote->Smp->ExpectedKeys = 1;
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    BthLeFrame(&Dev, Remote, 6, Id, sizeof(Id));
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(Result) && !Remote->HasLeKey && !Paired);
    BthRadioFreeRemotes(&Dev);
    Remote = Link();
    Remote->Smp->State = SmpWaitEncryption;
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    HOST_CHECK(Completed == 1 && !NT_SUCCESS(Result) && !Paired && !Ready);
    BthRadioFreeRemotes(&Dev);
    Remote = Link();
    Remote->Smp->State = SmpWaitEncryption;
    Remote->Smp->ExpectedKeys = 1;
    BthLeLinkEvent(&Dev, Encrypted, sizeof(Encrypted));
    BthLeLinkEvent(&Dev, EncryptionOff, sizeof(EncryptionOff));
    HOST_CHECK(Completed == 1 && Result == STATUS_ACCESS_DENIED && Disconnects == 1 && !Paired);
    BthRadioFreeRemotes(&Dev);
    Begin(FALSE);
    FailSend = TRUE;
    BthLeEvent(&Dev, Connection, sizeof(Connection));
    FailSend = FALSE;
    HOST_CHECK(Result == STATUS_INSUFFICIENT_RESOURCES && !Ready && Disconnects == 1);
    BthRadioFreeRemotes(&Dev);
    Link();
    Cancelled = TRUE;
    BthSmpTick(&Dev);
    Cancelled = FALSE;
    HOST_CHECK(Completed == 1 && Result == STATUS_CANCELLED && !Ready && Disconnects == 1);
    BthRadioFreeRemotes(&Dev);
    Link();
    BthRadioFreeRemotes(&Dev);
    HOST_CHECK(Completed == 1 && Result == STATUS_CANCELLED && !Ready && !Paired);
}

VOID BthL2capLinkChanged(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote, NTSTATUS Status) {}
VOID BthTdiRemoteKeyed(PBTHMINI_DEVICE Device, BTH_ADDR Address, BOOLEAN Keyed) {}
VOID BthEnumDiscover(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote) {}
VOID BthComDevicePaired(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE Remote) {}

static VOID Classic(BOOLEAN Timeout, BOOLEAN StoreError)
{
    static const UCHAR Key[25] = { 0x18, 23, 1, 2, 3, 4, 5, 6 };
    static const UCHAR Auth[] = { 6, 3, 0, 9, 0 };
    PBTHMINI_REMOTE Remote;

    RtlZeroMemory(&Bond, sizeof(Bond));
    RtlZeroMemory(&Dev, sizeof(Dev));
    InitializeListHead(&Dev.Remotes);
    Remote = BthRadioGetRemote(&Dev, BthReadAddress(Key + 2));
    Remote->Flags |= BDIF_CONNECTED;
    Remote->Handle = 9;
    Completed = Disconnects = 0;
    FailStore = StoreError;
    Peer = RtlUlonglongByteSwap(Remote->Address) >> 16;
    HOST_CHECK(BthConnStartAuthentication(&Dev, (WDFREQUEST)&Peer) == STATUS_PENDING);
    if (Timeout && StoreError)
    {
        FailStore = FALSE;
        Cancelled = TRUE;
        BthConnTick(&Dev);
        Cancelled = FALSE;
        HOST_CHECK(Result == STATUS_CANCELLED && Completed == 1 && Disconnects == 1);
        BthConnEvent(&Dev, Key, sizeof(Key));
        BthConnEvent(&Dev, Auth, sizeof(Auth));
        HOST_CHECK(!Remote->HasLinkKey && !(Remote->Flags & BDIF_PAIRED) && Completed == 1);
        BthRadioFreeRemotes(&Dev);
        return;
    }
    BthConnEvent(&Dev, Key, sizeof(Key));
    HOST_CHECK(!Completed && !(Remote->Flags & BDIF_PAIRED));
    if (Timeout)
    {
        HostSetInterruptTime(Remote->AuthDeadline * 10000);
        BthConnTick(&Dev);
        HOST_CHECK(Result == STATUS_IO_TIMEOUT && Disconnects == 1);
    }
    else
    {
        BthConnEvent(&Dev, Auth, sizeof(Auth));
        HOST_CHECK(Result == (StoreError ? STATUS_DISK_FULL : STATUS_SUCCESS));
    }
    HOST_CHECK(Completed == 1 && !!(Remote->Flags & BDIF_PAIRED) == !(StoreError || Timeout));
    HOST_CHECK(Remote->HasLinkKey == !(StoreError || Timeout));
    HOST_CHECK(!!(Bond.flags & BDIF_PAIRED) == !(StoreError || Timeout));
    BthRadioFreeRemotes(&Dev);
}

static VOID ClassicConnect(VOID)
{
    static const UCHAR PageTimeout[] = { 3, 11, 4, 0, 0, 1, 2, 3, 4, 5, 6, 1, 0 };
    PBTHMINI_REMOTE Remote;

    RtlZeroMemory(&Dev, sizeof(Dev));
    InitializeListHead(&Dev.Remotes);
    Remote = BthRadioGetRemote(&Dev, BthReadAddress(PageTimeout + 5));
    Peer = RtlUlonglongByteSwap(Remote->Address) >> 16;
    Completed = 0;
    FailSend = TRUE;
    HOST_CHECK(BthConnStartAuthentication(&Dev, (WDFREQUEST)&Peer) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Remote->Connecting && !Remote->Pairing && !Remote->AuthRequest);
    FailSend = FALSE;
    Command = 0;
    HOST_CHECK(BthConnStartAuthentication(&Dev, (WDFREQUEST)&Peer) == STATUS_PENDING);
    HOST_CHECK(Command == HCI_CREATE_CONNECTION && Remote->Connecting);
    BthConnEvent(&Dev, PageTimeout, sizeof(PageTimeout));
    HOST_CHECK(Completed == 1 && Result == STATUS_IO_TIMEOUT && !Remote->Connecting && !Remote->Pairing);
    BthRadioFreeRemotes(&Dev);
}

int main(void)
{
    HostWdfSet(WdfDeviceWdmGetPhysicalDevice, Physical);
    HostWdfSet(WdfRequestRetrieveInputBuffer, Input);
    HostWdfSet(WdfRequestComplete, Complete);
    HostWdfSet(WdfRequestRetrieveOutputBuffer, Output);
    HostWdfSet(WdfRequestCompleteWithInformation, CompleteInfo);
    HostWdfSet(WdfRequestIsCanceled, IsCanceled);
    Timeouts();
    Legacy(FALSE);
    Legacy(TRUE);
    EarlyKeys();
    Secure(FALSE);
    Secure(TRUE);
    Incomplete();
    ClassicConnect();
    Classic(FALSE, FALSE);
    Classic(FALSE, TRUE);
    Classic(TRUE, FALSE);
    Classic(TRUE, TRUE);
    return HOST_CHECK_DONE();
}
