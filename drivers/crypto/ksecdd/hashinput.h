/*
 * PROJECT:     LiberNT Kernel Security Support Provider Interface Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the input of a hash can be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN
KsecIsHashInputReadable(
    _In_reads_bytes_(Size) const UCHAR *Input,
    _In_ ULONG Size);
