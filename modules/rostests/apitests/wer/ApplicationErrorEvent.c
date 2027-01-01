/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     wer.dll has the text of the event that Windows records when a program crashes
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>

START_TEST(ApplicationErrorEvent)
{
    static const WCHAR Expected[] =
        L"Faulting application name: %1, version: %2, time stamp: 0x%3\r\n"
        L"Faulting module name: %4, version: %5, time stamp: 0x%6\r\n"
        L"Exception code: 0x%7\r\n"
        L"Fault offset: 0x%8\r\n"
        L"Faulting process id: %9\r\n"
        L"Faulting application start time: %10\r\n"
        L"Faulting application path: %11\r\n"
        L"Faulting module path: %12\r\n"
        L"Report Id: %13\r\n"
        L"Faulting package full name: %14\r\n"
        L"Faulting package-relative application ID: %15\r\n";
    static const WCHAR ExpectedFormatted[] =
        L"Faulting application name: app.exe, version: 1.2.3.4, time stamp: 0x11111111\r\n"
        L"Faulting module name: module.dll, version: 5.6.7.8, time stamp: 0x22222222\r\n"
        L"Exception code: 0xc0000005\r\n"
        L"Fault offset: 0x0000000000003333\r\n"
        L"Faulting process id: 0x444\r\n"
        L"Faulting application start time: 0x555\r\n"
        L"Faulting application path: X:\\one\\app.exe\r\n"
        L"Faulting module path: X:\\two\\module.dll\r\n"
        L"Report Id: report\r\n"
        L"Faulting package full name: package\r\n"
        L"Faulting package-relative application ID: application\r\n";
    static const PCWSTR Inserts[] =
    {
        L"app.exe", L"1.2.3.4", L"11111111", L"module.dll", L"5.6.7.8", L"22222222", L"c0000005", L"0000000000003333",
        L"0x444", L"0x555", L"X:\\one\\app.exe", L"X:\\two\\module.dll", L"report", L"package", L"application"
    };
    WCHAR Path[MAX_PATH], *Text = NULL;
    HMODULE Module;
    DWORD Length;

    Length = GetSystemDirectoryW(Path, RTL_NUMBER_OF(Path));
    ok(Length != 0 && Length + RTL_NUMBER_OF(L"\\wer.dll") <= RTL_NUMBER_OF(Path), "GetSystemDirectoryW: %lu, error %lu\n", Length, GetLastError());
    if (!Length || Length + RTL_NUMBER_OF(L"\\wer.dll") > RTL_NUMBER_OF(Path)) return;
    wcscat(Path, L"\\wer.dll");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "LoadLibraryExW: %lu\n", GetLastError());
    if (!Module) return;

    Length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, Module, 1000,
                            MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), (PWSTR)&Text, 0, NULL);
    ok(Length != 0, "FormatMessageW: %lu\n", GetLastError());
    if (Length) ok(!wcscmp(Text, Expected), "%ls\n", Text);

    LocalFree(Text);

    Text = NULL;
    Length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ARGUMENT_ARRAY, Module, 1000,
                            MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), (PWSTR)&Text, 0, (va_list *)Inserts);
    ok(Length != 0, "FormatMessageW with inserts: %lu\n", GetLastError());
    if (Length) ok(!wcscmp(Text, ExpectedFormatted), "%ls\n", Text);

    LocalFree(Text);
    FreeLibrary(Module);
}
