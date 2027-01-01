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
    WCHAR Path[MAX_PATH], *Text = NULL;
    HMODULE Module;
    DWORD Length;

    GetSystemDirectoryW(Path, RTL_NUMBER_OF(Path));
    wcscat(Path, L"\\wer.dll");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "LoadLibraryExW: %lu\n", GetLastError());

    Length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, Module, 1000,
                            MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), (PWSTR)&Text, 0, NULL);
    ok(Length != 0, "FormatMessageW: %lu\n", GetLastError());
    if (Length) ok(!wcscmp(Text, Expected), "%ls\n", Text);

    LocalFree(Text);
    FreeLibrary(Module);
}
