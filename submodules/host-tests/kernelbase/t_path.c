/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths that are made canonical, combined and appended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <ctype.h>
#include <string.h>
#include <windef.h>

#define wcsncmp HostCompare
#define wcsnicmp HostCompareNoCase
#define _wcsnicmp HostCompareNoCase
#define towupper toupper
#define iswalnum isalnum
int __cdecl HostCompare(const WCHAR *First, const WCHAR *Second, size_t Count);
int __cdecl HostCompareNoCase(const WCHAR *First, const WCHAR *Second, size_t Count);
#include "dll/win32/kernelbase/wine/path.c"

int __cdecl HostCompare(const WCHAR *First, const WCHAR *Second, size_t Count)
{
    size_t i;

    for (i = 0; i < Count && First[i] == Second[i] && First[i]; i++);
    return i == Count ? 0 : First[i] - Second[i];
}

int __cdecl HostCompareNoCase(const WCHAR *First, const WCHAR *Second, size_t Count)
{
    size_t i;

    for (i = 0; i < Count && toupper(First[i]) == toupper(Second[i]) && First[i]; i++);
    return i == Count ? 0 : toupper(First[i]) - toupper(Second[i]);
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size)
{
    INT i;

    for (i = 0; i + 1 < Size && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Target;
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source) { return lstrcpynW(Target, Source, lstrlenW(Source) + 1); }
LPWSTR WINAPI lstrcatW(LPWSTR Target, LPCWSTR Source) { lstrcpyW(Target + lstrlenW(Target), Source); return Target; }

static DWORD LastError;
static ULONG Allocations;
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI GetLastError(VOID) { return LastError; }
PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, ULONG_PTR Size)
{
    Allocations++;
    return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size);
}
HLOCAL WINAPI LocalAlloc(UINT Flags, ULONG_PTR Size)
{
    return RtlAllocateHeap(NULL, Flags & LMEM_ZEROINIT ? HEAP_ZERO_MEMORY : 0, Size);
}
BOOLEAN NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Memory)
{
    Allocations -= Memory != NULL;
    free(Memory);
    return TRUE;
}
HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    RtlFreeHeap(NULL, 0, Memory);
    return NULL;
}
HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }

#include "modules/rostests/apitests/shlwapi/pathcases.h"

static WCHAR Path[50000], Result[50000];

static BOOL IsText(const WCHAR *Text, const WCHAR *Expected)
{
    return lstrlenW(Text) == lstrlenW(Expected) && !HostCompare(Text, Expected, lstrlenW(Expected));
}

static VOID CanonicalResults(VOID)
{
    WCHAR *Allocated;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(CanonicalPaths); i++)
    {
        const WCHAR *Text = CanonicalPaths[i].Path, *Expected = CanonicalPaths[i].Expected;
        ULONG Flags = CanonicalPaths[i].Flags;
        BOOL IsDrive = lstrlenW(Text) == 2 && Text[1] == ':' && !Flags;

        HOST_CHECK_MSG(PathCchCanonicalizeEx(Result, 300, Text, Flags) == S_OK && IsText(Result, Expected), "path %u", i);
        HOST_CHECK_MSG(PathAllocCanonicalize(Text, Flags, &Allocated) == S_OK && IsText(Allocated, IsDrive ? Text : Expected),
                       "path %u", i);
        LocalFree(Allocated);
        if (!Flags)
            HOST_CHECK_MSG(PathCanonicalizeW(Result, Text) && IsText(Result, Expected), "path %u", i);
    }
}

static VOID Pairs(VOID)
{
    WCHAR *Allocated;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(PathPairs); i++)
    {
        const WCHAR *First = PathPairs[i].First, *Second = PathPairs[i].Second, *Expected = PathPairs[i].Combined;
        HRESULT Status = Expected ? S_OK : E_INVALIDARG;
        ULONG Flags = PathPairs[i].Flags;

        HOST_CHECK_MSG(PathCchCombineEx(Result, 300, First, Second, Flags) == Status && IsText(Result, Expected ? Expected : L""),
                       "pair %u", i);
        HOST_CHECK_MSG(PathAllocCombine(First, Second, Flags, &Allocated) == Status, "pair %u", i);
        HOST_CHECK_MSG(Expected ? IsText(Allocated, Expected) : !Allocated, "pair %u", i);
        LocalFree(Allocated);
        lstrcpyW(Result, First);
        HOST_CHECK_MSG(PathCchCombineEx(Result, 300, Result, Second, Flags) == Status && IsText(Result, Expected ? Expected : L""),
                       "pair %u in place", i);
        lstrcpyW(Result, First);
        HOST_CHECK_MSG(PathCchAppendEx(Result, 300, Second, Flags) == S_OK && IsText(Result, PathPairs[i].Appended), "pair %u", i);
        if (Flags)
            continue;
        HOST_CHECK_MSG(PathCombineW(Result, First, Second) == (Expected ? Result : NULL) && IsText(Result, Expected ? Expected : L""),
                       "pair %u", i);
        lstrcpyW(Result, First);
        HOST_CHECK_MSG(PathAppendW(Result, Second) && IsText(Result, PathPairs[i].Appended), "pair %u", i);
    }
    HOST_CHECK(PathCchCombineEx(Result, 300, L"dir", L"\\name", 0) == E_INVALIDARG && !*Result);
    HOST_CHECK(PathCchCombineEx(Result, 300, NULL, NULL, 0) == E_INVALIDARG && !*Result);
}

/* The buffers have exactly the size that is given: nothing is written behind them */
static VOID Buffers(VOID)
{
    WCHAR *Exact;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(SmallBuffers); i++)
    {
        Exact = malloc(SmallBuffers[i].Size * sizeof(WCHAR));
        HOST_CHECK_MSG(PathCchCanonicalizeEx(Exact, SmallBuffers[i].Size, SmallBuffers[i].Path, 0) == SmallBuffers[i].Result
                       && IsText(Exact, SmallBuffers[i].Expected), "buffer %u", i);
        free(Exact);
    }
    Result[0] = 'x';
    HOST_CHECK(PathCchCanonicalizeEx(Result, 0, L"a", 0) == E_INVALIDARG && Result[0] == 'x');
    HOST_CHECK(PathCchCanonicalizeEx(Result, PATHCCH_MAX_CCH + 1, L"a", 0) == E_INVALIDARG && !Result[0]);
}

static VOID MakePath(const char *Form)
{
    ULONG Length = 0, Count, i;

    while (*Form)
    {
        if (*Form != '<')
        {
            Path[Length++] = *Form++;
            continue;
        }
        Count = strtoul(Form + 1, (char **)&Form, 10);
        for (i = 0; i < Count; i++)
            Path[Length++] = 'a' + i % 26;
        Form++;
    }
    Path[Length] = 0;
}

static VOID CheckLength(const char *Form, ULONG Size, ULONG Flags, HRESULT Status, INT Length, const WCHAR *Start)
{
    WCHAR *Exact = malloc(Size * sizeof(WCHAR));
    HRESULT Seen;

    MakePath(Form);
    Seen = PathCchCanonicalizeEx(Exact, Size, Path, Flags);
    HOST_CHECK_MSG(Seen == Status, "%s, size %u, flags %#x: result %#x", Form, Size, Flags, (UINT)Seen);
    HOST_CHECK_MSG(lstrlenW(Exact) == Length && !HostCompare(Exact, Start, lstrlenW(Start)), "%s, size %u, flags %#x: %d characters",
                   Form, Size, Flags, lstrlenW(Exact));
    free(Exact);
}

static VOID Lengths(VOID)
{
    static const struct { const char *Path; ULONG Flags; } Room[] =
    {
        { "C:a\\..\\\\srv\\<260>", 1 }, { "\\\\?\\C:a\\..\\\\srv\\<260>", 5 }, { "\\\\a\\..\\..\\C:\\<260>", 1 }, { "..\\C:\\<260>", 0x21 },
        { "..\\\\\\s\\<260>", 0x21 }, { "C:\\<260>", 0x61 }, { "\\\\s\\<260>", 0x30 }, { "C:\\<260>", 0x70 },
    };
    WCHAR *Exact, *Allocated;
    ULONG i, Size;

    for (i = 0; i < ARRAYSIZE(LongPaths); i++)
        CheckLength(LongPaths[i].Path, LongPaths[i].Size, LongPaths[i].Flags, LongPaths[i].Result, LongPaths[i].Length,
                    LongPaths[i].Start);

    /* With each size there is an error or a result that fits */
    for (i = 0; i < ARRAYSIZE(Room); i++)
    {
        MakePath(Room[i].Path);
        for (Size = 255; Size < 290; Size++)
        {
            Exact = malloc(Size * sizeof(WCHAR));
            if (PathCchCanonicalizeEx(Exact, Size, Path, Room[i].Flags) != S_OK)
                HOST_CHECK(!*Exact);
            else
                HOST_CHECK_MSG(lstrlenW(Exact) < (INT)Size, "%s, size %u", Room[i].Path, Size);
            free(Exact);
        }
        HOST_CHECK(PathAllocCanonicalize(Path, Room[i].Flags, &Allocated) == S_OK && lstrlenW(Allocated) > 255);
        LocalFree(Allocated);
    }
}

int main(void)
{
    CanonicalResults();
    Pairs();
    Buffers();
    Lengths();
    HOST_CHECK_MSG(!Allocations, "%u allocations left", Allocations);
    return HOST_CHECK_DONE();
}
