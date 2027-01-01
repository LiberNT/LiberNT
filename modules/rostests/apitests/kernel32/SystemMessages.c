/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the texts, the languages and the place of the system messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static WCHAR Text[2048];

static DWORD
Format(DWORD Flags, HMODULE Module, DWORD Id, DWORD Language)
{
    SetLastError(KEPT);
    if (FormatMessageW(Flags | FORMAT_MESSAGE_IGNORE_INSERTS, Module, Id, Language, Text, RTL_NUMBER_OF(Text), NULL))
        return ERROR_SUCCESS;
    return GetLastError();
}

START_TEST(SystemMessages)
{
    static const struct
    {
        DWORD Id;
        PCWSTR Text;
    } Messages[] =
    {
        { 0x0, L"The operation completed successfully.\r\n" },
        { 0x2, L"The system cannot find the file specified.\r\n" },
        { 0x5, L"Access is denied.\r\n" },
        { 0x8, L"Not enough memory resources are available to process this command.\r\n" },
        { 0xa0, L"One or more arguments are not correct.\r\n" },
        { 0x23d, L"{Missing System File}\r\nThe required system file %hs is bad or missing.\r\n" },
        { 0x23e, L"{Application Error}\r\nThe exception %s (0x" },
        { 0x3e6, L"Invalid access to memory location.\r\n" },
        { 0x52e, L"The user name or password is incorrect.\r\n" },
        { 0x836, L"The workstation driver is not installed.\r\n" },
        { 0x838, L"An internal error occurred.  The network cannot access a shared memory segment.\r\n" },
        { 0x8ca, L"This network connection does not exist.\r\n" },
        { 0xa89, L"The specified computer account could not be found. Contact an administrator to verify the account is in the domain. If the account has been deleted unjoin, reboot, and rejoin the domain.\r\n" },
        { 0xbd3, L"The user accounts database (NET.ACC) is corrupted.  The local security\r\nsystem is replacing the corrupted NET.ACC with the backup\r\nmade on %1 at %2.\r\nAny updates made to the database after this time are lost.\r\n\r\n" },
        { 0x1101, L"Read" },
        { 0x14b9, L"A network control block (NCB) command timed-out.  The session may have\r\nterminated abnormally.  The NCB is the data.\r\n" },
        { 0x1770, L"The specified file could not be encrypted.\r\n" },
        { 0x274d, L"No connection could be made because the target machine actively refused it.\r\n" },
        { 0x35e9, L"IKE authentication credentials are unacceptable\r\n" },
        { 0x3a98, L"The specified channel path is invalid.\r\n" },
        { 0x3afc, L"The resource loader failed to find MUI file.\r\n" },
        { 0x12ac, L"None" },
        { 0x14b1, L"Deny" },
        { 0x80004001, L"Not implemented\r\n" },
        { 0x80004005, L"Unspecified error\r\n" },
        { 0x80040154, L"Class not registered\r\n" },
        { 0x80090016, L"Keyset does not exist\r\n" },
        { 0x800b0109, L"A certificate chain processed, but terminated in a root certificate which is not trusted by the trust provider.\r\n" },
        { 0x80310001, L"This drive is not encrypted.\r\n" },
        { 0x887a0001, L"The application made a call that is invalid. Either the parameters of the call or the state of some object was incorrect.\r\nEnable the D3D debug layer in order to see details via debug messages.\r\n" },
        { 0xc0351000, L"No hypervisor is present on this system.\r\n" },
    };
    /* A language that the system has no messages in gives ERROR_MUI_FILE_NOT_FOUND, then ERROR_MUI_FILE_NOT_LOADED */
    static const struct
    {
        LANGID Language;
        DWORD Id;
        PCWSTR Text;
    } Translations[] =
    {
        { MAKELANGID(LANG_BULGARIAN, SUBLANG_DEFAULT), 0x5, L"\x0414\x043e\x0441\x0442\x044a\x043f\x044a\x0442 \x0435 \x043e\x0442\x043a\x0430\x0437\x0430\x043d.\r\n" },
        { MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN), 0x0, L"Der Vorgang wurde erfolgreich abgeschlossen.\r\n" },
        { MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN), 0x5, L"Zugriff verweigert.\r\n" },
        { MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN), 0x29d, L"Es ist ein Fehler im ACPI-System aufgetreten.\r\n" },
        { MAKELANGID(LANG_ROMANIAN, SUBLANG_DEFAULT), 0x219, L"Application verifier has found an error in the current process.\r\n" },
        { MAKELANGID(LANG_RUSSIAN, SUBLANG_DEFAULT), 0x10b, L"\x041d\x0435\x0432\x0435\x0440\x043d\x043e\x0435 \x0438\x043c\x044f \x0434\x0438\x0440\x0435\x043a\x0442\x043e\x0440\x0438\x0438.\r\n" },
        { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), 0x509, L"The operation occurred beyond the valid data length of the file.\r\n" },
        { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), 0x12a6, L"\x7f13\x5b58\x5df2\x7981\x7528" },
    };
    static const struct
    {
        LANGID Language;
        DWORD Error;
    } Absent[] =
    {
        { MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH), ERROR_MUI_FILE_NOT_FOUND },
        { MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH), ERROR_MUI_FILE_NOT_LOADED },
        { MAKELANGID(LANG_FRENCH, SUBLANG_NEUTRAL), ERROR_MUI_FILE_NOT_LOADED },
        { MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH_BELGIAN), ERROR_MUI_FILE_NOT_LOADED },
        { MAKELANGID(LANG_ITALIAN, SUBLANG_NEUTRAL), ERROR_MUI_FILE_NOT_FOUND },
        { MAKELANGID(LANG_ITALIAN, SUBLANG_ITALIAN), ERROR_MUI_FILE_NOT_LOADED },
    };
    static const DWORD Unknown[] = { 317, 0x4f2, 0xc80, 0xc0070002, 0x00070002, 0x8007ffff, 0x80072ee2, 0xc0000005 };
    static const PCWSTR Modules[] = { L"kernel32.dll", L"kernelbase.dll" };
    HMODULE Module;
    ULONG i, Count = 0;

    for (i = 0; i < RTL_NUMBER_OF(Messages); i++)
    {
        winetest_push_context("message %lx", Messages[i].Id);
        ok_long(Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, Messages[i].Id, 0), ERROR_SUCCESS);
        ok(!wcscmp(Text, Messages[i].Text), "text %s\n", wine_dbgstr_w(Text));
        if (Messages[i].Id < 0x10000 && Messages[i].Id)
        {
            ok_long(Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 0x80070000 | Messages[i].Id, 0), ERROR_SUCCESS);
            ok(!wcscmp(Text, Messages[i].Text), "text of the result %s\n", wine_dbgstr_w(Text));
        }
        winetest_pop_context();
    }
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
        ok(Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, Unknown[i], 0) == ERROR_MR_MID_NOT_FOUND || Unknown[i] == 317, "%lx: error %lu\n",
           Unknown[i], GetLastError());
    for (i = 0; i < 0x10000; i++)
        Count += Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, i, 0) == ERROR_SUCCESS;
    ok(Count > 4400, "%lu messages\n", Count);

    ok_long(Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 5, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)), ERROR_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Absent); i++)
        ok(Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 5, Absent[i].Language) == Absent[i].Error, "%x, search %lu: error %lu\n",
           Absent[i].Language, i, GetLastError());

    for (i = 0; i < RTL_NUMBER_OF(Translations); i++)
    {
        DWORD Error = Format(FORMAT_MESSAGE_FROM_SYSTEM, NULL, Translations[i].Id, Translations[i].Language);

        ok(Error == ERROR_MUI_FILE_NOT_FOUND || Error == ERROR_MUI_FILE_NOT_LOADED || (!Error && !wcscmp(Text, Translations[i].Text)), "%x, %lx: error %lu, text %s\n",
           Translations[i].Language, Translations[i].Id, Error, Error ? "" : wine_dbgstr_w(Text));
    }

    for (i = 0; i < RTL_NUMBER_OF(Modules); i++)
    {
        winetest_push_context("%S", Modules[i]);
        Module = GetModuleHandleW(Modules[i]);
        ok_long(Format(FORMAT_MESSAGE_FROM_HMODULE, Module, 5, 0), ERROR_SUCCESS);
        ok(!wcscmp(Text, L"Access is denied.\r\n"), "text %s\n", wine_dbgstr_w(Text));
        ok_long(Format(FORMAT_MESSAGE_FROM_HMODULE, Module, 0x80070005, 0), ERROR_SUCCESS);
        ok(!wcscmp(Text, L"General access denied error\r\n"), "text %s\n", wine_dbgstr_w(Text));
        ok_long(Format(FORMAT_MESSAGE_FROM_HMODULE, Module, 0x80070002, 0), ERROR_MR_MID_NOT_FOUND);
        ok_long(Format(FORMAT_MESSAGE_FROM_HMODULE, Module, 2102, 0), ERROR_MR_MID_NOT_FOUND);
        winetest_pop_context();
    }

    Module = GetModuleHandleW(L"kernel32.dll");
    for (i = 1; i <= 0x1000; i++)
        ok(!FindResourceW(Module, (PCWSTR)(ULONG_PTR)i, (PCWSTR)6), "string table %lu in kernel32\n", i);
}
