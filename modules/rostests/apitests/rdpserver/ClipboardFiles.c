/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check file group layout and limits for the RDP clipboard
 * COPYRIGHT:   Copyright 2026 phsb <phsb@nsgpremier.com>
 */

#include <apitest.h>
#include "filedrop.h"

START_TEST(ClipboardFiles)
{
    static FILE_DROP drop;
    static struct
    {
        UINT32 Count;
        FILEDESCRIPTORW Files[4];
    } group;
    const BYTE *data = (const BYTE *)&group;
    BOOL prepared;

    group.Count = 4;
    group.Files[0].dwFlags = FD_ATTRIBUTES;
    group.Files[0].dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    lstrcpyW(group.Files[0].cFileName, L"Folder");
    group.Files[1].dwFlags = FD_FILESIZE;
    group.Files[1].nFileSizeLow = DROP_CHUNK + 1;
    lstrcpyW(group.Files[1].cFileName, L"Folder\\Data.bin");
    group.Files[2].dwFlags = FD_FILESIZE;
    lstrcpyW(group.Files[2].cFileName, L"Empty.txt");
    group.Files[3].dwFlags = FD_FILESIZE;
    group.Files[3].nFileSizeLow = DROP_BYTES - group.Files[1].nFileSizeLow;
    lstrcpyW(group.Files[3].cFileName, L"Last.bin");

    prepared = DropPrepare(&drop, data, sizeof(group));
    ok(prepared, "Could not prepare a file group at the size limit\n");
    if (prepared)
    {
        ok(drop.Count == 4, "Expected four entries\n");
        ok(drop.Size == DROP_BYTES, "Unexpected total data size\n");
        ok(drop.Offset[1] == 0, "Directory consumed file data\n");
        ok(drop.Offset[2] == DROP_CHUNK + 1, "Unexpected offset after the first file\n");
        ok(drop.Offset[3] == drop.Offset[2], "Empty file consumed data\n");
    }
    DropClear(&drop, NULL);
    ok(!drop.Count && !drop.Size && !drop.Data, "File group was not cleared\n");

    group.Files[3].nFileSizeLow++;
    ok(!DropPrepare(&drop, data, sizeof(group)), "Accepted more than 8 MiB across files\n");
    DropClear(&drop, NULL);

    group.Files[1].nFileSizeLow = group.Files[3].nFileSizeLow = 0;
    ok(DropPrepare(&drop, data, sizeof(group)), "Could not prepare an empty file set\n");
    ok(!drop.Size, "Expected no data for empty files\n");
    DropClear(&drop, NULL);
}
