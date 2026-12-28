/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names of the files in a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define NAME_MAX_LENGTH 32767
#define NAME_MAX_PART 255
#define NAME_CONTENT_TYPES "[Content_Types].xml"

/* The names that become a part of the folder of a package */
BOOL
AppxIsIdentifier(
    _In_ PCWSTR Name,
    _In_ SIZE_T LengthMin,
    _In_ SIZE_T LengthMax)
{
    static const WCHAR Allowed[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-";
    SIZE_T Length = wcsspn(Name, Allowed);

    return !Name[Length] && Length >= LengthMin && Length <= LengthMax && Name[Length - 1] != L'.';
}

static
BOOL
IsDeviceName(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length)
{
    static const PCWSTR Devices[] = { L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$" };
    SIZE_T Base, Index;

    for (Base = 0; Base < Length && Name[Base] != L'.'; Base++)
        ;
    while (Base && Name[Base - 1] == L' ')
        Base--;
    for (Index = 0; Index < ARRAYSIZE(Devices); Index++)
    {
        if (wcslen(Devices[Index]) == Base && !_wcsnicmp(Name, Devices[Index], Base))
            return TRUE;
    }
    if (Base != 4 || (_wcsnicmp(Name, L"COM", 3) && _wcsnicmp(Name, L"LPT", 3)))
        return FALSE;
    /* The superscript digits name the same ports */
    return (Name[3] >= L'0' && Name[3] <= L'9') || Name[3] == 0xB9 || Name[3] == 0xB2 || Name[3] == 0xB3;
}

/* S_FALSE for what is not the name of a part, an error for a part that cannot be a file */
static
HRESULT
CheckName(
    _In_ PCWSTR Name)
{
    PCWSTR Part = Name;
    SIZE_T Length, Index;
    HRESULT hr = S_OK;

    for (;;)
    {
        Length = wcscspn(Part, L"\\");
        if (!Length || Part[Length - 1] == L'.')
            return S_FALSE;
        if (Length > NAME_MAX_PART || Part[Length - 1] == L' ' || IsDeviceName(Part, Length))
            hr = APPX_E_INVALID_BLOCKMAP;
        for (Index = 0; Index < Length; Index++)
        {
            if (Part[Index] < L' ' || wcschr(L"<>:\"/|?*", Part[Index]))
                hr = APPX_E_INVALID_BLOCKMAP;
        }
        if (!Part[Length])
            return hr;
        Part += Length + 1;
    }
}

static
INT
HexDigit(
    _In_ BYTE Character)
{
    if (Character >= '0' && Character <= '9')
        return Character - '0';
    if (Character >= 'A' && Character <= 'F')
        return Character - 'A' + 10;
    if (Character >= 'a' && Character <= 'f')
        return Character - 'a' + 10;
    return -1;
}

static
BOOL
IsUriCharacter(
    _In_ BYTE Character)
{
    return (Character >= '0' && Character <= '9') || (Character >= 'A' && Character <= 'Z') || (Character >= 'a' && Character <= 'z') ||
           (Character && strchr("-._~!$&'()*+,;=:@", Character));
}

HRESULT
AppxNameFromPart(
    _In_ PCWSTR Part,
    _Inout_ PAPPX_POOL Pool,
    _Outptr_result_maybenull_ PCWSTR *Result)
{
    PSTR Bytes;
    HRESULT hr;
    int Size;

    *Result = NULL;
    Size = WideCharToMultiByte(CP_UTF8, 0, Part, -1, NULL, 0, NULL, NULL);
    Bytes = AppxAllocate(Size);
    if (!Bytes)
        return E_OUTOFMEMORY;
    if (WideCharToMultiByte(CP_UTF8, 0, Part, -1, Bytes, Size, NULL, NULL) != Size)
        hr = HRESULT_FROM_WIN32(GetLastError());
    else
        hr = AppxNameFromZip((const BYTE *)Bytes, Size - 1, Pool, Result);
    AppxFree(Bytes);
    return hr;
}

/* The package stores a URI path: slashes, and UTF-8 with percent escapes. No result for a path that names no file. */
HRESULT
AppxNameFromZip(
    _In_reads_(Length) const BYTE *Name,
    _In_ ULONG Length,
    _Inout_ PAPPX_POOL Pool,
    _Outptr_result_maybenull_ PCWSTR *Result)
{
    BOOL ContentTypes = Length == sizeof(NAME_CONTENT_TYPES) - 1 && !memcmp(Name, NAME_CONTENT_TYPES, Length);
    ULONG Index, Count = 0;
    HRESULT hr = S_FALSE;
    PSTR Bytes;
    PWSTR Text;
    BYTE Character;
    int Size;

    *Result = NULL;
    if (!Length || Length > NAME_MAX_LENGTH)
        return hr;
    Bytes = AppxAllocate(Length);
    if (!Bytes)
        return E_OUTOFMEMORY;
    for (Index = 0; Index < Length; Index++)
    {
        Character = Name[Index];
        if (Character == '%')
        {
            if (Length - Index < 3 || HexDigit(Name[Index + 1]) < 0 || HexDigit(Name[Index + 2]) < 0)
                goto Done;
            Character = (BYTE)(HexDigit(Name[Index + 1]) << 4 | HexDigit(Name[Index + 2]));
            /* An escaped separator would hide a folder */
            if (Character == '/')
                goto Done;
            Index += 2;
        }
        else if (Character == '/')
        {
            Bytes[Count++] = '\\';
            continue;
        }
        else if (!IsUriCharacter(Character) && !ContentTypes)
        {
            goto Done;
        }
        if (Character == '\\' || !Character)
            goto Done;
        Bytes[Count++] = Character;
    }
    Size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Bytes, Count, NULL, 0);
    if (Size <= 0)
        goto Done;
    Text = AppxPoolAllocate(Pool, (Size + 1) * sizeof(WCHAR));
    if (!Text)
    {
        hr = E_OUTOFMEMORY;
        goto Done;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Bytes, Count, Text, Size);
    Text[Size] = UNICODE_NULL;
    hr = CheckName(Text);
    if (hr == S_OK)
        *Result = Text;

Done:
    AppxFree(Bytes);
    return hr;
}
