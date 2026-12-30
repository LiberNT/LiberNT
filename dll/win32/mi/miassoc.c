/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queries for the associators and references of an instance
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <stdlib.h>
#include <wchar.h>

#include "mi_client.h"

typedef struct _MI_QUERY_PART
{
    const MI_Char *Keyword;
    const MI_Char *Value;
} MI_QUERY_PART;

static MI_Char *
MiJoinQuery(const MI_Char *Verb, const MI_Char *Path, const MI_QUERY_PART *Parts, MI_Uint32 Count)
{
    SIZE_T Length = wcslen(Verb) + wcslen(Path) + ARRAYSIZE(L" OF {} WHERE");
    MI_Uint32 Index, Used = 0;
    MI_Char *Text;

    for (Index = 0; Index < Count; Index++)
    {
        if (Parts[Index].Value)
            Length += wcslen(Parts[Index].Keyword) + wcslen(Parts[Index].Value) + 2;
    }
    if (!(Text = malloc(Length * sizeof(*Text))))
        return NULL;
    wcscpy(Text, Verb);
    wcscat(Text, L" OF {");
    wcscat(Text, Path);
    wcscat(Text, L"}");
    for (Index = 0; Index < Count; Index++)
    {
        if (!Parts[Index].Value || !*Parts[Index].Value)
            continue;
        if (!Used++)
            wcscat(Text, L" WHERE");
        wcscat(Text, L" ");
        wcscat(Text, Parts[Index].Keyword);
        wcscat(Text, L"=");
        wcscat(Text, Parts[Index].Value);
    }
    assert(wcslen(Text) < Length);
    return Text;
}

MI_Char *
MiAssociatorQuery(const MI_Char *Path, const MI_Char *AssocClass, const MI_Char *ResultClass, const MI_Char *Role,
                  const MI_Char *ResultRole)
{
    const MI_QUERY_PART Parts[] =
    {
        { L"AssocClass", AssocClass },
        { L"ResultClass", ResultClass },
        { L"Role", Role },
        { L"ResultRole", ResultRole }
    };

    assert(Path);
    return MiJoinQuery(L"ASSOCIATORS", Path, Parts, ARRAYSIZE(Parts));
}

MI_Char *
MiReferenceQuery(const MI_Char *Path, const MI_Char *ResultClass, const MI_Char *Role)
{
    const MI_QUERY_PART Parts[] =
    {
        { L"ResultClass", ResultClass },
        { L"Role", Role }
    };

    assert(Path);
    return MiJoinQuery(L"REFERENCES", Path, Parts, ARRAYSIZE(Parts));
}
