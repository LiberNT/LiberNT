/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connection settings of a WiFiCx driver carry every documented field, those of a WDI miniport the older ones, and an older WiFiCx driver gets the form it accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60wdi.c"

#undef KeQueryInterruptTime
#define KeQueryInterruptTime() 0ULL
#define Ndis6WdiTask FakeTask
#define Ndis6WdiProperty FakeProperty
#define Ndis6WdiIndicateStatusUp FakeIndicate
NDIS_STATUS FakeTask(PNDIS6_WDI_ADAPTER, ULONG, WDI_PORT_ID, PNDIS6_WDI_TLV_BUILDER, BOOLEAN, NDIS6_WDI_TASK_CALLBACK, PVOID);
NDIS_STATUS FakeProperty(PNDIS6_WDI_ADAPTER, ULONG, WDI_PORT_ID, PNDIS6_WDI_TLV_BUILDER, PUCHAR *, PULONG);
VOID FakeIndicate(PNDIS6_WDI_ADAPTER, NDIS_STATUS, PVOID, ULONG);
#include "drivers/network/ndis/ndis/60wdidot11.c"
#include <hostrt.h>

#define WDI_SETTINGS_LENGTH 14
#define WIFICX_SETTINGS_LENGTH 18

static NDIS6_WDI_ADAPTER Wdi;
static NDIS_MINIPORT_DRIVER_WDI_CHARACTERISTICS Miniport;

static VOID Check(BOOLEAN WifiCx, BOOLEAN Roam)
{
    static const UCHAR Zero[WIFICX_SETTINGS_LENGTH - WDI_SETTINGS_LENGTH] = { 0 };
    USHORT Expected = WifiCx ? WIFICX_SETTINGS_LENGTH : WDI_SETTINGS_LENGTH;
    NDIS6_WDI_TLV_BUILDER Tlvs;
    NDIS6_WDI_TLV Connect, Settings, Name;
    DOT11_SSID Ssid = { 4, "test" };

    Wdi.Wdi = WifiCx ? &Wdi.EngineWdi : &Miniport;
    Ndis6WdiTlvInit(&Tlvs);
    Ndis6WdiBuildConnectParameters(&Wdi, &Tlvs, &Ssid, Roam, 0x11223344, 0x55667788);
    HOST_CHECK(!Tlvs.Failed);
    HOST_CHECK(Ndis6WdiTlvFind(Tlvs.Buffer, Tlvs.Length, WDI_TLV_CONNECT_PARAMETERS, &Connect));
    HOST_CHECK(Connect.Length == Tlvs.Length - 4);
    HOST_CHECK(Ndis6WdiTlvFind(Connect.Value, Connect.Length, WDI_TLV_CONNECTION_SETTINGS, &Settings));
    HOST_CHECK_MSG(Settings.Length == Expected, "%s settings are %u bytes, not %u", WifiCx ? "WiFiCx" : "WDI", Settings.Length, Expected);
    HOST_CHECK(Settings.Value[0] == Roam);
    HOST_CHECK(Settings.Value[1] == 1);
    HOST_CHECK(Settings.Value[2] == 0);
    HOST_CHECK(Ndis6WdiRead32(Settings.Value + 5) == 0x11223344);
    HOST_CHECK(Ndis6WdiRead32(Settings.Value + 9) == 0x55667788);
    HOST_CHECK(Settings.Value[13] == 1);
    if (Settings.Length == WIFICX_SETTINGS_LENGTH)
        HOST_CHECK(RtlEqualMemory(Settings.Value + WDI_SETTINGS_LENGTH, Zero, sizeof(Zero)));
    HOST_CHECK(Ndis6WdiTlvFind(Connect.Value, Connect.Length, WDI_TLV_SSID, &Name));
    HOST_CHECK(Name.Length == 4 && RtlEqualMemory(Name.Value, "test", 4));
    Ndis6WdiTlvFree(&Tlvs);
}

#define OLD_DRIVER (1 << 0)
#define NEW_DRIVER (1 << 1)

static ULONG Accepts;
static ULONG Sent;
static ULONG Failures;
static USHORT SentLength[4];

NDIS_STATUS FakeTask(PNDIS6_WDI_ADAPTER Adapter, ULONG MessageId, WDI_PORT_ID PortId, PNDIS6_WDI_TLV_BUILDER Tlvs,
                     BOOLEAN Wait, NDIS6_WDI_TASK_CALLBACK Callback, PVOID Context)
{
    NDIS6_WDI_TLV Connect, Settings, Entry;

    HOST_CHECK(MessageId == WDI_TASK_CONNECT);
    HOST_CHECK(Ndis6WdiTlvFind(Tlvs->Buffer, Tlvs->Length, WDI_TLV_CONNECT_PARAMETERS, &Connect));
    HOST_CHECK(Ndis6WdiTlvFind(Connect.Value, Connect.Length, WDI_TLV_CONNECTION_SETTINGS, &Settings));
    HOST_CHECK(Ndis6WdiTlvFind(Tlvs->Buffer, Tlvs->Length, WDI_TLV_CONNECT_BSS_ENTRY, &Entry));
    if (Sent < RTL_NUMBER_OF(SentLength))
        SentLength[Sent] = Settings.Length;
    Sent++;
    if (((Accepts & OLD_DRIVER) && Settings.Length == WDI_SETTINGS_LENGTH) ||
        ((Accepts & NEW_DRIVER) && Settings.Length == WIFICX_SETTINGS_LENGTH))
    {
        return NDIS_STATUS_SUCCESS;
    }
    return NDIS_STATUS_INVALID_DATA;
}

NDIS_STATUS FakeProperty(PNDIS6_WDI_ADAPTER Adapter, ULONG MessageId, WDI_PORT_ID PortId, PNDIS6_WDI_TLV_BUILDER Tlvs,
                         PUCHAR *Response, PULONG ResponseLength)
{
    return NDIS_STATUS_SUCCESS;
}

VOID FakeIndicate(PNDIS6_WDI_ADAPTER Adapter, NDIS_STATUS Code, PVOID Buffer, ULONG Length)
{
    if (Code == NDIS_STATUS_DOT11_CONNECTION_COMPLETION &&
        ((PDOT11_CONNECTION_COMPLETION_PARAMETERS)Buffer)->uStatus == DOT11_CONNECTION_STATUS_FAILURE)
    {
        Failures++;
    }
}

static VOID Connect(ULONG DriverAccepts)
{
    NDIS_OID_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Accepts = DriverAccepts;
    Sent = 0;
    Failures = 0;
    HOST_CHECK(Ndis6WdiJobConnect(&Wdi, &Request) == NDIS_STATUS_SUCCESS);
}

static VOID CheckConnect(BOOLEAN WifiCx, ULONG DriverAccepts)
{
    static NDIS6_WDI_BSS Bss;
    BOOLEAN Ok = WifiCx ? DriverAccepts != 0 : (DriverAccepts & OLD_DRIVER) != 0;
    USHORT Length = !WifiCx || DriverAccepts == OLD_DRIVER ? WDI_SETTINGS_LENGTH : WIFICX_SETTINGS_LENGTH;

    RtlZeroMemory(&Wdi, sizeof(Wdi));
    Wdi.Wdi = WifiCx ? &Wdi.EngineWdi : &Miniport;
    KeInitializeSpinLock(&Wdi.StateLock);
    InitializeListHead(&Wdi.BssList);
    InsertTailList(&Wdi.BssList, &Bss.Link);

    Connect(DriverAccepts);
    HOST_CHECK_MSG((Failures == 0) == Ok, "WifiCx %u, driver %lu: %lu failures", WifiCx, DriverAccepts, Failures);
    HOST_CHECK(Sent == ((WifiCx && DriverAccepts != NEW_DRIVER) ? 2 : 1));
    if (Ok)
        HOST_CHECK(SentLength[Sent - 1] == Length);

    Connect(DriverAccepts);
    HOST_CHECK((Failures == 0) == Ok);
    HOST_CHECK(Sent == ((WifiCx && !DriverAccepts) ? 2 : 1));
    HOST_CHECK(SentLength[0] == Length);
}

int main(void)
{
    Wdi.Dot11.HiddenNetwork = TRUE;
    Wdi.BssTransitionSupported = TRUE;
    Wdi.Dot11.AuthCount = 1;
    Wdi.Dot11.Auth[0] = DOT11_AUTH_ALGO_RSNA_PSK;
    Wdi.Dot11.MulticastCipherCount = 1;
    Wdi.Dot11.MulticastCipher[0] = DOT11_CIPHER_ALGO_CCMP;
    Wdi.Dot11.UnicastCount = 1;
    Wdi.Dot11.Unicast[0] = DOT11_CIPHER_ALGO_CCMP;

    Check(FALSE, FALSE);
    Check(FALSE, TRUE);
    Check(TRUE, FALSE);
    Check(TRUE, TRUE);
    CheckConnect(TRUE, OLD_DRIVER);
    CheckConnect(TRUE, NEW_DRIVER);
    CheckConnect(TRUE, 0);
    CheckConnect(FALSE, OLD_DRIVER);
    CheckConnect(FALSE, 0);
    return HOST_CHECK_DONE();
}
