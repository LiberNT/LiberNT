/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read core and extension rates from MPEG-4 AudioSpecificConfig
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct aac_config
{
    UINT32 core_rate;
    UINT32 extension_rate;
    BOOL parametric_stereo;
};

/* Both frequency indices start five bits into a byte, even after a 24-bit explicit rate. */
static inline UINT32 aac_read_frequency(const BYTE *data, UINT32 size, UINT32 *rate)
{
    static const UINT32 rates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    UINT32 index;

    if (size < 2)
        return 0;
    index = ((data[0] & 7) << 1) | (data[1] >> 7);
    if (index < ARRAY_SIZE(rates))
    {
        *rate = rates[index];
        return 1;
    }
    if (index != 15 || size < 5)
        return 0;
    *rate = ((data[1] & 0x7f) << 17) | (data[2] << 9) | (data[3] << 1) | (data[4] >> 7);
    return *rate ? 4 : 0;
}

static inline BOOL aac_read_config(const BYTE *data, UINT32 size, struct aac_config *config)
{
    UINT32 offset, object;

    if (!data || !(offset = aac_read_frequency(data, size, &config->core_rate)))
        return FALSE;
    object = data[0] >> 3;
    config->parametric_stereo = object == 29;
    config->extension_rate = 0;
    if (object == 5 || object == 29)
        return aac_read_frequency(data + offset, size - offset, &config->extension_rate) != 0;
    return TRUE;
}
