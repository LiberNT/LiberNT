/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <stdlib.h>
#include <wchar.h>
#include <assert.h>

#include "mi_client.h"

static const MI_Char *
MiSkipValue(const MI_Char *Text)
{
    if (*Text != '"')
    {
        while (*Text && *Text != ',')
            Text++;
        return Text;
    }
    for (Text++; *Text && *Text != '"'; Text++)
    {
        if (*Text == '\\' && Text[1])
            Text++;
    }
    return *Text ? Text + 1 : Text;
}

static MI_Char *
MiCopyText(const MI_Char *Start, const MI_Char *End)
{
    SIZE_T Length = End - Start;
    MI_Char *Copy = malloc((Length + 1) * sizeof(*Copy));

    if (!Copy)
        return NULL;
    memcpy(Copy, Start, Length * sizeof(*Copy));
    Copy[Length] = 0;
    return Copy;
}

static void
MiUnescape(MI_Char *Text)
{
    MI_Char *Out = Text;

    for (; *Text; Text++)
    {
        if (*Text == '\\' && Text[1])
            Text++;
        *Out++ = *Text;
    }
    *Out = 0;
}

static MI_Result
MiKeyValue(const MI_Char *Start, const MI_Char *End, MI_Type Type, MI_Char **Text, MI_Value *Value)
{
    BOOL Quoted = *Start == '"';

    memset(Value, 0, sizeof(*Value));
    *Text = Quoted ? MiCopyText(Start + 1, End - 1 > Start ? End - 1 : Start + 1) : MiCopyText(Start, End);
    if (!*Text)
        return MI_RESULT_SERVER_LIMITS_EXCEEDED;
    if (Quoted)
        MiUnescape(*Text);
    switch (Type)
    {
        case MI_STRING:
            Value->string = *Text;
            return MI_RESULT_OK;
        case MI_BOOLEAN:
            Value->boolean = !_wcsicmp(*Text, L"TRUE");
            return MI_RESULT_OK;
        case MI_UINT64:
            Value->uint64 = _wcstoui64(*Text, NULL, 10);
            return MI_RESULT_OK;
        case MI_UINT8:
        case MI_SINT8:
        case MI_UINT16:
        case MI_SINT16:
        case MI_UINT32:
        case MI_SINT32:
        case MI_SINT64:
            Value->sint64 = _wcstoi64(*Text, NULL, 10);
            return MI_RESULT_OK;
        default:
            /* TODO: keys that are dates or references */
            return MI_RESULT_NOT_SUPPORTED;
    }
}

static MI_Result
MiAddKey(MI_Instance *Instance, const MI_Char *Name, MI_Type Type, const MI_Char *Start, const MI_Char *End)
{
    MI_Char *Text;
    MI_Value Value;
    MI_Result Result = MiKeyValue(Start, End, Type, &Text, &Value);

    if (Result == MI_RESULT_OK)
        Result = Instance->ft->AddElement(Instance, Name, &Value, Type, MI_FLAG_KEY);
    free(Text);
    return Result;
}

static BOOL
MiFindKey(const MI_Char *Keys, const MI_Char *Name, const MI_Char **Start, const MI_Char **End)
{
    SIZE_T Length = wcslen(Name);

    while (*Keys)
    {
        const MI_Char *Equal = wcschr(Keys, '=');

        if (!Equal)
            return FALSE;
        *Start = Equal + 1;
        *End = MiSkipValue(*Start);
        if ((SIZE_T)(Equal - Keys) == Length && !_wcsnicmp(Keys, Name, Length))
            return TRUE;
        Keys = **End == ',' ? *End + 1 : *End;
        if (**End && **End != ',')
            return FALSE;
    }
    return FALSE;
}

static MI_Result
MiAddOtherKeys(MI_Instance *Instance, const MI_Char *Keys)
{
    MI_Result Result = MI_RESULT_OK;

    while (*Keys && Result == MI_RESULT_OK)
    {
        const MI_Char *Equal = wcschr(Keys, '='), *End;
        MI_Char *Name;

        if (!Equal)
            return MI_RESULT_INVALID_PARAMETER;
        End = MiSkipValue(Equal + 1);
        if (!(Name = MiCopyText(Keys, Equal)))
            return MI_RESULT_SERVER_LIMITS_EXCEEDED;
        if (Instance->ft->GetElement(Instance, Name, NULL, NULL, NULL, NULL) != MI_RESULT_OK)
            Result = MiAddKey(Instance, Name, Equal[1] == '"' ? MI_STRING : MI_SINT64, Equal + 1, End);
        free(Name);
        Keys = *End == ',' ? End + 1 : End;
        if (*End && *End != ',')
            return MI_RESULT_INVALID_PARAMETER;
    }
    return Result;
}

void
MiFreeClassCache(MI_CLASS_CACHE *Cache)
{
    MI_Uint32 i;

    assert(Cache->Count <= ARRAYSIZE(Cache->Classes));
    for (i = 0; i < Cache->Count; i++)
        Cache->Classes[i]->ft->Delete(Cache->Classes[i]);
    for (i = 0; i < Cache->SchemaCount; i++)
        Cache->Schemas[i]->ft->Delete(Cache->Schemas[i]);
    free(Cache->Schemas);
    memset(Cache, 0, sizeof(*Cache));
}

static const MI_Instance *
MiClassTemplate(MI_CLASS_CACHE *Cache, const MI_Char *ClassName)
{
    const MI_Char *Name;
    MI_Instance *Class;
    MI_Uint32 i;

    for (i = 0; i < Cache->Count; i++)
    {
        if (Cache->Classes[i]->ft->GetClassName(Cache->Classes[i], &Name) == MI_RESULT_OK &&
            !_wcsicmp(Name, ClassName))
        {
            return Cache->Classes[i];
        }
    }
    if (Cache->Count == ARRAYSIZE(Cache->Classes) || !(Class = MiReadClass(Cache, ClassName)))
        return NULL;
    Cache->Classes[Cache->Count++] = Class;
    return Class;
}

static MI_Result
MiAddClassElements(MI_Instance *Instance, const MI_Instance *Class, const MI_Char *Keys)
{
    MI_Result Result = MI_RESULT_OK;
    MI_Uint32 Count = 0, i;

    Class->ft->GetElementCount(Class, &Count);
    for (i = 0; Result == MI_RESULT_OK && i < Count; i++)
    {
        const MI_Char *Name, *Start, *End;
        MI_Type Type;

        Result = Class->ft->GetElementAt(Class, i, &Name, NULL, &Type, NULL);
        if (Result != MI_RESULT_OK)
            break;
        if (MiFindKey(Keys, Name, &Start, &End))
            Result = MiAddKey(Instance, Name, Type, Start, End);
        else
            Result = Instance->ft->AddElement(Instance, Name, NULL, Type, MI_FLAG_NULL);
    }
    return Result;
}

MI_Instance *
MiInstanceFromPath(MI_CLASS_CACHE *Cache, const MI_Char *Path, const MI_Char *NameSpace)
{
    const MI_Char *Class = Path, *End, *Keys;
    const MI_Instance *Template;
    MI_Char *Text, *Position, *Server = NULL, *Space = NULL;
    MI_Instance *Instance;
    MI_Result Result = MI_RESULT_OK;

    if (Path[0] == '\\' && Path[1] == '\\')
    {
        const MI_Char *Slash = wcschr(Path + 2, '\\'), *Colon = wcschr(Path + 2, ':');

        if (!Slash || !Colon || Colon < Slash)
            return NULL;
        Server = MiCopyText(Path + 2, Slash);
        Space = MiCopyText(Slash + 1, Colon);
        Class = Colon + 1;
        if (!Server || !Space)
            Result = MI_RESULT_SERVER_LIMITS_EXCEEDED;
        for (Position = Space; Position && *Position; Position++)
        {
            if (*Position == '\\')
                *Position = '/';
        }
    }
    End = Class + wcscspn(Class, L".=");
    Keys = *End == '.' ? End + 1 : L"";
    Text = MiCopyText(Class, End);
    Instance = Text && *Text ? MiCreateInstance(Text) : NULL;
    Template = Instance ? MiClassTemplate(Cache, Text) : NULL;
    free(Text);
    if (Instance && Result == MI_RESULT_OK)
        Result = Instance->ft->SetNameSpace(Instance, Space ? Space : NameSpace);
    if (Instance && Result == MI_RESULT_OK && Server)
        Result = Instance->ft->SetServerName(Instance, Server);
    if (Template && Result == MI_RESULT_OK)
        Result = MiAddClassElements(Instance, Template, Keys);
    if (Instance && Result == MI_RESULT_OK)
        Result = MiAddOtherKeys(Instance, Keys);
    free(Server);
    free(Space);
    if (Instance && Result != MI_RESULT_OK)
    {
        Instance->ft->Delete(Instance);
        return NULL;
    }
    return Instance;
}

BOOL
MiPathHasKey(const MI_Char *RelativePath, const MI_Char *Name)
{
    const MI_Char *Keys = RelativePath + wcscspn(RelativePath, L".="), *Start, *End;

    return *Keys == '.' && MiFindKey(Keys + 1, Name, &Start, &End);
}
