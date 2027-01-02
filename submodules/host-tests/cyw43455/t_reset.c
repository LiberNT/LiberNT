/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CYW43455 miniport OID_DOT11_RESET_REQUEST method request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/cyw43455/oid.c"
#include <hostrt.h>

static CYW_ADAPTER Adapter;
static int ScanConfirms, AssocCompletions, ConnectCompletions;
static int AbortCalls, DisconnectCalls, Disassociations, LinkDowns, AddressSets;
static NDIS_STATUS AbortStatus;
static ULONG LastReason;
static UCHAR LastMac[6], SetAddress[6];
static NTSTATUS DisconnectResult;

static const UCHAR Station[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Other[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };
static const UCHAR Bssid[6] = { 0x24, 0x79, 0xEF, 0x01, 0x02, 0x03 };

static NDIS_OID_REQUEST PendingScan, PendingConnect;

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE Handle, PNDIS_OID_REQUEST Request, NDIS_STATUS Status)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(Request == (AbortCalls ? &PendingConnect : &PendingScan));
    AbortCalls++;
    AbortStatus = Status;
}

NTSTATUS CywDisconnect(PCYW_ADAPTER A)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DisconnectCalls++;
    A->LinkUp = FALSE;
    return DisconnectResult;
}

VOID NTAPI NdisMIndicateStatusEx(NDIS_HANDLE Handle, PNDIS_STATUS_INDICATION Indication)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Indication->StatusCode == NDIS_STATUS_LINK_STATE)
    {
        PNDIS_LINK_STATE Link = Indication->StatusBuffer;

        HOST_CHECK(Indication->StatusBufferSize == sizeof(*Link));
        HOST_CHECK(Link->MediaConnectState == MediaConnectStateDisconnected);
        LinkDowns++;
    }
    else if (Indication->StatusCode == NDIS_STATUS_DOT11_SCAN_CONFIRM)
    {
        ScanConfirms++;
    }
    else if (Indication->StatusCode == NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION)
    {
        AssocCompletions++;
    }
    else if (Indication->StatusCode == NDIS_STATUS_DOT11_CONNECTION_COMPLETION)
    {
        ConnectCompletions++;
    }
    else
    {
        DOT11_DISASSOCIATION_PARAMETERS *Parameters = Indication->StatusBuffer;

        HOST_CHECK(Indication->StatusCode == NDIS_STATUS_DOT11_DISASSOCIATION);
        HOST_CHECK(Indication->StatusBufferSize == sizeof(*Parameters));
        Disassociations++;
        LastReason = Parameters->uReason;
        RtlCopyMemory(LastMac, Parameters->MacAddr, 6);
    }
}

NTSTATUS CywFilIovarSet(PCYW_ADAPTER A, PCSTR Name, PVOID Data, ULONG Length)
{
    HOST_CHECK(strcmp(Name, "cur_etheraddr") == 0);
    HOST_CHECK(Length == 6);
    AddressSets++;
    RtlCopyMemory(SetAddress, Data, 6);
    return STATUS_SUCCESS;
}

typedef union
{
    DOT11_RESET_REQUEST Request;
    DOT11_STATUS_INDICATION Confirm;
} RESET_BUFFER;

static void Reset(BOOLEAN LinkUp)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.PendingScanOid = &PendingScan;
    Adapter.PendingConnectOid = &PendingConnect;
    Adapter.LinkUp = LinkUp;
    memcpy(Adapter.ConnectedBssid, Bssid, 6);
    memcpy(Adapter.CurrentAddress, Station, 6);
    Adapter.DesiredSsidLength = 7;
    Adapter.HasDesiredBssid = TRUE;
    Adapter.SaePasswordLen = 8;
    memset(Adapter.SaePassword, 'p', 8);
    Adapter.DefaultKeyId = 2;
    Adapter.BssCount = 5;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.TxOkCount = 10;
    Adapter.TxErrCount = 11;
    Adapter.RxOkCount = 12;
    ScanConfirms = AssocCompletions = ConnectCompletions = 0;
    AbortCalls = DisconnectCalls = Disassociations = LinkDowns = AddressSets = 0;
    AbortStatus = NDIS_STATUS_SUCCESS;
    LastReason = 0;
    memset(LastMac, 0, 6);
    memset(SetAddress, 0, 6);
    DisconnectResult = STATUS_SUCCESS;
}

static NDIS_STATUS ResetMethod(RESET_BUFFER *B, DOT11_RESET_TYPE Type, const UCHAR *Address, BOOLEAN Defaults,
                               ULONG InputLength, ULONG OutputLength, PNDIS_OID_REQUEST R)
{
    memset(B, 0xA5, sizeof(*B));
    B->Request.dot11ResetType = Type;
    memcpy(B->Request.dot11MacAddress, Address, 6);
    B->Request.bSetDefaultMIB = Defaults;
    memset(R, 0, sizeof(*R));
    R->RequestType = NdisRequestMethod;
    R->DATA.METHOD_INFORMATION.Oid = OID_DOT11_RESET_REQUEST;
    R->DATA.METHOD_INFORMATION.InformationBuffer = B;
    R->DATA.METHOD_INFORMATION.InputBufferLength = InputLength;
    R->DATA.METHOD_INFORMATION.OutputBufferLength = OutputLength;
    R->DATA.METHOD_INFORMATION.BytesWritten = 0x5A5A;
    return CywMiniportOidRequest(&Adapter, R);
}

static void CheckMibKept(void)
{
    HOST_CHECK(Adapter.BssCount == 5);
    HOST_CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
    HOST_CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_CCMP);
    HOST_CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_CCMP);
}

static void CheckUntouched(void)
{
    HOST_CHECK(AbortCalls == 0 && Adapter.PendingScanOid && Adapter.PendingConnectOid);
    HOST_CHECK(DisconnectCalls == 0);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
    HOST_CHECK(AddressSets == 0);
    HOST_CHECK(Adapter.LinkUp == TRUE);
    HOST_CHECK(Adapter.DesiredSsidLength == 7);
    HOST_CHECK(Adapter.TxOkCount == 10);
    CheckMibKept();
}

/* OID_DOT11_RESET_REQUEST is a method request (Native 802.11 OID reference): input DOT11_RESET_REQUEST, output the
 * DOT11_STATUS_INDICATION reset confirm in the same buffer, BytesRead the request size, BytesWritten not set. The
 * station leaves its BSS with an OS disassociation indication and keeps its MIB unless bSetDefaultMIB asks for the
 * defaults. An ExtSTA station supports only the PHY and MAC reset. */
static void TestReset(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;

    /* nwifi's request while associated: phy_and_mac, the current address, MIB kept. */
    Reset(TRUE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesWritten == 0);
    HOST_CHECK(AbortCalls == 2 && !Adapter.PendingScanOid && !Adapter.PendingConnectOid);
    HOST_CHECK(AbortStatus == NDIS_STATUS_REQUEST_ABORTED);
    HOST_CHECK(ScanConfirms == 1 && AssocCompletions == 1 && ConnectCompletions == 1);
    HOST_CHECK(DisconnectCalls == 1);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    HOST_CHECK(RtlEqualMemory(LastMac, Bssid, 6));
    HOST_CHECK(LinkDowns == 1);
    HOST_CHECK(AddressSets == 1);
    HOST_CHECK(RtlEqualMemory(SetAddress, Station, 6));
    HOST_CHECK(RtlEqualMemory(Adapter.CurrentAddress, Station, 6));
    HOST_CHECK(Adapter.DesiredSsidLength == 0);
    HOST_CHECK(Adapter.HasDesiredBssid == FALSE);
    HOST_CHECK(Adapter.SaePasswordLen == 0);
    HOST_CHECK(Adapter.SaePassword[0] == 0);
    HOST_CHECK(Adapter.DefaultKeyId == 0);
    HOST_CHECK(Adapter.TxOkCount == 0);
    HOST_CHECK(Adapter.TxErrCount == 0);
    HOST_CHECK(Adapter.RxOkCount == 0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    CheckMibKept();

    /* The same request when the station already lost its BSS, the case nwifi meets before each connect. */
    Reset(FALSE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    HOST_CHECK(DisconnectCalls == 1);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
    CheckMibKept();

    /* bSetDefaultMIB returns the MIB to its defaults. */
    Reset(FALSE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.BssCount == 0);
    HOST_CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
    HOST_CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_NONE);
    HOST_CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_NONE);

    /* A locally administered address given in the request becomes the station address. */
    Reset(FALSE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Other, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(RtlEqualMemory(SetAddress, Other, 6));
    HOST_CHECK(RtlEqualMemory(Adapter.CurrentAddress, Other, 6));

    /* A failed reset still confirms, with the failure in the confirm. */
    Reset(TRUE);
    DisconnectResult = STATUS_IO_TIMEOUT;
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_FAILURE);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(AddressSets == 0);

    /* Short buffers fail before the station is touched. */
    Reset(TRUE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request) - 1, sizeof(B), &R) == NDIS_STATUS_INVALID_LENGTH);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_RESET_REQUEST));
    CheckUntouched();
    Reset(TRUE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(DOT11_STATUS_INDICATION) - 1, &R) == NDIS_STATUS_BUFFER_OVERFLOW);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_STATUS_INDICATION));
    CheckUntouched();

    /* ExtSTA supports only the PHY and MAC reset, and the address must be a unicast one. */
    Reset(TRUE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();
    Reset(TRUE);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();
    {
        UCHAR Multicast[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 };
        UCHAR Zero[6] = { 0 };

        Reset(TRUE);
        HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Multicast, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
        CheckUntouched();
        Reset(TRUE);
        HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Zero, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
        CheckUntouched();
    }

    /* A halting adapter takes no request. */
    Reset(TRUE);
    Adapter.Halting = 1;
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_NOT_ACCEPTED);
    CheckUntouched();
}

int main(void)
{
    TestReset();
    return HOST_CHECK_DONE();
}
