/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check association command ownership when expansion allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

namespace
{
typedef int32_t HRESULT;
typedef uint32_t DWORD;
typedef wchar_t WCHAR, *LPWSTR;
typedef const WCHAR *LPCWSTR;

const HRESULT S_OK = 0;
const HRESULT E_OUTOFMEMORY = (HRESULT)0x8007000e;

#define FAILED_UNEXPECTEDLY(hr) ((hr) < 0)
#define HRESULT_FROM_WIN32(code) ((HRESULT)(0x80070000u | (code)))
#define ERROR_FILE_NOT_FOUND 2
#define HeapAlloc(heap, flags, size) Allocate(size)
#define HeapFree(heap, flags, ptr) Free(ptr)
#define SearchPathW(dir, file, ext, size, path, part) FindFile(file, size, path)
#define strchrW wcschr

static WCHAR Blocks[2][64];
static unsigned int Allocations, Frees[2], FailAt, Queries, Expansions, Searches;

static void *Allocate(size_t Size)
{
    if (Size > sizeof(Blocks[0]) || Allocations >= 2)
        abort();
    ++Allocations;
    return Allocations == FailAt ? NULL : Blocks[Allocations - 1];
}

static void Free(void *Pointer)
{
    if (Pointer == Blocks[0])
        ++Frees[0];
    else if (Pointer == Blocks[1])
        ++Frees[1];
    else
        abort();
}

struct NullDestination {};

static DWORD ExpandEnvironmentStringsW(LPCWSTR Command, LPWSTR Buffer, DWORD Capacity)
{
    if (Command != Blocks[0] || Frees[0])
        abort();
    DWORD Required = static_cast<DWORD>(wcslen(Command) + 1);
    if (!Capacity)
    {
        ++Queries;
        return Required;
    }
    ++Expansions;
    if (!Buffer)
        throw NullDestination();
    if (Buffer != Blocks[1] || Capacity < Required)
        abort();
    memcpy(Buffer, Command, Required * sizeof(WCHAR));
    return Required;
}

static DWORD FindFile(LPCWSTR Command, DWORD Capacity, LPWSTR Path)
{
    ++Searches;
    DWORD Length = static_cast<DWORD>(wcslen(Command));
    if (Length >= Capacity)
        abort();
    memcpy(Path, Command, (Length + 1) * sizeof(WCHAR));
    return Length;
}

class CQueryAssociations
{
    HRESULT GetCommand(LPCWSTR, WCHAR **Command)
    {
        static const WCHAR Value[] = L"\"reader.exe\" %1";
        *Command = static_cast<WCHAR *>(Allocate(sizeof(Value)));
        if (!*Command)
            return E_OUTOFMEMORY;
        memcpy(*Command, Value, sizeof(Value));
        return S_OK;
    }

public:
    HRESULT GetExecutable(LPCWSTR, LPWSTR, DWORD, DWORD *);
};

#include "association_command.inc"

static void CheckCommand(unsigned int Failure)
{
    CQueryAssociations Query;
    WCHAR Path[64] = L"untouched";
    DWORD Length = 64;
    HRESULT Result = S_OK;
    bool Returned = true;
    FailAt = Failure;
    Allocations = Frees[0] = Frees[1] = Queries = Expansions = Searches = 0;
    try
    {
        Result = Query.GetExecutable(NULL, Path, 64, &Length);
    }
    catch (const NullDestination &)
    {
        Returned = false;
    }
    HOST_CHECK(Allocations == (Failure == 1 ? 1u : 2u));
    HOST_CHECK(Returned && Result == (Failure ? E_OUTOFMEMORY : S_OK));
    HOST_CHECK(Frees[0] == (Failure == 1 ? 0u : 1u));
    HOST_CHECK(Frees[1] == (Failure ? 0u : 1u));
    HOST_CHECK(Queries == (Failure == 1 ? 0u : 1u));
    HOST_CHECK(Expansions == (Failure ? 0u : 1u));
    HOST_CHECK(Searches == (Failure ? 0u : 1u));
    HOST_CHECK(wcscmp(Path, Failure ? L"untouched" : L"reader.exe") == 0);
    HOST_CHECK(Length == (Failure ? 64 : wcslen(L"reader.exe")));
}
}

int main()
{
    CheckCommand(1);
    CheckCommand(2);
    CheckCommand(0);
    return HOST_CHECK_DONE();
}
