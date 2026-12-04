/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Final permissions for legacy driver INIT sections
 */

#pragma once

static __inline ULONG
LntFinalImageSectionCharacteristics(
    _In_ const IMAGE_SECTION_HEADER *Section,
    _In_ ULONG PageSize)
{
    static const UCHAR InitName[IMAGE_SIZEOF_SHORT_NAME] = { 'I', 'N', 'I', 'T' };
    const ULONG LegacyInit = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_DISCARDABLE |
                             IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    ULONG Flags = Section->Characteristics;

    /* Older WDKs marked INIT code RWX. Windows removes write permission
     * after loading it. Adjacent writable sections still participate in
     * the loader's normal per-page conflict check. */
    if ((Flags & LegacyInit) == LegacyInit &&
        !(Section->VirtualAddress & (PageSize - 1)) &&
        RtlCompareMemory(Section->Name, InitName, sizeof(InitName)) == sizeof(InitName))
        Flags &= ~IMAGE_SCN_MEM_WRITE;

    return Flags;
}
