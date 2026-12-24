/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Loading a string from an indirect string reference
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winerror.h>
#include <winuser.h>
#include "UnknownLocale.h"

static
BOOL
ParseStringReference(
    _In_ PCWSTR Source,
    _Out_writes_(PathLength) PWSTR Path,
    _In_ ULONG PathLength,
    _Out_ UINT *Id)
{
    PCWSTR Comma, Digit;
    ULONG Length;
    UINT Value = 0;

    *Id = 0;
    if (Source[0] != L'@')
        return FALSE;
    Comma = wcsrchr(Source, L',');
    if (!Comma || Comma == Source + 1 || Comma[1] != L'-')
        return FALSE;
    for (Digit = Comma + 2; *Digit >= L'0' && *Digit <= L'9'; Digit++)
    {
        Value = Value * 10 + (*Digit - L'0');
        if (Value > 0xffff)
            return FALSE;
    }
    if (Digit == Comma + 2 || (*Digit && *Digit != L';'))
        return FALSE;
    Length = (ULONG)(Comma - (Source + 1));
    if (Length >= PathLength)
        return FALSE;
    memcpy(Path, Source + 1, Length * sizeof(WCHAR));
    Path[Length] = UNICODE_NULL;
    *Id = Value;
    return TRUE;
}

static
BOOL
ValidLanguageList(
    _In_ PCWSTR Language)
{
    for (; *Language; Language += wcslen(Language) + 1)
    {
        if (!HasLocaleData(Language))
            return FALSE;
    }
    return TRUE;
}

static
DWORD
FindStringResource(
    _In_ HMODULE Module,
    _In_ UINT Id,
    _In_opt_ PCWSTR Language,
    _Out_ PCWSTR *String,
    _Out_ ULONG *Length)
{
    HRSRC Resource = NULL;
    HGLOBAL Memory;
    const WCHAR *Entry;
    UINT Index;

    *String = NULL;
    *Length = 0;
    if (Language && *Language)
    {
        LCID Lcid = LocaleNameToLCID(Language, 0);

        if (Lcid)
            Resource = FindResourceExW(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW((Id >> 4) + 1),
                                       LANGIDFROMLCID(Lcid));
    }
    if (!Resource)
        Resource = FindResourceW(Module, MAKEINTRESOURCEW((Id >> 4) + 1), (LPCWSTR)RT_STRING);
    if (!Resource || !(Memory = LoadResource(Module, Resource)) || !(Entry = LockResource(Memory)))
        return ERROR_RESOURCE_NAME_NOT_FOUND;
    for (Index = 0; Index < (Id & 0xf); Index++)
        Entry += *Entry + 1;
    if (!*Entry)
        return ERROR_RESOURCE_NAME_NOT_FOUND;
    *String = Entry + 1;
    *Length = *Entry;
    return ERROR_SUCCESS;
}

BOOL
WINAPI
LoadStringByReference(
    _In_ DWORD Flags,
    _In_opt_ PCWSTR Language,
    _In_ PCWSTR SourceString,
    _Out_writes_opt_(cchBuffer) PWSTR Buffer,
    _In_ ULONG cchBuffer,
    _In_opt_ PCWSTR Directory,
    _Out_opt_ PULONG pcchBufferOut)
{
    WCHAR Path[MAX_PATH], Expanded[MAX_PATH], Full[MAX_PATH * 2];
    PCWSTR File = Expanded, String;
    HMODULE Module;
    ULONG Length, Required;
    UINT Id;
    DWORD Error;

    UNREFERENCED_PARAMETER(Flags);

    if (!SourceString || (!Buffer && cchBuffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ParseStringReference(SourceString, Path, RTL_NUMBER_OF(Path), &Id))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (Language && !ValidLanguageList(Language))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Length = ExpandEnvironmentStringsW(Path, Expanded, RTL_NUMBER_OF(Expanded));
    if (!Length || Length > RTL_NUMBER_OF(Expanded))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (Directory && *Directory && Expanded[0] != L'\\' && Expanded[0] != L'/' &&
        !(Expanded[0] && Expanded[1] == L':'))
    {
        Length = (ULONG)wcslen(Directory);
        if (Length + 1 + wcslen(Expanded) >= RTL_NUMBER_OF(Full))
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        wcscpy(Full, Directory);
        if (Length && Full[Length - 1] != L'\\')
            wcscat(Full, L"\\");
        wcscat(Full, Expanded);
        File = Full;
    }

    Module = LoadLibraryExW(File, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!Module)
        return FALSE;
    Error = FindStringResource(Module, Id, Language, &String, &Length);
    if (Error != ERROR_SUCCESS)
    {
        FreeLibrary(Module);
        SetLastError(Error);
        return FALSE;
    }

    Required = Length + 1;
    if (pcchBufferOut)
        *pcchBufferOut = Required;
    if (Buffer)
    {
        if (cchBuffer < Required)
        {
            FreeLibrary(Module);
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memcpy(Buffer, String, Length * sizeof(WCHAR));
        Buffer[Length] = UNICODE_NULL;
    }
    FreeLibrary(Module);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
