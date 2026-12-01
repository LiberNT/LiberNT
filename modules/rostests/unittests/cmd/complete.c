/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test cmd.exe subcommand and registry key tab-completion
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>
#include <apitest.h>
#include <stdio.h>
#include <strsafe.h>

static void SendKey(HANDLE hConIn, WCHAR ch, WORD vk)
{
    INPUT_RECORD records[2];
    DWORD written;

    ZeroMemory(records, sizeof(records));
    records[0].EventType = KEY_EVENT;
    records[0].Event.KeyEvent.bKeyDown = TRUE;
    records[0].Event.KeyEvent.wRepeatCount = 1;
    records[0].Event.KeyEvent.wVirtualKeyCode = vk;
    records[0].Event.KeyEvent.uChar.UnicodeChar = ch;

    records[1] = records[0];
    records[1].Event.KeyEvent.bKeyDown = FALSE;

    WriteConsoleInputW(hConIn, records, 2, &written);
}

static void SendText(HANDLE hConIn, const WCHAR *text)
{
    while (*text) {
        WORD vk = 0;
        if (*text == L'\t')
            vk = VK_TAB;
        else if (*text == L'\r')
            vk = VK_RETURN;
        SendKey(hConIn, *text, vk);
        text++;
    }
}

static BOOL ReadCurrentLine(HANDLE hConOut, WCHAR *buf, DWORD bufSize, SHORT *outY)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    COORD origin;
    DWORD readCount = 0;
    DWORD toRead;

    if (!GetConsoleScreenBufferInfo(hConOut, &csbi))
        return FALSE;

    origin.X = 0;
    origin.Y = csbi.dwCursorPosition.Y;
    if (outY)
        *outY = origin.Y;

    toRead = min((DWORD)csbi.dwSize.X, bufSize - 1);
    if (!ReadConsoleOutputCharacterW(hConOut, buf, toRead, origin, &readCount))
        return FALSE;

    while (readCount > 0 && buf[readCount - 1] == L' ')
        readCount--;
    buf[readCount] = L'\0';
    return TRUE;
}

static BOOL WaitForLine(HANDLE hConOut, const WCHAR *expected, DWORD timeoutMs, WCHAR *lastLine, DWORD lastLineSize)
{
    DWORD start = GetTickCount();

    while (GetTickCount() - start < timeoutMs) {
        if (ReadCurrentLine(hConOut, lastLine, lastLineSize, NULL) && wcscmp(lastLine, expected) == 0)
            return TRUE;
        Sleep(20);
    }
    ReadCurrentLine(hConOut, lastLine, lastLineSize, NULL);
    return wcscmp(lastLine, expected) == 0;
}

static BOOL WaitForLineI(HANDLE hConOut, const WCHAR *expected, DWORD timeoutMs, WCHAR *lastLine, DWORD lastLineSize)
{
    DWORD start = GetTickCount();

    while (GetTickCount() - start < timeoutMs) {
        if (ReadCurrentLine(hConOut, lastLine, lastLineSize, NULL) && _wcsicmp(lastLine, expected) == 0)
            return TRUE;
        Sleep(20);
    }
    ReadCurrentLine(hConOut, lastLine, lastLineSize, NULL);
    return _wcsicmp(lastLine, expected) == 0;
}

static BOOL WaitForPromptAfter(HANDLE hConOut, SHORT prevY, DWORD timeoutMs)
{
    DWORD start = GetTickCount();
    WCHAR line[256];
    SHORT curY = prevY;

    while (GetTickCount() - start < timeoutMs) {
        if (ReadCurrentLine(hConOut, line, ARRAY_SIZE(line), &curY) &&
            curY > prevY && wcscmp(line, L">") == 0)
            return TRUE;
        Sleep(20);
    }
    return FALSE;
}

static BOOL ReadScreenRegionContains(HANDLE hConOut, SHORT fromY, SHORT toY, const WCHAR *needle)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    WCHAR line[256];
    SHORT y;

    if (!GetConsoleScreenBufferInfo(hConOut, &csbi))
        return FALSE;

    for (y = fromY; y <= toY; y++) {
        COORD origin = { 0, y };
        DWORD readCount = 0;
        DWORD toRead = min((DWORD)csbi.dwSize.X, (DWORD)ARRAY_SIZE(line) - 1);
        if (ReadConsoleOutputCharacterW(hConOut, line, toRead, origin, &readCount)) {
            line[readCount] = L'\0';
            if (wcsstr(line, needle) != NULL)
                return TRUE;
        }
    }
    return FALSE;
}

START_TEST(complete)
{
    WCHAR tempDir[MAX_PATH], filePath[MAX_PATH], cmdLine[MAX_PATH];
    WCHAR line[256];
    HANDLE hConIn = INVALID_HANDLE_VALUE;
    HANDLE hConOut = INVALID_HANDLE_VALUE;
    HANDLE hOldOut = INVALID_HANDLE_VALUE;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    BOOL allocatedConsole = FALSE;
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    SHORT startY, afterY;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hFile;

    if (!GetTempPathW(ARRAY_SIZE(tempDir), tempDir)) {
        skip("GetTempPathW failed: %lu\n", GetLastError());
        return;
    }
    StringCchCatW(tempDir, ARRAY_SIZE(tempDir), L"cmd_complete_test");
    CreateDirectoryW(tempDir, NULL);

    StringCchPrintfW(filePath, ARRAY_SIZE(filePath), L"%s\\zebra.txt", tempDir);
    hFile = CreateFileW(filePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE)
        CloseHandle(hFile);

    hConIn = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         &sa, OPEN_EXISTING, 0, NULL);
    if (hConIn == INVALID_HANDLE_VALUE) {
        if (!AllocConsole()) {
            skip("No console available and AllocConsole failed: %lu\n", GetLastError());
            goto cleanup_files;
        }
        allocatedConsole = TRUE;
        hConIn = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, NULL);
    }

    hOldOut = GetStdHandle(STD_OUTPUT_HANDLE);
    hConOut = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        &sa, CONSOLE_TEXTMODE_BUFFER, NULL);
    if (hConIn == INVALID_HANDLE_VALUE || hConOut == INVALID_HANDLE_VALUE) {
        skip("Failed to acquire console handles\n");
        goto cleanup_console;
    }
    SetConsoleActiveScreenBuffer(hConOut);
    FlushConsoleInputBuffer(hConIn);

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hConIn;
    si.hStdOutput = hConOut;
    si.hStdError = hConOut;

    StringCchCopyW(cmdLine, ARRAY_SIZE(cmdLine), L"cmd.exe /d /k prompt $G");
    if (!CreateProcessW(NULL, cmdLine, NULL, NULL, TRUE, 0, NULL, tempDir, &si, &pi)) {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
        goto cleanup_console;
    }

    ok(WaitForLine(hConOut, L">", 5000, line, ARRAY_SIZE(line)),
       "Expected initial prompt '>', got '%S'\n", line);

    SendText(hConIn, L"reg q\t");
    ok(WaitForLine(hConOut, L">reg query", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg query', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg query'\n");

    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"reg \t");
    Sleep(200);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    afterY = csbi.dwCursorPosition.Y;
    ok(afterY > startY, "Expected 'reg <Tab>' to list subcommands (startY=%d, afterY=%d)\n", startY, afterY);
    ok(ReadScreenRegionContains(hConOut, startY, afterY, L"query"), "Subcommand list missing 'query'\n");
    ok(ReadScreenRegionContains(hConOut, startY, afterY, L"delete"), "Subcommand list missing 'delete'\n");
    ok(!ReadScreenRegionContains(hConOut, startY, afterY, L"zebra.txt"),
       "Subcommand list should not include filesystem files\n");

    SendText(hConIn, L"\t");
    ok(WaitForLine(hConOut, L">reg add", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg add', got '%S'\n", line);
    SendText(hConIn, L"\t");
    ok(WaitForLine(hConOut, L">reg copy", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg copy', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg copy'\n");

    SendText(hConIn, L"REG.EXE D\t");
    ok(WaitForLine(hConOut, L">REG.EXE delete", 3000, line, ARRAY_SIZE(line)),
       "Expected '>REG.EXE delete', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'REG.EXE delete'\n");

    SendText(hConIn, L"echo ok & reg e\t");
    ok(WaitForLine(hConOut, L">echo ok & reg export", 3000, line, ARRAY_SIZE(line)),
       "Expected '>echo ok & reg export', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after chained reg\n");

    SendText(hConIn, L"reg z\t");
    Sleep(200);
    ReadCurrentLine(hConOut, line, ARRAY_SIZE(line), NULL);
    ok(wcscmp(line, L">reg z") == 0, "Expected '>reg z', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg z'\n");

    SendText(hConIn, L"reg import z\t");
    ok(WaitForLine(hConOut, L">reg import zebra.txt", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg import zebra.txt', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg import zebra.txt'\n");

    SendText(hConIn, L"reg query hkl\t");
    ok(WaitForLine(hConOut, L">reg query HKLM", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg query HKLM', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg query HKLM'\n");

    SendText(hConIn, L"reg query HKEY_LOCAL_\t");
    ok(WaitForLine(hConOut, L">reg query HKEY_LOCAL_MACHINE", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg query HKEY_LOCAL_MACHINE', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg query HKEY_LOCAL_MACHINE'\n");

    SendText(hConIn, L"reg query HKLM\\Soft\t");
    ok(WaitForLineI(hConOut, L">reg query HKLM\\SOFTWARE", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg query HKLM\\SOFTWARE', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg query HKLM\\SOFTWARE'\n");

    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"reg query HKLM\\\t");
    Sleep(200);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    afterY = csbi.dwCursorPosition.Y;
    ok(afterY > startY, "Expected 'reg query HKLM\\<Tab>' to list subkeys (startY=%d, afterY=%d)\n", startY, afterY);
    ok(ReadScreenRegionContains(hConOut, startY, afterY, L"SYSTEM") ||
       ReadScreenRegionContains(hConOut, startY, afterY, L"System"),
       "HKLM subkey list missing SYSTEM\n");
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg query HKLM\\'\n");

    SendText(hConIn, L"reg query \"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVer\t");
    ok(WaitForLineI(hConOut, L">reg query \"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\"",
                    3000, line, ARRAY_SIZE(line)),
       "Expected quoted CurrentVersion path, got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after quoted reg query\n");

    SendText(hConIn, L"reg copy HKLM\\NonExistentKey HKCU\\Soft\t");
    ok(WaitForLineI(hConOut, L">reg copy HKLM\\NonExistentKey HKCU\\Software", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg copy HKLM\\NonExistentKey HKCU\\Software', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg copy'\n");

    SendText(hConIn, L"reg export HKLM\\NonExistentKey z\t");
    ok(WaitForLine(hConOut, L">reg export HKLM\\NonExistentKey zebra.txt", 3000, line, ARRAY_SIZE(line)),
       "Expected '>reg export HKLM\\NonExistentKey zebra.txt', got '%S'\n", line);
    GetConsoleScreenBufferInfo(hConOut, &csbi);
    startY = csbi.dwCursorPosition.Y;
    SendText(hConIn, L"\r");
    ok(WaitForPromptAfter(hConOut, startY, 5000), "Did not return to prompt after 'reg export'\n");

    SendText(hConIn, L"exit\r");
    WaitForSingleObject(pi.hProcess, 5000);
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

cleanup_console:
    if (hOldOut != INVALID_HANDLE_VALUE && hOldOut != NULL)
        SetConsoleActiveScreenBuffer(hOldOut);
    if (hConOut != INVALID_HANDLE_VALUE)
        CloseHandle(hConOut);
    if (hConIn != INVALID_HANDLE_VALUE)
        CloseHandle(hConIn);
    if (allocatedConsole)
        FreeConsole();

cleanup_files:
    DeleteFileW(filePath);
    RemoveDirectoryW(tempDir);
}
