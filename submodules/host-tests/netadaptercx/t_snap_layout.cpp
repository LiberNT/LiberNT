/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ethernet SNAP frames only expose an EtherType when their organizationally unique identifier is zero
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include "drivers/network/netadaptercx/netcx/translator/framelayout/layer2layout.hpp"
#include <stdio.h>

static unsigned long HostChecks;
static unsigned long HostCheckFailures;

#define HOST_CHECK(e) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define HOST_CHECK_MSG(e, ...) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define HOST_CHECK_DONE() (printf("%lu checks, %lu failures\n", HostChecks, HostCheckFailures), HostCheckFailures ? 1 : 0)

extern "C" unsigned short __cdecl _byteswap_ushort(unsigned short Value)
{
    return static_cast<unsigned short>((Value >> 8) | (Value << 8));
}

extern "C" unsigned long __cdecl _byteswap_ulong(unsigned long Value)
{
    return ((Value & 0xffu) << 24) | ((Value & 0xff00u) << 8) |
           ((Value >> 8) & 0xff00u) | ((Value >> 24) & 0xffu);
}

static void
CheckSnapCase(
    _In_ PCSTR Name,
    _In_ UINT8 Oui0,
    _In_ UINT8 Oui1,
    _In_ UINT8 Oui2,
    _In_ bool Expected)
{
    UINT8 Frame[14 + 8 + 20] = {};
    NET_PACKET_LAYOUT Layout = {};
    size_t Offset = 0;
    size_t Length = sizeof(Frame);
    UINT8 *Snap = Frame + 14;
    bool Parsed;

    Frame[12] = 0x00;
    Frame[13] = 0x14;
    Snap[0] = 0xaa;
    Snap[1] = 0xaa;
    Snap[2] = 0x03;
    Snap[3] = Oui0;
    Snap[4] = Oui1;
    Snap[5] = Oui2;
    Snap[6] = 0x08;
    Snap[7] = 0x00;

    Layout.Layer2Type = NetPacketLayer2TypeEthernet;
    Parsed = Layer2::ParseEthernetLayout(Layout, Frame, Offset, Length);
    HOST_CHECK_MSG(Parsed == Expected, "%s: parsed=%u expected=%u", Name, Parsed, Expected);
    if (Parsed)
    {
        HOST_CHECK_MSG(Layout.Layer2HeaderLength == 22, "%s: layer-2 length %u", Name, Layout.Layer2HeaderLength);
        HOST_CHECK_MSG(Layout.Layer3Type == NetPacketLayer3TypeIPv4UnspecifiedOptions,
                       "%s: layer-3 type %u", Name, Layout.Layer3Type);
        HOST_CHECK_MSG(Offset == 22 && Length == sizeof(Frame) - 22,
                       "%s: offset %zu remaining %zu", Name, Offset, Length);
    }
}

static void
CheckDirectEtherType()
{
    UINT8 Frame[14 + 20] = {};
    NET_PACKET_LAYOUT Layout = {};
    size_t Offset = 0;
    size_t Length = sizeof(Frame);
    bool Parsed;

    Frame[12] = 0x86;
    Frame[13] = 0xdd;
    Layout.Layer2Type = NetPacketLayer2TypeEthernet;
    Parsed = Layer2::ParseEthernetLayout(Layout, Frame, Offset, Length);
    HOST_CHECK(Parsed);
    HOST_CHECK(Layout.Layer2HeaderLength == 14);
    HOST_CHECK(Layout.Layer3Type == NetPacketLayer3TypeIPv6UnspecifiedExtensions);
    HOST_CHECK(Offset == 14 && Length == sizeof(Frame) - 14);
}

int
main()
{
    CheckDirectEtherType();
    CheckSnapCase("zero OUI", 0, 0, 0, true);
    CheckSnapCase("nonzero OUI byte 0", 1, 0, 0, false);
    CheckSnapCase("nonzero OUI byte 1", 0, 1, 0, false);
    CheckSnapCase("nonzero OUI byte 2", 0, 0, 1, false);
    return HOST_CHECK_DONE();
}
