/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocate aligned memory with sizes near the limit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <malloc.h>

START_TEST(AlignedSize)
{
    static const size_t Alignments[] = { 1, 8, 16, 4096 };
    void *Memory;
    UINT Index;
    size_t Less;

    for (Index = 0; Index < _countof(Alignments); Index++)
    {
        for (Less = 0; Less <= 32; Less += 8)
        {
            Memory = _aligned_malloc((size_t)-1 - Less, Alignments[Index]);
            ok(!Memory, "Alignment %Iu, limit - %Iu: _aligned_malloc returned %p\n", Alignments[Index], Less, Memory);
            Memory = _aligned_offset_malloc((size_t)-1 - Less, Alignments[Index], 0);
            ok(!Memory, "Alignment %Iu, limit - %Iu: _aligned_offset_malloc returned %p\n", Alignments[Index], Less, Memory);
        }
        Memory = _aligned_malloc(100, Alignments[Index]);
        ok(Memory && !((ULONG_PTR)Memory % Alignments[Index]), "Alignment %Iu: got %p\n", Alignments[Index], Memory);
        _aligned_free(Memory);
    }
}
