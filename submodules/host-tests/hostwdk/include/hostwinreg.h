/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Win32 registry calls on a registry in memory, for tests of user-mode sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTWINREG_H
#define _HOSTWINREG_H

#include <hostkernel32.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _HOST_REG_VALUE
{
    struct _HOST_REG_VALUE *Next;
    DWORD Type, Size;
    BYTE *Data;
    WCHAR Name[128];
} HOST_REG_VALUE;

typedef struct _HOST_REG_KEY
{
    struct _HOST_REG_KEY *Parent, *Next, *Child;
    HOST_REG_VALUE *Values;
    WCHAR Name[256];
} HOST_REG_KEY;

typedef struct _HOST_REG_HANDLE
{
    HOST_REG_KEY *Key;
    REGSAM Access;
} HOST_REG_HANDLE;

static HOST_REG_KEY HostRegRoots[16];
static LONG HostRegHandles;
/* Called before a key is opened or created and before a value is read or written; an error it returns is the result */
static LONG (*HostRegHook)(PCSTR Call, HOST_REG_KEY *Key, PCWSTR Name);

static HOST_REG_HANDLE *
HostRegHandle(HKEY Handle)
{
    static HOST_REG_HANDLE Predefined[16];
    ULONG_PTR Value = (ULONG_PTR)Handle & 0xFFFFFFFF;

    if ((Value & 0xFFFFFFF0) != 0x80000000)
        return (HOST_REG_HANDLE *)Handle;
    Predefined[Value & 15].Key = &HostRegRoots[Value & 15];
    Predefined[Value & 15].Access = KEY_ALL_ACCESS;
    return &Predefined[Value & 15];
}

static HOST_REG_KEY *
HostRegWalk(HOST_REG_KEY *Key, PCWSTR Path, BOOL Create)
{
    HOST_REG_KEY **Link;
    WCHAR Name[256];
    int Length, Order;

    for (; Path && *Path; Path += Length + (Path[Length] == '\\'))
    {
        for (Length = 0; Path[Length] && Path[Length] != '\\'; ++Length)
            Name[Length] = Path[Length];
        Name[Length] = 0;
        for (Link = &Key->Child, Order = 1; *Link && (Order = lstrcmpiW((*Link)->Name, Name)) < 0; Link = &(*Link)->Next)
            ;
        if (!*Link || Order)
        {
            HOST_REG_KEY *Added;

            if (!Create)
                return NULL;
            Added = (HOST_REG_KEY *)calloc(1, sizeof(*Added));
            lstrcpyW(Added->Name, Name);
            Added->Parent = Key;
            Added->Next = *Link;
            *Link = Added;
        }
        Key = *Link;
    }
    return Key;
}

static HOST_REG_VALUE **
HostRegValue(HOST_REG_KEY *Key, PCWSTR Name)
{
    HOST_REG_VALUE **Link;

    for (Link = &Key->Values; *Link && lstrcmpiW((*Link)->Name, Name ? Name : L""); Link = &(*Link)->Next)
        ;
    return Link;
}

static void
HostRegStore(HOST_REG_KEY *Key, PCWSTR Name, DWORD Type, const void *Data, DWORD Size)
{
    HOST_REG_VALUE **Link = HostRegValue(Key, Name);

    if (!*Link)
    {
        *Link = (HOST_REG_VALUE *)calloc(1, sizeof(**Link));
        lstrcpyW((*Link)->Name, Name ? Name : L"");
    }
    free((*Link)->Data);
    (*Link)->Data = (BYTE *)malloc(Size + 1);
    memcpy((*Link)->Data, Data, Size);
    (*Link)->Type = Type;
    (*Link)->Size = Size;
}

static void
HostRegRemove(HOST_REG_KEY *Key, BOOL Itself)
{
    HOST_REG_VALUE *Value;
    HOST_REG_KEY **Link;

    while (Key->Child)
        HostRegRemove(Key->Child, TRUE);
    while ((Value = Key->Values))
    {
        Key->Values = Value->Next;
        free(Value->Data);
        free(Value);
    }
    if (!Itself || !Key->Parent)
        return;
    for (Link = &Key->Parent->Child; *Link != Key; Link = &(*Link)->Next)
        ;
    *Link = Key->Next;
    free(Key);
}

/* What the test prepares and looks at, under a predefined key and without the hook */
static void
HostRegClear(void)
{
    int Index;

    for (Index = 0; Index < 16; ++Index)
        HostRegRemove(&HostRegRoots[Index], FALSE);
}

static HOST_REG_KEY *
HostRegKey(HKEY Root, PCWSTR Path)
{
    return HostRegWalk(HostRegHandle(Root)->Key, Path, FALSE);
}

static HOST_REG_VALUE *
HostRegGet(HKEY Root, PCWSTR Path, PCWSTR Name)
{
    HOST_REG_KEY *Key = HostRegKey(Root, Path);

    return Key ? *HostRegValue(Key, Name) : NULL;
}

static void
HostRegSet(HKEY Root, PCWSTR Path, PCWSTR Name, DWORD Type, const void *Data, DWORD Size)
{
    HostRegStore(HostRegWalk(HostRegHandle(Root)->Key, Path, TRUE), Name, Type, Data, Size);
}

static void
HostRegSetString(HKEY Root, PCWSTR Path, PCWSTR Name, PCWSTR Text)
{
    HostRegSet(Root, Path, Name, REG_SZ, Text, (lstrlenW(Text) + 1) * sizeof(WCHAR));
}

static LONG
HostRegOpen(HOST_REG_KEY *Key, REGSAM Access, PHKEY Result)
{
    HOST_REG_HANDLE *Handle = (HOST_REG_HANDLE *)calloc(1, sizeof(*Handle));

    Handle->Key = Key;
    Handle->Access = Access;
    *Result = (HKEY)Handle;
    ++HostRegHandles;
    return ERROR_SUCCESS;
}

static LONG
HostRegAsk(PCSTR Call, HOST_REG_KEY *Key, PCWSTR Name)
{
    return HostRegHook ? HostRegHook(Call, Key, Name) : ERROR_SUCCESS;
}

LONG WINAPI
RegOpenKeyExW(HKEY Key, LPCWSTR Path, DWORD Options, REGSAM Access, PHKEY Result)
{
    HOST_REG_KEY *Found = HostRegWalk(HostRegHandle(Key)->Key, Path, FALSE);
    LONG Error = HostRegAsk("open", HostRegHandle(Key)->Key, Path);

    if (Error == ERROR_SUCCESS)
        Error = Found ? HostRegOpen(Found, Access, Result) : ERROR_FILE_NOT_FOUND;
    return Error;
}

LONG WINAPI
RegCreateKeyExW(HKEY Key, LPCWSTR Path, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                const LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    HOST_REG_KEY *Parent = HostRegHandle(Key)->Key;
    BOOL Found = HostRegWalk(Parent, Path, FALSE) != NULL;
    LONG Error = HostRegAsk("create", Parent, Path);

    if (Error != ERROR_SUCCESS)
        return Error;
    if (Disposition)
        *Disposition = Found ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
    return HostRegOpen(HostRegWalk(Parent, Path, TRUE), Access, Result);
}

LONG WINAPI
RegCloseKey(HKEY Key)
{
    if (((ULONG_PTR)Key & 0xFFFFFFF0) == 0x80000000)
        return ERROR_SUCCESS;
    HOST_CHECK(Key != NULL && HostRegHandles > 0);
    --HostRegHandles;
    free(Key);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    HOST_REG_HANDLE *Handle = HostRegHandle(Key);
    HOST_REG_VALUE *Value = *HostRegValue(Handle->Key, Name);
    LONG Error = Handle->Access & KEY_QUERY_VALUE ? HostRegAsk("query", Handle->Key, Name) : ERROR_ACCESS_DENIED;

    if (Error != ERROR_SUCCESS)
        return Error;
    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = Value->Type;
    if (Data && *Size < Value->Size)
        Error = ERROR_MORE_DATA;
    else if (Data)
        memcpy(Data, Value->Data, Value->Size);
    if (Size)
        *Size = Value->Size;
    return Error;
}

LONG WINAPI
RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    HOST_REG_HANDLE *Handle = HostRegHandle(Key);
    LONG Error = Handle->Access & KEY_SET_VALUE ? HostRegAsk("set", Handle->Key, Name) : ERROR_ACCESS_DENIED;

    if (Error == ERROR_SUCCESS)
        HostRegStore(Handle->Key, Name, Type, Data, Size);
    return Error;
}

LONG WINAPI
RegDeleteValueW(HKEY Key, LPCWSTR Name)
{
    HOST_REG_HANDLE *Handle = HostRegHandle(Key);
    HOST_REG_VALUE **Link = HostRegValue(Handle->Key, Name), *Value = *Link;

    if (!(Handle->Access & KEY_SET_VALUE))
        return ERROR_ACCESS_DENIED;
    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    *Link = Value->Next;
    free(Value->Data);
    free(Value);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Length, LPDWORD Reserved, LPWSTR Class, LPDWORD ClassLength,
              PFILETIME Time)
{
    HOST_REG_HANDLE *Handle = HostRegHandle(Key);
    HOST_REG_KEY *Child;

    if (!(Handle->Access & KEY_ENUMERATE_SUB_KEYS))
        return ERROR_ACCESS_DENIED;
    for (Child = Handle->Key->Child; Child && Index; Child = Child->Next)
        --Index;
    if (!Child)
        return ERROR_NO_MORE_ITEMS;
    if (*Length <= (DWORD)lstrlenW(Child->Name))
        return ERROR_MORE_DATA;
    lstrcpyW(Name, Child->Name);
    *Length = lstrlenW(Name);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    static const DWORD Allowed[] =
    {
        RRF_RT_REG_NONE, RRF_RT_REG_SZ, RRF_RT_REG_EXPAND_SZ, RRF_RT_REG_BINARY, RRF_RT_REG_DWORD, 0, 0, RRF_RT_REG_MULTI_SZ,
        0, 0, 0, RRF_RT_REG_QWORD
    };
    HOST_REG_HANDLE *Handle = HostRegHandle(Key);
    HOST_REG_KEY *Found = HostRegWalk(Handle->Key, Path, FALSE);
    HOST_REG_VALUE *Value;
    LONG Error;

    if (!Found)
        return ERROR_FILE_NOT_FOUND;
    if (!(Handle->Access & KEY_QUERY_VALUE))
        return ERROR_ACCESS_DENIED;
    if ((Error = HostRegAsk("query", Found, Name)) != ERROR_SUCCESS)
        return Error;
    if (!(Value = *HostRegValue(Found, Name)))
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = Value->Type;
    if (Value->Type >= _countof(Allowed) || !(Flags & Allowed[Value->Type]))
        return ERROR_UNSUPPORTED_TYPE;
    if (Data && *Size < Value->Size)
        Error = ERROR_MORE_DATA;
    else if (Data)
        memcpy(Data, Value->Data, Value->Size);
    if (Size)
        *Size = Value->Size;
    return Error;
}

static void
HostRegCopy(HOST_REG_KEY *Source, HOST_REG_KEY *Target)
{
    HOST_REG_VALUE *Value;
    HOST_REG_KEY *Child;

    for (Value = Source->Values; Value; Value = Value->Next)
        HostRegStore(Target, Value->Name, Value->Type, Value->Data, Value->Size);
    for (Child = Source->Child; Child; Child = Child->Next)
        HostRegCopy(Child, HostRegWalk(Target, Child->Name, TRUE));
}

LONG WINAPI
RegCopyTreeW(HKEY Source, LPCWSTR Path, HKEY Target)
{
    HOST_REG_KEY *Found = HostRegWalk(HostRegHandle(Source)->Key, Path, FALSE);
    LONG Error = HostRegAsk("copy", HostRegHandle(Target)->Key, Path);

    if (Error != ERROR_SUCCESS)
        return Error;
    if (!Found)
        return ERROR_FILE_NOT_FOUND;
    HostRegCopy(Found, HostRegHandle(Target)->Key);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegDeleteTreeW(HKEY Key, LPCWSTR Path)
{
    HOST_REG_KEY *Found = HostRegWalk(HostRegHandle(Key)->Key, Path, FALSE);

    if (!Found)
        return ERROR_FILE_NOT_FOUND;
    HostRegRemove(Found, Path && *Path);
    return ERROR_SUCCESS;
}

#ifdef __cplusplus
}
#endif

#endif
