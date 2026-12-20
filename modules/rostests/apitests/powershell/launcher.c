/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Windows PowerShell command line, exit codes and registration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

static WCHAR s_dir[MAX_PATH];
static WCHAR s_powershell[MAX_PATH];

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

static BOOL run_powershell(PCWSTR arguments, PCSTR input, DWORD *exit_code, char *output, DWORD size)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    HANDLE read_pipe, write_pipe, in, err;
    WCHAR command_line[1024], path[MAX_PATH];
    char buffer[512];
    DWORD got, total = 0;
    BOOL ret;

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
    err = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0))
        return FALSE;
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = write_pipe;
    si.hStdError = err;
    StringCchPrintfW(command_line, ARRAYSIZE(command_line), L"\"%s\" %s", s_powershell, arguments);
    ret = CreateProcessW(s_powershell, command_line, NULL, NULL, TRUE, 0, NULL, s_dir, &si, &pi);
    CloseHandle(write_pipe);
    CloseHandle(in);
    CloseHandle(err);
    if (!ret)
    {
        CloseHandle(read_pipe);
        return FALSE;
    }

    while (ReadFile(read_pipe, buffer, sizeof(buffer), &got, NULL) && got)
    {
        if (total + got >= size)
            got = size - 1 - total;
        memcpy(output + total, buffer, got);
        total += got;
    }
    output[total] = 0;
    CloseHandle(read_pipe);

    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (input)
        delete_file(L"input.txt");
    return TRUE;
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

    GetSystemDirectoryW(system_dir, ARRAYSIZE(system_dir));
    StringCchPrintfW(s_powershell, ARRAYSIZE(s_powershell), L"%s\\WindowsPowerShell\\v1.0\\powershell.exe", system_dir);
    GetTempPathW(ARRAYSIZE(s_dir), s_dir);
    StringCchCatW(s_dir, ARRAYSIZE(s_dir), L"powershell_apitest");
    CreateDirectoryW(s_dir, NULL);

    test_registration();
    ok(GetFileAttributesW(s_powershell) != INVALID_FILE_ATTRIBUTES, "%ls does not exist\n", s_powershell);
    if (GetFileAttributesW(s_powershell) == INVALID_FILE_ATTRIBUTES)
    {
        RemoveDirectoryW(s_dir);
        return;
    }
    if (!engine_runs() && !pwsh_installed())
        skip("PowerShell 7 is not installed\n");
    else
        test_command_line();

    RemoveDirectoryW(s_dir);
}
