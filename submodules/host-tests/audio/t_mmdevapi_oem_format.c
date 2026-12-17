/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A default format from a driver's INF is read only when its stored sizes are right
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/mmdevapi/libernt_wdmaud.c"
#include <hostcheck.h>

static void check(const char *name, DWORD type, DWORD stated, WORD tag, WORD extra, DWORD size, BOOL expected)
{
    BYTE *data = malloc(size ? size : 1), full[48] = { 0 };
    WAVEFORMATEXTENSIBLE format, result;
    DWORD mask = tag == WAVE_FORMAT_PCM ? 0 : 3;
    WORD stored = tag == WAVE_FORMAT_PCM ? 0 : 22;
    UINT failures = HostCheckFailures;
    BOOL ret;

    memset(&format, 0, sizeof(format));
    format.Format.wFormatTag = tag;
    format.Format.nChannels = 2;
    format.Format.nSamplesPerSec = 48000;
    format.Format.wBitsPerSample = 16;
    format.Format.cbSize = extra;
    format.dwChannelMask = 3;
    memcpy(full, &type, 4);
    memcpy(full + 4, &stated, 4);
    memcpy(full + 8, &format, sizeof(format));
    memcpy(data, full, size);
    ret = reactos_parse_oem_format(data, size, &result);
    HOST_CHECK(ret == expected);
    if (ret)
        HOST_CHECK(result.Format.nSamplesPerSec == 48000 && result.Format.cbSize == stored && result.dwChannelMask == mask);
    if (HostCheckFailures != failures)
        fprintf(stderr, "%s, %u bytes\n", name, size);
    free(data);
}

int main(void)
{
    DWORD size;

    C_ASSERT(sizeof(WAVEFORMATEXTENSIBLE) == 40);
    check("extensible", VT_BLOB, 40, WAVE_FORMAT_EXTENSIBLE, 22, 48, TRUE);
    check("PCM", VT_BLOB, 18, WAVE_FORMAT_PCM, 0, 26, TRUE);
    check("another type", VT_UI4, 40, WAVE_FORMAT_EXTENSIBLE, 22, 48, FALSE);
    check("a size beyond the data", VT_BLOB, 41, WAVE_FORMAT_EXTENSIBLE, 22, 48, FALSE);
    check("the largest size", VT_BLOB, 0xFFFFFFFF, WAVE_FORMAT_EXTENSIBLE, 22, 48, FALSE);
    check("extra bytes beyond the size", VT_BLOB, 40, WAVE_FORMAT_EXTENSIBLE, 23, 48, FALSE);
    check("extensible without its fields", VT_BLOB, 18, WAVE_FORMAT_EXTENSIBLE, 0, 26, FALSE);
    check("float", VT_BLOB, 18, WAVE_FORMAT_IEEE_FLOAT, 0, 26, FALSE);
    for (size = 0; size < 48; ++size)
        check("cut short", VT_BLOB, 40, WAVE_FORMAT_EXTENSIBLE, 22, size, FALSE);
    return HOST_CHECK_DONE();
}
