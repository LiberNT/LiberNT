/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The process environment block names the shared GDI handle table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/pstypes.h>

START_TEST(GdiSharedHandleTable)
{
    HBITMAP Bitmap;
    PVOID Table;

    Bitmap = CreateBitmap(1, 1, 1, 1, NULL);
    ok(Bitmap != NULL, "CreateBitmap failed: %lu\n", GetLastError());

    Table = ((PPEB)NtCurrentTeb()->ProcessEnvironmentBlock)->GdiSharedHandleTable;
    ok(Table != NULL, "the process environment block names no GDI handle table\n");
    if (Table != NULL)
    {
        MEMORY_BASIC_INFORMATION Info;

        ok(VirtualQuery(Table, &Info, sizeof(Info)) == sizeof(Info), "VirtualQuery(%p) failed: %lu\n", Table, GetLastError());
        ok(Info.State == MEM_COMMIT, "table %p: state %lx\n", Table, Info.State);
        ok(Info.Type == MEM_MAPPED, "table %p: type %lx\n", Table, Info.Type);
        ok(Info.Protect == PAGE_READONLY, "table %p: protection %lx\n", Table, Info.Protect);
    }

    if (Bitmap != NULL)
        DeleteObject(Bitmap);
}
