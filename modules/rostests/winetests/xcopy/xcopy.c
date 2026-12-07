/*
 * Copyright 2013 Francois Gouget
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <windows.h>

#include "wine/test.h"


static DWORD runcmd(const char* cmd)
{
    STARTUPINFOA si = {sizeof(STARTUPINFOA)};
    PROCESS_INFORMATION pi;
    char* wcmd;
    DWORD rc;

    /* Create a writable copy for CreateProcessA() */
    wcmd = HeapAlloc(GetProcessHeap(), 0, strlen(cmd) + 1);
    strcpy(wcmd, cmd);

    /* On Windows 2003 and older, xcopy.exe fails if stdin is not a console
     * handle, even with '/I /Y' options.
     */
    rc = CreateProcessA(NULL, wcmd, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi);
    HeapFree(GetProcessHeap(), 0, wcmd);
    if (!rc)
        return 260;

#ifdef __REACTOS__
    rc = WaitForSingleObject(pi.hProcess, 120000);
#else
    rc = WaitForSingleObject(pi.hProcess, 5000);
#endif
    if (rc == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &rc);
    else
        TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    return rc;
}

static DWORD run_xcopy_answer(char *command, WCHAR answer)
{
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), NULL, TRUE};
    STARTUPINFOA si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    INPUT_RECORD events[2] = {{0}};
    HANDLE input, reader = NULL, writer = NULL;
    DWORD rc = ERROR_INVALID_HANDLE, count, available;
    unsigned i;

    input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &inherit, OPEN_EXISTING, 0, NULL);
    if (input == INVALID_HANDLE_VALUE)
        return rc;
    if (!CreatePipe(&reader, &writer, &inherit, 0))
        goto close_handles;
    if (!SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0))
        goto close_handles;

    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input;
    si.hStdOutput = si.hStdError = writer;
    if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
        goto close_handles;

    rc = WAIT_TIMEOUT;
    for (i = 0; i < 100; ++i)
    {
        if (WaitForSingleObject(pi.hProcess, 20) != WAIT_TIMEOUT ||
            !PeekNamedPipe(reader, NULL, 0, NULL, &available, NULL))
            break;
        if (!available)
            continue;

        events[0].EventType = KEY_EVENT;
        events[0].Event.KeyEvent.bKeyDown = TRUE;
        events[0].Event.KeyEvent.wRepeatCount = 1;
        events[0].Event.KeyEvent.wVirtualKeyCode = answer - 'a' + 'A';
        events[0].Event.KeyEvent.uChar.UnicodeChar = answer;
        events[1] = events[0];
        events[1].Event.KeyEvent.bKeyDown = FALSE;
        if (WriteConsoleInputW(input, events, ARRAY_SIZE(events), &count) &&
            count == ARRAY_SIZE(events) && WaitForSingleObject(pi.hProcess, 2000) == WAIT_OBJECT_0)
            GetExitCodeProcess(pi.hProcess, &rc);
        break;
    }

    if (rc == WAIT_TIMEOUT)
    {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 500);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

close_handles:
    if (writer) CloseHandle(writer);
    if (reader) CloseHandle(reader);
    CloseHandle(input);
    return rc;
}

static DWORD run_xcopy_input(char *command, const char *answers)
{
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    STARTUPINFOA si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    DWORD rc = ERROR_INVALID_HANDLE, written, length = strlen(answers);
    HANDLE input, output;

    input = CreateFileA("answers.tmp", GENERIC_READ | GENERIC_WRITE, 0, &sa, CREATE_NEW,
                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (input == INVALID_HANDLE_VALUE)
        return rc;
    output = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                         OPEN_EXISTING, 0, NULL);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input;
    si.hStdOutput = si.hStdError = output;
    if (output != INVALID_HANDLE_VALUE && WriteFile(input, answers, length, &written, NULL) &&
        written == length && SetFilePointer(input, 0, NULL, FILE_BEGIN) == 0 &&
        CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
    {
        rc = WaitForSingleObject(pi.hProcess, 5000);
        if (rc == WAIT_OBJECT_0)
            GetExitCodeProcess(pi.hProcess, &rc);
        else
        {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (output != INVALID_HANDLE_VALUE)
        CloseHandle(output);
    CloseHandle(input);
    return rc;
}

static DWORD answer_xcopy(char answer, const char *options, const char *source, const char *dest)
{
    char program[MAX_PATH], command[3 * MAX_PATH + 64];
    DWORD length = GetModuleFileNameA(NULL, program, ARRAY_SIZE(program));

    if (!length || length == ARRAY_SIZE(program))
        return ERROR_INVALID_NAME;
    sprintf(command, "\"%s\" xcopy answer %c \"%s\" \"%s\" \"%s\"", program, answer, options, source, dest);
    return runcmd(command);
}

static void test_date_format(void)
{
    DWORD rc;

    rc = runcmd("xcopy /D:20-01-2000 xcopy1 xcopytest");
    ok(rc == 4, "xcopy /D:d-m-y test returned rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") == INVALID_FILE_ATTRIBUTES,
       "xcopy should not have created xcopytest\\xcopy1\n");

    rc = runcmd("xcopy /D:01-20-2000 xcopy1 xcopytest");
    ok(rc == 0, "xcopy /D:m-d-y test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") != INVALID_FILE_ATTRIBUTES,
       "xcopy did not create xcopytest\\xcopy1\n");
    DeleteFileA("xcopytest\\xcopy1");

    rc = runcmd("xcopy /D:1-20-2000 xcopy1 xcopytest");
    ok(rc == 0, "xcopy /D:m-d-y test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") != INVALID_FILE_ATTRIBUTES,
       "xcopy did not create xcopytest\\xcopy1\n");
    DeleteFileA("xcopytest\\xcopy1");
}

static void test_parms_syntax(void)
{
    DWORD rc;

    rc = runcmd("xcopy /H/D:20-01-2000 xcopy1 xcopytest");
    ok(rc == 4, "xcopy /H/D:d-m-y test returned rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") == INVALID_FILE_ATTRIBUTES,
       "xcopy should not have created xcopytest\\xcopy1\n");

    rc = runcmd("xcopy /D:01-20-2000/H xcopy1 xcopytest");
    ok(rc == 0, "xcopy /H/D:m-d-y test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") != INVALID_FILE_ATTRIBUTES,
       "xcopy did not create xcopytest\\xcopy1\n");
    DeleteFileA("xcopytest\\xcopy1");

    /* The following test is commented out as under wine it generates
       a recursively deep directory tree (todo_wine)
    rc = runcmd("xcopy /D:1-20-2000/E xcopy1 xcopytest");
    ok(rc == 0, "xcopy /D:m-d-y/E test failed rc=%u\n", rc);
    ok(GetFileAttributesA("xcopytest\\xcopy1") != INVALID_FILE_ATTRIBUTES,
       "xcopy did not create xcopytest\\xcopy1\n");
    DeleteFileA("xcopytest\\xcopy1"); */

    rc = runcmd("xcopy /D/S xcopytest xcopytest2\\");
    ok(rc == 0, "xcopy /D/S test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest2") == INVALID_FILE_ATTRIBUTES,
       "xcopy copied empty directory incorrectly\n");

    rc = runcmd("xcopy xcopytest xcopytest2\\/D/S/E");
    ok(rc == 0, "xcopy /D/S/E test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest2") != INVALID_FILE_ATTRIBUTES,
       "xcopy failed to copy empty directory\n");
    RemoveDirectoryA("xcopytest2");

    rc = runcmd("xcopy xcopytest xcopytest2\\ /D/S/\"E\"");
    ok(rc == 4, "xcopy /D/S/\"E\" test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest2") == INVALID_FILE_ATTRIBUTES,
       "xcopy copied empty directory incorrectly\n");

    rc = runcmd("xcopy xcopytest xcopytest2\\/DSE");
    ok(rc == 0, "xcopy /DSE test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopytest2") != INVALID_FILE_ATTRIBUTES,
       "xcopy failed to copy empty directory\n");
    RemoveDirectoryA("xcopytest2");

    CreateDirectoryA("xcopy test2", NULL);
    rc = runcmd("xcopy /S/R/Y/I \"xcopytest\" \"xcopy test2\"");
    ok(rc == 0, "xcopy /S/R/Y/I test failed rc=%lu\n", rc);
    ok(GetFileAttributesA("xcopy test2") != INVALID_FILE_ATTRIBUTES,
       "xcopy failed to copy empty directory\n");
    RemoveDirectoryA("xcopy test2");

    rc = runcmd("xcopy xcopy1 xcopy1");
    ok(rc == 4, "xcopy file to self failed rc=%lu\n", rc);
}

static void test_destination_wildcard(void)
{
    static const char *const patterns[] = {"*", "*.*"};
    char destination[MAX_PATH], command[MAX_PATH + 48];
    char path[MAX_PATH + sizeof("\\Sibling\\child.txt")];
    DWORD attributes, rc;
    BOOL ret;

    ret = GetTempFileNameA(".", "xcp", 0, destination);
    ok(ret, "Failed to reserve a destination name, error %lu\n", GetLastError());
    if (!ret)
        return;
    if (!DeleteFileA(destination))
    {
        ok(0, "Failed to remove the placeholder, error %lu\n", GetLastError());
        return;
    }

    ret = CreateDirectoryA("xcopytest\\Level", NULL);
    ok(ret, "Failed to create the source subdirectory, error %lu\n", GetLastError());
    if (!ret)
        return;
    ret = CopyFileA("xcopy1", "xcopytest\\named file.txt", TRUE);
    ok(ret, "Failed to create the source file, error %lu\n", GetLastError());
    ret = CopyFileA("xcopy1", "xcopytest\\Level\\child.txt", TRUE);
    ok(ret, "Failed to create the nested source file, error %lu\n", GetLastError());

    for (unsigned i = 0; i < ARRAY_SIZE(patterns); ++i)
    {
        sprintf(command, "xcopy /S /-Y xcopytest \"%s\\%s\"", destination, patterns[i]);
        rc = runcmd(command);
        ok(rc == 0, "XCOPY with a missing destination ending in \\%s returned %lu\n", patterns[i], rc);
        attributes = GetFileAttributesA(destination);
        ok(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY),
           "Expected a destination directory, got attributes %#lx\n", attributes);
        sprintf(path, "%s\\named file.txt", destination);
        ok(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES, "The source file was not copied\n");
        DeleteFileA(path);
        sprintf(path, "%s\\Level\\child.txt", destination);
        ok(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES, "The nested source file was not copied\n");
        DeleteFileA(path);
        sprintf(path, "%s\\Level", destination);
        RemoveDirectoryA(path);
        RemoveDirectoryA(destination);
    }

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        rc = answer_xcopy('d', "/S /-Y", "xcopytest", destination);
        ok(rc == 0, "A single directory key returned %lu\n", rc);
        sprintf(path, "%s\\named file.txt", destination);
        ok(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES, "The directory answer did not copy the source file\n");
        sprintf(path, "%s\\Level\\child.txt", destination);
        ok(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES, "The directory answer did not copy the nested file\n");
    }
    else
        skip("Directory key depends on the XCOPY UI language\n");
    sprintf(path, "%s\\named file.txt", destination);
    DeleteFileA(path);
    sprintf(path, "%s\\Level\\child.txt", destination);
    DeleteFileA(path);
    sprintf(path, "%s\\Level", destination);
    RemoveDirectoryA(path);
    RemoveDirectoryA(destination);

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        HANDLE file;
        DWORD count;
        static const char marker = 'N';
        const char *sources[] = {"xcopytest\\Level\\child.txt", "xcopytest\\Sibling\\child.txt"};
        const char *files[] = {"Level\\child.txt", "Sibling\\child.txt"};
        unsigned i;

        ret = CreateDirectoryA(destination, NULL);
        ok(ret, "Could not create the existing destination, error %lu\n", GetLastError());
        sprintf(path, "%s\\Level", destination);
        ret = CreateDirectoryA(path, NULL);
        ok(ret, "Could not create the first destination subdirectory, error %lu\n", GetLastError());
        sprintf(path, "%s\\Sibling", destination);
        ret = CreateDirectoryA(path, NULL);
        ok(ret, "Could not create the second destination subdirectory, error %lu\n", GetLastError());
        ret = CreateDirectoryA("xcopytest\\Sibling", NULL);
        ok(ret, "Could not create the second source subdirectory, error %lu\n", GetLastError());
        DeleteFileA("xcopytest\\named file.txt");

        for (i = 0; i < ARRAY_SIZE(sources); ++i)
        {
            sprintf(path, "%s\\%s", destination, files[i]);
            ret = CopyFileA("xcopy1", path, TRUE);
            ok(ret, "Could not seed %s, error %lu\n", path, GetLastError());
            file = CreateFileA(sources[i], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            ok(file != INVALID_HANDLE_VALUE, "Could not update the source file %s\n", sources[i]);
            if (file == INVALID_HANDLE_VALUE)
                continue;
            ret = WriteFile(file, &marker, sizeof(marker), &count, NULL);
            ok(ret && count == sizeof(marker), "Could not write the replacement bytes\n");
            CloseHandle(file);
        }

        sprintf(command, "xcopy /S /-Y xcopytest \"%s\"", destination);
        rc = run_xcopy_input(command, "");
        ok(rc == 2, "End of input at a nested prompt returned %lu\n", rc);
        rc = run_xcopy_input(command, "ny");
        ok(rc == 0, "Two redirected answers returned %lu\n", rc);
        {
            unsigned int copied = 0;
            WIN32_FILE_ATTRIBUTE_DATA data;
            for (i = 0; i < ARRAY_SIZE(files); ++i)
            {
                sprintf(path, "%s\\%s", destination, files[i]);
                ret = GetFileAttributesExA(path, GetFileExInfoStandard, &data);
                ok(ret, "Missing destination %s, error %lu\n", path, GetLastError());
                if (ret && data.nFileSizeLow == sizeof(marker))
                    ++copied;
            }
            ok(copied == 1, "Expected one replacement after No and Yes, got %u\n", copied);
        }

        rc = answer_xcopy('a', "/S /-Y", "xcopytest", destination);
        ok(rc == 0, "A single overwrite-all key returned %lu\n", rc);
        for (i = 0; i < ARRAY_SIZE(files); ++i)
        {
            char value = 0;
            sprintf(path, "%s\\%s", destination, files[i]);
            file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(file != INVALID_HANDLE_VALUE, "Could not read destination file %s\n", files[i]);
            if (file == INVALID_HANDLE_VALUE)
                continue;
            ret = ReadFile(file, &value, sizeof(value), &count, NULL);
            ok(ret && count == sizeof(value) && value == marker, "Overwrite-all did not update %s\n", files[i]);
            CloseHandle(file);
            DeleteFileA(path);
        }
        sprintf(path, "%s\\Level", destination);
        RemoveDirectoryA(path);
        sprintf(path, "%s\\Sibling", destination);
        RemoveDirectoryA(path);
        RemoveDirectoryA(destination);
        DeleteFileA("xcopytest\\Sibling\\child.txt");
        RemoveDirectoryA("xcopytest\\Sibling");
    }
    else
        skip("Overwrite key depends on the XCOPY UI language\n");

    DeleteFileA("xcopytest\\Level\\child.txt");
    RemoveDirectoryA("xcopytest\\Level");
    DeleteFileA("xcopytest\\named file.txt");
}

static void test_keep_attributes(void)
{
    DWORD rc;

    SetFileAttributesA("xcopy1", FILE_ATTRIBUTE_READONLY);

    rc = runcmd("xcopy xcopy1 xcopytest");
    ok(rc == 0, "xcopy failed to copy read only file\n");
    ok((GetFileAttributesA("xcopytest\\xcopy1") & FILE_ATTRIBUTE_READONLY) != FILE_ATTRIBUTE_READONLY,
       "xcopy should not have copied file permissions\n");
    SetFileAttributesA("xcopytest\\xcopy1", FILE_ATTRIBUTE_NORMAL);
    DeleteFileA("xcopytest\\xcopy1");

    rc = runcmd("xcopy /K xcopy1 xcopytest");
    ok(rc == 0, "xcopy failed to copy read only file with /k\n");
    ok((GetFileAttributesA("xcopytest\\xcopy1") & FILE_ATTRIBUTE_READONLY) == FILE_ATTRIBUTE_READONLY,
       "xcopy did not keep file permissions\n");
    SetFileAttributesA("xcopytest\\xcopy1", FILE_ATTRIBUTE_NORMAL);
    DeleteFileA("xcopytest\\xcopy1");

    SetFileAttributesA("xcopy1", FILE_ATTRIBUTE_NORMAL);

    }

START_TEST(xcopy)
{
    char **argv;
    char tmpdir[MAX_PATH], workdir[MAX_PATH], previous[MAX_PATH];
    DWORD length;
    HANDLE hfile;

    if (winetest_get_mainargs(&argv) == 7 && !strcmp(argv[2], "answer"))
    {
        char command[2 * MAX_PATH + 64];
        if (_snprintf(command, sizeof(command), "xcopy %s \"%s\" \"%s\"", argv[4], argv[5], argv[6]) < 0 || !memchr(command, 0, sizeof(command)))
            ExitProcess(ERROR_INVALID_PARAMETER);
        ExitProcess(run_xcopy_answer(command, argv[3][0]));
    }

    length = GetCurrentDirectoryA(ARRAY_SIZE(previous), previous);
    if (!length || length >= ARRAY_SIZE(previous))
    {
        skip("Cannot save the working directory\n");
        return;
    }
    length = GetTempPathA(ARRAY_SIZE(tmpdir), tmpdir);
    if (!length || length >= ARRAY_SIZE(tmpdir) || !GetTempFileNameA(tmpdir, "xcp", 0, workdir) ||
        !DeleteFileA(workdir) || !CreateDirectoryA(workdir, NULL))
    {
        skip("Cannot create the XCOPY fixture, error %lu\n", GetLastError());
        return;
    }
    if (!SetCurrentDirectoryA(workdir) || !CreateDirectoryA("xcopytest", NULL))
    {
        skip("Cannot enter the XCOPY fixture, error %lu\n", GetLastError());
        goto restore_directory;
    }
    hfile = CreateFileA("xcopy1", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, NULL);
    ok(hfile != INVALID_HANDLE_VALUE, "Failed to create xcopy1 file\n");
    if (hfile == INVALID_HANDLE_VALUE)
    {
        skip("skipping xcopy tests\n");
        goto remove_subdirectory;
    }
    CloseHandle(hfile);

    test_date_format();
    test_parms_syntax();
    test_destination_wildcard();
    test_keep_attributes();

    DeleteFileA("xcopy1");
remove_subdirectory:
    ok(RemoveDirectoryA("xcopytest"), "Cannot remove XCOPY subdirectory, error %lu\n", GetLastError());
restore_directory:
    ok(SetCurrentDirectoryA(previous), "Cannot restore the working directory, error %lu\n", GetLastError());
    ok(RemoveDirectoryA(workdir), "Cannot remove XCOPY fixture, error %lu\n", GetLastError());
}
