/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test list for ntdsapi.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CrackSpn(void);
extern void func_DsBind(void);
extern void func_GetSpn(void);
extern void func_NoDirectory(void);
extern void func_PasswordCredentials(void);
extern void func_RdnValue(void);

const struct test winetest_testlist[] =
{
    { "CrackSpn", func_CrackSpn },
    { "DsBind", func_DsBind },
    { "GetSpn", func_GetSpn },
    { "NoDirectory", func_NoDirectory },
    { "PasswordCredentials", func_PasswordCredentials },
    { "RdnValue", func_RdnValue },
    { 0, 0 }
};
