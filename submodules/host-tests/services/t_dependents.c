/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failure to read the dependencies of any service fails the search for dependent services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/services/dependents.c"
#include "base/services/svchost/registry.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SERVICE_COUNT 4
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: call %u: %s\n", Case, __LINE__, FailedCall, #e); } } while (0)

typedef enum _CALL_KIND
{
    CallOpen,
    CallQuery,
    CallAllocate
} CALL_KIND;

static const WCHAR *Names[SERVICE_COUNT] = { L"Base", L"Middle", L"Top", L"Other" };
static const WCHAR Lists[SERVICE_COUNT][16] = { L"", L"Missing\0Base\0", L"middle\0", L"Missing\0" };
static SERVICE Services[SERVICE_COUNT];
static const char *Case = "";
static unsigned Checks, Failures, Calls, FailedCall, Allocations, OpenKeys, Growing;
static DWORD InjectedError;
static BOOL MissingKey[SERVICE_COUNT];
static DWORD GroupValue[2], GroupType, GroupSize;

LIST_ENTRY ServiceListHead;

static BOOL Fails(CALL_KIND Kind)
{
    return ++Calls == FailedCall;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    if (Fails(CallAllocate))
        return NULL;
    Allocations++;
    return calloc(1, Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    CHECK(Allocations != 0);
    Allocations--;
    free(Memory);
    return TRUE;
}

DWORD ScmOpenServiceKey(LPWSTR Name, REGSAM Access, PHKEY Key)
{
    unsigned i;

    *Key = NULL;
    if (Fails(CallOpen))
        return InjectedError;
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        if (!wcscmp(Name, Names[i]) && !MissingKey[i])
        {
            OpenKeys++;
            *Key = (HKEY)(ULONG_PTR)(i + 1);
            return ERROR_SUCCESS;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    CHECK(OpenKeys != 0);
    OpenKeys--;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    const WCHAR *List;
    DWORD Length = 0;

    if (Key == HKEY_LOCAL_MACHINE)
    {
        if (wcscmp(Name, L"AuthenticationCapabilities") != 0)
            return ERROR_FILE_NOT_FOUND;
        *Type = GroupType;
        if (Data && *Size < GroupSize)
        {
            *Size = GroupSize;
            return ERROR_MORE_DATA;
        }
        if (Data)
            memcpy(Data, GroupValue, GroupSize);
        *Size = GroupSize;
        return ERROR_SUCCESS;
    }

    List = Lists[(ULONG_PTR)Key - 1];
    if (Fails(CallQuery))
        return InjectedError;
    if (!List[0])
        return ERROR_FILE_NOT_FOUND;
    while (List[Length])
        Length += wcslen(List + Length) + 1;
    Length = (Length + 1) * sizeof(WCHAR);
    *Type = REG_MULTI_SZ;
    if (Data && Growing)
    {
        Growing--;
        *Size = Length;
        return ERROR_MORE_DATA;
    }
    if (Data)
    {
        CHECK(*Size >= Length);
        memcpy(Data, List, Length);
    }
    *Size = Length;
    return ERROR_SUCCESS;
}

static DWORD AcpBytes(WCHAR Char)
{
    return Char < 0x80 ? 1 : Char < 0x800 ? 2 : 3;
}

int WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWCH Wide, int WideLength, LPSTR Buffer, int Size,
                               LPCCH Default, LPBOOL Used)
{
    int Needed = 0, i = 0, j;

    CHECK(WideLength == -1);
    do
    {
        Needed += AcpBytes(Wide[i]);
    } while (Wide[i++]);
    if (Size == 0)
        return Needed;
    if (Size < Needed)
        return 0;
    for (j = 0; j < Needed; j++)
        Buffer[j] = j == Needed - 1 ? 0 : 'a';
    return Needed;
}

static void CheckAnsi(const WCHAR *Display, DWORD NameBytes, DWORD Required)
{
    PSERVICE List[1] = { &Services[1] };
    BYTE Buffer[256];
    DWORD Needed = 0, Returned = 0;
    ENUM_SERVICE_STATUS_WIRE *Wire = (ENUM_SERVICE_STATUS_WIRE *)Buffer;

    Services[1].lpDisplayName = (LPWSTR)Display;
    CHECK(ScmPackDependentServices(List, 1, Buffer, Required - 1, FALSE, &Needed, &Returned) == ERROR_MORE_DATA);
    CHECK(Needed == Required);
    CHECK(Returned == 0);
    CHECK(ScmPackDependentServices(List, 1, Buffer, Needed, FALSE, &Needed, &Returned) == ERROR_SUCCESS);
    CHECK(Returned == 1);
    CHECK(Wire->dwDisplayNameOffset == sizeof(*Wire));
    CHECK(Wire->dwServiceNameOffset == sizeof(*Wire) + NameBytes);
}

static DWORD Search(PSERVICE Service, DWORD State, PSERVICE **Found, PDWORD Count)
{
    DWORD Error;

    Calls = 0;
    *Found = (PSERVICE *)1;
    *Count = MAXDWORD;
    Error = ScmGetDependentServices(Service, State, Found, Count);
    CHECK(OpenKeys == 0);
    CHECK(Allocations == (Error == ERROR_SUCCESS ? 1 : 0));
    return Error;
}

static void CheckChain(void)
{
    PSERVICE *Found;
    DWORD Count;

    CHECK(Search(&Services[0], SERVICE_STATE_ALL, &Found, &Count) == ERROR_SUCCESS);
    CHECK(Count == 2);
    if (Count == 2)
    {
        CHECK(Found[0] == &Services[2]);
        CHECK(Found[1] == &Services[1]);
    }
    HeapFree(NULL, 0, Found);
}

static void CheckGroupDword(void)
{
    DWORD Value = 0xdeadbeef;

    Case = "svchost group settings";
    GroupValue[0] = 0x2000;
    GroupType = REG_DWORD;
    GroupSize = sizeof(DWORD);
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationCapabilities", &Value) == ERROR_SUCCESS);
    CHECK(Value == GroupValue[0]);
    GroupValue[0] = 0;
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationCapabilities", &Value) == ERROR_SUCCESS);
    CHECK(Value == 0);
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationLevel", &Value) == ERROR_FILE_NOT_FOUND);
    Value = 0xdeadbeef;
    GroupType = REG_BINARY;
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationCapabilities", &Value) == ERROR_INVALID_DATATYPE);
    CHECK(Value == 0);
    GroupType = REG_DWORD;
    GroupSize = 1;
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationCapabilities", &Value) != ERROR_SUCCESS);
    GroupSize = sizeof(DWORD) + 1;
    CHECK(RegQueryDword(HKEY_LOCAL_MACHINE, L"AuthenticationCapabilities", &Value) == ERROR_MORE_DATA);
}

int main(void)
{
    static const DWORD Errors[] = { ERROR_ACCESS_DENIED, ERROR_NOT_ENOUGH_MEMORY, ERROR_NO_SYSTEM_RESOURCES };
    PSERVICE *Found;
    unsigned i, Total;
    DWORD Count, Error;

    CheckGroupDword();
    InitializeListHead(&ServiceListHead);
    for (i = 0; i < SERVICE_COUNT; i++)
    {
        Services[i].lpServiceName = (LPWSTR)Names[i];
        Services[i].Status.dwCurrentState = SERVICE_STOPPED;
        InsertTailList(&ServiceListHead, &Services[i].ServiceListEntry);
    }
    Services[2].Status.dwCurrentState = SERVICE_RUNNING;

    Case = "chain";
    CheckChain();
    Total = Calls;

    Case = "running dependents behind a stopped one";
    CHECK(Search(&Services[0], SERVICE_ACTIVE, &Found, &Count) == ERROR_SUCCESS);
    CHECK(Count == 1);
    CHECK(Count == 0 || Found[0] == &Services[2]);
    HeapFree(NULL, 0, Found);

    Case = "each call fails";
    for (i = 0; i < ARRAYSIZE(Errors); i++)
    {
        InjectedError = Errors[i];
        for (FailedCall = 1; FailedCall <= Total; FailedCall++)
        {
            Error = Search(&Services[0], SERVICE_ACTIVE, &Found, &Count);
            CHECK(Error == InjectedError || Error == ERROR_NOT_ENOUGH_MEMORY);
            CHECK(Found == NULL);
            CHECK(Count == 0);
            if (Error == ERROR_SUCCESS)
                HeapFree(NULL, 0, Found);
        }
        FailedCall = 0;
    }

    Case = "list grows between the two reads";
    Growing = 2;
    CheckChain();
    CHECK(Growing == 0);

    Case = "service without a key";
    MissingKey[3] = TRUE;
    CheckChain();

    Case = "names that the code page makes longer than UTF-16";
    CheckAnsi(L"\x65e5\x672c\x8a9e\x306e\x30b5\x30fc\x30d3\x30b9", 25, sizeof(ENUM_SERVICE_STATUS_WIRE) + 25 + 14);

    Case = "names that stay shorter in the code page";
    CheckAnsi(L"Display", 8, sizeof(ENUM_SERVICE_STATUS_WIRE) + 16 + 14);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
