/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A software device never has new IDs in the registry without a request to choose its driver again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/services/umpnpmgr/swdevice.c"
#include <stdio.h>
#include <stdlib.h>

static int Checks, Failures, Allocations;

#define CHECK_MSG(Condition, ...) do { Checks++; if (!(Condition)) { Failures++; \
    printf("%s:%d: %s: ", __FILE__, __LINE__, #Condition); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK(Condition) CHECK_MSG(Condition, "check failed")

typedef struct _VALUE
{
    WCHAR Name[32];
    DWORD Type, Size;
    BYTE Data[128];
} VALUE;

static const WCHAR OldIds[] = L"OLD\0", NewIds[] = L"NEW\0", OldCompatible[] = L"OLD_C\0", NewCompatible[] = L"NEW_C\0";
static VALUE Values[12], Before[12];
static int Calls, FailCall;
HKEY hEnumKey = (HKEY)&Values;

static BOOL Fails(void)
{
    return Calls++ == FailCall;
}

static VALUE *Find(LPCWSTR Name)
{
    int i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        if (!_wcsicmp(Values[i].Name, Name))
            return &Values[i];
    }
    return NULL;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            CONST LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    (void)Key; (void)Name; (void)Reserved; (void)Class; (void)Options; (void)Access; (void)Security; (void)Disposition;
    *Result = (HKEY)&Values;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { (void)Key; return ERROR_SUCCESS; }

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    VALUE *Value = Find(Name);

    (void)Key; (void)Reserved;
    if (Fails())
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = Value->Type;
    if (Data)
    {
        CHECK(*Size >= Value->Size);
        memcpy(Data, Value->Data, Value->Size);
    }
    *Size = Value->Size;
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, CONST BYTE *Data, DWORD Size)
{
    VALUE *Value = Find(Name);

    (void)Key; (void)Reserved;
    if (Fails())
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!Value)
        Value = Find(L"");
    CHECK(Value && Size <= sizeof(Value->Data));
    wcscpy(Value->Name, Name);
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteValueW(HKEY Key, LPCWSTR Name)
{
    VALUE *Value = Find(Name);

    (void)Key;
    if (Fails())
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    memset(Value, 0, sizeof(*Value));
    return ERROR_SUCCESS;
}

HANDLE WINAPI GetProcessHeap(void) { return (HANDLE)&Values; }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    if (Fails())
        return NULL;
    Allocations++;
    return malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    (void)Heap; (void)Flags;
    Allocations--;
    free(Memory);
    return TRUE;
}

static LONG Write(PCWSTR Ids, DWORD IdsLength, PCWSTR Compatible, DWORD CompatibleLength)
{
    return WriteDeviceInstance(L"SWD\\TEST\\1", Ids, IdsLength, Compatible, CompatibleLength, 0, NULL, NULL);
}

static BOOL Requested(void)
{
    VALUE *Flags = Find(L"ConfigFlags");

    return Flags && (*(DWORD *)Flags->Data & CONFIGFLAG_REINSTALL);
}

static BOOL IdsAre(const VALUE *Old, LPCWSTR Name)
{
    VALUE *Value = Find(Name);
    int i;

    for (i = 0; i < ARRAYSIZE(Before) && _wcsicmp(Old[i].Name, Name); i++);
    return i < ARRAYSIZE(Before) && Value && !memcmp(Value, &Old[i], sizeof(*Value));
}

static void Check(PCSTR Name, PCWSTR Ids, DWORD IdsLength, PCWSTR Compatible, DWORD CompatibleLength, BOOL Request)
{
    LONG Error;
    int Count;

    memset(Values, 0, sizeof(Values));
    FailCall = -1;
    CHECK(Write(OldIds, ARRAYSIZE(OldIds), OldCompatible, ARRAYSIZE(OldCompatible)) == ERROR_SUCCESS);
    CHECK(!Requested());
    memcpy(Before, Values, sizeof(Before));

    Calls = 0;
    CHECK(Write(Ids, IdsLength, Compatible, CompatibleLength) == ERROR_SUCCESS);
    CHECK_MSG(Requested() == Request, "%s: requested %d", Name, Requested());
    Count = Calls;

    for (FailCall = 0; FailCall < Count; FailCall++)
    {
        memcpy(Values, Before, sizeof(Values));
        Calls = 0;
        Error = Write(Ids, IdsLength, Compatible, CompatibleLength);
        CHECK_MSG(Requested() || (IdsAre(Before, L"HardwareID") && IdsAre(Before, L"CompatibleIDs")),
                       "%s, failure %d: new IDs without a request, error %ld", Name, FailCall, (long)Error);
        CHECK_MSG(Allocations == 0, "%s, failure %d: memory is left", Name, FailCall);
    }
}

int main(void)
{
    Check("the same IDs", OldIds, ARRAYSIZE(OldIds), OldCompatible, ARRAYSIZE(OldCompatible), FALSE);
    Check("another hardware ID", NewIds, ARRAYSIZE(NewIds), OldCompatible, ARRAYSIZE(OldCompatible), TRUE);
    Check("another compatible ID", OldIds, ARRAYSIZE(OldIds), NewCompatible, ARRAYSIZE(NewCompatible), TRUE);
    Check("both", NewIds, ARRAYSIZE(NewIds), NewCompatible, ARRAYSIZE(NewCompatible), TRUE);
    Check("no hardware ID", NULL, 0, OldCompatible, ARRAYSIZE(OldCompatible), TRUE);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
