/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test cmd.exe batch scripts: echo-on display, %*, syntax errors, IF redirections, FOR /F code pages, start arguments and NUL bytes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>

static char s_dir[MAX_PATH];

static void write_file(const char *name, const char *content)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD written;

    StringCbPrintfA(path, sizeof(path), "%s\\%s", s_dir, name);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", path, GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, content, lstrlenA(content), &written, NULL);
    CloseHandle(file);
}

static void write_bytes(const char *name, const char *content, DWORD size)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD written;

    StringCbPrintfA(path, sizeof(path), "%s\\%s", s_dir, name);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", path, GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, content, size, &written, NULL);
    CloseHandle(file);
}

static void delete_file(const char *name)
{
    char path[MAX_PATH];

    StringCbPrintfA(path, sizeof(path), "%s\\%s", s_dir, name);
    DeleteFileA(path);
}

static void check_file(int line, const char *name, const char *expected)
{
    char path[MAX_PATH], buffer[256];
    HANDLE file;
    DWORD got = 0;

    StringCbPrintfA(path, sizeof(path), "%s\\%s", s_dir, name);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, line)(file != INVALID_HANDLE_VALUE, "%s not created, error %lu\n", name, GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    ReadFile(file, buffer, sizeof(buffer) - 1, &got, NULL);
    buffer[got] = 0;
    CloseHandle(file);
    DeleteFileA(path);
    ok_(__FILE__, line)(!strcmp(buffer, expected), "%s holds '%s', expected '%s'\n", name, buffer, expected);
}

static BOOL run_cmd(const char *cmdline, const char *input, DWORD *exit_code, char *output, DWORD size)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    HANDLE read_pipe, write_pipe, in, err;
    char buffer[512], path[MAX_PATH];
    DWORD got, total = 0;
    BOOL ret;

    if (input)
    {
        write_file("input.txt", input);
        StringCbPrintfA(path, sizeof(path), "%s\\input.txt", s_dir);
        in = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, NULL);
    }
    else
        in = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    err = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0))
        return FALSE;
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = write_pipe;
    si.hStdError = err;
    lstrcpynA(buffer, cmdline, sizeof(buffer));
    ret = CreateProcessA(NULL, buffer, NULL, NULL, TRUE, 0, NULL, s_dir, &si, &pi);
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

    ok(WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0, "%s did not exit\n", cmdline);
    GetExitCodeProcess(pi.hProcess, exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (input)
        delete_file("input.txt");
    return TRUE;
}

static void check_cmd(int line, const char *cmdline, const char *input, DWORD expected_code,
                      const char *expected_output, BOOL exact)
{
    static char output[4096];
    DWORD exit_code = 0xdeadbeef;

    if (!run_cmd(cmdline, input, &exit_code, output, sizeof(output)))
    {
        ok_(__FILE__, line)(FALSE, "Running %s failed with %lu\n", cmdline, GetLastError());
        return;
    }
    ok_(__FILE__, line)(exit_code == expected_code, "%s: exit code %lu, expected %lu\n",
                        cmdline, exit_code, expected_code);
    if (exact)
        ok_(__FILE__, line)(!strcmp(output, expected_output), "%s: output '%s', expected '%s'\n",
                            cmdline, output, expected_output);
    else
        ok_(__FILE__, line)(strstr(output, expected_output) != NULL, "%s: output '%s' lacks '%s'\n",
                            cmdline, output, expected_output);
}

static void test_echo_on_display(void)
{
    write_file("echoon.cmd",
        "@prompt X$G\r\n"
        "@echo on\r\n"
        "echo a & echo b\r\n"
        "echo c | sort\r\n"
        "dir nonexist >nul 2>&1\r\n"
        "if 1==1 (echo d) else (echo e)\r\n"
        "if 1==1 (echo f)\r\n"
        "(echo g) > nul\r\n"
        "iF /I nOt 1==2 echo h\r\n"
        "echo i 2>nul >nul\r\n"
        "echo j || echo k\r\n"
        "for %%a in (1) do (echo %%a)\r\n"
        "@echo off\r\n");
    check_cmd(__LINE__, "cmd /c echoon.cmd", NULL, 0,
        "\r\n"
        "X>echo a   & echo b \r\n"
        "a \r\n"
        "b\r\n"
        "\r\n"
        "X>echo c   | sort\r\n"
        "c \r\n"
        "\r\n"
        "X>dir nonexist  1>nul 2>&1 \r\n"
        "\r\n"
        "X>if 1 == 1 (echo d )  else (echo e ) \r\n"
        "d\r\n"
        "\r\n"
        "X>if 1 == 1 (echo f ) \r\n"
        "f\r\n"
        "\r\n"
        "X>(echo g ) 1>nul \r\n"
        "\r\n"
        "X>iF /I nOt 1 == 2 echo h \r\n"
        "h\r\n"
        "\r\n"
        "X>echo i  2>nul 1>nul \r\n"
        "\r\n"
        "X>echo j   || echo k \r\n"
        "j \r\n"
        "\r\n"
        "X>for %a in (1) do (echo %a ) \r\n"
        "\r\n"
        "X>(echo 1 ) \r\n"
        "1\r\n", TRUE);
    delete_file("echoon.cmd");
}

static void test_echo_on_redirections_and_keywords(void)
{
    write_file("echoon2.cmd",
        "@prompt X$G\r\n"
        "@echo on\r\n"
        "echo a >x1.txt b\r\n"
        "echo a >x2.txt   b\r\n"
        "echo a 2>nul b\r\n"
        "echo a>x3.txt& rem\r\n"
        "echo a >x4.txt \r\n"
        "If Exist echoon2.cmd echo e1\r\n"
        "iF DeFiNeD PROMPT echo e2\r\n"
        "IF ErrorLevel 0 echo e3\r\n"
        "if a equ a echo e4\r\n"
        "if 1 Lss 2 echo e5\r\n"
        "if a==a (echo e6) ELSE (echo e7)\r\n"
        "@setlocal enabledelayedexpansion\r\n"
        "@set x=1\r\n"
        "echo !x!\r\n"
        "(echo !x!)\r\n"
        "for %%a in (1) do @echo %%a\r\n"
        "for %%a in (1) do (echo %%a & echo b)\r\n"
        "sort < nul\r\n"
        "sort <nul >nul\r\n"
        "@echo off\r\n");
    check_cmd(__LINE__, "cmd /c echoon2.cmd", NULL, 0,
        "\r\n"
        "X>echo a  b 1>x1.txt \r\n"
        "\r\n"
        "X>echo a    b 1>x2.txt \r\n"
        "\r\n"
        "X>echo a  b 2>nul \r\n"
        "a  b\r\n"
        "\r\n"
        "X>echo a 1>x3.txt  & rem\r\n"
        "\r\n"
        "X>echo a   1>x4.txt \r\n"
        "\r\n"
        "X>If Exist echoon2.cmd echo e1 \r\n"
        "e1\r\n"
        "\r\n"
        "X>iF DeFiNeD PROMPT echo e2 \r\n"
        "e2\r\n"
        "\r\n"
        "X>IF ErrorLevel 0 echo e3 \r\n"
        "e3\r\n"
        "\r\n"
        "X>if a EQU a echo e4 \r\n"
        "e4\r\n"
        "\r\n"
        "X>if 1 LSS 2 echo e5 \r\n"
        "e5\r\n"
        "\r\n"
        "X>if a == a (echo e6 )  ELSE (echo e7 ) \r\n"
        "e6\r\n"
        "\r\n"
        "X>echo !x! \r\n"
        "1\r\n"
        "\r\n"
        "X>(echo !x! ) \r\n"
        "1\r\n"
        "\r\n"
        "X>for %a in (1) do @echo %a \r\n"
        "1\r\n"
        "\r\n"
        "X>for %a in (1) do (echo %a   & echo b ) \r\n"
        "\r\n"
        "X>(echo 1   & echo b ) \r\n"
        "1 \r\n"
        "b\r\n"
        "\r\n"
        "X>sort  0<nul \r\n"
        "\r\n"
        "X>sort  0<nul 1>nul \r\n", TRUE);
    check_file(__LINE__, "x1.txt", "a  b\r\n");
    check_file(__LINE__, "x2.txt", "a    b\r\n");
    check_file(__LINE__, "x3.txt", "a\r\n");
    check_file(__LINE__, "x4.txt", "a  \r\n");
    delete_file("echoon2.cmd");
}

static void test_echo_on_noecho_chains(void)
{
    write_file("echoon3.cmd",
        "@prompt X$G\r\n"
        "@echo on\r\n"
        "for %%i in (zz_absent.exe) do @echo | set /p x=%%~$PATH:i\r\n"
        "for %%i in (1) do @echo A && echo B\r\n"
        "for %%i in (1) do @echo C | find \"C\"\r\n"
        "for %%i in (1) do @(echo H) || echo I\r\n"
        "@echo F & echo G\r\n"
        "@echo off\r\n");
    check_cmd(__LINE__, "cmd /c echoon3.cmd", NULL, 0,
        "\r\n"
        "X>for %i in (zz_absent.exe) do @echo   | set /p x=%~$PATH:i \r\n"
        "\r\n"
        "X>for %i in (1) do @echo A   && echo B \r\n"
        "A \r\n"
        "B\r\n"
        "\r\n"
        "X>for %i in (1) do @echo C   | find \"C\" \r\n"
        "C \r\n"
        "\r\n"
        "X>for %i in (1) do @(echo H )  || echo I \r\n"
        "H\r\n"
        "F \r\n"
        "G\r\n", TRUE);
    delete_file("echoon3.cmd");
}

static void test_set_filter_redirections(void)
{
    /* Whitespace left in the command tail before a redirection is not part
       of the variable name prefix filter: 'set WENVF 2>nul' must still find
       WENVF. echo, in contrast, keeps that whitespace verbatim. */
    write_file("setfilter.cmd",
        "@echo off\r\n"
        "set WENVF=visible\r\n"
        "set WENVF 2>nul\r\n"
        "set WENVF \r\n"
        "set WENVF 1>sfltr1.out\r\n"
        "set WENVF >sfltr2.out\r\n"
        "set WENVF 2>nul 1>sfltr3.out\r\n"
        "echo echokeep 2>nul\r\n");
    check_cmd(__LINE__, "cmd /c setfilter.cmd", NULL, 0,
        "WENVF=visible\r\n"
        "WENVF=visible\r\n"
        "echokeep \r\n", TRUE);
    check_file(__LINE__, "sfltr1.out", "WENVF=visible\r\n");
    check_file(__LINE__, "sfltr2.out", "WENVF=visible\r\n");
    check_file(__LINE__, "sfltr3.out", "WENVF=visible\r\n");
    delete_file("setfilter.cmd");
}

static void test_digit_redirections(void)
{
    write_file("digitredir.cmd",
        "@echo off\r\n"
        "echo X0=0>>d0.out\r\n"
        "echo X1=1>>d1.out\r\n"
        "echo X2=2>>d2.out\r\n"
        "echo X7=7>>d7.out\r\n"
        "echo X17=17>>d17.out\r\n"
        "echo XS0=0 >>ds0.out\r\n"
        "echo T0=0>t0.out\r\n"
        "echo T1=1>t1.out\r\n"
        "echo T2=2>t2.out\r\n"
        "echo C0,0>>c0.out\r\n"
        "echo S0;0>>s0.out\r\n"
        "echo ED0^=0>>ed0.out\r\n"
        "echo DC0=^^0>>dc0.out\r\n"
        "echo EQ^\"0>>eq0.out\r\n"
        "echo P(0>>p0.out\r\n"
        "echo RP)0>>rp0.out\r\n"
        "echo A1=foo1>>a1.out\r\n"
        "echo E0=^0>>e0.out\r\n");
    check_cmd(__LINE__, "cmd /c digitredir.cmd", NULL, 0,
        "X0=\r\n"
        "X2=\r\n"
        "X7=\r\n"
        "T0=\r\n"
        "T2=\r\n"
        "C0,\r\n"
        "S0;\r\n"
        "ED0=\r\n"
        "EQ\"\r\n"
        "P(\r\n"
        "RP)\r\n", TRUE);
    check_file(__LINE__, "d0.out", "");
    check_file(__LINE__, "d1.out", "X1=\r\n");
    check_file(__LINE__, "d2.out", "");
    check_file(__LINE__, "d7.out", "");
    check_file(__LINE__, "d17.out", "X17=17\r\n");
    check_file(__LINE__, "ds0.out", "XS0=0 \r\n");
    check_file(__LINE__, "t0.out", "");
    check_file(__LINE__, "t1.out", "T1=\r\n");
    check_file(__LINE__, "t2.out", "");
    check_file(__LINE__, "c0.out", "");
    check_file(__LINE__, "s0.out", "");
    check_file(__LINE__, "ed0.out", "");
    check_file(__LINE__, "dc0.out", "DC0=^0\r\n");
    check_file(__LINE__, "eq0.out", "");
    check_file(__LINE__, "p0.out", "");
    check_file(__LINE__, "rp0.out", "");
    check_file(__LINE__, "a1.out", "A1=foo1\r\n");
    check_file(__LINE__, "e0.out", "E0=0\r\n");
    delete_file("digitredir.cmd");
}

static void test_numeric_for_modifiers(void)
{
    write_file("numeric.cmd",
        "@echo off\r\n"
        "for %%0 in (item.txt) do echo [%~nx0][%%~nx0]\r\n"
        "for %%1 in (item.txt) do echo [%~nx1][%%~nx1]\r\n"
        "for %%9 in (item.txt) do echo [%~nx9][%%~nx9]\r\n"
        "shift /1\r\n"
        "for %%0 in (item.txt) do echo [%~nx0][%%~nx0]\r\n"
        "for %%1 in (item.txt) do echo [%~nx1][%%~nx1]\r\n"
        "for %%9 in (item.txt) do echo [%~nx9][%%~nx9]\r\n");
    check_cmd(__LINE__, "cmd /d /a /e:on /c numeric.cmd one.txt two.txt 3 4 5 6 7 8 nine.txt ten.txt",
              NULL, 0,
              "[numeric.cmd][item.txt]\r\n"
              "[one.txt][item.txt]\r\n"
              "[nine.txt][item.txt]\r\n"
              "[numeric.cmd][item.txt]\r\n"
              "[two.txt][item.txt]\r\n"
              "[ten.txt][item.txt]\r\n", TRUE);
    delete_file("numeric.cmd");
}

static void test_all_arguments(void)
{
    write_file("bar.bat", "@echo [%*]\r\n");
    write_file("args.cmd",
        "@echo off\r\n"
        "call bar.bat cp1 & rem\r\n"
        "call bar.bat cp2\r\n"
        "call %%undefvar%% bar.bat cp3 %%undefvar%%\r\n"
        "call bar.bat  cp4  x  & rem\r\n"
        "call bar.bat cp5\t& rem\r\n"
        "set foobar=echo\r\n"
        "call %%%foobar%%% bar.bat cp6 %%%foobar%%%\r\n");
    check_cmd(__LINE__, "cmd /c args.cmd", NULL, 0,
        "[cp1]\r\n"
        "[cp2]\r\n"
        "[cp3]\r\n"
        "[cp4  x]\r\n"
        "[cp5]\r\n"
        "[cp6]\r\n", TRUE);
    delete_file("args.cmd");
    delete_file("bar.bat");
}

static void test_syntax_errors(void)
{
    write_file("sub.cmd",
        "@echo off\r\n"
        "echo before\r\n"
        "echo>\r\n"
        "echo after %errorlevel%\r\n");
    write_file("main2.cmd",
        "@echo off\r\n"
        "call sub.cmd\r\n"
        "echo back %errorlevel%\r\n");
    write_file("andand.cmd",
        "@echo off\r\n"
        "echo before\r\n"
        "echo a &&\r\n"
        "echo after\r\n");
    check_cmd(__LINE__, "cmd /c sub.cmd", NULL, 255, "before\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c main2.cmd", NULL, 255, "before\r\n", TRUE);
    check_cmd(__LINE__, "cmd /q /c \"echo>\"", NULL, 1, "", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"echo>\"", "echo alive %errorlevel%\r\n", 1, "", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"echo a|\"", "echo alive %errorlevel%\r\n", 1, "", TRUE);
    check_cmd(__LINE__, "cmd /c andand.cmd", NULL, 255, "before\r\n", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"echo a &&\"", "echo alive %errorlevel%\r\n", 1, "", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"echo a ||\"", "echo alive %errorlevel%\r\n", 1, "", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"(echo a\"", "echo alive %errorlevel%\r\n", 1, "", TRUE);
    check_cmd(__LINE__, "cmd /q /k \"echo a &\"", "echo alive %errorlevel%\r\n", 0, "alive 0\r\n", FALSE);
    check_cmd(__LINE__, "cmd /q /k \"echo a & (dir nonexist >nul)\"", "echo alive %errorlevel%\r\n", 0,
              "alive 1\r\n", FALSE);
    check_cmd(__LINE__, "cmd /q", "echo>\r\necho still alive %errorlevel%\r\n", 0, "still alive 0\r\n", FALSE);
    delete_file("andand.cmd");
    delete_file("main2.cmd");
    delete_file("sub.cmd");
}

static void test_choice_options(void)
{
    check_cmd(__LINE__, "cmd /d /c choice /c XY /n /t 0 /d Y", NULL, 2, "Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /cs /c XY /t 0 /d Y", NULL, 2, "[X,Y]?Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /z /t 0 /d Y", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c YX /C:XY /t 0 /d Y", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /m Q /M:R /t 0 /d Y", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /d X /D:Y /t 0", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /t 0 /T:0 /d Y", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /n /N /t 0 /d Y", NULL, 255, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /c XY /cs /CS /t 0 /d Y", NULL, 255, "", TRUE);
}

static void test_exit_codes(void)
{
    write_file("bat1.cmd", "@echo off\r\ndir nonexist >nul 2>&1\r\necho x\r\n");
    write_file("bat2.cmd", "@echo off\r\ndir nonexist >nul 2>&1\r\nrem x\r\n");
    write_file("bat4.cmd", "@echo off\r\ndir nonexist >nul 2>&1\r\n");
    write_file("bat5.cmd", "@echo off\r\ndir nonexist >nul 2>&1\r\necho x\r\necho eof %errorlevel%\r\n");
    write_file("bat6.cmd", "@echo off\r\ncall bat1.cmd\r\necho back %errorlevel%\r\n");
    write_file("bat7.cmd", "@echo off\r\ndir nonexist >nul 2>&1\r\nset y=1\r\n");
    check_cmd(__LINE__, "cmd /c \"dir nonexist >nul 2>&1 & echo x\"", NULL, 0, "x\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c \"dir nonexist >nul 2>&1 & rem\"", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /c \"dir nonexist >nul 2>&1 & set x=1\"", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /c bat1.cmd", NULL, 0, "x\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c bat2.cmd", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /c bat4.cmd", NULL, 1, "", TRUE);
    check_cmd(__LINE__, "cmd /c bat5.cmd", NULL, 0, "x\r\neof 1\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c bat7.cmd", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /c \"call bat1.cmd\"", NULL, 1, "x\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c \"bat1.cmd & echo y\"", NULL, 0, "x\r\ny\r\n", TRUE);
    check_cmd(__LINE__, "cmd /c bat6.cmd", NULL, 0, "x\r\nback 1\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c cmd /d /c exit 258", NULL, 258, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c cmd /d /c exit 259", NULL, 259, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c cmd /d /c exit 260", NULL, 260, "", TRUE);
    check_cmd(__LINE__, "cmd /d /c start /b /wait cmd /d /c exit 259 & if errorlevel 259 if not errorlevel 260 echo 259", NULL, 0, "259\r\n", TRUE);
    delete_file("bat7.cmd");
    delete_file("bat6.cmd");
    delete_file("bat5.cmd");
    delete_file("bat4.cmd");
    delete_file("bat2.cmd");
    delete_file("bat1.cmd");
}

static void test_if_redirections(void)
{
    write_file("ifredir.cmd",
        "@echo off\r\n"
        "if not exist nothere echo a>ifa.txt 2>&1\r\n"
        "if not exist nothere (\r\n"
        "    echo y\r\n"
        "    echo b>ifb.txt 2>&1\r\n"
        ")\r\n"
        "echo after\r\n");
    check_cmd(__LINE__, "cmd /c ifredir.cmd", NULL, 0, "y\r\nafter\r\n", TRUE);
    check_file(__LINE__, "ifa.txt", "a\r\n");
    check_file(__LINE__, "ifb.txt", "b\r\n");
    delete_file("ifredir.cmd");
}

static void test_redirection_before_block(void)
{
    write_file("preredir.cmd",
        "@echo off\r\n"
        ">pre.txt (\r\n"
        "    echo a\r\n"
        "    echo b\r\n"
        ")\r\n"
        "echo after\r\n");
    check_cmd(__LINE__, "cmd /c preredir.cmd", NULL, 0, "after\r\n", TRUE);
    check_file(__LINE__, "pre.txt", "a\r\nb\r\n");
    check_cmd(__LINE__, "cmd /c \">pre2.txt (echo a& echo b)\"", NULL, 0, "", TRUE);
    check_file(__LINE__, "pre2.txt", "a\r\nb\r\n");
    write_file("preredir.cmd",
        "> pre3.txt (\r\n"
        "echo a\r\n"
        "echo b\r\n"
        ")\r\n");
    check_cmd(__LINE__, "cmd /c preredir.cmd", NULL, 0, "", FALSE);
    check_file(__LINE__, "pre3.txt", "a\r\nb\r\n");
    delete_file("preredir.cmd");
}

/* FOR /F reads a file in the console code page that chcp sets (Windows 11: found under 65001, not under 437) */
static void test_for_f_code_page(void)
{
    UINT input_cp = GetConsoleCP(), output_cp = GetConsoleOutputCP();
    WCHAR path[MAX_PATH];
    HANDLE file;

    StringCbPrintfW(path, sizeof(path), L"%hs\\caf\x00e9.txt", s_dir);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Creating the accented file failed with %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(file);

    write_file("names.txt", "caf\xc3\xa9.txt\r\n");
    write_file("forf.cmd",
        "@echo off\r\n"
        "chcp 65001 >nul\r\n"
        "for /f \"usebackq delims=\" %%a in (\"names.txt\") do if exist \"%%a\" (echo UTF8_FOUND) else (echo UTF8_MISSING)\r\n"
        "chcp 437 >nul\r\n"
        "for /f \"usebackq delims=\" %%a in (\"names.txt\") do if exist \"%%a\" (echo OEM_FOUND) else (echo OEM_MISSING)\r\n");
    check_cmd(__LINE__, "cmd /c forf.cmd", NULL, 0, "UTF8_FOUND\r\nOEM_MISSING\r\n", TRUE);

    SetConsoleCP(input_cp);
    SetConsoleOutputCP(output_cp);
    delete_file("forf.cmd");
    delete_file("names.txt");
    DeleteFileW(path);
}

static void test_external_help(void)
{
    static const struct
    {
        const char *usage, *help;
    } cases[] =
    {
        { "cmd /d /c xcopy /?", "cmd /d /c help xcopy" },
        { "cmd /d /c attrib /?", "cmd /d /c help AtTrIb" },
        { "cmd /d /c label /?", "cmd /d /c help label" },
    };
    static char usage[16384], help[16384];
    unsigned int i;
    BOOL ret;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        DWORD code = 0xdeadbeef;

        ret = run_cmd(cases[i].usage, NULL, &code, usage, sizeof(usage));
        ok(ret, "%s failed with %lu\n", cases[i].usage, GetLastError());
        if (!ret) continue;
        ok(code == 0, "%s returned %lu\n", cases[i].usage, code);
        ok(usage[0] && strlen(usage) < sizeof(usage) - 1, "%s missing or truncated output\n", cases[i].usage);

        ret = run_cmd(cases[i].help, NULL, &code, help, sizeof(help));
        ok(ret, "%s failed with %lu\n", cases[i].help, GetLastError());
        if (!ret) continue;
        ok(code == 1, "%s returned %lu\n", cases[i].help, code);
        ok(!strcmp(usage, help), "%s output differs from %s\n", cases[i].help, cases[i].usage);
    }
}

static void test_external_label(void)
{
    static char usage[16384], program[16384];
    DWORD code = 0xdeadbeef, program_code = 0xbeefdead;

    ok(run_cmd("cmd /d /c label /?", NULL, &code, usage, sizeof(usage)), "label failed with %lu\n", GetLastError());
    ok(run_cmd("label.exe /?", NULL, &program_code, program, sizeof(program)), "label.exe failed with %lu\n",
       GetLastError());
    ok(code == program_code, "label returned %lu, label.exe %lu\n", code, program_code);
    ok(usage[0] && !strcmp(usage, program), "label does not run label.exe\n");
    check_cmd(__LINE__, "cmd /d /c \"set PATH=& label /?\"", NULL, 1, "", TRUE);
}

/* DIR takes a path that starts with two backslashes as it is, not as a path on the current drive */
static void test_dir_double_backslash(void)
{
    char cmdline[2 * MAX_PATH];

    write_file("unc.txt", "x");
    StringCbPrintfA(cmdline, sizeof(cmdline), "cmd /c \"dir /b \\\\?\\%s\\unc.txt\"", s_dir);
    check_cmd(__LINE__, cmdline, NULL, 0, "unc.txt\r\n", TRUE);
    delete_file("unc.txt");
}

/* Without /O, DIR lists in enumeration order and prints each link's own print name, not the tail of a longer one */
static void test_dir_symlink_target(void)
{
    char target[MAX_PATH], link[MAX_PATH], cmdline[2 * MAX_PATH], output[4096], expected[MAX_PATH + 16];
    const char *first, *second;
    DWORD exit_code = 0;
    BOOL result;

    write_file("t.txt", "x");
    StringCbPrintfA(target, sizeof(target), "%s\\a_much_longer_symlink_target_name.txt", s_dir);
    StringCbPrintfA(link, sizeof(link), "%s\\a.lnk", s_dir);
    result = CreateSymbolicLinkA(link, target, 0);
    if (!result && GetLastError() == ERROR_PRIVILEGE_NOT_HELD)
    {
        skip("the token cannot create symbolic links\n");
        delete_file("t.txt");
        return;
    }
    ok(result, "CreateSymbolicLinkA(a.lnk) failed with %lu\n", GetLastError());
    StringCbPrintfA(link, sizeof(link), "%s\\b.lnk", s_dir);
    StringCbPrintfA(target, sizeof(target), "%s\\t.txt", s_dir);
    ok(CreateSymbolicLinkA(link, target, 0), "CreateSymbolicLinkA(b.lnk) failed with %lu\n", GetLastError());
    StringCbPrintfA(expected, sizeof(expected), "b.lnk [%s]\r\n", target);

    StringCbPrintfA(cmdline, sizeof(cmdline), "cmd /c \"dir %s\\*.lnk\"", s_dir);
    ok(run_cmd(cmdline, NULL, &exit_code, output, sizeof(output)), "cannot run %s\n", cmdline);
    ok(exit_code == 0, "dir exited with %lu\n", exit_code);
    first = strstr(output, "a.lnk [");
    second = strstr(output, "b.lnk [");
    ok(first != NULL, "no target printed for a.lnk:\n%s\n", output);
    ok(second != NULL && first < second, "a.lnk is not listed before b.lnk:\n%s\n", output);
    ok(strstr(output, expected) != NULL, "wrong target printed for b.lnk:\n%s\n", output);

    delete_file("a.lnk");
    delete_file("b.lnk");
    delete_file("t.txt");
}

static void write_own_command_line(void)
{
    char line[1024];
    int length;
    HANDLE file;
    DWORD written;

    length = WideCharToMultiByte(CP_ACP, 0, GetCommandLineW(), -1, line, sizeof(line), NULL, NULL);
    if (length <= 0)
        return;
    file = CreateFileA("cmdline.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, line, length - 1, &written, NULL);
    CloseHandle(file);
}

static void test_start_passes_arguments_verbatim(void)
{
    static const char arguments[] = "/S /v\"/qn REBOOT=R\"";
    char self[MAX_PATH], script[2 * MAX_PATH], path[MAX_PATH], line[1024];
    const char *tail;
    HANDLE file;
    DWORD got = 0;

    GetModuleFileNameA(NULL, self, sizeof(self));
    StringCbPrintfA(script, sizeof(script), "@echo off\r\nstart \"\" /wait \"%s\" script cmdline %s\r\n", self, arguments);
    write_file("startargs.cmd", script);
    check_cmd(__LINE__, "cmd /c startargs.cmd", NULL, 0, "", TRUE);
    delete_file("startargs.cmd");

    StringCbPrintfA(path, sizeof(path), "%s\\cmdline.txt", s_dir);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "The program started by start did not run, error %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    ReadFile(file, line, sizeof(line) - 1, &got, NULL);
    line[got] = 0;
    CloseHandle(file);
    DeleteFileA(path);

    tail = strstr(line, " script cmdline ");
    ok(tail != NULL, "Unexpected command line '%s'\n", line);
    if (tail)
        ok(!strcmp(tail + strlen(" script cmdline "), arguments), "start passed '%s', expected '%s'\n",
           tail + strlen(" script cmdline "), arguments);
}

static BOOL run_cmd_bounded(const char *cmdline, DWORD *exit_code, char *output, DWORD size)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    char buffer[512], path[MAX_PATH];
    HANDLE in, out;
    DWORD got = 0;
    BOOL ret, exited;

    StringCbPrintfA(path, sizeof(path), "%s\\bounded.txt", s_dir);
    in = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    out = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = out;
    lstrcpynA(buffer, cmdline, sizeof(buffer));
    ret = CreateProcessA(NULL, buffer, NULL, NULL, TRUE, 0, NULL, s_dir, &si, &pi);
    CloseHandle(in);
    CloseHandle(out);
    if (!ret)
        return FALSE;

    exited = (WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0);
    if (!exited)
    {
        TerminateProcess(pi.hProcess, 0xdead);
        WaitForSingleObject(pi.hProcess, INFINITE);
    }
    GetExitCodeProcess(pi.hProcess, exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    out = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (out != INVALID_HANDLE_VALUE)
    {
        ReadFile(out, output, size - 1, &got, NULL);
        CloseHandle(out);
    }
    output[got] = 0;
    DeleteFileA(path);
    return exited;
}

static void check_nul_batch(int line, const char *data, DWORD size, DWORD expected_code, const char *expected)
{
    static char output[4096];
    DWORD exit_code = 0xdeadbeef;
    BOOL exited;

    write_bytes("nulbyte.cmd", data, size);
    exited = run_cmd_bounded("cmd /c nulbyte.cmd", &exit_code, output, sizeof(output));
    ok_(__FILE__, line)(exited, "cmd did not finish the batch\n");
    ok_(__FILE__, line)(exit_code == expected_code, "exit code %lu, expected %lu\n", exit_code, expected_code);
    if (expected)
        ok_(__FILE__, line)(!strcmp(output, expected), "output '%s', expected '%s'\n", output, expected);
    delete_file("nulbyte.cmd");
}

#define NUL_BATCH(data, expected) check_nul_batch(__LINE__, data, sizeof(data) - 1, 0, expected)

static void test_nul_bytes(void)
{
    static const char goto_nul[] = "@echo off\r\ngoto end\r\n\0x\r\n:end\r\necho F\r\n";
    static const char input[] = "x\0y\r\n";
    static char output[4096];
    DWORD exit_code = 0xdeadbeef;
    BOOL exited;

    NUL_BATCH("@echo off\r\necho A\0B\r\necho C\r\necho D\r\n", "Aecho C\r\nD\r\n");
    NUL_BATCH("@echo off\r\necho A\0B\rX\necho C\r\necho D\r\n", "Aecho D\r\n");
    NUL_BATCH("@echo off\r\necho A\0B\r\n\r\necho C\r\necho D\r\n", "A\r\nC\r\nD\r\n");
    NUL_BATCH("@echo off\r\necho A\0B\0C\r\necho D\r\necho E\r\n", "Aecho D\r\nE\r\n");
    NUL_BATCH("@echo off\r\necho 1\r\n \0x\r\necho E\r\necho F\r\n", "1\r\nE\r\nF\r\n");
    NUL_BATCH("@echo off\r\necho 1\r\n\0echo D\r\necho E\r\n", "1\r\n");
    NUL_BATCH("@echo off\r\necho A\0B\r\n\0x\r\necho C\r\necho D\r\n", "A\r\n");
    NUL_BATCH("@echo off\r\necho A\0B\necho C\necho D\n", "A\r\n");
    NUL_BATCH("@echo off\r\necho A\r\necho B\0", "A\r\nB\r\n");
    NUL_BATCH("@echo off\r\ngoto end\r\necho X\0Y\r\n:end\r\necho F\r\n", "F\r\n");
    check_nul_batch(__LINE__, goto_nul, sizeof(goto_nul) - 1, 1, NULL);

    write_bytes("nulbyte.txt", input, sizeof(input) - 1);
    exited = run_cmd_bounded("cmd /v:on /c \"set /p X=<nulbyte.txt& echo [!X!]\"", &exit_code, output, sizeof(output));
    ok(exited, "set /p did not finish\n");
    ok(!strcmp(output, "[x]\r\n"), "set /p output '%s'\n", output);
    delete_file("nulbyte.txt");
}

static void test_choice_prompt(void)
{
    check_cmd(__LINE__, "cmd /d /c choice /cs /n /m:Q /c XY /t 0 /d Y", NULL, 2, "Q Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /n /m \"Q \" /c XY /t 0 /d Y", NULL, 2, "Q Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /m \"Q  \" /c XY /t 0 /d Y", NULL, 2, "Q [X,Y]?Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /n /m \" \tA  B\t \" /c XY /t 0 /d Y", NULL, 2, "A  B Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /n /m \"   \" /c XY /t 0 /d Y", NULL, 2, " Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /n /m: /c XY /t 0 /d Y", NULL, 2, " Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /m Q /c XY /t 0 /d Y", NULL, 2, "Q [X,Y]?Y\r\n", TRUE);
    check_cmd(__LINE__, "cmd /d /c choice /n /c XY /t 0 /d Y", NULL, 2, "Y\r\n", TRUE);
}

static void test_set_p_prompt(void)
{
    write_file("sp.txt", "y\r\n");
    check_cmd(__LINE__, "cmd /v:on /c \"set /p X=<sp.txt & echo [!X!]\"", NULL, 0, "[y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"set /p X= <sp.txt& echo [!X!]\"", NULL, 0, "[y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p \"X=ab \" & echo [!X!]\"", NULL, 0, "ab [y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p X=ab  & echo [!X!]\"", NULL, 0, "ab  [y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p X=ab<sp.txt & echo [!X!]\"", NULL, 0, "ab [y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p X=  ab& echo [!X!]\"", NULL, 0, "ab[y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p \"X=  ab\"& echo [!X!]\"", NULL, 0, "ab[y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p X=\tab& echo [!X!]\"", NULL, 0, "ab[y]\r\n", TRUE);
    check_cmd(__LINE__, "cmd /v:on /c \"<sp.txt set /p \"X= \"& echo [!X!]\"", NULL, 0, "[y]\r\n", TRUE);
    delete_file("sp.txt");
}

static void check_prompt_after(int line, const char *cmdline, BOOL expected)
{
    static char output[4096];
    DWORD exit_code;

    if (!run_cmd(cmdline, "set /a 6*7\r\nexit\r\n", &exit_code, output, sizeof(output)))
    {
        ok_(__FILE__, line)(FALSE, "Running %s failed with %lu\n", cmdline, GetLastError());
        return;
    }
    ok_(__FILE__, line)(strstr(output, "42") != NULL, "%s: output '%s' lacks '42'\n", cmdline, output);
    ok_(__FILE__, line)((strstr(output, "[P]") != NULL) == expected, "%s: output '%s', expected %s prompt\n",
                        cmdline, output, expected ? "a" : "no");
}

static void test_echo_after_initial_script(void)
{
    write_file("echooff.cmd", "@echo off\r\nprompt [P]\r\n");
    write_file("echoon.cmd", "@prompt [P]\r\n@echo on\r\n");
    write_file("outer.cmd", "@echo off\r\ncall echooff.cmd\r\necho hidden\r\n");
    check_prompt_after(__LINE__, "cmd /d /k echooff.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /k call echooff.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /k \"echooff.cmd & echo next\"", TRUE);
    check_prompt_after(__LINE__, "cmd /d /k outer.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /k \"prompt [P]& echo off\"", FALSE);
    check_prompt_after(__LINE__, "cmd /d /k \"echo off & echoon.cmd\"", FALSE);
    /* /q hides the commands as they run, but it is not ECHO OFF: the prompt stays */
    check_prompt_after(__LINE__, "cmd /d /q /k echoon.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /q /k call echoon.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /q /k echooff.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /q /k outer.cmd", TRUE);
    check_prompt_after(__LINE__, "cmd /d /q /k \"prompt [P]& echo off\"", FALSE);
    check_prompt_after(__LINE__, "cmd /d /q /k \"echo off & echoon.cmd\"", FALSE);
    check_cmd(__LINE__, "cmd /d /c outer.cmd", NULL, 0, "hidden\r\n", TRUE);
    write_file("shown.cmd", "rem shown\r\n");
    check_cmd(__LINE__, "cmd /d /c \"echooff.cmd & shown.cmd\"", NULL, 0, "rem shown", FALSE);
    check_cmd(__LINE__, "cmd /d /q /c \"echo on & shown.cmd\"", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /d /q /c \"for %a in (1) do rem %a\"", NULL, 0, "", TRUE);
    delete_file("shown.cmd");
    delete_file("outer.cmd");
    delete_file("echoon.cmd");
    delete_file("echooff.cmd");
}

START_TEST(chcp)
{
    static const struct
    {
        const char *args;
        DWORD result;
        UINT page;
        const char *text;
    } cases[] =
    {
        { "", 0, 437, "Active code page: 437\r\n" },
        { "1252", 0, 1252, "Active code page: 1252\r\n" },
        { "65001", 0, 65001, "Active code page: 65001\r\n" },
        { "+1252", 0, 1252, "Active code page: 1252\r\n" },
        { "01252", 0, 1252, "Active code page: 1252\r\n" },
        { "9999", 1, 437, "Invalid code page\r\n" },
        { "0", 1, 437, "Invalid code page\r\n" },
        { "-1252", 1, 437, "Invalid code page\r\n" },
        { "0x4e4", 1, 437, "Parameter format not correct - 0x4e4\r\n" },
        { "nope", 1, 437, "Parameter format not correct - nope\r\n" },
        { "1252junk", 1, 437, "Parameter format not correct - 1252junk\r\n" },
        { "65001tag", 1, 437, "Parameter format not correct - 65001tag\r\n" },
        { "1252.0", 1, 437, "Parameter format not correct - 1252.0\r\n" },
        { "1252,437", 1, 437, "Parameter format not correct - 1252,437\r\n" },
        { "1252;437", 1, 437, "Parameter format not correct - 1252;437\r\n" },
        { "1252=437", 1, 437, "Parameter format not correct - 1252=437\r\n" },
        { "1252 437", 1, 437, "Parameter format not correct - 437\r\n" },
        { "nope 437", 1, 437, "Parameter format not correct - nope\r\n" },
        { "0 437", 1, 437, "Parameter format not correct - 437\r\n" },
        { "1252 437 65001", 1, 437, "Parameter format not correct - 437\r\n" },
        { "999999999999", 1, 437, "Parameter format not correct - 999999999999\r\n" },
        { "+", 1, 437, "Invalid code page\r\n" },
        { "1252\t", 0, 1252, "Active code page: 1252\r\n" },
        { "-", 1, 437, "Invalid code page\r\n" },
        { "++1252", 1, 437, "Invalid code page\r\n" },
        { "--1252", 1, 437, "Invalid code page\r\n" },
        { "+-1252", 1, 437, "Invalid code page\r\n" },
        { "1+252", 1, 437, "Invalid code page\r\n" },
        { "/? hi", 1, 437, "Parameter format not correct - hi\r\n" },
        { "1252+5", 0, 1252, "Active code page: 1252\r\n" },
        { "1252+", 0, 1252, "Active code page: 1252\r\n" },
        { "1252-", 0, 1252, "Active code page: 1252\r\n" },
        { "+1252+", 0, 1252, "Active code page: 1252\r\n" },
        { "++1252junk", 1, 437, "Parameter format not correct - ++1252junk\r\n" },
        { "2147483648", 1, 437, "Parameter format not correct - 2147483648\r\n" },
        { "000000000001252", 0, 1252, "Active code page: 1252\r\n" },
        { "\"1252\"", 1, 437, "Parameter format not correct - \"1252\"\r\n" },
        { "\" 1252 \"", 1, 437, "Parameter format not correct - \"\r\n" },
        { "/1252", 1, 437, "Parameter format not correct - /1252\r\n" },
    };
    UINT input_cp = GetConsoleCP(), output_cp = GetConsoleOutputCP();
    BOOL english = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    DWORD length, index;

    if (!input_cp || !output_cp)
    {
        skip("An attached console is required\n");
        return;
    }

    length = GetCurrentDirectoryA(ARRAYSIZE(s_dir), s_dir);
    ok(length && length < ARRAYSIZE(s_dir), "Could not read the working directory: %lu\n", GetLastError());
    if (!length || length >= ARRAYSIZE(s_dir))
        return;

    for (index = 0; index < ARRAYSIZE(cases); ++index)
    {
        char cmdline[100], output[256];
        DWORD code;
        BOOL ret = SetConsoleCP(437) && SetConsoleOutputCP(437);

        ok(ret, "%s: could not reset the code pages to 437: %lu\n", cases[index].args, GetLastError());
        if (!ret)
            break;

        StringCbPrintfA(cmdline, sizeof(cmdline), "cmd /d /c chcp.com %s 2>&1", cases[index].args);
        ret = run_cmd(cmdline, NULL, &code, output, sizeof(output));
        ok(ret, "%s: could not run chcp.com: %lu\n", cases[index].args, GetLastError());
        if (!ret)
            break;

        ok(code == cases[index].result, "%s: exit code %lu, wanted %lu\n",
           cases[index].args, code, cases[index].result);
        if (english)
            ok(!strcmp(output, cases[index].text), "%s: output '%s', wanted '%s'\n",
               cases[index].args, output, cases[index].text);
        length = GetConsoleCP();
        ok(length == cases[index].page, "%s: input page %lu, wanted %u\n",
           cases[index].args, length, cases[index].page);
        length = GetConsoleOutputCP();
        ok(length == cases[index].page, "%s: output page %lu, wanted %u\n",
           cases[index].args, length, cases[index].page);
    }
    ok(SetConsoleCP(input_cp), "Could not restore the input code page: %lu\n", GetLastError());
    ok(SetConsoleOutputCP(output_cp), "Could not restore the output code page: %lu\n", GetLastError());
}

START_TEST(script)
{
    char temp[MAX_PATH];
    char **argv;
    int argc;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3 && !strcmp(argv[2], "cmdline"))
    {
        write_own_command_line();
        return;
    }

    GetTempPathA(sizeof(temp), temp);
    StringCbPrintfA(s_dir, sizeof(s_dir), "%scmd_script_test", temp);
    CreateDirectoryA(s_dir, NULL);

    check_cmd(__LINE__, "cmd /d /c set /a 6*7", NULL, 0, "42", TRUE);
    test_echo_on_display();
    test_echo_on_redirections_and_keywords();
    test_set_filter_redirections();
    test_echo_on_noecho_chains();
    test_digit_redirections();
    test_numeric_for_modifiers();
    test_all_arguments();
    test_syntax_errors();
    test_choice_options();
    test_exit_codes();
    test_if_redirections();
    test_redirection_before_block();
    test_for_f_code_page();
    test_external_help();
    test_external_label();
    test_dir_double_backslash();
    test_dir_symlink_target();
    test_start_passes_arguments_verbatim();
    test_nul_bytes();
    test_choice_prompt();
    test_set_p_prompt();
    test_echo_after_initial_script();

    RemoveDirectoryA(s_dir);
}

static void test_pushd_listing(void)
{
    char output[3 * MAX_PATH + 16];

    StringCbPrintfA(output, sizeof(output), "%s\\A\r\n%s\r\n%s\r\n", s_dir, s_dir, s_dir);
    check_cmd(__LINE__,
              "cmd /d /a /e:on /c \"pushd A && pushd ..\\B && pushd && popd && pushd && popd && pushd\"",
              NULL, 0, output, TRUE);
    check_cmd(__LINE__,
              "cmd /d /a /e:off /c \"pushd A && pushd ..\\B && pushd && popd && pushd && popd && pushd\"",
              NULL, 0, output, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c pushd", NULL, 0, "", TRUE);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd \"\" && popd\"", NULL, 1, "", TRUE);
    StringCbPrintfA(output, sizeof(output), "%s\r\n", s_dir);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd A && pushd \"\" && popd\"", NULL, 0, output, TRUE);
}

static void test_pushd_stack_switches(void)
{
    char output[MAX_PATH + 64];
    static const char syntax[] = "The syntax of the command is incorrect.\r\n";

    StringCbPrintfA(output, sizeof(output), "%s\\A\r\n", s_dir);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd A && popd /x & cd & popd\"", NULL, 0, output, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd A && popd \"/x\" & cd & popd\"", NULL, 0, output, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd A && popd a/x & cd & popd\"", NULL, 0, output, TRUE);
    StringCbPrintfA(output, sizeof(output), "%s\r\n", s_dir);
    check_cmd(__LINE__, "cmd /d /a /c \"pushd A && popd \"a /x\" && cd\"", NULL, 0, output, TRUE);

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        check_cmd(__LINE__, "cmd /d /a /c \"pushd /x 2>&1\"", NULL, 1, syntax, TRUE);
        check_cmd(__LINE__, "cmd /d /a /c \"pushd A/B 2>&1\"", NULL, 1, syntax, TRUE);
        check_cmd(__LINE__, "cmd /d /a /c \"popd /x 2>&1\"", NULL, 1, syntax, TRUE);
    }
}

static void test_popd_restore(void)
{
    char output[MAX_PATH + 32];

    StringCbPrintfA(output, sizeof(output), "restore-failed\r\n%s\r\n", s_dir);
    check_cmd(__LINE__,
              "cmd /d /a /c \"pushd A && pushd ..\\B && rd ..\\A && "
              "(popd && echo restore-succeeded || echo restore-failed)&md ..\\A&popd&cd\"",
              NULL, 0, output, TRUE);
}

START_TEST(pushd_stack)
{
    char temp[MAX_PATH], first[MAX_PATH], second[MAX_PATH];
    BOOL made_first, made_second;
    UINT created;

    created = GetTempPathA(sizeof(temp), temp);
    ok(created && created < sizeof(temp), "GetTempPathA returned %u\n", created);
    if (!created || created >= sizeof(temp))
        return;
    created = GetTempFileNameA(temp, "psh", 0, s_dir);
    ok(created, "GetTempFileNameA failed with %lu\n", GetLastError());
    if (!created)
        return;
    if (!DeleteFileA(s_dir) || !CreateDirectoryA(s_dir, NULL))
    {
        ok(0, "could not create fixture directory, error %lu\n", GetLastError());
        return;
    }

    StringCbPrintfA(first, sizeof(first), "%s\\A", s_dir);
    StringCbPrintfA(second, sizeof(second), "%s\\B", s_dir);
    made_first = CreateDirectoryA(first, NULL);
    ok(made_first, "could not create %s, error %lu\n", first, GetLastError());
    made_second = CreateDirectoryA(second, NULL);
    ok(made_second, "could not create %s, error %lu\n", second, GetLastError());
    if (made_first && made_second)
    {
        test_pushd_listing();
        test_pushd_stack_switches();
        test_popd_restore();
    }
    if (made_second)
        RemoveDirectoryA(second);
    if (made_first)
        RemoveDirectoryA(first);
    RemoveDirectoryA(s_dir);
}

static BOOL encode_vol_label(PCWSTR input, char *output, DWORD size)
{
    UINT code_page = GetConsoleOutputCP() ? GetConsoleOutputCP() : GetOEMCP();
    DWORD length = WideCharToMultiByte(code_page, 0, input, -1, output, size, NULL, NULL);

    ok(length != 0, "WideCharToMultiByte(%u) failed with %lu\n", code_page, GetLastError());
    return length != 0;
}

static void test_vol_output_encoding(void)
{
    static const struct
    {
        UINT code_page;
        const char *text;
    } cases[] = { { 437, "Caf\x82" }, { CP_UTF8, "Caf\xC3\xA9" } };
    UINT previous = GetConsoleOutputCP(), i;
    char encoded[32];

    if (!previous || GetACP() != 1252)
    {
        skip("The output encoding check needs a console and code page 1252\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        if (!SetConsoleOutputCP(cases[i].code_page))
        {
            skip("Code page %u is not available\n", cases[i].code_page);
            continue;
        }
        if (encode_vol_label(L"Caf\xE9", encoded, sizeof(encoded)))
            ok(!strcmp(encoded, cases[i].text), "The label encodes as '%s' in code page %u\n", encoded, cases[i].code_page);
        check_cmd(__LINE__, "cmd /d /a /c echo Caf\xE9", NULL, 0, cases[i].text, FALSE);
    }
    ok(SetConsoleOutputCP(previous), "Restoring code page %u failed with %lu\n", previous, GetLastError());
}

START_TEST(vol)
{
    static const char syntax[] = "The syntax of the command is incorrect.\r\n";
    static const char help[] =
        "Displays the disk volume label and serial number, if they exist.\r\n\r\nVOL [drive:]\r\n";
    char root[] = "C:\\";
    WCHAR root_w[] = L"C:\\";
    WCHAR label_w[MAX_PATH];
    char label[MAX_PATH], command[128], expected[MAX_PATH + 100], listing[2 * (MAX_PATH + 100)];
    char drive;
    DWORD length, serial, drives;
    BOOL info;

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("VOL output assertions require English resources\n");
        return;
    }

    length = GetWindowsDirectoryA(s_dir, sizeof(s_dir));
    ok(length >= 2 && length < sizeof(s_dir) && s_dir[1] == ':',
       "GetWindowsDirectoryA returned %lu, directory %s\n", length, s_dir);
    if (length < 2 || length >= sizeof(s_dir) || s_dir[1] != ':')
        return;
    drive = s_dir[0];
    if (drive >= 'a' && drive <= 'z')
        drive -= 'a' - 'A';
    root[0] = drive;
    root_w[0] = drive;
    info = GetVolumeInformationW(root_w, label_w, ARRAYSIZE(label_w), &serial, NULL, NULL, NULL, 0);
    ok(info, "GetVolumeInformationW(%s) failed with %lu\n", root, GetLastError());
    if (!info || !encode_vol_label(label_w, label, sizeof(label)))
        return;
    test_vol_output_encoding();
    if (label[0])
        StringCbPrintfA(expected, sizeof(expected),
                       " Volume in drive %c is %s\r\n Volume Serial Number is %04X-%04X\r\n",
                       drive, label, (UINT)HIWORD(serial), (UINT)LOWORD(serial));
    else
        StringCbPrintfA(expected, sizeof(expected),
                       " Volume in drive %c has no label.\r\n Volume Serial Number is %04X-%04X\r\n",
                       drive, (UINT)HIWORD(serial), (UINT)LOWORD(serial));
    StringCbPrintfA(listing, sizeof(listing), "%s%s", expected, expected);

    check_cmd(__LINE__, "cmd /d /a /c vol", NULL, 0, expected, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c vol %c:", drive - 'A' + 'a');
    check_cmd(__LINE__, command, NULL, 0, expected, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c vol %c: %c:", drive, drive);
    check_cmd(__LINE__, command, NULL, 0, listing, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c \"vol %c: \"\"\"", drive);
    check_cmd(__LINE__, command, NULL, 0, listing, TRUE);
    StringCbPrintfA(listing, sizeof(listing), "%s\r\n Directory of ", expected);
    check_cmd(__LINE__, "cmd /d /a /c dir", NULL, 0, listing, FALSE);

    check_cmd(__LINE__, "cmd /d /a /c \"vol invalid 2>&1\"", NULL, 1,
              "\r\nThe system cannot find the drive specified.\r\n", TRUE);
    StringCbPrintfA(listing, sizeof(listing), "\r\n%s", expected);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c vol invalid %c:", drive);
    check_cmd(__LINE__, command, NULL, 1, listing, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c \"vol invalid %c: 2>&1\"", drive);
    check_cmd(__LINE__, command, NULL, 1, "Error occurred while processing: invalid.\r\n", FALSE);
    drives = GetLogicalDrives();
    ok(drives, "GetLogicalDrives failed with %lu\n", GetLastError());
    for (drive = 'Z'; drive >= 'A'; --drive)
    {
        if (!(drives & (1u << (drive - 'A'))))
            break;
    }
    if (drive >= 'A')
    {
        StringCbPrintfA(command, sizeof(command), "cmd /d /a /c \"vol %c: 2>&1\"", drive);
        check_cmd(__LINE__, command, NULL, 1, "\r\nThe system cannot find the path specified.\r\n", TRUE);
    }
    else
        skip("No unused drive letter for the missing-volume check\n");

    check_cmd(__LINE__, "cmd /d /a /c \"vol /x 2>&1\"", NULL, 1, syntax, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c \"vol %c: /x 2>&1\"", root[0]);
    check_cmd(__LINE__, command, NULL, 1, syntax, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c vol /?", NULL, 1, help, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c vol /x /?", NULL, 1, help, TRUE);
    check_cmd(__LINE__, "cmd /d /a /c \"vol \"/?\" 2>&1\"", NULL, 1, syntax, TRUE);
    StringCbPrintfA(command, sizeof(command), "cmd /d /a /c vol %c: /?", root[0]);
    check_cmd(__LINE__, command, NULL, 1, help, TRUE);
}
