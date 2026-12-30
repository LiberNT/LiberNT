/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default format a driver's INF gives its audio endpoints
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* PKEY_AudioEngine_OEMFormat as an INF stores it: the variant type, the size and the format */
static inline BOOL reactos_parse_oem_format(const BYTE *data, DWORD size, WAVEFORMATEXTENSIBLE *format)
{
    DWORD header[2];
    WAVEFORMATEX base;

    if (size < sizeof(header))
        return FALSE;
    memcpy(header, data, sizeof(header));
    data += sizeof(header);
    size -= sizeof(header);
    if (header[0] != VT_BLOB || header[1] > size || header[1] < sizeof(base))
        return FALSE;
    memcpy(&base, data, sizeof(base));
    if (base.cbSize > header[1] - sizeof(base))
        return FALSE;

    ZeroMemory(format, sizeof(*format));
    if (base.wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        if (base.cbSize < sizeof(*format) - sizeof(base))
            return FALSE;
        memcpy(format, data, sizeof(*format));
        format->Format.cbSize = sizeof(*format) - sizeof(base);
        return TRUE;
    }
    if (base.wFormatTag != WAVE_FORMAT_PCM)
        return FALSE;
    format->Format = base;
    format->Format.cbSize = 0;
    return TRUE;
}
