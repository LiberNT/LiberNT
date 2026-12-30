/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the interactive FTP client tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CaseMapping(void);
extern void func_Confirmation(void);
extern void func_GetItOwnership(void);
extern void func_LongInput(void);
extern void func_ServerReply(void);
extern void func_UserAccountOwnership(void);

const struct test winetest_testlist[] =
{
    { "CaseMapping", func_CaseMapping },
    { "Confirmation", func_Confirmation },
    { "GetItOwnership", func_GetItOwnership },
    { "LongInput", func_LongInput },
    { "ServerReply", func_ServerReply },
    { "UserAccountOwnership", func_UserAccountOwnership },
    { 0, 0 }
};
