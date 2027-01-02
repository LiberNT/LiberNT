/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First SSDT before IoAcpiBlocking and IoAcpiResources for HalAcpiCache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT1", "HALCACHE", 1)
{
    Name (HC34, One)
}
