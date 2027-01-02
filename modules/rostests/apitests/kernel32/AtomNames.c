/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local and global atom names and output lengths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

static void
TestNames(BOOL Global)
{
    ATOM (WINAPI *AddA)(LPCSTR) = Global ? GlobalAddAtomA : AddAtomA;
    ATOM (WINAPI *AddW)(LPCWSTR) = Global ? GlobalAddAtomW : AddAtomW;
    ATOM (WINAPI *FindA)(LPCSTR) = Global ? GlobalFindAtomA : FindAtomA;
    ATOM (WINAPI *FindW)(LPCWSTR) = Global ? GlobalFindAtomW : FindAtomW;
    ATOM (WINAPI *Remove)(ATOM) = Global ? GlobalDeleteAtom : DeleteAtom;
    UINT (WINAPI *NameW)(ATOM, LPWSTR, int) = Global ? GlobalGetAtomNameW : GetAtomNameW;
    UINT (WINAPI *NameA)(ATOM, LPSTR, int) = Global ? GlobalGetAtomNameA : GetAtomNameA;
    WCHAR Wide[257];
    CHAR Ansi[8];
    ATOM Atom, Second;
    UINT Size, Index;
    DWORD Error;

    SetLastError(0xface);
    ok_int(FindW(NULL), 0);
    ok_hex(GetLastError(), 0xface);
    SetLastError(0xface);
    ok_int(FindA((LPCSTR)(ULONG_PTR)0xc000), 0);
    ok_int(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(0xface);
    ok_int(FindW((LPCWSTR)(ULONG_PTR)0xffff), 0);
    ok_int(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(0xface);
    ok_int(AddA(""), 0);
    ok_int(GetLastError(), ERROR_INVALID_NAME);
    SetLastError(0xface);
    ok_int(FindW(L""), 0);
    ok_int(GetLastError(), ERROR_INVALID_NAME);

    ok_int(FindA("#00042"), 42);
    ok_int(FindW(L"#49151"), 49151);
    SetLastError(0xface);
    ok_int(FindW(L"#0"), 0);
    ok_int(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(0xface);
    ok_int(FindA("#49152"), 0);
    ok_int(GetLastError(), ERROR_INVALID_PARAMETER);
    Atom = AddW(L"#00042");
    ok_int(Atom, 42);
    if (Atom) ok_int(Remove(Atom), 0);

    Atom = AddA("#");
    ok(Atom >= 0xc000, "Expected string atom for '#', got %x\n", Atom);
    if (Atom)
    {
        ok_int(FindW(L"#"), Atom);
        ok_int(Remove(Atom), 0);
    }

    for (Index = 0; Index < 256; Index++) Wide[Index] = L'Q';
    Wide[256] = 0;
    SetLastError(0xface);
    ok_int(FindW(Wide), 0);
    ok_int(GetLastError(), Global ? ERROR_INVALID_PARAMETER : ERROR_FILE_NOT_FOUND);
    SetLastError(0xface);
    ok_int(AddW(Wide), 0);
    ok_int(GetLastError(), ERROR_INVALID_PARAMETER);
    Wide[255] = 0;
    Atom = AddW(Wide);
    ok(Atom >= 0xc000, "Expected a 255-character name, got %x\n", Atom);
    if (Atom)
    {
        ok_int(FindW(Wide), Atom);
        ok_int(Remove(Atom), 0);
    }

    Atom = AddW(L"LntAtomNameTest");
    ok(Atom >= 0xc000, "Expected a string atom, got %x\n", Atom);
    if (!Atom) return;

    Second = AddA("LNTATOMNAMETEST");
    ok_int(Second, Atom);
    if (Second) ok_int(Remove(Second), 0);
    ok_int(FindA("lntatomnametest"), Atom);

    for (Index = 0; Index < 8; Index++) Wide[Index] = L'!';
    SetLastError(0xface);
    Size = NameW(Atom, Wide, 0);
    Error = GetLastError();
    ok_int(Size, 0);
    ok_int(Error, ERROR_MORE_DATA);
    ok_int(Wide[0], L'!');

    SetLastError(0xface);
    Size = NameW(Atom, Wide, 3);
    Error = GetLastError();
    ok_int(Size, Global ? 3 : 2);
    ok_hex(Error, 0xface);
    ok_int(Wide[0], L'L');
    ok_int(Wide[1], L'n');
    ok_int(Wide[2], Global ? L't' : 0);
    ok_int(Wide[3], L'!');

    memset(Ansi, '!', sizeof(Ansi));
    SetLastError(0xface);
    Size = NameA(Atom, Ansi, 3);
    Error = GetLastError();
    ok_int(Size, Global ? 0 : 2);
    ok_int(Error, Global ? ERROR_MORE_DATA : 0xface);
    ok_int(Ansi[0], 'L');
    ok_int(Ansi[1], 'n');
    ok_int(Ansi[2], 0);
    ok_int(Ansi[3], '!');
    ok_int(Remove(Atom), 0);
}

START_TEST(AtomNames)
{
    ok(InitAtomTable(37), "Could not initialize the atom table\n");
    TestNames(FALSE);
    ok(GetDesktopWindow() != NULL, "No desktop for global atoms\n");
    TestNames(TRUE);
}
