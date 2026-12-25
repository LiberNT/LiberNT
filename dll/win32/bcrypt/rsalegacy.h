/*
 * PROJECT:     LiberNT bcrypt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Export RSA keys as CryptoAPI key blobs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NTSTATUS RsaExportLegacyKey(PCSYMCRYPT_RSAKEY Key, BOOL Private, UCHAR *Output, ULONG OutputSize, ULONG *Size);
