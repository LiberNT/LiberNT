/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the buffer sizes of Url* functions around and above INTERNET_MAX_URL_LENGTH
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlwapi.h>
#include <wininet.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_TEXT 30000
#define REGION_SIZE 0x20000
#define GUARD_SIZE 0x1000
#define FILL 0xCC

typedef enum _URL_FUNCTION
{
    CombineFunction,
    ApplySchemeFunction,
    GetPartFunction,
} URL_FUNCTION;

typedef struct _URL_CASE
{
    PCSTR Name;
    URL_FUNCTION Function;
    DWORD Flags;
    PCSTR Input[3];
    PCSTR Relative[3];
    PCSTR Expected[3];
    BOOL VerbatimRelative;
} URL_CASE;

/* The middle string of each text is repeated */
static const URL_CASE Cases[] =
{
    { "relative", CombineFunction, 0, { "http://a.example/dir/file" }, { "", "r", "" },
      { "http://a.example/dir/", "r", "" } },
    { "root", CombineFunction, 0, { "http://a.example/dir/file" }, { "/", "r", "" }, { "http://a.example/", "r", "" } },
    { "host", CombineFunction, 0, { "http://a.example/dir/file" }, { "//h/", "r", "" }, { "http://h/", "r", "" } },
    { "scheme", CombineFunction, 0, { "http://a.example/dir/file" }, { "data:,", "r", "" }, { "data:,", "r", "" }, TRUE },
    { "drive", CombineFunction, 0, { "file:///c:/dir/file" }, { "c:\\", "r", "" }, { "file:///c:/", "r", "" } },
    { "spaces", CombineFunction, URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO, { "http://a.example/dir/file" },
      { "q", " ", "q" }, { "http://a.example/dir/q", "%20", "q" } },
    { "base", CombineFunction, 0, { "http://a.example/", "b", "/file" }, { "x" }, { "http://a.example/", "b", "/x" } },
    { "fragment", CombineFunction, 0, { "http://a.example/", "b", "/file" }, { "#x" },
      { "http://a.example/", "b", "/file#x" } },
    { "nobase", CombineFunction, 0, { "nobase", "b", "" }, { "x" }, { "x" }, TRUE },
    { "guess", ApplySchemeFunction, URL_APPLY_GUESSSCHEME, { "www.", "r", ".com/x" }, { "" },
      { "http://www.", "r", ".com/x" } },
    { "default", ApplySchemeFunction, URL_APPLY_DEFAULT, { "", "r", ".com/x" }, { "" }, { "http://", "r", ".com/x" } },
    { "query", GetPartFunction, URL_PART_QUERY, { "http://a.example/?", "q", "" }, { "" }, { "", "q", "" } },
};

static const ULONG Repeats[] =
{
    10, INTERNET_MAX_URL_LENGTH - 24, INTERNET_MAX_URL_LENGTH - 23, INTERNET_MAX_URL_LENGTH - 22,
    INTERNET_MAX_URL_LENGTH - 21, INTERNET_MAX_URL_LENGTH - 20, INTERNET_MAX_URL_LENGTH - 1, INTERNET_MAX_URL_LENGTH,
    INTERNET_MAX_URL_LENGTH + 1, 4000, 3 * INTERNET_MAX_URL_LENGTH - 21, 3 * INTERNET_MAX_URL_LENGTH + 1, 9000
};

static PBYTE Region;

static void BuildText(PSTR Text, const PCSTR *Parts, ULONG Repeat)
{
    ULONG i;

    strcpy(Text, Parts[0]);
    if (!Parts[1])
        return;
    Text += strlen(Text);
    for (i = 0; i < Repeat; i++)
    {
        strcpy(Text, Parts[1]);
        Text += strlen(Text);
    }
    strcpy(Text, Parts[2]);
}

static PVOID GuardedBuffer(SIZE_T Bytes)
{
    memset(Region, FILL, REGION_SIZE);
    return Region + REGION_SIZE - Bytes;
}

static BOOL IsUntouched(const void *End)
{
    const BYTE *Byte;

    for (Byte = Region; Byte < (const BYTE *)End; Byte++)
    {
        if (*Byte != FILL)
            return FALSE;
    }
    return TRUE;
}

static HRESULT CallFunction(const URL_CASE *Case, BOOL Wide, PCSTR Input, PCSTR Relative, PVOID Out, PDWORD Length)
{
    static WCHAR InputW[MAX_TEXT], RelativeW[MAX_TEXT];

    if (!Wide)
    {
        if (Case->Function == CombineFunction)
            return UrlCombineA(Input, Relative, Out, Length, Case->Flags);
        if (Case->Function == ApplySchemeFunction)
            return UrlApplySchemeA(Input, Out, Length, Case->Flags);
        return UrlGetPartA(Input, Out, Length, Case->Flags, 0);
    }

    MultiByteToWideChar(CP_ACP, 0, Input, -1, InputW, ARRAYSIZE(InputW));
    MultiByteToWideChar(CP_ACP, 0, Relative, -1, RelativeW, ARRAYSIZE(RelativeW));
    if (Case->Function == CombineFunction)
        return UrlCombineW(InputW, RelativeW, Out, Length, Case->Flags);
    if (Case->Function == ApplySchemeFunction)
        return UrlApplySchemeW(InputW, Out, Length, Case->Flags);
    return UrlGetPartW(InputW, Out, Length, Case->Flags, 0);
}

static void CheckBuffer(const URL_CASE *Case, BOOL Wide, PCSTR Input, PCSTR Relative, PCSTR Expected, DWORD Size)
{
    static WCHAR ExpectedW[MAX_TEXT];
    SIZE_T CharSize = Wide ? sizeof(WCHAR) : sizeof(CHAR);
    DWORD Needed = strlen(Expected) + 1, Length = Size;
    PBYTE Buffer = GuardedBuffer(Size * CharSize);
    HRESULT Result;
    BOOL Equal;

    winetest_push_context("size %lu", Size);
    Result = CallFunction(Case, Wide, Input, Relative, Buffer, &Length);
    if (Size < Needed)
    {
        ok(Result == E_POINTER, "Result %#lx\n", Result);
        ok(Length == Needed, "Length %lu, expected %lu\n", Length, Needed);
        ok(IsUntouched(Buffer + Size * CharSize), "The buffer was changed\n");
    }
    else
    {
        MultiByteToWideChar(CP_ACP, 0, Expected, -1, ExpectedW, ARRAYSIZE(ExpectedW));
        Equal = !memcmp(Buffer, Wide ? (const void *)ExpectedW : (const void *)Expected, Needed * CharSize);
        ok(Result == S_OK, "Result %#lx\n", Result);
        ok(Length == Needed - 1, "Length %lu, expected %lu\n", Length, Needed - 1);
        ok(Equal, "Wrong text\n");
        ok(IsUntouched(Buffer), "The memory before the buffer was changed\n");
    }
    winetest_pop_context();
}

static void CheckNullBuffer(const URL_CASE *Case, BOOL Wide, PCSTR Input, PCSTR Relative, PCSTR Expected)
{
    DWORD Needed = strlen(Expected) + 1, Length = 0;
    HRESULT Result;

    Result = CallFunction(Case, Wide, Input, Relative, NULL, &Length);
    ok(Result == E_POINTER, "Result %#lx\n", Result);
    ok(Length == Needed, "Length %lu, expected %lu\n", Length, Needed);

    Length = Needed + 10;
    Result = CallFunction(Case, Wide, Input, Relative, NULL, &Length);
    if (!Wide)
        ok(Result == E_POINTER, "Result %#lx\n", Result);
    else if (!Case->VerbatimRelative)
        ok(Result == S_OK, "Result %#lx\n", Result);
    ok(Length == Needed, "Length %lu, expected %lu\n", Length, Needed);
}

static void RunCase(const URL_CASE *Case, BOOL Wide)
{
    static CHAR Input[MAX_TEXT], Relative[MAX_TEXT], Expected[MAX_TEXT];
    DWORD Needed;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Repeats); i++)
    {
        winetest_push_context("repeat %lu", Repeats[i]);
        BuildText(Input, Case->Input, Repeats[i]);
        BuildText(Relative, Case->Relative, Repeats[i]);
        BuildText(Expected, Case->Expected, Repeats[i]);
        Needed = strlen(Expected) + 1;

        if (Case->Function == CombineFunction)
            CheckNullBuffer(Case, Wide, Input, Relative, Expected);
        CheckBuffer(Case, Wide, Input, Relative, Expected, 1);
        CheckBuffer(Case, Wide, Input, Relative, Expected, Needed - 1);
        CheckBuffer(Case, Wide, Input, Relative, Expected, Needed);
        CheckBuffer(Case, Wide, Input, Relative, Expected, Needed + 1);
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "The heap is damaged\n");
        winetest_pop_context();
    }
}

START_TEST(UrlBounds)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 64];
    DWORD OldProtect;
    PSTR *Argv;
    BOOL Wide, Ret;
    ULONG i;

    if (winetest_get_mainargs(&Argv) >= 4)
    {
        Region = VirtualAlloc(NULL, REGION_SIZE + GUARD_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        ok(Region != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
        if (!Region)
            return;
        VirtualProtect(Region + REGION_SIZE, GUARD_SIZE, PAGE_NOACCESS, &OldProtect);
        for (i = 0; i < ARRAYSIZE(Cases); i++)
        {
            if (!strcmp(Argv[2], Cases[i].Name))
                RunCase(&Cases[i], *Argv[3] == 'W');
        }
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        for (Wide = FALSE; Wide <= TRUE; Wide++)
        {
            winetest_push_context("%s %c", Cases[i].Name, Wide ? 'W' : 'A');
            sprintf(Command, "\"%s\" UrlBounds %s %c", Argv[0], Cases[i].Name, Wide ? 'W' : 'A');
            Ret = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
            ok(Ret, "CreateProcess failed with %lu\n", GetLastError());
            if (Ret)
            {
                winetest_wait_child_process(Process.hProcess);
                CloseHandle(Process.hThread);
                CloseHandle(Process.hProcess);
            }
            winetest_pop_context();
        }
    }
}
