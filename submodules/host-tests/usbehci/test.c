/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register layout of EHCI hosts with an integrated transaction translator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>

typedef uint8_t UCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;

#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define _In_
#define C_ASSERT(e) _Static_assert(e, #e)

#include <hardware.h>
#include <tdi.h>

static int Failures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            Failures++; \
        } \
    } while (0)

/* Tegra 3 USB2 controller (TRM DP-05644-001_v03p, 21.5.1): capability registers at 0x100, USBCMD at 0x130,
 * HOSTPC1_DEVLC at 0x1B4, USBMODE at 0x1F8; HCCPARAMS LEN (bit 17) = 1, PPC (bit 18) = 1, ASP = 1, PFL = 1.
 * PORTSC1 bits 31:25 are the device address (DA), the port speed is HOSTPC1 PSPD (26:25). */
#define TEGRA3_OPERATIONAL      0x130
#define TEGRA3_HCCPARAMS        0x00060006

static
void
TestLpmHost(void)
{
    BOOLEAN HostPc = EHCI_TdiHasHostPc(TEGRA3_HCCPARAMS);
    /* Port enabled at full speed while a device holds address 0x7F: DA bits set PORTSC 27:26. */
    ULONG PortSC = (0x7FUL << 25) | 0x1005;

    CHECK(HostPc);
    CHECK(TEGRA3_OPERATIONAL + EHCI_TdiUsbModeOffset(HostPc) == 0x1F8);
    CHECK(TEGRA3_OPERATIONAL + EHCI_TDI_LPM_HOSTPC == 0x1B4);

    CHECK(EHCI_TdiPortSpeed(HostPc, PortSC, 0UL << 25) == EHCI_TDI_PORT_SPEED_FULL);
    CHECK(EHCI_TdiPortSpeed(HostPc, PortSC, 1UL << 25) == EHCI_TDI_PORT_SPEED_LOW);
    CHECK(EHCI_TdiPortSpeed(HostPc, PortSC, 2UL << 25) == EHCI_TDI_PORT_SPEED_HIGH);
    CHECK(EHCI_TdiPortSpeed(HostPc, 0x1005, (2UL << 25) | (1UL << 27)) == EHCI_TDI_PORT_SPEED_HIGH);
}

static
void
TestHostWithoutLpm(void)
{
    BOOLEAN HostPc = EHCI_TdiHasHostPc(0x00000006);

    CHECK(!HostPc);
    CHECK(EHCI_TdiUsbModeOffset(HostPc) == 0x68);
    CHECK(EHCI_TdiPortSpeed(HostPc, (1UL << 26) | 0x1005, 2UL << 25) == EHCI_TDI_PORT_SPEED_LOW);
    CHECK(EHCI_TdiPortSpeed(HostPc, (2UL << 26) | 0x1005, 0) == EHCI_TDI_PORT_SPEED_HIGH);
}

int
main(void)
{
    TestLpmHost();
    TestHostWithoutLpm();

    if (Failures != 0)
    {
        printf("usbehci.tdi_layout: %d failure(s)\n", Failures);
        return 1;
    }
    printf("usbehci.tdi_layout: passed\n");
    return 0;
}
