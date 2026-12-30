/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The search for a cached icon ends when its parameters cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/cursoricon.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

PRTL_ATOM_TABLE gAtomTable;
static PROCESSINFO Process;
static int Entered;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

NTSTATUS NTAPI ProbeAndCaptureUnicodeStringOrAtom(PUNICODE_STRING pustrOut, PUNICODE_STRING pustrUnsafe)
{
    *pustrOut = *pustrUnsafe;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlLookupAtomInAtomTable(PRTL_ATOM_TABLE AtomTable, PWSTR AtomName, PRTL_ATOM Atom)
{
    *Atom = 5;
    return STATUS_SUCCESS;
}

VOID APIENTRY EngSetLastError(ULONG iError)
{
}

VOID FASTCALL SetLastNtError(NTSTATUS Status)
{
}

VOID FASTCALL UserEnterShared(VOID)
{
    Entered++;
}

VOID FASTCALL UserLeave(VOID)
{
}

int main(void)
{
    static FINDEXISTINGCURICONPARAM Good = { TRUE, 32, 32 };
    static CURICON_OBJECT Cached;
    static WCHAR ModuleName[] = L"m";
    UNICODE_STRING Module = { 2, 4, ModuleName }, Resource = { 0, 0, (PWSTR)(ULONG_PTR)0x10 };
    size_t Page = getpagesize();
    FINDEXISTINGCURICONPARAM *Bad = mmap(NULL, Page, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
    HICON Found;

    Cached.atomModName = 5;
    Cached.strName.Buffer = (PWSTR)(ULONG_PTR)0x10;
    Cached.rt = (USHORT)(ULONG_PTR)RT_ICON;
    Cached.head.h = (HANDLE)0x1234;
    Cached.bpp = 32;
    Cached.cx = Cached.cy = 32;
    Process.pCursorCache = &Cached;
    Found = NtUserFindExistingCursorIcon(&Module, &Resource, &Good);
    HOST_CHECK_MSG(Found == (HICON)0x1234, "a cached icon was not found");
    Entered = 0;
    Found = NtUserFindExistingCursorIcon(&Module, &Resource, Bad);
    HOST_CHECK_MSG(Found == NULL, "parameters that cannot be read found an icon");
    HOST_CHECK_MSG(Entered == 0, "parameters that cannot be read started a search");
    return HOST_CHECK_DONE();
}
