/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test list for bcrypt.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_Configuration(void);
extern void func_Curve25519(void);
extern void func_DeriveKey(void);
extern void func_ImportBounds(void);
extern void func_KeyExport(void);
extern void func_LegacyBlob(void);
extern void func_ResolveProviders(void);
extern void func_RsaPadding(void);

const struct test winetest_testlist[] =
{
    { "Configuration", func_Configuration },
    { "Curve25519", func_Curve25519 },
    { "DeriveKey", func_DeriveKey },
    { "ImportBounds", func_ImportBounds },
    { "KeyExport", func_KeyExport },
    { "LegacyBlob", func_LegacyBlob },
    { "ResolveProviders", func_ResolveProviders },
    { "RsaPadding", func_RsaPadding },
    { 0, 0 }
};
