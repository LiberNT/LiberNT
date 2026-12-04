/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax NDIS and Native 802.11 OID handling
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/oid.c"

static
NDIS_STATUS
QueryOid(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_OID Oid,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ UINT Length,
    _Out_ PUINT Written,
    _Out_ PUINT Needed)
{
    NDIS_OID_REQUEST Req;
    NDIS_STATUS Status;

    RtlZeroMemory(&Req, sizeof(Req));
    Req.RequestType = NdisRequestQueryInformation;
    Req.DATA.QUERY_INFORMATION.Oid = Oid;
    Req.DATA.QUERY_INFORMATION.InformationBuffer = Buffer;
    Req.DATA.QUERY_INFORMATION.InformationBufferLength = Length;
    Status = IwlMiniportOidRequest(Adapter, &Req);
    *Written = Req.DATA.QUERY_INFORMATION.BytesWritten;
    *Needed = Req.DATA.QUERY_INFORMATION.BytesNeeded;
    return Status;
}

static
NDIS_STATUS
SetOid(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_OID Oid,
    _In_reads_bytes_opt_(Length) PVOID Buffer,
    _In_ UINT Length,
    _Out_ PUINT Needed)
{
    NDIS_OID_REQUEST Req;
    NDIS_STATUS Status;

    RtlZeroMemory(&Req, sizeof(Req));
    Req.RequestType = NdisRequestSetInformation;
    Req.DATA.SET_INFORMATION.Oid = Oid;
    Req.DATA.SET_INFORMATION.InformationBuffer = Buffer;
    Req.DATA.SET_INFORMATION.InformationBufferLength = Length;
    Status = IwlMiniportOidRequest(Adapter, &Req);
    *Needed = Req.DATA.SET_INFORMATION.BytesNeeded;
    return Status;
}

START_TEST(Oid)
{
    static IWL_ADAPTER Adapter;
    ULONG UlongVal = 0;
    UINT Written = 0;
    UINT Needed = 0;
    UCHAR SsidBuf[FIELD_OFFSET(DOT11_SSID_LIST, SSIDs) + sizeof(DOT11_SSID)];
    PDOT11_SSID_LIST SsidList = (PDOT11_SSID_LIST)SsidBuf;
    UCHAR BssidBuf[FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs) + sizeof(DOT11_MAC_ADDRESS)];
    PDOT11_BSSID_LIST BssidList = (PDOT11_BSSID_LIST)BssidBuf;
    UCHAR ScanBuf[FIELD_OFFSET(DOT11_SCAN_REQUEST_V2, ucBuffer) + sizeof(DOT11_SSID)];
    PDOT11_SCAN_REQUEST_V2 ScanReq = (PDOT11_SCAN_REQUEST_V2)ScanBuf;
    UCHAR KeyBuf[FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey) +
                 FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + IWL_CCMP_KEY_LENGTH];
    PDOT11_CIPHER_DEFAULT_KEY_VALUE DefKey = (PDOT11_CIPHER_DEFAULT_KEY_VALUE)KeyBuf;
    PDOT11_KEY_ALGO_CCMP Ccmp;
    UCHAR MethodBuf[64];
    NDIS_OID_REQUEST AsyncReq;

    TestResetHarness(&Adapter);
    Adapter.HardwareReady = TRUE;
    Adapter.RadioOn = TRUE;

    ok_int(QueryOid(&Adapter, OID_GEN_MAXIMUM_FRAME_SIZE, &UlongVal, 2, &Written, &Needed),
           NDIS_STATUS_BUFFER_TOO_SHORT);
    ok_int((int)Needed, (int)sizeof(ULONG));
    ok_int(QueryOid(&Adapter, OID_GEN_MAXIMUM_FRAME_SIZE, &UlongVal, sizeof(UlongVal), &Written, &Needed),
           NDIS_STATUS_SUCCESS);
    ok_int((int)UlongVal, IWL_MTU_SIZE);

    ok_int(QueryOid(&Adapter, OID_PNP_QUERY_POWER, NULL, 0, &Written, &Needed), NDIS_STATUS_SUCCESS);

    RtlZeroMemory(SsidBuf, sizeof(SsidBuf));
    SsidList->uNumOfEntries = 1;
    SsidList->SSIDs[0].uSSIDLength = 6;
    RtlCopyMemory(SsidList->SSIDs[0].ucSSID, "GoodAp", 6);
    ok_int(SetOid(&Adapter, OID_DOT11_DESIRED_SSID_LIST, SsidBuf, sizeof(SsidBuf), &Needed), NDIS_STATUS_SUCCESS);
    ok_int((int)Adapter.DesiredSsid.uSSIDLength, 6);

    ok_int(SetOid(&Adapter, OID_DOT11_DESIRED_SSID_LIST, SsidBuf,
                  FIELD_OFFSET(DOT11_SSID_LIST, SSIDs) + 4, &Needed),
           NDIS_STATUS_INVALID_LENGTH);
    ok_int((int)Adapter.DesiredSsid.uSSIDLength, 6);

    SsidList->SSIDs[0].uSSIDLength = 33;
    ok_int(SetOid(&Adapter, OID_DOT11_DESIRED_SSID_LIST, SsidBuf, sizeof(SsidBuf), &Needed),
           NDIS_STATUS_INVALID_DATA);
    ok_int((int)Adapter.DesiredSsid.uSSIDLength, 6);

    RtlZeroMemory(BssidBuf, sizeof(BssidBuf));
    BssidList->uNumOfEntries = 1;
    BssidList->BSSIDs[0][0] = 0x10;
    BssidList->BSSIDs[0][5] = 0x99;
    ok_int(SetOid(&Adapter, OID_DOT11_DESIRED_BSSID_LIST, BssidBuf, sizeof(BssidBuf), &Needed), NDIS_STATUS_SUCCESS);
    ok(Adapter.HaveDesiredBssid == TRUE, "Expected DesiredBssid set\n");

    ok_int(SetOid(&Adapter, OID_DOT11_DESIRED_BSSID_LIST, BssidBuf,
                  FIELD_OFFSET(DOT11_BSSID_LIST, BSSIDs) + 2, &Needed),
           NDIS_STATUS_INVALID_LENGTH);
    ok(Adapter.HaveDesiredBssid == TRUE, "Malformed BSSID OID should preserve previous DesiredBssid\n");

    RtlZeroMemory(ScanBuf, sizeof(ScanBuf));
    ScanReq->dot11BSSType = dot11_BSS_type_infrastructure;
    ScanReq->dot11ScanType = dot11_scan_type_active;
    ok_int(SetOid(&Adapter, OID_DOT11_SCAN_REQUEST, ScanBuf, sizeof(ScanBuf), &Needed), NDIS_STATUS_SUCCESS);
    ok(Adapter.ScanQueued == TRUE, "Expected ScanQueued set\n");
    ok_int(SetOid(&Adapter, OID_DOT11_SCAN_REQUEST, ScanBuf, sizeof(ScanBuf), &Needed),
           NDIS_STATUS_DOT11_MEDIA_IN_USE);
    Adapter.ScanQueued = FALSE;

    Adapter.RadioOn = FALSE;
    ok_int(SetOid(&Adapter, OID_DOT11_SCAN_REQUEST, ScanBuf, sizeof(ScanBuf), &Needed),
           NDIS_STATUS_DOT11_POWER_STATE_INVALID);
    ok_int(SetOid(&Adapter, OID_DOT11_CONNECT_REQUEST, NULL, 0, &Needed),
           NDIS_STATUS_DOT11_POWER_STATE_INVALID);
    Adapter.RadioOn = TRUE;

    RtlZeroMemory(&AsyncReq, sizeof(AsyncReq));
    AsyncReq.RequestType = NdisRequestSetInformation;
    AsyncReq.RequestId = (PVOID)0xABCD;
    AsyncReq.DATA.SET_INFORMATION.Oid = OID_DOT11_DISCONNECT_REQUEST;
    ok_int(IwlMiniportOidRequest(&Adapter, &AsyncReq), NDIS_STATUS_INVALID_STATE);

    Adapter.ConnectQueued = TRUE;
    ok_int(IwlMiniportOidRequest(&Adapter, &AsyncReq), NDIS_STATUS_PENDING);
    ok(Adapter.ConnectQueued == FALSE, "Disconnect should cancel ConnectQueued\n");

    IwlCancelPendingOid(&Adapter, (PVOID)0x1111);
    ok(Adapter.PendingOid == &AsyncReq, "Unmatched RequestId should not cancel PendingOid\n");

    IwlCancelPendingOid(&Adapter, (PVOID)0xABCD);
    ok(Adapter.PendingOid == NULL, "Matching RequestId should clear PendingOid\n");
    ok_int((int)g_Test.OidCompleteCount, 1);
    ok_int(g_Test.LastOidCompleteStatus, NDIS_STATUS_REQUEST_ABORTED);

    Adapter.FwContexts = IWL_CTXT_STA;
    RtlZeroMemory(KeyBuf, sizeof(KeyBuf));
    DefKey->uKeyIndex = 1;
    DefKey->AlgorithmId = DOT11_CIPHER_ALGO_CCMP;
    DefKey->usKeyLength = FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + IWL_CCMP_KEY_LENGTH;
    Ccmp = (PDOT11_KEY_ALGO_CCMP)DefKey->ucKey;
    Ccmp->ulCCMPKeyLength = IWL_CCMP_KEY_LENGTH;
    RtlFillMemory(Ccmp->ucCCMPKey, IWL_CCMP_KEY_LENGTH, 0x42);

    RtlZeroMemory(&AsyncReq, sizeof(AsyncReq));
    AsyncReq.RequestType = NdisRequestSetInformation;
    AsyncReq.DATA.SET_INFORMATION.Oid = OID_DOT11_CIPHER_DEFAULT_KEY;
    AsyncReq.DATA.SET_INFORMATION.InformationBuffer = KeyBuf;
    AsyncReq.DATA.SET_INFORMATION.InformationBufferLength = sizeof(KeyBuf);
    g_Test.OidCompleteCount = 0;
    ok_int(IwlMiniportOidRequest(&Adapter, &AsyncReq), NDIS_STATUS_PENDING);
    IwlCompletePendingOid(&Adapter);
    ok_int((int)g_Test.OidCompleteCount, 1);
    ok_int(g_Test.LastOidCompleteStatus, NDIS_STATUS_SUCCESS);
    ok((Adapter.GroupKeyMask & (1UL << 1)) != 0, "Expected default group key 1 installed\n");

    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    RtlZeroMemory(MethodBuf, sizeof(MethodBuf));
    ((PDOT11_RESET_REQUEST)MethodBuf)->dot11ResetType = dot11_reset_type_phy_and_mac;
    ((PDOT11_RESET_REQUEST)MethodBuf)->bSetDefaultMIB = TRUE;
    RtlZeroMemory(&AsyncReq, sizeof(AsyncReq));
    AsyncReq.RequestType = NdisRequestMethod;
    AsyncReq.DATA.METHOD_INFORMATION.Oid = OID_DOT11_RESET_REQUEST;
    AsyncReq.DATA.METHOD_INFORMATION.InformationBuffer = MethodBuf;
    AsyncReq.DATA.METHOD_INFORMATION.InputBufferLength = sizeof(DOT11_RESET_REQUEST);
    AsyncReq.DATA.METHOD_INFORMATION.OutputBufferLength = sizeof(DOT11_STATUS_INDICATION);
    g_Test.OidCompleteCount = 0;
    ok_int(IwlMiniportOidRequest(&Adapter, &AsyncReq), NDIS_STATUS_PENDING);
    IwlCompletePendingOid(&Adapter);
    ok_int((int)g_Test.OidCompleteCount, 1);
    ok_int(g_Test.LastOidCompleteStatus, NDIS_STATUS_SUCCESS);
    ok_int((int)Adapter.AuthAlgorithm, DOT11_AUTH_ALGO_80211_OPEN);
    ok_int((int)((PDOT11_STATUS_INDICATION)MethodBuf)->uStatusType, DOT11_STATUS_RESET_CONFIRM);
}
