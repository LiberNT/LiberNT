/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _makepath and _wmakepath
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef void (__cdecl *PFN_MAKEPATH)(char *, const char *, const char *, const char *, const char *);
typedef void (__cdecl *PFN_WMAKEPATH)(wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *);

typedef struct _MAKEPATH_CASE {
    const char *Drive;
    const char *Dir;
    const char *Name;
    const char *Ext;
    const char *Expected;
} MAKEPATH_CASE;

static const MAKEPATH_CASE Cases[] =
{
    { "C", "\\dir\\sub\\", "file", ".txt", "C:\\dir\\sub\\file.txt" },
    { "C:", "\\dir\\sub\\", "file", ".txt", "C:\\dir\\sub\\file.txt" },
    { "C", "dir", "file", "txt", "C:dir\\file.txt" },
    { NULL, "dir", "file", "txt", "dir\\file.txt" },
    { NULL, "dir/", "file", "txt", "dir/file.txt" },
    { NULL, "dir\\", "file", "txt", "dir\\file.txt" },
    { NULL, "/", "file", "txt", "/file.txt" },
    { NULL, "\\", "file", "txt", "\\file.txt" },
    { NULL, NULL, "file", "txt", "file.txt" },
    { NULL, "", "file", ".txt", "file.txt" },
    { NULL, NULL, "file", NULL, "file" },
    { NULL, NULL, "file", "", "file" },
    { "C", "dir", NULL, "txt", "C:dir\\.txt" },
    { NULL, NULL, NULL, "txt", ".txt" },
    { NULL, NULL, NULL, NULL, "" },
    { "", "", "", "", "" },
    { NULL, NULL, "file", ".", "file." },
    { "C:", "", "file", ".txt", "C:file.txt" },
};

static const wchar_t *widen_ascii(const char *Input, wchar_t *Output)
{
    size_t i;

    if (!Input)
        return NULL;

    for (i = 0; Input[i]; i++)
        Output[i] = (unsigned char)Input[i];
    Output[i] = 0;
    return Output;
}

START_TEST(_makepath)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_MAKEPATH p_makepath;
    PFN_WMAKEPATH p_wmakepath;
    unsigned int i;

    p_makepath = (PFN_MAKEPATH)GetProcAddress(Msvcrt, "_makepath");
    p_wmakepath = (PFN_WMAKEPATH)GetProcAddress(Msvcrt, "_wmakepath");
    ok(p_makepath != NULL, "_makepath is not exported\n");
    ok(p_wmakepath != NULL, "_wmakepath is not exported\n");
    if (!p_makepath || !p_wmakepath)
        return;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char ResultA[512];
        wchar_t ResultW[512];
        wchar_t DriveW[32], DirW[256], NameW[256], ExtW[64], ExpectedW[512];
        const wchar_t *DriveP = widen_ascii(Cases[i].Drive, DriveW);
        const wchar_t *DirP = widen_ascii(Cases[i].Dir, DirW);
        const wchar_t *NameP = widen_ascii(Cases[i].Name, NameW);
        const wchar_t *ExtP = widen_ascii(Cases[i].Ext, ExtW);
        const wchar_t *ExpectedP = widen_ascii(Cases[i].Expected, ExpectedW);

        memset(ResultA, 'X', sizeof(ResultA));
        p_makepath(ResultA, Cases[i].Drive, Cases[i].Dir, Cases[i].Name, Cases[i].Ext);
        trace("case %u A result <%s> expected <%s>\n", i + 1, ResultA, Cases[i].Expected);
        ok(strcmp(ResultA, Cases[i].Expected) == 0,
           "case %u A result <%s>, expected <%s>\n", i + 1, ResultA, Cases[i].Expected);

        memset(ResultW, 'X', sizeof(ResultW));
        p_wmakepath(ResultW, DriveP, DirP, NameP, ExtP);
        trace("case %u W result <%ls> expected <%ls>\n", i + 1, ResultW, ExpectedP);
        ok(wcscmp(ResultW, ExpectedP) == 0,
           "case %u W result <%ls>, expected <%ls>\n", i + 1, ResultW, ExpectedP);
    }
}
