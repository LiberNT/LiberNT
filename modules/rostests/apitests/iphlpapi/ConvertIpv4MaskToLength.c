/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversions between IPv4 masks and prefix lengths
 * COPYRIGHT:   Copyright 2026 Aaron K. Clark <cryptojones@owasp.org>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <winsock2.h>

START_TEST(ConvertIpv4MaskToLength)
{
    static const struct
    {
        ULONG host_mask;
        UINT8 length;
    }
    valid_masks[] =
    {
        { 0x00000000u, 0 },
        { 0x80000000u, 1 },
        { 0xFF000000u, 8 },
        { 0xFFFF0000u, 16 },
        { 0xFFFFFF00u, 24 },
        { 0xFFFFFF80u, 25 },
        { 0xFFFFFFFEu, 31 },
        { 0xFFFFFFFFu, 32 },
    };
    static const ULONG invalid_masks[] =
    {
        0x00000001u,
        0x000000FFu,
        0x7FFFFFFFu,
        0xFF00FF00u,
        0xFFFFFF0Fu,
    };
    UINT8 length;
    ULONG mask;
    DWORD error;
    UINT index;

    for (index = 0; index < ARRAYSIZE(valid_masks); index++)
    {
        length = 0xAA;
        error = ConvertIpv4MaskToLength(htonl(valid_masks[index].host_mask), &length);
        ok(error == NO_ERROR, "mask 0x%08lx: error %lu, expected NO_ERROR\n",
           valid_masks[index].host_mask, error);
        ok(length == valid_masks[index].length, "mask 0x%08lx: length %u, expected %u\n",
           valid_masks[index].host_mask, length, valid_masks[index].length);
    }

    for (index = 0; index < ARRAYSIZE(invalid_masks); index++)
    {
        length = 0xAA;
        error = ConvertIpv4MaskToLength(htonl(invalid_masks[index]), &length);
        ok(error == ERROR_INVALID_PARAMETER, "mask 0x%08lx: error %lu, expected ERROR_INVALID_PARAMETER\n",
           invalid_masks[index], error);
    }

    error = ConvertIpv4MaskToLength(htonl(0xFFFFFF00u), NULL);
    ok(error == ERROR_INVALID_PARAMETER, "NULL length: error %lu, expected ERROR_INVALID_PARAMETER\n", error);

    for (index = 0; index <= 32; index++)
    {
        length = 0xAA;
        error = ConvertLengthToIpv4Mask(index, &mask);
        ok(error == NO_ERROR, "length %u: error %lu, expected NO_ERROR\n", index, error);
        error = ConvertIpv4MaskToLength(mask, &length);
        ok(error == NO_ERROR, "length %u: error %lu, expected NO_ERROR\n", index, error);
        ok(length == index, "length %u: got %u\n", index, length);
    }
}
