/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared secure formatted stdio test fixture helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef STDIO_SECURE_FORMAT_TESTLIB_H
#define STDIO_SECURE_FORMAT_TESTLIB_H

#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

static inline int SecureFormatNarrowEquals(const char *Actual, size_t ActualCapacity,
                                           const char *Expected)
{
    size_t ExpectedLength = strlen(Expected);

    if (ExpectedLength + 1 > ActualCapacity)
        return FALSE;
    return memcmp(Actual, Expected, ExpectedLength + 1) == 0;
}

static inline int SecureFormatWideEquals(const wchar_t *Actual, size_t ActualCapacity,
                                         const wchar_t *Expected)
{
    size_t ExpectedLength = wcslen(Expected);

    if (ExpectedLength + 1 > ActualCapacity)
        return FALSE;
    return memcmp(Actual, Expected, (ExpectedLength + 1) * sizeof(wchar_t)) == 0;
}

static inline void SecureFormatNarrowDiagnostic(char *Diagnostic, size_t DiagnosticCapacity,
                                                const char *Actual, size_t ActualCapacity)
{
    static const char NoTerminator[] = "<no-nul>";
    size_t Position = 0;
    size_t Index;
    int Terminated = FALSE;

    if (DiagnosticCapacity == 0)
        return;
    for (Index = 0; Index < ActualCapacity; ++Index)
    {
        unsigned char Value = (unsigned char)Actual[Index];

        if (Value == 0)
        {
            Terminated = TRUE;
            break;
        }
        if (Position + 1 >= DiagnosticCapacity)
            break;
        Diagnostic[Position++] = (Value >= 32 && Value <= 126) ? (char)Value : '?';
    }
    if (!Terminated)
    {
        size_t Marker;

        for (Marker = 0; NoTerminator[Marker] != '\0' && Position + 1 < DiagnosticCapacity; ++Marker)
            Diagnostic[Position++] = NoTerminator[Marker];
    }
    Diagnostic[Position] = '\0';
}

static inline void SecureFormatWideDiagnostic(char *Diagnostic, size_t DiagnosticCapacity,
                                              const wchar_t *Actual, size_t ActualCapacity)
{
    static const char NoTerminator[] = "<no-nul>";
    size_t Position = 0;
    size_t Index;
    int Terminated = FALSE;

    if (DiagnosticCapacity == 0)
        return;
    for (Index = 0; Index < ActualCapacity; ++Index)
    {
        wchar_t Value = Actual[Index];

        if (Value == L'\0')
        {
            Terminated = TRUE;
            break;
        }
        if (Position + 1 >= DiagnosticCapacity)
            break;
        Diagnostic[Position++] = (Value >= 32 && Value <= 126) ? (char)Value : '?';
    }
    if (!Terminated)
    {
        size_t Marker;

        for (Marker = 0; NoTerminator[Marker] != '\0' && Position + 1 < DiagnosticCapacity; ++Marker)
            Diagnostic[Position++] = NoTerminator[Marker];
    }
    Diagnostic[Position] = '\0';
}

static inline int CreateSecureFormatTempFile(const char *Tag, char *Path, size_t Capacity)
{
    char TempPath[MAX_PATH];
    DWORD Length;
    unsigned int Attempt;
    int Written;

    Length = GetTempPathA(ARRAYSIZE(TempPath), TempPath);
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
        return FALSE;

    for (Attempt = 0; Attempt < 256; ++Attempt)
    {
        HANDLE File;

        Written = snprintf(Path, Capacity, "%sucrt-securefmt-%s-%lx-%lx-%u.tmp",
                           TempPath, Tag, (unsigned long)GetCurrentProcessId(),
                           (unsigned long)GetTickCount(), Attempt);
        if (Written < 0 || (size_t)Written >= Capacity)
            return FALSE;
        File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            CloseHandle(File);
            return TRUE;
        }
        if (GetLastError() != ERROR_FILE_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static inline FILE *OpenSecureFormatInputFile(const char *Tag, const void *Data,
                                              size_t ElementSize, size_t ElementCount,
                                              char *Path, size_t Capacity)
{
    FILE *Stream;
    size_t Written = 0;
    int CloseResult = EOF;

    if (!CreateSecureFormatTempFile(Tag, Path, Capacity))
    {
        ok(0, "failed to create a secure-format input fixture in the temporary directory\n");
        return NULL;
    }
    Stream = fopen(Path, "wb");
    if (!Stream)
    {
        ok(0, "failed to open the secure-format input fixture for writing\n");
        _unlink(Path);
        return NULL;
    }
    Written = fwrite(Data, ElementSize, ElementCount, Stream);
    CloseResult = fclose(Stream);
    if (Written != ElementCount)
    {
        ok(0, "secure-format input fixture wrote %lu elements, expected %lu\n",
           (unsigned long)Written, (unsigned long)ElementCount);
        _unlink(Path);
        return NULL;
    }
    if (CloseResult != 0)
    {
        ok(0, "secure-format input fixture close failed\n");
        _unlink(Path);
        return NULL;
    }
    Stream = fopen(Path, "rb");
    if (!Stream)
    {
        ok(0, "failed to reopen the secure-format input fixture for reading\n");
        _unlink(Path);
    }
    return Stream;
}

#endif /* STDIO_SECURE_FORMAT_TESTLIB_H */
