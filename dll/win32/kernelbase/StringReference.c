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
#include <shlwapi.h>

/* Names of our own for the flags that Windows 11 takes, and what they were seen to do */
#define STRING_REFERENCE_FILE_ONLY      0x01    /* no package resource */
#define STRING_REFERENCE_PACKAGE_ONLY   0x02    /* no file */
#define STRING_REFERENCE_NO_SEARCH      0x04    /* the file name has to be a full path */
#define STRING_REFERENCE_VALID_FLAGS    0x1f

BOOL
HasLocaleData(
    _In_ PCWSTR Name);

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
    PathUnquoteSpacesW(Path);
    *Id = Value;
    return TRUE;
}

typedef struct _LANGUAGE_SEARCH
{
    LANGID Wanted;
    LANGID Found;
    ULONG Rank;
    BOOL Any;
} LANGUAGE_SEARCH, *PLANGUAGE_SEARCH;

/* The strings of a language: those of its region, then those without a region, then those without a language */
static
BOOL
CALLBACK
SearchLanguage(
    _In_opt_ HMODULE Module,
    _In_ PCWSTR Type,
    _In_ PCWSTR Name,
    _In_ WORD Language,
    _In_ LONG_PTR Parameter)
{
    PLANGUAGE_SEARCH Search = (PLANGUAGE_SEARCH)Parameter;
    ULONG Rank;

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Name);

    Search->Any = TRUE;
    if (Language == Search->Wanted)
        Rank = 3;
    else if (Language == MAKELANGID(PRIMARYLANGID(Search->Wanted), SUBLANG_NEUTRAL))
        Rank = 2;
    else
        Rank = Language == LANG_NEUTRAL ? 1 : 0;
    if (Rank > Search->Rank)
    {
        Search->Rank = Rank;
        Search->Found = Language;
    }
    return TRUE;
}

static
BOOL
CALLBACK
SearchTable(
    _In_opt_ HMODULE Module,
    _In_ PCWSTR Type,
    _In_ PWSTR Name,
    _In_ LONG_PTR Parameter)
{
    return EnumResourceLanguagesW(Module, Type, Name, SearchLanguage, Parameter);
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
    PCWSTR Table = MAKEINTRESOURCEW((Id >> 4) + 1);
    LANGUAGE_SEARCH Search = { 0 }, FileSearch = { 0 };
    LCID Locale = LOCALE_CUSTOM_UNSPECIFIED;
    HRSRC Resource;
    HGLOBAL Memory;
    const WCHAR *Entry;
    DWORD Error;
    UINT Index;

    *String = NULL;
    *Length = 0;

    if (Language)
    {
        Locale = LocaleNameToLCID(Language, LOCALE_ALLOW_NEUTRAL_NAMES);
        Search.Wanted = Locale == LOCALE_CUSTOM_UNSPECIFIED ? GetUserDefaultLangID() : LANGIDFROMLCID(Locale);
        EnumResourceLanguagesW(Module, (PCWSTR)RT_STRING, Table, SearchLanguage, (LONG_PTR)&Search);
    }
    if (Search.Rank)
        Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, Table, Search.Found);
    else
    {
        /* A locale without an identifier has no strings of its own to miss */
        Resource = FindResourceW(Module, Table, (PCWSTR)RT_STRING);
        Error = Resource ? ERROR_RESOURCE_LANG_NOT_FOUND : GetLastError();
        if (Locale != LOCALE_CUSTOM_UNSPECIFIED)
        {
            if (Error != ERROR_RESOURCE_TYPE_NOT_FOUND && FindResourceW(Module, MAKEINTRESOURCEW(1), L"MUI"))
            {
                FileSearch.Wanted = Search.Wanted;
                EnumResourceNamesW(Module, (PCWSTR)RT_STRING, SearchTable, (LONG_PTR)&FileSearch);
                if (Search.Any || !FileSearch.Rank)
                    Error = ERROR_MUI_FILE_NOT_FOUND;
            }
            return Error;
        }
        if (!Resource)
            return Error;
    }
    if (!Resource || !(Memory = LoadResource(Module, Resource)) || !(Entry = LockResource(Memory)))
        return GetLastError();
    for (Index = 0; Index < (Id & 0xf); Index++)
        Entry += *Entry + 1;
    if (!*Entry)
        return ERROR_NOT_FOUND;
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

    /* TODO: STRING_REFERENCE_PACKAGE_ONLY, package resources are not loaded and give ERROR_INVALID_DATA */
    if (!SourceString || (!Buffer && cchBuffer) || (Flags & ~STRING_REFERENCE_VALID_FLAGS) ||
        (Flags & (STRING_REFERENCE_FILE_ONLY | STRING_REFERENCE_PACKAGE_ONLY)) ==
            (STRING_REFERENCE_FILE_ONLY | STRING_REFERENCE_PACKAGE_ONLY) ||
        (Language && !HasLocaleData(Language)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if ((Flags & STRING_REFERENCE_PACKAGE_ONLY) ||
        !ParseStringReference(SourceString, Path, RTL_NUMBER_OF(Path), &Id))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    Length = ExpandEnvironmentStringsW(Path, Expanded, RTL_NUMBER_OF(Expanded));
    if (!Length || Length > RTL_NUMBER_OF(Expanded))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if ((Directory || (Flags & STRING_REFERENCE_NO_SEARCH)) && Expanded[0] != L'\\' && Expanded[0] != L'/' &&
        !(Expanded[0] && Expanded[1] == L':'))
    {
        if (!Directory)
        {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return FALSE;
        }
        Length = (ULONG)wcslen(Directory);
        if (Length + 1 + wcslen(Expanded) >= RTL_NUMBER_OF(Full))
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        wcscpy(Full, Directory);
        if (!Length || Full[Length - 1] != L'\\')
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
