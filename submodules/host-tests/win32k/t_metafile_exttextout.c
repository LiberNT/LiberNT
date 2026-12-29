/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Metafile ExtTextOut playback passes no rectangle when the record has none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>

static const RECT *SeenRect;
static UINT SeenOptions;
static RECT SeenRectValue;

BOOL WINAPI ExtTextOutA(HDC hdc, int x, int y, UINT options, const RECT *lprect,
                        LPCSTR lpString, UINT c, const INT *lpDx)
{
    (void)hdc;
    (void)x;
    (void)y;
    (void)lpString;
    (void)c;
    (void)lpDx;
    SeenOptions = options;
    SeenRect = lprect;
    if (lprect)
        SeenRectValue = *lprect;
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)1;
}

PVOID WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    (void)heap;
    (void)flags;
    return malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, PVOID block)
{
    (void)heap;
    (void)flags;
    free(block);
    return TRUE;
}

#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#include "metafile_exttextout.h"

static void MakeRecord(METARECORD *record, WORD options, const char *text, WORD length)
{
    DWORD size = sizeof(METARECORD) + (((length + 1) >> 1) * 2) + 2 * sizeof(short) +
                 sizeof(UINT16) + ((options & (ETO_OPAQUE | ETO_CLIPPED)) ? 4 * sizeof(SHORT) : 0);
    char *out;

    memset(record, 0, sizeof(*record) + 64);
    record->rdSize = size / 2;
    record->rdFunction = 0; /* only the parameter layout is consumed by the extracted function */
    record->rdParm[0] = 20;
    record->rdParm[1] = 10;
    record->rdParm[2] = length;
    record->rdParm[3] = options;
    out = (char *)&record->rdParm[4];
    if (options & (ETO_OPAQUE | ETO_CLIPPED))
    {
        record->rdParm[4] = 1;
        record->rdParm[5] = 2;
        record->rdParm[6] = 30;
        record->rdParm[7] = 40;
        out += 4 * sizeof(SHORT);
    }
    memcpy(out, text, length);
}

int main(void)
{
    union
    {
        METARECORD record;
        WORD words[32];
    } storage;

    MakeRecord(&storage.record, 0, "A", 1);
    SeenRect = (const RECT *)(ULONG_PTR)1;
    HOST_CHECK(MF_Play_MetaExtTextOut((HDC)(ULONG_PTR)1, &storage.record));
    HOST_CHECK_MSG(SeenRect == NULL, "rectangle-less metafile record forwarded %p", (const void *)SeenRect);

    MakeRecord(&storage.record, ETO_CLIPPED, "A", 1);
    SeenRect = NULL;
    HOST_CHECK(MF_Play_MetaExtTextOut((HDC)(ULONG_PTR)1, &storage.record));
    HOST_CHECK(SeenOptions == ETO_CLIPPED);
    HOST_CHECK(SeenRect != NULL);
    if (SeenRect)
    {
        HOST_CHECK(SeenRectValue.left == 1);
        HOST_CHECK(SeenRectValue.top == 2);
        HOST_CHECK(SeenRectValue.right == 30);
        HOST_CHECK(SeenRectValue.bottom == 40);
    }

    return HOST_CHECK_DONE();
}
