/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell firmware power save: PS_MODE_ENH, sleep confirm and host wake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_PS_ACTION_SLEEP_CONFIRM        0x0005
#define MRVL_PS_ACTION_DIS_AUTO_PS          0x00FE
#define MRVL_PS_ACTION_EN_AUTO_PS           0x00FF
#define MRVL_PS_BITMAP_STA_PS               0x0010
#define MRVL_PS_RESP_NEEDED                 0x0001
#define MRVL_PS_TLV_PS_PARAM                0x0172
#define MRVL_PS_TLV_HDR_LEN                 4
#define MRVL_PS_PARAM_LENGTH                14
#define MRVL_PS_MODE_AUTO                   1
#define MRVL_PS_MULTIPLE_DTIMS              1
#define MRVL_PS_BEACON_MISS_TIMEOUT         5
#define MRVL_PS_DELAY_TO_PS_MS              1000
#define MRVL_PS_DISABLE_BODY_LENGTH         4
#define MRVL_PS_ENABLE_BODY_LENGTH          (MRVL_PS_DISABLE_BODY_LENGTH + MRVL_PS_TLV_HDR_LEN + MRVL_PS_PARAM_LENGTH)
#define MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH   4

#define MRVL_EVENT_PS_AWAKE                 0x0A
#define MRVL_EVENT_PS_SLEEP                 0x0B

#define MRVL_REG_CONFIGURATION              0x00
#define MRVL_CONFIGURATION_HOST_POWER_UP    0x02
#define MRVL_PS_WAKE_TIMEOUT_MS             3000
#define MRVL_PS_WAKE_TIMEOUT_100NS          (MRVL_PS_WAKE_TIMEOUT_MS * 10000ULL)

#define MRVL_PS_AWAKE                       0
#define MRVL_PS_PRE_SLEEP                   1
#define MRVL_PS_SLEEP_CONFIRM               2
#define MRVL_PS_ASLEEP                      3
#define MRVL_PS_WAKING                      4

BOOLEAN
MrvlPsValidLevel(
    _In_ ULONG Level);

ULONG
MrvlPsBuildMode(
    _In_ BOOLEAN Enable,
    _Out_writes_bytes_(MRVL_PS_ENABLE_BODY_LENGTH) PUCHAR Body);
