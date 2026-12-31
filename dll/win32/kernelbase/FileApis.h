/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversion of 8-bit file and object names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

PWSTR
FileApisNameToUnicode(
    _In_opt_ PCSTR Text);
