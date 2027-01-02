/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Completion-signalling helper for the Run dialog history test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

int wmain(int argc, WCHAR **argv)
{
    static const WCHAR contents[] = L"ready\r\n";
    HANDLE file, event;
    DWORD written;

    if (argc < 3)
        return 2;

    file = CreateFileW(argv[1], GENERIC_WRITE, FILE_SHARE_READ, NULL,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 3;
    if (!WriteFile(file, contents, (lstrlenW(contents)) * sizeof(WCHAR), &written, NULL))
    {
        CloseHandle(file);
        return 4;
    }
    CloseHandle(file);

    event = OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[2]);
    if (!event)
        return 5;
    if (!SetEvent(event))
    {
        CloseHandle(event);
        return 6;
    }
    CloseHandle(event);
    return 0;
}
