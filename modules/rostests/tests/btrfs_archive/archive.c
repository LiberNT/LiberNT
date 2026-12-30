/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check archive attributes through file and directory queries
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    WCHAR file[MAX_PATH];
    WIN32_FIND_DATAW entry;
    HANDLE search;
    DWORD attrs;
    int failed = 1;

    if (!GetTempFileNameW(L".", L"arc", 0, file))
        return 2;
    if (!SetFileAttributesW(file, FILE_ATTRIBUTE_ARCHIVE))
        goto done;
    attrs = GetFileAttributesW(file);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_ARCHIVE))
        goto done;
    if (!SetFileAttributesW(file, FILE_ATTRIBUTE_NORMAL))
        goto done;
    attrs = GetFileAttributesW(file);
    if (attrs != FILE_ATTRIBUTE_NORMAL)
    {
        printf("After clearing archive, attributes are %#lx\n", attrs);
        goto done;
    }
    search = FindFirstFileW(file, &entry);
    if (search == INVALID_HANDLE_VALUE)
        goto done;
    FindClose(search);
    if (entry.dwFileAttributes == FILE_ATTRIBUTE_NORMAL)
        failed = 0;
done:
    if (!DeleteFileW(file))
        failed = 1;
    puts(failed ? "Archive attribute check failed" : "Archive attribute check passed");
    return failed;
}
