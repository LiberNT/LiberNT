/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Windows PowerShell command line, exit codes and registration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sddl.h>
#include <strsafe.h>

static WCHAR s_dir[MAX_PATH];
static WCHAR s_powershell[MAX_PATH];
static BOOL s_reader_stuck;

typedef struct _READER
{
    HANDLE File;
    char *Output;
    DWORD Size;
} READER;

static void write_file(PCWSTR name, PCSTR content)
{
    WCHAR path[MAX_PATH];
    HANDLE file;
    DWORD written;

    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%s", s_dir, name);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", path, GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(file, content, lstrlenA(content), &written, NULL), "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(file);
}

static void delete_file(PCWSTR name)
{
    WCHAR path[MAX_PATH];

    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%s", s_dir, name);
    DeleteFileW(path);
}

static void read_all(HANDLE file, char *output, DWORD size)
{
    char buffer[512];
    DWORD got, total = 0;

    while (ReadFile(file, buffer, sizeof(buffer), &got, NULL) && got)
    {
        if (total + got >= size)
            got = size - 1 - total;
        memcpy(output + total, buffer, got);
        total += got;
    }
    output[total] = 0;
}

static DWORD WINAPI reader_thread(PVOID context)
{
    READER *reader = context;

    read_all(reader->File, reader->Output, reader->Size);
    return 0;
}

static BOOL run_program(PCWSTR program, PCWSTR arguments, PCSTR input, DWORD *exit_code,
                        char *output, DWORD size, char *error, DWORD error_size)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    HANDLE read_pipe, write_pipe, in, err, thread;
    WCHAR path[MAX_PATH], error_path[MAX_PATH];
    PWSTR command_line;
    SIZE_T length;
    static READER reader;
    BOOL ret, ended;

    if (s_reader_stuck)
    {
        SetLastError(ERROR_BUSY);
        return FALSE;
    }
    output[0] = 0;
    if (error)
        error[0] = 0;
    if (input)
    {
        write_file(L"input.txt", input);
        StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\input.txt", s_dir);
        in = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, NULL);
    }
    else
    {
        in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    }
    if (in == INVALID_HANDLE_VALUE)
    {
        if (input)
            delete_file(L"input.txt");
        return FALSE;
    }
    StringCchPrintfW(error_path, ARRAYSIZE(error_path), L"%s\\stderr.txt", s_dir);
    err = CreateFileW(error_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, 0, NULL);
    if (err == INVALID_HANDLE_VALUE)
    {
        CloseHandle(in);
        if (input)
            delete_file(L"input.txt");
        return FALSE;
    }
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0))
    {
        CloseHandle(in);
        CloseHandle(err);
        DeleteFileW(error_path);
        if (input)
            delete_file(L"input.txt");
        return FALSE;
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    length = wcslen(program) + wcslen(arguments) + 4;
    command_line = HeapAlloc(GetProcessHeap(), 0, length * sizeof(WCHAR));
    if (!command_line)
    {
        CloseHandle(read_pipe);
        CloseHandle(write_pipe);
        CloseHandle(in);
        CloseHandle(err);
        DeleteFileW(error_path);
        if (input)
            delete_file(L"input.txt");
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    StringCchPrintfW(command_line, length, L"\"%s\" %s", program, arguments);

    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = write_pipe;
    si.hStdError = err;
    ret = CreateProcessW(program, command_line, NULL, NULL, TRUE, 0, NULL, s_dir, &si, &pi);
    HeapFree(GetProcessHeap(), 0, command_line);
    CloseHandle(write_pipe);
    CloseHandle(in);
    CloseHandle(err);
    if (!ret)
    {
        CloseHandle(read_pipe);
        DeleteFileW(error_path);
        if (input)
            delete_file(L"input.txt");
        return FALSE;
    }

    reader.File = read_pipe;
    reader.Output = output;
    reader.Size = size;
    thread = CreateThread(NULL, 0, reader_thread, &reader, 0, NULL);
    ok(thread != NULL, "CreateThread failed with %lu\n", GetLastError());

    ended = WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0;
    if (!ended)
    {
        ok(FALSE, "%ls %.200ls did not end\n", program, arguments);
        ok(TerminateProcess(pi.hProcess, 1), "TerminateProcess failed with %lu\n", GetLastError());
        ok(WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0, "the terminated child did not end\n");
    }
    if (thread)
    {
        if (WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0)
        {
            ok(FALSE, "%ls %.200ls kept its output open\n", program, arguments);
            CancelSynchronousIo(thread);
            if (WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0)
                s_reader_stuck = TRUE;
        }
        CloseHandle(thread);
    }
    if (!s_reader_stuck)
        CloseHandle(read_pipe);
    if (ended)
        GetExitCodeProcess(pi.hProcess, exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    err = CreateFileW(error_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (error && err != INVALID_HANDLE_VALUE)
        read_all(err, error, error_size);
    if (err != INVALID_HANDLE_VALUE)
        CloseHandle(err);
    DeleteFileW(error_path);
    if (input)
        delete_file(L"input.txt");
    if (!thread || s_reader_stuck)
    {
        SetLastError(ERROR_BUSY);
        return FALSE;
    }
    return ended;
}

static BOOL run_powershell(PCWSTR arguments, PCSTR input, DWORD *exit_code, char *output, DWORD size)
{
    return run_program(s_powershell, arguments, input, exit_code, output, size, NULL, 0);
}

static void check_powershell(int line, PCWSTR arguments, PCSTR input, DWORD expected_code, PCSTR expected_output)
{
    static char output[8192];
    DWORD exit_code = 0xdeadbeef;

    if (!run_powershell(arguments, input, &exit_code, output, sizeof(output)))
    {
        ok_(__FILE__, line)(FALSE, "Running powershell %ls failed with %lu\n", arguments, GetLastError());
        return;
    }
    ok_(__FILE__, line)(exit_code == expected_code, "powershell %ls: exit code %ld, expected %ld\n",
                        arguments, (LONG)exit_code, (LONG)expected_code);
    if (expected_output)
        ok_(__FILE__, line)(!strcmp(output, expected_output), "powershell %ls: output '%s', expected '%s'\n",
                            arguments, output, expected_output);
}

static void test_command_line(void)
{
    WCHAR arguments[512];

    check_powershell(__LINE__, L"-NoProfile -NonInteractive \"exit 3\"", NULL, 3, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command exit 4", NULL, 4, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command Write-Output a b \"c d\"", NULL, 0, "a\r\nb\r\nc\r\nd\r\n");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"exit\" 15", NULL, 15, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"Get-Item C:\\nonexistent_ps_zz\"", NULL, 1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"throw 'x'\"", NULL, 1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"exit 300\"", NULL, 300, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"exit -1\"", NULL, (DWORD)-1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command -", "Write-Output fromstdin\r\n", 0, "fromstdin\r\n");
    check_powershell(__LINE__, L"-Version 5.1 -NoProfile -NonInteractive -Command \"exit 7\"", NULL, 7, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Bogus", NULL, 1, "");
    check_powershell(__LINE__, L"-nop -noni -ex bypass -c \"exit 8\"", NULL, 8, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -EncodedCommand ZQB4AGkAdAAgADkA", NULL, 9, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -e ZQB4AGkAdAAgADkA", NULL, 9, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -ec ZQB4AGkAdAAgADkA", NULL, 9, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -E Bypass", NULL, 0xfffd0000, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -ec Z", NULL, 0xfffd0000, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -ec \"\"", NULL, 0xfffd0000, NULL);
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -ec \" \"", NULL, 0, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -ec \"ZQB4 AGkA dAAg ADkA\"", NULL, 9, NULL);
    check_powershell(__LINE__, L"/NoProfile /NonInteractive /Command \"exit 17\"", NULL, 17, "");
    check_powershell(__LINE__, L"-NoP -NonI -Command \"exit 18\"", NULL, 18, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive --Command \"exit 19\"", NULL, 1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Non \"exit 20\"", NULL, 1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -command:\"exit 21\"", NULL, 1, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -InputFormat Text -OutputFormat Text -Command \"exit 13\"", NULL, 13, "");
    check_powershell(__LINE__, L"-NoLogo -NoExit -NoProfile -NonInteractive -WindowStyle Normal -Command \"exit 16\"", NULL, 16, "");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"$PSVersionTable.PSVersion.Major -ge 5\"", NULL, 0, "True\r\n");
    check_powershell(__LINE__, L"-NoProfile -NonInteractive -Command \"[Threading.Thread]::CurrentThread.ApartmentState\"", NULL, 0, "STA\r\n");
    check_powershell(__LINE__, L"-Sta -NoProfile -NonInteractive -Command \"[Threading.Thread]::CurrentThread.ApartmentState\"", NULL, 0, "STA\r\n");
    check_powershell(__LINE__, L"-Mta -NoProfile -NonInteractive -Command \"[Threading.Thread]::CurrentThread.ApartmentState\"", NULL, 0, "MTA\r\n");

    write_file(L"args.ps1", "\"args: \" + ($args -join \"|\")\r\nexit 5\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\args.ps1\" x \"y z\"", s_dir);
    check_powershell(__LINE__, arguments, NULL, 5, "args: x|y z\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\args.ps1\" -NoProfile", s_dir);
    check_powershell(__LINE__, arguments, NULL, 5, "args: -NoProfile\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -File \"%s\\args.ps1\"", s_dir);
    check_powershell(__LINE__, arguments, NULL, 1, "");
    delete_file(L"args.ps1");

    write_file(L"param.ps1", "param($Name)\r\n\"name: $Name\"\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\param.ps1\" -Name abc", s_dir);
    check_powershell(__LINE__, arguments, NULL, 0, "name: abc\r\n");
    delete_file(L"param.ps1");

    write_file(L"throw.ps1", "throw 'x'\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\throw.ps1\"", s_dir);
    check_powershell(__LINE__, arguments, NULL, 1, "");
    delete_file(L"throw.ps1");

    write_file(L"soft.ps1", "Get-Item C:\\nonexistent_ps_zz\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\soft.ps1\"", s_dir);
    check_powershell(__LINE__, arguments, NULL, 0, "");
    delete_file(L"soft.ps1");

    check_powershell(__LINE__, L"-NoProfile -NonInteractive -File C:\\nonexistent_ps_zz.ps1", NULL, 0xfffd0000, NULL);
}

#define STDERR_ANY   0
#define STDERR_EMPTY 1
#define STDERR_TEXT  2

static void check_program(int line, PCWSTR program, PCWSTR arguments, PCSTR input, DWORD expected_code,
                          PCSTR expected_output, int expected_error)
{
    static char output[16384], error[16384];
    DWORD exit_code = 0xdeadbeef;

    if (!run_program(program, arguments, input, &exit_code, output, sizeof(output), error, sizeof(error)))
    {
        ok_(__FILE__, line)(FALSE, "Running %ls %ls failed with %lu\n", program, arguments, GetLastError());
        return;
    }
    ok_(__FILE__, line)(exit_code == expected_code, "powershell %.200ls: exit code %ld, expected %ld\n",
                        arguments, (LONG)exit_code, (LONG)expected_code);
    if (expected_output)
        ok_(__FILE__, line)(!strcmp(output, expected_output), "powershell %.200ls: output '%.200s', expected '%.200s'\n",
                            arguments, output, expected_output);
    if (expected_error == STDERR_EMPTY)
        ok_(__FILE__, line)(error[0] == 0, "powershell %.200ls: error output '%.200s'\n", arguments, error);
    else if (expected_error == STDERR_TEXT)
        ok_(__FILE__, line)(error[0] != 0, "powershell %.200ls: no error output\n", arguments);
}

#define check_streams(arguments, input, code, out, err) check_program(__LINE__, s_powershell, arguments, input, code, out, err)

static void test_streams(void)
{
    check_streams(L"-NoProfile -NonInteractive -Command \"[Console]::Error.Write('e'); [Console]::Out.Write('o')\"", NULL, 0, "o", STDERR_TEXT);
    check_streams(L"-NoProfile -NonInteractive -Command \"Write-Error x; exit 2\"", NULL, 2, "", STDERR_TEXT);
    check_streams(L"-NoProfile -NonInteractive -Command \"Write-Output a\"", NULL, 0, "a\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"throw 'x'\"", NULL, 1, "", STDERR_TEXT);
    check_streams(L"-NoProfile -NonInteractive -Command \"Read-Host\"", NULL, 1, "", STDERR_TEXT);
}

static void test_native_commands(void)
{
    WCHAR arguments[512];

    check_streams(L"-NoProfile -NonInteractive -Command \"cmd /c exit 4\"", NULL, 1, "", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -Command \"cmd /c exit 0\"", NULL, 0, "", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -Command \"cmd /c exit 4; exit $LASTEXITCODE\"", NULL, 4, "", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -Command \"cmd /c echo hi\"", NULL, 0, "hi\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"cmd /c exit 4; Write-Output $LASTEXITCODE\"", NULL, 0, "4\r\n", STDERR_ANY);

    write_file(L"native.ps1", "cmd /c exit 6\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\native.ps1\"", s_dir);
    check_streams(arguments, NULL, 0, "", STDERR_ANY);
    delete_file(L"native.ps1");
}

static void test_arguments(void)
{
    WCHAR arguments[512], long_dir[MAX_PATH];
    PWSTR long_arguments;
    char expected[MAX_PATH + 4];
    SIZE_T index;
    DWORD length;

    check_streams(L"-NoProfile -NonInteractive -Command \"[int][char]'\x05D0'\"", NULL, 0, "1488\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Write-Output \\\"a b\\\"\"", NULL, 0, "a b\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Write-Output 'it''s'\"", NULL, 0, "it's\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command Write-Output 'a  b'", NULL, 0, "a b\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"('x' * 5000).Length\"", NULL, 0, "5000\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command -", "exit 6\r\n", 6, "", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -Command -", "Write-Output a\r\nWrite-Output b\r\n", 0, "a\r\nb\r\n", STDERR_EMPTY);

    long_arguments = HeapAlloc(GetProcessHeap(), 0, 8192 * sizeof(WCHAR));
    if (long_arguments)
    {
        StringCchCopyW(long_arguments, 8192, L"-NoProfile -NonInteractive -Command \"$s = '");
        for (index = 0; index < 6000; index++)
            StringCchCatW(long_arguments, 8192, L"x");
        StringCchCatW(long_arguments, 8192, L"'; $s.Length\"");
        check_streams(long_arguments, NULL, 0, "6000\r\n", STDERR_EMPTY);
        HeapFree(GetProcessHeap(), 0, long_arguments);
    }

    length = GetLongPathNameW(s_dir, long_dir, ARRAYSIZE(long_dir));
    ok(length != 0 && length < ARRAYSIZE(long_dir), "GetLongPathNameW returned %lu, error %lu\n", length, GetLastError());
    if (length == 0 || length >= ARRAYSIZE(long_dir))
        StringCchCopyW(long_dir, ARRAYSIZE(long_dir), s_dir);
    if (WideCharToMultiByte(CP_ACP, 0, long_dir, -1, expected, MAX_PATH, NULL, NULL))
    {
        StringCchCatA(expected, ARRAYSIZE(expected), "\r\n");
        check_streams(L"-NoProfile -NonInteractive -Command \"(Get-Location).Path\"", NULL, 0, expected, STDERR_EMPTY);
    }
    else
    {
        ok(FALSE, "WideCharToMultiByte(%ls) failed with %lu\n", long_dir, GetLastError());
    }

    SetEnvironmentVariableW(L"POWERSHELL_APITEST", L"abc");
    check_streams(L"-NoProfile -NonInteractive -Command \"$env:POWERSHELL_APITEST\"", NULL, 0, "abc\r\n", STDERR_EMPTY);
    SetEnvironmentVariableW(L"POWERSHELL_APITEST", NULL);

    check_streams(L"-?", NULL, 0, NULL, STDERR_ANY);
    check_streams(L"-Help", NULL, 0, NULL, STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -File", NULL, 0xfffd0000, NULL, STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -Command", NULL, 0xfffd0000, NULL, STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy", NULL, 0xfffd0000, NULL, STDERR_ANY);

    write_file(L"\x05D0.ps1", "exit 12\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\\x05D0.ps1\"", s_dir);
    check_streams(arguments, NULL, 12, "", STDERR_ANY);
    delete_file(L"\x05D0.ps1");
}

static void test_short_switches(void)
{
    static const WCHAR command[] =
        L"cABhAHIAYQBtACgAJABhACwAJABiACkAIAAiADwAJABhAD4APAAkAGIAPgAiADsAIABlAHgAaQB0ACAAMQAxAA==";
    static const WCHAR values[] =
        L"PABPAGIAagBzACAAVgBlAHIAcwBpAG8AbgA9ACIAMQAuADEALgAwAC4AMQAiACAAeABtAGwAbgBzAD0AIgBoAHQAdABwADoALwAv"
        L"AHMAYwBoAGUAbQBhAHMALgBtAGkAYwByAG8AcwBvAGYAdAAuAGMAbwBtAC8AcABvAHcAZQByAHMAaABlAGwAbAAvADIAMAAwADQA"
        L"LwAwADQAIgA+ADwATwBiAGoAIABSAGUAZgBJAGQAPQAiADAAIgA+ADwAVABOACAAUgBlAGYASQBkAD0AIgAwACIAPgA8AFQAPgBT"
        L"AHkAcwB0AGUAbQAuAEMAbwBsAGwAZQBjAHQAaQBvAG4AcwAuAEEAcgByAGEAeQBMAGkAcwB0ADwALwBUAD4APABUAD4AUwB5AHMA"
        L"dABlAG0ALgBPAGIAagBlAGMAdAA8AC8AVAA+ADwALwBUAE4APgA8AEwAUwBUAD4APABJADMAMgA+ADUAPAAvAEkAMwAyAD4APABT"
        L"AD4AYgAgAGMAPAAvAFMAPgA8AC8ATABTAFQAPgA8AC8ATwBiAGoAPgA8AC8ATwBiAGoAcwA+AA==";
    WCHAR arguments[2048];

    check_streams(L"-NoProfile -NonInteractive -ep Bypass -Command \"Get-ExecutionPolicy\"", NULL, 0, "Bypass\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -if Text -of Text -Command \"exit 13\"", NULL, 13, "", STDERR_ANY);
    check_streams(L"\x2013NoProfile \x2014NonInteractive \x2015" L"Command \"exit 14\"", NULL, 14, "", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -wd C:\\ -Command \"(Get-Location).Path -eq 'C:\\'\"", NULL, 0, "False\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -WorkingDirectory C:\\ -Command \"(Get-Location).Path -eq 'C:\\'\"", NULL, 0, "False\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -ea x -Command \"exit 15\"", NULL, 0xfffd0000, NULL, STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ec %s -ea %s", command, values);
    check_streams(arguments, NULL, 11, "<5><b c>\r\n", STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -encodedArguments %s -ec %s", values, command);
    check_streams(arguments, NULL, 11, "<5><b c>\r\n", STDERR_ANY);
}

static void test_file_names(void)
{
    WCHAR arguments[512], path[MAX_PATH];

    check_streams(L"-NoProfile -NonInteractive -File -", "exit 6\r\n", 6, NULL, STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy Restricted -File - a b", "exit 7\r\n", 7, NULL, STDERR_ANY);

    write_file(L"blank.ps1", "exit 5\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\blank.ps1 \"", s_dir);
    check_streams(arguments, NULL, 5, "", STDERR_ANY);
    delete_file(L"blank.ps1");

    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\folder.ps1", s_dir);
    ok(CreateDirectoryW(path, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\"", path);
    check_streams(arguments, NULL, 0xfffd0000, NULL, STDERR_TEXT);
    ok(RemoveDirectoryW(path), "RemoveDirectoryW failed with %lu\n", GetLastError());
}

static void test_script_files(void)
{
    WCHAR arguments[512];

    write_file(L"args.ps1", "\"args: \" + ($args -join \"|\")\r\nexit 5\r\n");
    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File args.ps1 a", NULL, 5, "args: a\r\n", STDERR_ANY);
    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File .\\args.ps1 b", NULL, 5, "args: b\r\n", STDERR_ANY);
    delete_file(L"args.ps1");

    write_file(L"switch.ps1", "param([switch]$Flag, [int]$Count = 1)\r\n\"flag: $Flag count: $Count\"\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\switch.ps1\" -Flag -Count 3", s_dir);
    check_streams(arguments, NULL, 0, "flag: True count: 3\r\n", STDERR_EMPTY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\switch.ps1\"", s_dir);
    check_streams(arguments, NULL, 0, "flag: False count: 1\r\n", STDERR_EMPTY);
    delete_file(L"switch.ps1");

    write_file(L"leaf.ps1", "Split-Path -Leaf $PSCommandPath\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\leaf.ps1\"", s_dir);
    check_streams(arguments, NULL, 0, "leaf.ps1\r\n", STDERR_EMPTY);
    delete_file(L"leaf.ps1");

    write_file(L"input.ps1", "$input | ForEach-Object { \"<$_>\" }\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\input.ps1\"", s_dir);
    check_streams(arguments, "a\r\nb\r\n", 0, "<a>\r\n<b>\r\n", STDERR_EMPTY);
    delete_file(L"input.ps1");

    write_file(L"text.txt", "exit 3\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\\text.txt\"", s_dir);
    check_streams(arguments, NULL, 0xfffd0000, NULL, STDERR_ANY);
    delete_file(L"text.txt");
}

static void test_execution_policy(void)
{
    WCHAR arguments[512];

    write_file(L"policy.ps1", "exit 5\r\n");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 5, "", STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Unrestricted -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 5, "", STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Restricted -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 1, "", STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy AllSigned -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 1, "", STDERR_ANY);
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -ExecutionPolicy Bogus -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 1, NULL, STDERR_ANY);

    SetEnvironmentVariableW(L"PSExecutionPolicyPreference", L"Bypass");
    StringCchPrintfW(arguments, ARRAYSIZE(arguments), L"-NoProfile -NonInteractive -File \"%s\\policy.ps1\"", s_dir);
    check_streams(arguments, NULL, 5, "", STDERR_ANY);
    SetEnvironmentVariableW(L"PSExecutionPolicyPreference", NULL);
    delete_file(L"policy.ps1");

    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"Get-ExecutionPolicy\"", NULL, 0, "Bypass\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy\"", NULL, 0, "Restricted\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy -Scope Process\"", NULL, 0, "Undefined\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy -Scope LocalMachine\"", NULL, 0, "Undefined\r\n", STDERR_EMPTY);
}

static void check_machine_policy(int line, PCWSTR expected)
{
    WCHAR value[64];
    DWORD size = sizeof(value);
    LONG error;

    error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell", L"ExecutionPolicy",
                         RRF_RT_REG_SZ, NULL, value, &size);
    ok_(__FILE__, line)(error == (expected ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND), "ExecutionPolicy: error %ld\n", error);
    if (error == ERROR_SUCCESS && expected)
        ok_(__FILE__, line)(!wcscmp(value, expected), "ExecutionPolicy is '%ls', expected '%ls'\n", value, expected);
}

static BOOL is_administrator(void)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof(sid);
    BOOL member = FALSE;

    ok(CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, sid, &size), "CreateWellKnownSid failed with %lu\n", GetLastError());
    ok(CheckTokenMembership(NULL, sid, &member), "CheckTokenMembership failed with %lu\n", GetLastError());
    return member;
}

static void test_machine_policy(void)
{
    static const WCHAR name[] = L"ExecutionPolicy";
    WCHAR saved[64];
    DWORD size = sizeof(saved);
    LONG error, saved_error;
    HKEY key;

    if (!is_administrator())
    {
        check_machine_policy(__LINE__, NULL);
        check_streams(L"-NoProfile -NonInteractive -Command \"Set-ExecutionPolicy RemoteSigned -Scope LocalMachine -Force\"", NULL, 1, "", STDERR_ANY);
        check_machine_policy(__LINE__, NULL);
        skip("The machine policy needs an administrator\n");
        return;
    }
    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell", 0,
                          KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    ok(error == ERROR_SUCCESS, "RegOpenKeyExW failed with %ld\n", error);
    if (error != ERROR_SUCCESS)
        return;
    saved_error = RegGetValueW(key, NULL, name, RRF_RT_REG_SZ, NULL, saved, &size);

    error = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)L"RemoteSigned", sizeof(L"RemoteSigned"));
    ok(error == ERROR_SUCCESS, "RegSetValueExW failed with %ld\n", error);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy\"", NULL, 0, "RemoteSigned\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy -Scope LocalMachine\"", NULL, 0, "RemoteSigned\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy -Scope Process\"", NULL, 0, "Undefined\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"Get-ExecutionPolicy -Scope LocalMachine\"", NULL, 0, "RemoteSigned\r\n", STDERR_EMPTY);
    check_machine_policy(__LINE__, L"RemoteSigned");

    check_streams(L"-NoProfile -NonInteractive -Command \"Set-ExecutionPolicy Unrestricted -Scope LocalMachine -Force; exit 6\"", NULL, 6, "", STDERR_EMPTY);
    check_machine_policy(__LINE__, L"Unrestricted");
    check_streams(L"-NoProfile -NonInteractive -Command \"Get-ExecutionPolicy -Scope LocalMachine\"", NULL, 0, "Unrestricted\r\n", STDERR_EMPTY);
    check_streams(L"-NoProfile -NonInteractive -Command \"Set-ExecutionPolicy Undefined -Scope LocalMachine -Force\"", NULL, 0, "", STDERR_EMPTY);
    check_machine_policy(__LINE__, NULL);

    if (saved_error == ERROR_SUCCESS)
        error = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)saved, (DWORD)((wcslen(saved) + 1) * sizeof(WCHAR)));
    else
        error = RegDeleteValueW(key, name);
    ok(error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND, "Restoring the policy failed with %ld\n", error);
    RegCloseKey(key);
}

static void test_settings_file(void)
{
    static char output[1024];
    PSECURITY_DESCRIPTOR descriptor;
    ACL_SIZE_INFORMATION information;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    BOOL present = FALSE, defaulted, ret;
    ACCESS_ALLOWED_ACE *ace;
    DWORD exit_code = 0xdeadbeef, revision, index;
    PSID owner = NULL;
    PACL dacl = NULL;
    PSTR end;

    if (!is_administrator())
    {
        skip("The protected settings file needs an administrator\n");
        return;
    }
    ret = run_powershell(L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"$a = [Environment]::GetCommandLineArgs(); "
                         L"$i = [Array]::IndexOf($a, '-SettingsFile'); if ($i -lt 0) { 'none' } else { (Get-Acl $a[$i + 1]).Sddl }\"",
                         NULL, &exit_code, output, sizeof(output));
    ok(ret && exit_code == 0, "Reading the security of the settings file failed with %lu\n", exit_code);
    if ((end = strpbrk(output, "\r\n")) != NULL)
        *end = 0;
    if (!strcmp(output, "none"))
    {
        skip("This PowerShell has no settings file\n");
        return;
    }
    ret = ConvertStringSecurityDescriptorToSecurityDescriptorA(output, SDDL_REVISION_1, &descriptor, NULL);
    ok(ret, "'%s' is not a security descriptor, error %lu\n", output, GetLastError());
    if (!ret)
        return;
    ret = GetSecurityDescriptorOwner(descriptor, &owner, &defaulted);
    ok(ret && owner && IsWellKnownSid(owner, WinBuiltinAdministratorsSid), "The owner is not Administrators: %s\n", output);
    ret = GetSecurityDescriptorControl(descriptor, &control, &revision);
    ok(ret && (control & SE_DACL_PROTECTED), "The file inherits rights from its folder: %s\n", output);
    ret = GetSecurityDescriptorDacl(descriptor, &present, &dacl, &defaulted);
    ok(ret && present && dacl, "The file has no DACL: %s\n", output);
    if (dacl && GetAclInformation(dacl, &information, sizeof(information), AclSizeInformation))
    {
        for (index = 0; index < information.AceCount; index++)
        {
            ret = GetAce(dacl, index, (PVOID *)&ace);
            ok(ret && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
               (IsWellKnownSid(&ace->SidStart, WinBuiltinAdministratorsSid) || IsWellKnownSid(&ace->SidStart, WinLocalSystemSid)),
               "Entry %lu gives rights to somebody else: %s\n", index, output);
        }
    }
    LocalFree(descriptor);
}

/* Reads up to the end of a line or of the file, one byte at a time, so that nothing after the line is taken. */
static BOOL read_line(HANDLE file, char *line, DWORD size)
{
    DWORD got, length = 0;
    char ch;

    while (ReadFile(file, &ch, 1, &got, NULL) && got && ch != '\n')
    {
        if (length + 1 < size && ch != '\r')
            line[length++] = ch;
    }
    line[length] = 0;
    return length != 0;
}

static void test_terminated(void)
{
    static WCHAR command_line[512];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    HANDLE in_read = NULL, in_write = NULL, out_read = NULL, out_write = NULL, nul, engine = NULL;
    char line[64];
    DWORD id, written;
    BOOL ret;

    ok(CreatePipe(&in_read, &in_write, &sa, 0), "CreatePipe failed with %lu\n", GetLastError());
    ok(CreatePipe(&out_read, &out_write, &sa, 0), "CreatePipe failed with %lu\n", GetLastError());
    nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(command_line, ARRAYSIZE(command_line), L"\"%s\" -NoProfile -NonInteractive -Command "
                     L"\"[Console]::Out.WriteLine($PID); if ([Console]::In.ReadLine()) { [Console]::Out.WriteLine('late') }\"",
                     s_powershell);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_read;
    si.hStdOutput = out_write;
    si.hStdError = nul;
    ret = CreateProcessW(s_powershell, command_line, NULL, NULL, TRUE, 0, NULL, s_dir, &si, &pi);
    ok(ret, "CreateProcessW failed with %lu\n", GetLastError());
    CloseHandle(in_read);
    CloseHandle(out_write);
    CloseHandle(nul);
    if (ret)
    {
        id = read_line(out_read, line, sizeof(line)) ? strtoul(line, NULL, 10) : 0;
        ok(id != 0, "PowerShell wrote '%s' instead of its process ID\n", line);
        if (id)
            engine = OpenProcess(SYNCHRONIZE, FALSE, id);
        ok(engine != NULL, "OpenProcess(%lu) failed with %lu\n", id, GetLastError());
        ok(TerminateProcess(pi.hProcess, 5), "TerminateProcess failed with %lu\n", GetLastError());
        WaitForSingleObject(pi.hProcess, INFINITE);
        WriteFile(in_write, "go\r\n", 4, &written, NULL);
        if (engine)
        {
            WaitForSingleObject(engine, INFINITE);
            CloseHandle(engine);
        }
        ok(!read_line(out_read, line, sizeof(line)), "PowerShell went on after powershell.exe was ended: '%s'\n", line);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(in_write);
    CloseHandle(out_read);
}

static void test_planted_engine(void)
{
    static char output[256];
    WCHAR planted[MAX_PATH], folder[MAX_PATH], self[MAX_PATH];
    DWORD exit_code = 0xdeadbeef;
    BOOL ret;

    GetModuleFileNameW(NULL, self, ARRAYSIZE(self));
    StringCchPrintfW(planted, ARRAYSIZE(planted), L"%s\\pwsh.exe", s_dir);
    ok(CopyFileW(self, planted, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    GetCurrentDirectoryW(ARRAYSIZE(folder), folder);
    ok(SetCurrentDirectoryW(s_dir), "SetCurrentDirectoryW failed with %lu\n", GetLastError());
    ret = run_powershell(L"-NoProfile -Command \"exit 3\"", NULL, &exit_code, output, sizeof(output));
    ok(ret, "powershell.exe did not run, error %lu\n", GetLastError());
    ok(!output[0], "The pwsh.exe of the current folder ran: %s\n", output);
    ok(exit_code == 1, "The exit code is %lu\n", exit_code);
    SetCurrentDirectoryW(folder);
    delete_file(L"pwsh.exe");
}

static BOOL has_32bit_engine(void)
{
    static const WCHAR app_path[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\pwsh.exe";
    HKEY key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, app_path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return TRUE;
    RegCloseKey(key);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShellCore\\InstalledVersions", 0,
                      KEY_READ | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    RegCloseKey(key);
    return TRUE;
}

static void test_other_view(void)
{
    WCHAR windows_dir[MAX_PATH], program[MAX_PATH];
    BOOL wow64 = FALSE;

    GetWindowsDirectoryW(windows_dir, ARRAYSIZE(windows_dir));
    IsWow64Process(GetCurrentProcess(), &wow64);
    if (sizeof(void *) == 8 || !wow64 || has_32bit_engine())
    {
        check_streams(L"-NoProfile -NonInteractive -Command \"[Environment]::Is64BitProcess\"", NULL, 0,
                      sizeof(void *) == 8 ? "True\r\n" : "False\r\n", STDERR_EMPTY);
    }
    else
    {
        skip("The 32-bit PowerShell 7 is not installed\n");
    }
    if (sizeof(void *) == 8)
    {
        StringCchPrintfW(program, ARRAYSIZE(program), L"%s\\SysWOW64\\WindowsPowerShell\\v1.0\\powershell.exe", windows_dir);
        if (has_32bit_engine())
            check_program(__LINE__, program, L"-NoProfile -NonInteractive -Command \"[Environment]::Is64BitProcess\"", NULL, 0, "False\r\n", STDERR_EMPTY);
        else
            skip("The 32-bit PowerShell 7 is not installed\n");
        check_program(__LINE__, program, L"-NoProfile -NonInteractive -Command \"exit 23\"", NULL, 23, "", STDERR_EMPTY);
    }
    else if (wow64)
    {
        StringCchPrintfW(program, ARRAYSIZE(program), L"%s\\Sysnative\\WindowsPowerShell\\v1.0\\powershell.exe", windows_dir);
        check_program(__LINE__, program, L"-NoProfile -NonInteractive -Command \"[Environment]::Is64BitProcess\"", NULL, 0, "True\r\n", STDERR_EMPTY);
        check_program(__LINE__, program, L"-NoProfile -NonInteractive -Command \"exit 23\"", NULL, 23, "", STDERR_EMPTY);
    }
}

static DWORD view_flags(REGSAM view)
{
    if (view == KEY_WOW64_32KEY)
        return RRF_SUBKEY_WOW6432KEY;
    if (view == KEY_WOW64_64KEY)
        return RRF_SUBKEY_WOW6464KEY;
    return 0;
}

static void check_string_value(HKEY root, PCWSTR subkey, PCWSTR name, REGSAM view, PCWSTR expected, BOOL prefix)
{
    WCHAR value[MAX_PATH];
    DWORD size = sizeof(value), type = 0;
    LONG error;

    error = RegGetValueW(root, subkey, name, RRF_RT_REG_SZ | view_flags(view), &type, value, &size);
    ok(error == ERROR_SUCCESS, "%ls\\%ls: error %ld\n", subkey, name, error);
    if (error != ERROR_SUCCESS)
        return;
    if (prefix)
        ok(!_wcsnicmp(value, expected, wcslen(expected)), "%ls\\%ls is '%ls', expected '%ls...'\n", subkey, name, value, expected);
    else
        ok(!_wcsicmp(value, expected), "%ls\\%ls is '%ls', expected '%ls'\n", subkey, name, value, expected);
}

static void check_registration(REGSAM view, PCWSTR system_dir)
{
    WCHAR expected[MAX_PATH];
    DWORD install = 0, size = sizeof(install);
    LONG error;

    StringCchPrintfW(expected, ARRAYSIZE(expected), L"%s\\WindowsPowerShell\\v1.0\\powershell.exe", system_dir);
    check_string_value(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell", L"Path", view, expected, FALSE);
    ok(GetFileAttributesW(expected) != INVALID_FILE_ATTRIBUTES, "%ls does not exist\n", expected);
    StringCchPrintfW(expected, ARRAYSIZE(expected), L"%s\\WindowsPowerShell\\v1.0", system_dir);
    check_string_value(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\3\\PowerShellEngine", L"ApplicationBase", view, expected, FALSE);
    check_string_value(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\3\\PowerShellEngine", L"PowerShellVersion", view, L"5.1.", TRUE);
    check_string_value(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\3\\PowerShellEngine", L"PSCompatibleVersion", view, L"1.0, 2.0, 3.0, 4.0, 5.0, 5.1", FALSE);
    error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShell\\3", L"Install",
                         RRF_RT_REG_DWORD | view_flags(view), NULL, &install, &size);
    ok(error == ERROR_SUCCESS, "PowerShell\\3\\Install: error %ld\n", error);
    ok(install == 1, "PowerShell\\3\\Install is %lu\n", install);
}

static void test_registration(void)
{
    WCHAR system_dir[MAX_PATH], windows_dir[MAX_PATH];
    BOOL wow64 = FALSE;

    GetWindowsDirectoryW(windows_dir, ARRAYSIZE(windows_dir));
    IsWow64Process(GetCurrentProcess(), &wow64);
    if (sizeof(void *) == 8 || wow64)
    {
        StringCchPrintfW(system_dir, ARRAYSIZE(system_dir), L"%s\\System32", windows_dir);
        check_registration(KEY_WOW64_64KEY, system_dir);
        StringCchPrintfW(system_dir, ARRAYSIZE(system_dir), L"%s\\SysWOW64", windows_dir);
        check_registration(KEY_WOW64_32KEY, system_dir);
    }
    else
    {
        StringCchPrintfW(system_dir, ARRAYSIZE(system_dir), L"%s\\System32", windows_dir);
        check_registration(0, system_dir);
    }
}

static void test_search_path(void)
{
    WCHAR value[2048], expected[MAX_PATH], found[MAX_PATH];
    DWORD size = sizeof(value);
    LONG error;

    error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"Path",
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, value, &size);
    ok(error == ERROR_SUCCESS, "Reading the system Path failed with %ld\n", error);
    if (error == ERROR_SUCCESS)
    {
        _wcsupr(value);
        ok(wcsstr(value, L"%SYSTEMROOT%\\SYSTEM32\\WINDOWSPOWERSHELL\\V1.0\\") != NULL,
           "The system Path '%ls' has no PowerShell folder\n", value);
    }

    ExpandEnvironmentStringsW(L"%SystemRoot%\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", expected, ARRAYSIZE(expected));
    ok(SearchPathW(NULL, L"powershell.exe", NULL, ARRAYSIZE(found), found, NULL) != 0,
       "powershell.exe is not on the Path, error %lu\n", GetLastError());
    ok(!_wcsicmp(found, expected), "powershell.exe found as '%ls', expected '%ls'\n", found, expected);
}

static BOOL pwsh_installed(void)
{
    static const WCHAR key[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\pwsh.exe";
    WCHAR path[MAX_PATH];
    DWORD size = sizeof(path);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, NULL, RRF_RT_REG_SZ, NULL, path, &size) == ERROR_SUCCESS)
        return TRUE;
    size = sizeof(path);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, NULL, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, NULL, path, &size) == ERROR_SUCCESS)
        return TRUE;
    return SearchPathW(NULL, L"pwsh.exe", NULL, ARRAYSIZE(path), path, NULL) != 0;
}

static BOOL engine_runs(void)
{
    static char output[256];
    DWORD exit_code = 0xdeadbeef;

    return run_powershell(L"-NoProfile -NonInteractive -Command \"exit 3\"", NULL, &exit_code, output, sizeof(output)) &&
           exit_code == 3;
}

START_TEST(launcher)
{
    WCHAR system_dir[MAX_PATH];
    DWORD length, index;

    GetSystemDirectoryW(system_dir, ARRAYSIZE(system_dir));
    StringCchPrintfW(s_powershell, ARRAYSIZE(s_powershell), L"%s\\WindowsPowerShell\\v1.0\\powershell.exe", system_dir);
    length = GetTempPathW(ARRAYSIZE(s_dir), s_dir);
    if (length == 0 || length >= ARRAYSIZE(s_dir))
    {
        ok(FALSE, "GetTempPathW returned %lu, error %lu\n", length, GetLastError());
        return;
    }
    for (index = 0; index < 100; index++)
    {
        StringCchPrintfW(s_dir + length, ARRAYSIZE(s_dir) - length, L"powershell_apitest_%lu_%lu", GetCurrentProcessId(), index);
        if (CreateDirectoryW(s_dir, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            ok(FALSE, "CreateDirectoryW(%ls) failed with %lu\n", s_dir, GetLastError());
            return;
        }
    }
    if (index == 100)
    {
        ok(FALSE, "No free test folder under the temp path\n");
        return;
    }

    test_registration();
    test_search_path();
    ok(GetFileAttributesW(s_powershell) != INVALID_FILE_ATTRIBUTES, "%ls does not exist\n", s_powershell);
    if (GetFileAttributesW(s_powershell) == INVALID_FILE_ATTRIBUTES)
    {
        RemoveDirectoryW(s_dir);
        return;
    }
    if (!engine_runs() && !pwsh_installed())
    {
        test_planted_engine();
        skip("PowerShell 7 is not installed\n");
    }
    else
    {
        static void (*const tests[])(void) =
        {
            test_command_line, test_streams, test_native_commands, test_arguments,
            test_script_files, test_short_switches, test_file_names, test_execution_policy, test_machine_policy, test_settings_file, test_other_view, test_terminated
        };

        for (index = 0; index < ARRAYSIZE(tests) && !s_reader_stuck; index++)
            tests[index]();
        ok(!s_reader_stuck, "A child kept its output open; the remaining cases did not run\n");
    }

    ok(RemoveDirectoryW(s_dir), "RemoveDirectoryW(%ls) failed with %lu\n", s_dir, GetLastError());
}
