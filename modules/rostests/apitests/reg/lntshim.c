/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local reproduction of the lntcmd output boundary for the reg ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The production reg.c uses exactly three lntcmd entry points: CmdLoadString,
 * CmdPrint and CmdWrite.  lntcmd.dll is a host-locked system DLL: its entry
 * point refuses to initialize when the host ntdll is not LiberNT's
 * (sdk/lib/crt/startup/hostcheck.c), so a test binary importing it can never
 * start on the Windows 11 reference.  The ownership contract under test lives
 * in the production sources, not in these output helpers, so the test
 * reproduces the small boundary locally with the same observable semantics:
 * CmdWrite expands line feeds to carriage return/line feed pairs and writes
 * to the console or the file handle, CmdPrint formats into a caller-visible
 * string written the same way.  CmdLoadString is reproduced in ownership.c
 * because its allocation shape is part of the ownership contract under test.
 *
 * Allocations in this file use the plain CRT allocator and are released
 * inside the same function; nothing here crosses into the production code,
 * so the tracker ledger only ever sees the production-side pairing.
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#define SHIM_STACK_CHARS 1024

static VOID
ShimWriteBytes(HANDLE Handle, PCWSTR Text, size_t Count)
{
    /* Mirrors lntcmd!CmdWriteBytes: the console output code page with the
       OEM code page as fallback, narrowing lossy in exactly the same way. */
    UINT CodePage = GetConsoleOutputCP();
    CHAR *Bytes;
    DWORD Written;
    int Length;

    if (!CodePage)
        CodePage = GetOEMCP();
    Length = WideCharToMultiByte(CodePage, 0, Text, (int)Count, NULL, 0, NULL, NULL);
    if (Length <= 0)
        return;
    Bytes = malloc(Length);
    if (!Bytes)
        return;
    WideCharToMultiByte(CodePage, 0, Text, (int)Count, Bytes, Length, NULL, NULL);
    WriteFile(Handle, Bytes, Length, &Written, NULL);
    free(Bytes);
}

VOID
CmdWrite(_In_ DWORD StdHandle, _In_ PCWSTR Text)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    size_t Length, Index, Used = 0;
    PWSTR Expanded;
    DWORD Mode, Written;

    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Text)
        return;
    Length = wcslen(Text);
    if (!Length || Length > MAXLONG / (2 * sizeof(WCHAR)))
        return;
    Expanded = malloc(2 * Length * sizeof(WCHAR));
    if (!Expanded)
        return;
    for (Index = 0; Index < Length; ++Index)
    {
        if (Text[Index] == L'\n')
            Expanded[Used++] = L'\r';
        Expanded[Used++] = Text[Index];
    }
    if (GetConsoleMode(Handle, &Mode))
        WriteConsoleW(Handle, Expanded, (DWORD)Used, &Written, NULL);
    else
        ShimWriteBytes(Handle, Expanded, Used);
    free(Expanded);
}

static VOID
ShimPrintV(DWORD StdHandle, PCWSTR Format, va_list Arguments)
{
    WCHAR Stack[SHIM_STACK_CHARS];
    PWSTR Text = Stack;
    size_t Size = SHIM_STACK_CHARS;
    va_list Copy;
    int Length;

    for (;;)
    {
        va_copy(Copy, Arguments);
        Length = _vsnwprintf(Text, Size, Format, Copy);
        va_end(Copy);
        if (Length >= 0 && (size_t)Length < Size)
            break;
        if (Text != Stack)
            free(Text);
        if (Size >= 1024 * 1024)
            return;
        Size *= 4;
        Text = malloc(Size * sizeof(WCHAR));
        if (!Text)
            return;
    }
    CmdWrite(StdHandle, Text);
    if (Text != Stack)
        free(Text);
}

VOID
CmdPrint(_In_ DWORD StdHandle, _In_ PCWSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    ShimPrintV(StdHandle, Format, Arguments);
    va_end(Arguments);
}
