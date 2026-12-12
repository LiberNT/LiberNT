/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate multibyte ctype and casemap table accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <mbctype.h>

static void CheckInitialTables(const unsigned char *Types, const unsigned char *CaseMap, const char *Name)
{
    ok(Types[0] == 0, "%s eof type %u\n", Name, Types[0]);
    ok(Types[1] == 0, "%s nul type %u\n", Name, Types[1]);
    ok(Types[1 + 'A'] == 0x10, "%s A type %x\n", Name, Types[1 + 'A']);
    ok(Types[1 + 'Z'] == 0x10, "%s Z type %x\n", Name, Types[1 + 'Z']);
    ok(Types[1 + 'a'] == 0x20, "%s a type %x\n", Name, Types[1 + 'a']);
    ok(Types[1 + 'z'] == 0x20, "%s z type %x\n", Name, Types[1 + 'z']);
    ok(Types[1 + '0'] == 0, "%s zero type %x\n", Name, Types[1 + '0']);
    ok(CaseMap[0] == 0, "%s nul casemap %u\n", Name, CaseMap[0]);
    ok(CaseMap['A'] == 'a', "%s A casemap %u\n", Name, CaseMap['A']);
    ok(CaseMap['Z'] == 'z', "%s Z casemap %u\n", Name, CaseMap['Z']);
    ok(CaseMap['a'] == 'A', "%s a casemap %u\n", Name, CaseMap['a']);
    ok(CaseMap['z'] == 'Z', "%s z casemap %u\n", Name, CaseMap['z']);
    ok(CaseMap['0'] == 0, "%s zero casemap %u\n", Name, CaseMap['0']);
}

static void RunLocaleDataMbctype(void)
{
    unsigned char *Types = __p__mbctype();
    unsigned char *CaseMap = __p__mbcasemap();
    int Error;
    int SetResult;

    ok(Types != NULL, "type table null\n");
    ok(CaseMap != NULL, "casemap null\n");
    if (Types == NULL || CaseMap == NULL)
        return;

    errno = 7;
    ok(__p__mbctype() == Types, "type pointer stable\n");
    ok(__p__mbcasemap() == CaseMap, "casemap pointer stable\n");
    Error = errno;
    ok(Error == 7, "pointer errno %d\n", Error);
    CheckInitialTables(Types, CaseMap, "initial");

    errno = 7;
    SetResult = _setmbcp(932);
    Error = errno;
    ok(SetResult == 0, "set cp932\n");
    if (SetResult == 0)
    {
        ok(Error == 7, "setmbcp errno %d\n", Error);
        Types = __p__mbctype();
        CaseMap = __p__mbcasemap();
        ok(Types != NULL, "cp932 type table null\n");
        ok(CaseMap != NULL, "cp932 casemap null\n");
        if (Types != NULL && CaseMap != NULL)
        {
            ok(Types[1 + 0x81] == 0x0c, "cp932 81 type %x\n", Types[1 + 0x81]);
            ok(Types[1 + 0x9f] == 0x0c, "cp932 9f type %x\n", Types[1 + 0x9f]);
            ok(Types[1 + 0xe0] == 0x0c, "cp932 e0 type %x\n", Types[1 + 0xe0]);
            ok(Types[1 + 0xfc] == 0x0c, "cp932 fc type %x\n", Types[1 + 0xfc]);
            ok(Types[1 + 0xa6] == 0x09, "cp932 a6 type %x\n", Types[1 + 0xa6]);
            ok(Types[1 + 0xa1] == 0x0a, "cp932 a1 type %x\n", Types[1 + 0xa1]);
            ok(Types[1 + 'A'] == 0x18, "cp932 A type %x\n", Types[1 + 'A']);
            ok(Types[1 + 'a'] == 0x28, "cp932 a type %x\n", Types[1 + 'a']);
            ok(Types[1 + 0xfd] == 0, "cp932 fd type %x\n", Types[1 + 0xfd]);
            ok(CaseMap['A'] == 'a', "cp932 A casemap %u\n", CaseMap['A']);
            ok(CaseMap['a'] == 'A', "cp932 a casemap %u\n", CaseMap['a']);
        }
    }

    SetResult = _setmbcp(_MB_CP_SBCS);
    ok(SetResult == 0, "restore sbcs\n");
    if (SetResult == 0)
    {
        Types = __p__mbctype();
        CaseMap = __p__mbcasemap();
        ok(Types != NULL, "restored type table null\n");
        ok(CaseMap != NULL, "restored casemap null\n");
        if (Types != NULL && CaseMap != NULL)
            CheckInitialTables(Types, CaseMap, "restored");
    }
}
START_TEST(locale_data_mbctype)
{
    int PreviousCodePage = _getmbcp();
    int SetResult = _setmbcp(_MB_CP_SBCS);

    ok(SetResult == 0, "initial sbcs setup failed\n");
    if (SetResult == 0)
        RunLocaleDataMbctype();
    ok(_setmbcp(PreviousCodePage) == 0, "incoming code page restore failed\n");
}
