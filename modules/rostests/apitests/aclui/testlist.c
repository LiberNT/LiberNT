/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the aclui API tests
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_RegeditSecurity(void);
extern void func_FileSecurity(void);
extern void func_SecurityPage(void);

const struct test winetest_testlist[] =
{
    { "RegeditSecurity", func_RegeditSecurity },
    { "FileSecurity", func_FileSecurity },
    { "SecurityPage", func_SecurityPage },
    { 0, 0 }
};
