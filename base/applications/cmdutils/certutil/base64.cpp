/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CertUtil -encode and -decode verbs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "certutil.h"
#include <wincrypt.h>
#include <stdlib.h>

BOOL read_file(LPCWSTR Path, BYTE **Data, DWORD *Length)
{
    LARGE_INTEGER Size;
    DWORD Read = 0;
    HANDLE File;
    BYTE *Buffer;
    BOOL Ok = FALSE;

    *Data = NULL;
    *Length = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!GetFileSizeEx(File, &Size))
    {
        CloseHandle(File);
        return FALSE;
    }
    if (Size.QuadPart == 0)
    {
        CloseHandle(File);
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (Size.QuadPart >= MAXDWORD)
    {
        CloseHandle(File);
        SetLastError(ERROR_FILE_TOO_LARGE);
        return FALSE;
    }
    Buffer = (BYTE *)malloc(Size.LowPart);
    if (Buffer == NULL)
    {
        CloseHandle(File);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (ReadFile(File, Buffer, Size.LowPart, &Read, NULL))
    {
        Ok = (Read == Size.LowPart);
        if (!Ok)
            SetLastError(ERROR_HANDLE_EOF);
    }
    CloseHandle(File);
    if (!Ok)
    {
        free(Buffer);
        return FALSE;
    }
    *Data = Buffer;
    *Length = Read;
    return TRUE;
}

BOOL write_file(LPCWSTR Path, const void *Data, DWORD Length, DWORD Disposition)
{
    DWORD Written = 0, Error;
    HANDLE File;
    BOOL Ok;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, Disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Data, Length, &Written, NULL);
    if (Ok && Written != Length)
    {
        SetLastError(ERROR_DISK_FULL);
        Ok = FALSE;
    }
    Error = GetLastError();
    CloseHandle(File);
    if (!Ok)
    {
        DeleteFileW(Path);
        SetLastError(Error);
    }
    return Ok;
}

BOOL encode_file(LPCWSTR InFile, LPCWSTR OutFile)
{
    BYTE *Data;
    char *Text = NULL;
    DWORD Length, Chars = 0;
    BOOL Ok;

    if (!read_file(InFile, &Data, &Length))
    {
        certutil_report_failure(L"encode", L"DecodeFile", GetLastError());
        return FALSE;
    }
    ConPrintf(StdOut, L"Input Length = %lu\n", Length);

    Ok = CryptBinaryToStringA(Data, Length, CRYPT_STRING_BASE64HEADER, NULL, &Chars);
    if (Ok)
    {
        Text = (char *)malloc(Chars);
        Ok = (Text != NULL);
        if (!Ok)
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    if (Ok)
        Ok = CryptBinaryToStringA(Data, Length, CRYPT_STRING_BASE64HEADER, Text, &Chars);
    if (Ok)
        Ok = write_file(OutFile, Text, Chars, g_ForceOverwrite ? CREATE_ALWAYS : CREATE_NEW);
    if (Ok)
        ConPrintf(StdOut, L"Output Length = %lu\n", Chars);
    else
        certutil_report_failure(L"encode", L"EncodeToFile", GetLastError());

    free(Text);
    free(Data);
    return Ok;
}

BOOL decode_file(LPCWSTR InFile, LPCWSTR OutFile)
{
    BYTE *Text, *Data = NULL;
    DWORD Length, Needed = 0, Error;
    BOOL Ok;

    if (!read_file(InFile, &Text, &Length))
    {
        certutil_report_failure(L"decode", L"DecodeFile", GetLastError());
        return FALSE;
    }

    Error = ERROR_INVALID_DATA;
    Ok = CryptStringToBinaryA((LPCSTR)Text, Length, CRYPT_STRING_BASE64_ANY, NULL, &Needed, NULL, NULL) &&
         Needed != 0;
    if (Ok)
    {
        Data = (BYTE *)malloc(Needed);
        if (Data == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            Ok = FALSE;
        }
        else
        {
            Ok = CryptStringToBinaryA((LPCSTR)Text, Length, CRYPT_STRING_BASE64_ANY, Data, &Needed, NULL, NULL);
        }
    }
    if (!Ok)
    {
        free(Data);
        free(Text);
        certutil_report_failure(L"decode", L"DecodeFile", Error);
        return FALSE;
    }

    ConPrintf(StdOut, L"Input Length = %lu\n", Length);
    Ok = write_file(OutFile, Data, Needed, g_ForceOverwrite ? CREATE_ALWAYS : CREATE_NEW);
    if (Ok)
        ConPrintf(StdOut, L"Output Length = %lu\n", Needed);
    else
        certutil_report_failure(L"decode", L"EncodeToFile", GetLastError());

    free(Data);
    free(Text);
    return Ok;
}
