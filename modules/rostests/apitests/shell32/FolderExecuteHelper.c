/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Command-line capture helper for FolderExecute
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <windows.h>

int wmain(int argc, WCHAR **argv)
{
    HANDLE file;
    DWORD written;
    int i;

    if ((argc == 3 || argc == 5) && !lstrcmpW(argv[1], L"--working-directory"))
    {
        struct
        {
            DWORD ProcessId;
            WCHAR Directory[MAX_PATH];
        } result = { GetCurrentProcessId() };
        WCHAR output[MAX_PATH];
        HANDLE completion = NULL;
        HANDLE release = NULL;
        DWORD length;
        int status = 2;

        if (argc == 5)
        {
            completion = OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[3]);
            release = completion ? OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, argv[4]) : NULL;
            if (!completion || !release)
            {
                if (completion)
                    CloseHandle(completion);
                return 2;
            }
        }

        length = GetCurrentDirectoryW(ARRAYSIZE(result.Directory), result.Directory);
        if (length && length < ARRAYSIZE(result.Directory))
        {
            length = GetEnvironmentVariableW(argv[2], output, ARRAYSIZE(output));
            if (length && length < ARRAYSIZE(output))
            {
                file = CreateFileW(output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                if (file == INVALID_HANDLE_VALUE)
                    status = 3;
                else
                {
                    BOOL saved = WriteFile(file, &result, sizeof(result), &written, NULL) && written == sizeof(result);
                    CloseHandle(file);
                    status = saved ? 0 : 4;
                }
            }
        }

        if (completion)
        {
            SetEvent(completion);
            WaitForSingleObject(release, INFINITE);
            CloseHandle(completion);
            CloseHandle(release);
        }
        return status;
    }

    if (argc < 4 || lstrcmpW(argv[1], L"--capture"))
        return 2;

    file = CreateFileW(argv[2], GENERIC_WRITE, FILE_SHARE_READ, NULL,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 3;

    for (i = 3; i < argc; ++i)
    {
        WriteFile(file, argv[i], lstrlenW(argv[i]) * sizeof(WCHAR), &written, NULL);
        WriteFile(file, L"\r\n", 2 * sizeof(WCHAR), &written, NULL);
    }
    CloseHandle(file);
    return 0;
}
