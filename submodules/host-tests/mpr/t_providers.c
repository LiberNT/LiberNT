/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when mpr loads the network providers, also when two threads do it together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define WIN32_LEAN_AND_MEAN
#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>
#include <windef.h>
#include <hostcheck.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(Array) ARRAYSIZE(Array)
#endif
static LONG Blocks;
static void *TestAlloc(size_t Size) { Blocks++; return calloc(1, Size); }
static void TestFree(void *Block) { Blocks -= Block != NULL; free(Block); }
static WCHAR *TestFind(const WCHAR *Text, WCHAR Char)
{
    for (; *Text != Char; Text++)
        if (!*Text)
            return NULL;
    return (WCHAR *)Text;
}
#define malloc(Size) TestAlloc(Size)
#define calloc(Count, Size) TestAlloc((Count) * (Size))
#define free TestFree
#define wcschr TestFind
#define swprintf(Out, ...) ((Out)[0] = 0)
#include "dll/win32/mpr/wnet.c"
#undef malloc
#undef calloc
#undef free
#undef wcschr
#undef swprintf

static HKEY const OrderKey = (HKEY)(ULONG_PTR)0x10, ServiceKey = (HKEY)(ULONG_PTR)0x20;
static HMODULE const Library = (HMODULE)(ULONG_PTR)0x30;
static const WCHAR ProviderName[] = L"Test Network";
static LONG Keys, Loads, Frees;
static BOOL HaveOrder, SecondThread;
static PWNetProviderTable SecondTable;

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpyW(LPWSTR Out, LPCWSTR Text) { return memcpy(Out, Text, (lstrlenW(Text) + 1) * sizeof(WCHAR)); }

void WINAPI SetLastError(DWORD Error) { }

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Name[0] && !HaveOrder)
        return ERROR_FILE_NOT_FOUND;
    *Result = Name[0] ? OrderKey : ServiceKey;
    Keys++;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    Keys--;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    const WCHAR *Value = Key == ServiceKey && Name[0] == L'N' ? ProviderName : L"test";

    if (Type)
        *Type = REG_SZ;
    *Size = (lstrlenW(Value) + 1) * sizeof(WCHAR);
    if (Data)
        memcpy(Data, Value, *Size);
    return ERROR_SUCCESS;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Size)
{
    HOST_CHECK(Instance == Library);
    *(LPCWSTR *)Buffer = L"All";
    return 3;
}

static DWORD APIENTRY GetCaps(DWORD Index) { return Index == WNNC_NET_TYPE ? WNNC_NET_LANMAN : 0; }

FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name) { return strcmp(Name, "NPGetCaps") ? NULL : (FARPROC)GetCaps; }

static BOOL
FindsProvider(void)
{
    WCHAR Name[32] = { 0 };
    DWORD Size = ARRAYSIZE(Name);

    return WNetGetProviderNameW(WNNC_NET_LANMAN, Name, &Size) == WN_SUCCESS && !memcmp(Name, ProviderName, sizeof(ProviderName));
}

HMODULE WINAPI LoadLibraryW(LPCWSTR Name)
{
    Loads++;
    if (SecondThread)
    {
        SecondThread = FALSE;
        HOST_CHECK(FindsProvider());
        SecondTable = providerTable;
        HOST_CHECK(SecondTable != NULL);
    }
    return Library;
}

BOOL WINAPI FreeLibrary(HMODULE Module)
{
    HOST_CHECK(Module == Library);
    Frees++;
    return TRUE;
}

int
main(void)
{
    /* loading mpr itself reads no list and loads no provider */
    HaveOrder = TRUE;
    wnetInit(Library);
    HOST_CHECK(Loads == 0 && Keys == 0 && Blocks == 0);
    wnetFree();
    HOST_CHECK(Frees == 0);

    /* the first call loads them, the next ones use what is there */
    HOST_CHECK(FindsProvider() && FindsProvider());
    HOST_CHECK(Loads == 1 && Frees == 0 && Keys == 0);
    wnetFree();
    HOST_CHECK(Frees == 1 && Blocks == 0 && !providerTable);

    /* a second thread is done while the first still loads: its table stays, and the other one goes away */
    Loads = Frees = 0;
    SecondThread = TRUE;
    HOST_CHECK(FindsProvider());
    HOST_CHECK(Loads == 2 && Frees == 1 && Keys == 0);
    HOST_CHECK(SecondTable && providerTable == SecondTable && providerTable->numProviders == 1);
    wnetFree();
    HOST_CHECK(Frees == 2 && Blocks == 0);

    /* without a list there is no network, and nothing is left behind */
    Loads = Frees = 0;
    HaveOrder = FALSE;
    HOST_CHECK(!FindsProvider());
    HOST_CHECK(Loads == 0 && Frees == 0 && Keys == 0 && Blocks == 0 && !providerTable);
    return HOST_CHECK_DONE();
}
