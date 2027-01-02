/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for url.dll
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#define STANDALONE
#include <apitest.h>

extern void func_ProtocolHandlers(void);
extern void func_TranslateURL(void);

const struct test winetest_testlist[] =
{
    { "ProtocolHandlers", func_ProtocolHandlers },
    { "TranslateURL", func_TranslateURL },
    { 0, 0 }
};
