/*
 * PROJECT:     LiberNT Bluetooth USB transport
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     MediaTek controller firmware download
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

BOOLEAN BthUsbIsMediaTek(_In_ USHORT VendorId, _In_ USHORT ProductId);
NTSTATUS BthUsbMediaTekInitialize(_In_ PBTHUSB_DEVICE Dev);
