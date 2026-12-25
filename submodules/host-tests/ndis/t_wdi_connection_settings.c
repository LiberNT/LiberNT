/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connection settings of a WiFiCx driver carry every documented field, those of a WDI miniport the older ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60wdi.c"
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
    return HOST_CHECK_DONE();
}
