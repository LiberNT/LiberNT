/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the signature of a connection file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <wincrypt.h>

typedef enum RDPCLIENT_SIGNATURE
{
    RdpClientUnsigned,
    RdpClientSigned,
    RdpClientCorruptFile
} RDPCLIENT_SIGNATURE;

RDPCLIENT_SIGNATURE RdpClientFileSignature(const BYTE *data, size_t size, HCERTSTORE roots, FILETIME *time,
                                           PCCERT_CONTEXT *signer);
