/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Values shared by the scatter/gather DMA test miniport and its user-mode test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#pragma once

#define NDISSG_HARDWARE_ID L"PCI\\VEN_1234&DEV_11E8"
#define NDISSG_MESSAGE_HARDWARE_ID L"PCI\\VEN_1AF4&DEV_1005"
#define NDISSG_BLOCK_HARDWARE_ID L"PCI\\VEN_1033&DEV_0194"
#define NDISSG_PARAMETERS_KEY L"SYSTEM\\CurrentControlSet\\Services\\ndissg_drv\\Parameters"
#define NDISSG_UNSET 0xA5A5A5A5UL
#define NDISSG_CONNECT_LINE_BASED 1
#define NDISSG_CONNECT_MESSAGE_BASED 2
#define NDISSG_MAPPING_COUNT 2
#define NDISSG_HOLD_COUNT 16

static const ULONG NdisSgMappings[NDISSG_MAPPING_COUNT] = { 1514, 0x10000 };
static const PCWSTR NdisSgStatusNames[NDISSG_MAPPING_COUNT] = { L"Status0", L"Status1" };
static const PCWSTR NdisSgSizeNames[NDISSG_MAPPING_COUNT] = { L"Size0", L"Size1" };
static const PCWSTR NdisSgRequiredNames[NDISSG_MAPPING_COUNT] = { L"Required0", L"Required1" };

#define NDISSG_WIDTH_COUNT 2
#define NDISSG_HIGH_OFFSET 0x80
#define NDISSG_HIGH_LENGTH 1500
#define NDISSG_ASYNC_LENGTH 1920

static const ULONG NdisSgWidthFlags[NDISSG_WIDTH_COUNT] = { 0, 0x00000001 };
static const PCWSTR NdisSgWidthNames[NDISSG_WIDTH_COUNT][8] =
{
    { L"Status32", L"SharedHigh32", L"ListStatus32", L"Elements32", L"Length32", L"Reachable32", L"Matches32", L"Direct32" },
    { L"Status64", L"SharedHigh64", L"ListStatus64", L"Elements64", L"Length64", L"Reachable64", L"Matches64", L"Direct64" },
};
