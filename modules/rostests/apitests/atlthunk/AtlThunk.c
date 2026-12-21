/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the window procedure thunks of atlthunk.dll
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <atlthunk.h>

static UINT LastMessage;
static WPARAM LastWParam;
static LPARAM LastLParam;

static LRESULT CALLBACK AddOne(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LastMessage = Message;
    LastWParam = WParam;
    LastLParam = LParam;
    return (LRESULT)Window + 1;
}

static LRESULT CALLBACK AddTwo(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return (LRESULT)Window + 2;
}

static void TestThunks(AtlThunkData_t *First, AtlThunkData_t *Second)
{
    AtlThunkData_t *Third;
    WNDPROC FirstCode, SecondCode, ThirdCode;
    MEMORY_BASIC_INFORMATION Info;
    SIZE_T Size;

    FirstCode = AtlThunk_DataToCode(First);
    SecondCode = AtlThunk_DataToCode(Second);
    ok(FirstCode != NULL && SecondCode != NULL, "AtlThunk_DataToCode returned %p and %p\n", FirstCode, SecondCode);
    if (FirstCode == NULL || SecondCode == NULL)
    {
        AtlThunk_FreeData(First);
        AtlThunk_FreeData(Second);
        return;
    }
    ok(FirstCode != SecondCode, "two thunks share their code\n");
    ok(AtlThunk_DataToCode(First) == FirstCode, "the code of a thunk moved\n");

    Size = VirtualQuery(FirstCode, &Info, sizeof(Info));
    ok(Size == sizeof(Info), "VirtualQuery failed with %lu\n", GetLastError());
    if (Size != sizeof(Info))
    {
        AtlThunk_FreeData(First);
        AtlThunk_FreeData(Second);
        return;
    }
    ok(Info.State == MEM_COMMIT, "the thunk code is in memory of state %#lx\n", Info.State);
    ok(Info.Protect == PAGE_EXECUTE_READ, "the thunk code is in memory protected %#lx\n", Info.Protect);

    AtlThunk_InitData(First, AddOne, 100);
    ok(FirstCode((HWND)0x1234, 0x401, 0x5678, 0x9abc) == 101, "the thunk did not replace the window handle with its argument\n");
    ok(LastMessage == 0x401 && LastWParam == 0x5678 && LastLParam == 0x9abc,
       "the thunk passed message %#x, wParam %#Ix, lParam %#Ix\n", LastMessage, LastWParam, (UINT_PTR)LastLParam);

    AtlThunk_InitData(First, AddTwo, 200);
    ok(FirstCode(NULL, 0, 0, 0) == 202, "a thunk initialized again kept its first procedure or argument\n");

    AtlThunk_InitData(Second, AddOne, 300);
    ok(SecondCode(NULL, 0, 0, 0) == 301, "the second thunk does not call its own procedure\n");
    ok(FirstCode(NULL, 0, 0, 0) == 202, "initializing the second thunk changed the first one\n");

    AtlThunk_FreeData(First);
    ok(SecondCode(NULL, 0, 0, 0) == 301, "freeing one thunk broke another one\n");

    Third = AtlThunk_AllocateData();
    ok(Third != NULL, "AtlThunk_AllocateData after a free returned NULL\n");
    if (Third != NULL)
    {
        ThirdCode = AtlThunk_DataToCode(Third);
        ok(ThirdCode != NULL, "AtlThunk_DataToCode after a free returned NULL\n");
        if (ThirdCode != NULL)
        {
            AtlThunk_InitData(Third, AddOne, (SIZE_T)-2);
            ok(ThirdCode(NULL, 0, 0, 0) == (LRESULT)-1, "a thunk with the largest argument returned the wrong value\n");
            ok(SecondCode(NULL, 0, 0, 0) == 301, "a new thunk changed an older one\n");
        }
        AtlThunk_FreeData(Third);
    }
    AtlThunk_FreeData(Second);
}

START_TEST(AtlThunk)
{
    AtlThunkData_t *First, *Second;

    First = AtlThunk_AllocateData();
    Second = AtlThunk_AllocateData();
    ok(First != NULL && Second != NULL, "AtlThunk_AllocateData returned %p and %p\n", First, Second);
    ok(First != Second, "two allocations returned the same thunk\n");
    if (First == NULL || Second == NULL || First == Second)
    {
        if (First != NULL)
            AtlThunk_FreeData(First);
        if (Second != NULL && Second != First)
            AtlThunk_FreeData(Second);
        return;
    }
    TestThunks(First, Second);
}
