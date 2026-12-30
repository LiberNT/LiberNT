/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test LoadStringBaseW and LoadStringBaseExW against user32's LoadStringW
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winuser.h>

typedef int (WINAPI *PFN_LOAD_STRING_BASE)(HINSTANCE, UINT, LPWSTR, int);
typedef int (WINAPI *PFN_LOAD_STRING_BASE_EX)(HINSTANCE, UINT, LPWSTR, int, WORD);

static PFN_LOAD_STRING_BASE pLoadStringBaseW;
static PFN_LOAD_STRING_BASE_EX pLoadStringBaseExW;

static void
CompareResourceString(HMODULE Module, UINT Id)
{
    WCHAR Expected[256], Actual[256];
    PCWSTR ExpectedPtr = NULL, ActualPtr = NULL;
    int ExpectedLength, ActualLength;

    ExpectedLength = LoadStringW(Module, Id, Expected, ARRAYSIZE(Expected));
    ActualLength = pLoadStringBaseW(Module, Id, Actual, ARRAYSIZE(Actual));
    ok(ActualLength == ExpectedLength, "id %u: length %d, LoadStringW %d\n", Id, ActualLength, ExpectedLength);
    ok(!wcscmp(Actual, Expected), "id %u: %ls, LoadStringW %ls\n", Id, Actual, Expected);

    ActualLength = pLoadStringBaseExW(Module, Id, Actual, ARRAYSIZE(Actual), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
    ok(ActualLength == ExpectedLength && !wcscmp(Actual, Expected), "id %u, neutral language: %d %ls\n", Id, ActualLength, Actual);

    ExpectedLength = LoadStringW(Module, Id, (LPWSTR)&ExpectedPtr, 0);
    ActualLength = pLoadStringBaseW(Module, Id, (LPWSTR)&ActualPtr, 0);
    ok(ActualLength == ExpectedLength, "id %u, pointer mode: length %d, LoadStringW %d\n", Id, ActualLength, ExpectedLength);
    ok(ActualPtr == ExpectedPtr && ActualPtr != NULL, "id %u, pointer mode: %p, LoadStringW %p\n", Id, ActualPtr, ExpectedPtr);
    ActualPtr = NULL;
    ActualLength = pLoadStringBaseExW(Module, Id, (LPWSTR)&ActualPtr, 0, MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
    ok(ActualLength == ExpectedLength && ActualPtr == ExpectedPtr, "id %u, Ex pointer mode: %d %p\n", Id, ActualLength, ActualPtr);

    if (ExpectedLength >= 3)
    {
        memset(Actual, 0xcc, sizeof(Actual));
        ActualLength = pLoadStringBaseW(Module, Id, Actual, 3);
        ok(ActualLength == 2, "id %u, 3 characters: length %d\n", Id, ActualLength);
        ok(Actual[0] == Expected[0] && Actual[1] == Expected[1] && Actual[2] == 0, "id %u, 3 characters: not truncated as expected\n", Id);
        ok(Actual[3] == 0xcccc, "id %u, 3 characters: wrote past the buffer\n", Id);
    }

    memset(Actual, 0xcc, sizeof(Actual));
    ActualLength = pLoadStringBaseW(Module, Id, Actual, 1);
    ok(ActualLength == 0, "id %u, 1 character: length %d\n", Id, ActualLength);
    ok(Actual[0] == 0 && Actual[1] == 0xcccc, "id %u, 1 character: buffer %04x %04x\n", Id, Actual[0], Actual[1]);
}

START_TEST(LoadStringBase)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    WCHAR Buffer[64];
    UINT Id, Found = 0;
    int Length;

    pLoadStringBaseW = (PFN_LOAD_STRING_BASE)GetProcAddress(Kernel32, "LoadStringBaseW");
    pLoadStringBaseExW = (PFN_LOAD_STRING_BASE_EX)GetProcAddress(Kernel32, "LoadStringBaseExW");
    ok(pLoadStringBaseW != NULL && pLoadStringBaseExW != NULL, "kernel32 does not export LoadStringBaseW/ExW\n");
    if (!pLoadStringBaseW || !pLoadStringBaseExW || !User32)
        return;

    for (Id = 1; Id < 4096 && Found < 4; Id++)
    {
        if (LoadStringW(User32, Id, Buffer, ARRAYSIZE(Buffer)) > 0)
        {
            CompareResourceString(User32, Id);
            Found++;
        }
    }
    ok(Found == 4, "found %u strings in user32\n", Found);

    Buffer[0] = L'x';
    Length = pLoadStringBaseW(User32, 0xfff0, Buffer, ARRAYSIZE(Buffer));
    ok(Length == 0, "missing string: length %d\n", Length);
    ok(Buffer[0] == 0, "missing string: buffer not emptied\n");

    Buffer[0] = L'x';
    Length = pLoadStringBaseW(NULL, 1, Buffer, ARRAYSIZE(Buffer));
    ok(Length == 0, "string from the executable, which has none: length %d\n", Length);

    Length = pLoadStringBaseW(User32, 1, NULL, 10);
    ok(Length == 0, "NULL buffer: length %d\n", Length);

    Buffer[0] = L'x';
    Length = pLoadStringBaseExW(User32, 0xfff0, Buffer, ARRAYSIZE(Buffer), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
    ok(Length == 0 && Buffer[0] == 0, "Ex, missing string: length %d\n", Length);
}
