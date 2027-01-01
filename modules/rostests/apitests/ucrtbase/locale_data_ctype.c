/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow and wide ctype table accessors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <string.h>

typedef int (__cdecl *CONFIGTHREADLOCALE)(int);

static void CheckNarrowInitial(const unsigned short *Table, const char *Name)
{
    ok(Table[-1] == 0, "%s eof %u\n", Name, Table[-1]);
    ok(Table[0] == 32, "%s nul %u\n", Name, Table[0]);
    ok(Table['\t'] == 40, "%s tab %u\n", Name, Table['\t']);
    ok(Table[' '] == 72, "%s space %u\n", Name, Table[' ']);
    ok(Table['!'] == 16, "%s bang %u\n", Name, Table['!']);
    ok(Table['0'] == 132, "%s zero %u\n", Name, Table['0']);
    ok(Table['A'] == 129, "%s A %u\n", Name, Table['A']);
    ok(Table['G'] == 1, "%s G %u\n", Name, Table['G']);
    ok(Table['a'] == 130, "%s a %u\n", Name, Table['a']);
    ok(Table['g'] == 2, "%s g %u\n", Name, Table['g']);
    ok(Table[0x7f] == 32, "%s delete %u\n", Name, Table[0x7f]);
}

static void CheckWideInitial(const unsigned short *Table, const char *Name)
{
    ok(Table[-1] == 0, "%s eof %u\n", Name, Table[-1]);
    ok(Table[0] == 32, "%s nul %u\n", Name, Table[0]);
    ok(Table['\t'] == 40, "%s tab %u\n", Name, Table['\t']);
    ok(Table[' '] == 72, "%s space %u\n", Name, Table[' ']);
    ok(Table['!'] == 16, "%s bang %u\n", Name, Table['!']);
    ok(Table['0'] == 132, "%s zero %u\n", Name, Table['0']);
    ok(Table['A'] == 385, "%s A %u\n", Name, Table['A']);
    ok(Table['G'] == 257, "%s G %u\n", Name, Table['G']);
    ok(Table['a'] == 386, "%s a %u\n", Name, Table['a']);
    ok(Table['g'] == 258, "%s g %u\n", Name, Table['g']);
    ok(Table[0x7f] == 32, "%s delete %u\n", Name, Table[0x7f]);
}

static void RunLocaleDataCtype(void)
{
    const unsigned short *Narrow = __pctype_func();
    const unsigned short *Wide = __pwctype_func();
    int Error;

    ok(Narrow != NULL, "narrow table null\n");
    ok(Wide != NULL, "wide table null\n");
    if (Narrow == NULL || Wide == NULL)
        return;

    errno = 7;
    ok(__pctype_func() == Narrow, "narrow pointer stable\n");
    ok(__pwctype_func() == Wide, "wide pointer stable\n");
    Error = errno;
    ok(Error == 7, "pointer errno %d\n", Error);

    CheckNarrowInitial(Narrow, "narrow-c");
    CheckWideInitial(Wide, "wide-c");

    if (setlocale(LC_CTYPE, ".1252") != NULL)
    {
        ok(1, "set cp1252 locale\n");
        Narrow = __pctype_func();
        ok(Narrow != NULL, "cp1252 narrow table null\n");
        if (Narrow != NULL)
        {
            ok(Narrow[0xc4] == 769, "cp1252 A-umlaut %u\n", Narrow[0xc4]);
            ok(Narrow[0xe4] == 770, "cp1252 a-umlaut %u\n", Narrow[0xe4]);
            ok(Narrow[0xdf] == 770, "cp1252 sharp-s %u\n", Narrow[0xdf]);
            ok(Narrow['A'] == 897, "cp1252 A %u\n", Narrow['A']);
        }
    }
    else
    {
        ok(0, "set cp1252 locale\n");
    }
    if (setlocale(LC_CTYPE, "C") != NULL)
        ok(1, "restore C locale\n");
    else
        ok(0, "restore C locale\n");
}
START_TEST(locale_data_ctype)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    CONFIGTHREADLOCALE ConfigThreadLocale = (CONFIGTHREADLOCALE)GetProcAddress(Ucrt, "_configthreadlocale");
    char IncomingLocale[256];
    const char *CurrentLocale;
    const char *Restore;
    int PreviousConfig;
    int EnableResult;

    ok(ConfigThreadLocale != NULL, "_configthreadlocale export is missing\n");
    if (!ConfigThreadLocale)
        return;
    CurrentLocale = setlocale(LC_CTYPE, NULL);
    ok(CurrentLocale != NULL, "incoming LC_CTYPE query failed\n");
    if (!CurrentLocale)
        return;
    ok(strlen(CurrentLocale) < sizeof(IncomingLocale), "incoming LC_CTYPE is too long\n");
    if (strlen(CurrentLocale) >= sizeof(IncomingLocale))
        return;
    strcpy(IncomingLocale, CurrentLocale);

    PreviousConfig = ConfigThreadLocale(0);
    ok(PreviousConfig == _ENABLE_PER_THREAD_LOCALE || PreviousConfig == _DISABLE_PER_THREAD_LOCALE,
       "initial thread locale state %d\n", PreviousConfig);
    if (PreviousConfig != _ENABLE_PER_THREAD_LOCALE && PreviousConfig != _DISABLE_PER_THREAD_LOCALE)
        return;
    EnableResult = ConfigThreadLocale(_ENABLE_PER_THREAD_LOCALE);
    ok(EnableResult == PreviousConfig,
       "enable per-thread locale failed\n");
    if (EnableResult != PreviousConfig)
        return;
    Restore = setlocale(LC_CTYPE, "C");
    ok(Restore != NULL, "C locale setup failed\n");
    if (Restore == NULL)
    {
        ConfigThreadLocale(PreviousConfig);
        return;
    }

    RunLocaleDataCtype();

    Restore = setlocale(LC_CTYPE, IncomingLocale);
    ok(Restore != NULL, "incoming LC_CTYPE restore failed\n");
    ok(ConfigThreadLocale(PreviousConfig) == _ENABLE_PER_THREAD_LOCALE,
       "thread locale state restore failed\n");
}
