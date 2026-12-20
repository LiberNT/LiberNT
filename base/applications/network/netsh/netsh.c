/*
 * PROJECT:     LiberNT Network Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry point and the helper API of netsh.exe
 * COPYRIGHT:   Copyright 2023 Eric Kohl <eric.kohl@reactos.org>
 *              Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

HMODULE g_hModule = NULL;

static
BOOL
IsOption(
    _In_ PCWSTR Argument,
    _In_ WCHAR Letter)
{
    return (Argument[0] == L'-' || Argument[0] == L'/') && towlower(Argument[1]) == Letter && Argument[2] == UNICODE_NULL;
}

static
BOOL
IsHelpOption(
    _In_ PCWSTR Argument)
{
    return !_wcsicmp(Argument, L"-?") || !_wcsicmp(Argument, L"/?") || !_wcsicmp(Argument, L"?");
}

DWORD
RunScript(
    _In_ LPCWSTR filename)
{
    WCHAR Line[MAX_STRING_SIZE];
    DWORD Error = ERROR_SUCCESS;
    FILE *Script;

    Script = _wfopen(filename, L"r");
    if (Script == NULL)
    {
        ConResPrintf(StdErr, IDS_OPEN_FAILED, filename);
        return ERROR_FILE_NOT_FOUND;
    }
    while (Error == ERROR_SUCCESS && fgetws(Line, ARRAYSIZE(Line), Script) != NULL)
        Error = InterpretLine(Line);
    fclose(Script);
    return Error;
}

LPWSTR
MergeStrings(
    _In_ LPWSTR pszStringArray[],
    _In_ UINT nCount)
{
    SIZE_T Length = 0;
    LPWSTR Merged, Next;
    UINT Index;

    if (pszStringArray == NULL || nCount == 0)
        return NULL;
    for (Index = 0; Index < nCount; Index++)
        Length += wcslen(pszStringArray[Index]) + 1;
    Merged = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (Merged == NULL)
        return NULL;
    Next = Merged;
    for (Index = 0; Index < nCount; Index++)
    {
        SIZE_T Part = wcslen(pszStringArray[Index]);

        if (Index != 0)
            *Next++ = L' ';
        CopyMemory(Next, pszStringArray[Index], Part * sizeof(WCHAR));
        Next += Part;
    }
    *Next = UNICODE_NULL;
    ASSERT((SIZE_T)(Next - Merged) + 1 == Length);
    return Merged;
}

static
DWORD
SetMachine(
    _In_ PCWSTR Machine)
{
    SIZE_T Size = (wcslen(Machine) + 1) * sizeof(WCHAR);

    g_pszMachine = HeapAlloc(GetProcessHeap(), 0, Size);
    if (g_pszMachine == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    CopyMemory(g_pszMachine, Machine, Size);
    return ERROR_SUCCESS;
}

static
DWORD
RunCommandLine(
    _In_ int argc,
    _In_ LPWSTR argv[])
{
    LPWSTR AliasFile = NULL, Context = NULL, ScriptFile = NULL;
    DWORD Error;
    int Index;

    for (Index = 1; Index < argc; Index++)
    {
        LPWSTR *Value;

        if (IsHelpOption(argv[Index]))
        {
            ConResPuts(StdOut, IDS_APP_USAGE);
            return ERROR_SUCCESS;
        }
        if (IsOption(argv[Index], L'a'))
            Value = &AliasFile;
        else if (IsOption(argv[Index], L'c'))
            Value = &Context;
        else if (IsOption(argv[Index], L'f'))
            Value = &ScriptFile;
        else if (IsOption(argv[Index], L'r'))
            Value = NULL;
        else
            break;
        /* TODO: the -u and -p options of a remote session */
        if (Index + 1 >= argc)
        {
            ConResPuts(StdOut, IDS_APP_USAGE);
            return ERROR_INVALID_SYNTAX;
        }
        Index++;
        if (Value)
        {
            *Value = argv[Index];
            continue;
        }
        if (g_pszMachine == NULL && SetMachine(argv[Index]) != ERROR_SUCCESS)
        {
            PrintError(NULL, ERROR_NOT_ENOUGH_MEMORY);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if (ScriptFile != NULL && Index < argc)
    {
        ConResPuts(StdOut, IDS_APP_USAGE);
        return ERROR_INVALID_SYNTAX;
    }

    if (AliasFile != NULL)
    {
        Error = RunScript(AliasFile);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    if (Context != NULL)
    {
        Error = InterpretLine(Context);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    if (ScriptFile != NULL)
        return RunScript(ScriptFile);
    if (Index >= argc)
        return InterpretInteractive();
    if (wcspbrk(argv[Index], L" \t") == NULL)
        return InterpretArguments(&argv[Index], argc - Index);

    {
        LPWSTR Line = MergeStrings(&argv[Index], argc - Index);

        if (Line == NULL)
        {
            PrintError(NULL, ERROR_NOT_ENOUGH_MEMORY);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        Error = InterpretLine(Line);
        HeapFree(GetProcessHeap(), 0, Line);
        return Error;
    }
}

int
wmain(
    _In_ int argc,
    _In_ LPWSTR argv[])
{
    DWORD Error;

    GetWmiVersionInfo();
    g_hModule = GetModuleHandleW(NULL);
    ConInitStdStreams();
    InitAliases();
    CreateRootHelper();
    CreateRootContext();
    LoadHelpers();

    Error = RunCommandLine(argc, argv);

    if (g_pszMachine != NULL)
    {
        HeapFree(GetProcessHeap(), 0, g_pszMachine);
        g_pszMachine = NULL;
    }
    CleanupContext();
    UnloadHelpers();
    DestroyAliases();
    return Error == ERROR_SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
}

VOID
WINAPI
FreeQuotedString(
    _In_ LPWSTR pszQuotedString)
{
    HeapFree(GetProcessHeap(), 0, pszQuotedString);
}

VOID
WINAPI
FreeString(
    _In_ LPWSTR pszString)
{
    LocalFree(pszString);
}

LPWSTR
WINAPI
MakeQuotedString(
    _In_ LPWSTR pszString)
{
    SIZE_T Length = wcslen(pszString);
    LPWSTR Quoted;

    Quoted = HeapAlloc(GetProcessHeap(), 0, (Length + 3) * sizeof(WCHAR));
    if (Quoted == NULL)
        return NULL;
    Quoted[0] = L'"';
    CopyMemory(Quoted + 1, pszString, Length * sizeof(WCHAR));
    Quoted[Length + 1] = L'"';
    Quoted[Length + 2] = UNICODE_NULL;
    return Quoted;
}

LPWSTR
CDECL
MakeString(
    _In_ HANDLE hModule,
    _In_ DWORD dwMsgId,
    ...)
{
    LPWSTR Format, Result = NULL;
    PCWSTR Resource;
    va_list Arguments;
    int Length;

    Length = LoadStringW(hModule, dwMsgId, (LPWSTR)&Resource, 0);
    if (Length <= 0)
        return NULL;
    Format = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    if (Format == NULL)
        return NULL;
    CopyMemory(Format, Resource, Length * sizeof(WCHAR));
    Format[Length] = UNICODE_NULL;

    va_start(Arguments, dwMsgId);
    if (!FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_STRING, Format, 0, 0, (LPWSTR)&Result, 0,
                        &Arguments))
    {
        Result = NULL;
    }
    va_end(Arguments);
    HeapFree(GetProcessHeap(), 0, Format);
    return Result;
}

BOOL
WINAPI
MatchToken(
    _In_ LPCWSTR pwszUserToken,
    _In_ LPCWSTR pwszCmdToken)
{
    if (pwszUserToken == NULL || pwszCmdToken == NULL)
        return FALSE;
    return _wcsnicmp(pwszUserToken, pwszCmdToken, wcslen(pwszUserToken)) == 0;
}

DWORD
WINAPI
MatchEnumTag(
    _In_ HANDLE hModule,
    _In_ LPCWSTR pwcArg,
    _In_ DWORD dwNumArg,
    _In_ const TOKEN_VALUE *pEnumTable,
    _Out_ PDWORD pdwValue)
{
    DWORD Index;

    if (pEnumTable == NULL || pdwValue == NULL)
        return ERROR_INVALID_PARAMETER;
    for (Index = 0; Index < dwNumArg; Index++)
    {
        if (MatchToken(pwcArg, pEnumTable[Index].pwszToken))
        {
            *pdwValue = pEnumTable[Index].dwValue;
            return ERROR_SUCCESS;
        }
    }
    return ERROR_NOT_FOUND;
}

static
DWORD
FindTag(
    _In_ PCWSTR Name,
    _In_ const TAG_TYPE *Tags,
    _In_ DWORD TagCount)
{
    DWORD Index;

    for (Index = 0; Index < TagCount; Index++)
    {
        if (MatchToken(Name, Tags[Index].pwszTag))
            return Index;
    }
    return (DWORD)-1;
}

DWORD
WINAPI
MatchTagsInCmdLine(
    _In_ HANDLE hModule,
    _Inout_ LPWSTR *ppwcArguments,
    _In_ DWORD dwCurrentIndex,
    _In_ DWORD dwArgCount,
    _Inout_ TAG_TYPE *pttTags,
    _In_ DWORD dwTagCount,
    _Out_ DWORD *pdwTagType)
{
    DWORD Index, Tag;

    ASSERT(dwCurrentIndex <= dwArgCount);
    for (Index = dwCurrentIndex; Index < dwArgCount; Index++)
    {
        PWSTR Equal = wcschr(ppwcArguments[Index], L'=');

        pdwTagType[Index - dwCurrentIndex] = (DWORD)-1;
        if (Equal == NULL)
            continue;

        *Equal = UNICODE_NULL;
        Tag = Equal != ppwcArguments[Index] ? FindTag(ppwcArguments[Index], pttTags, dwTagCount) : (DWORD)-1;
        if (Tag == (DWORD)-1)
        {
            PrintError(NULL, ERROR_INVALID_OPTION_TAG, ppwcArguments[Index]);
            *Equal = L'=';
            return ERROR_INVALID_SYNTAX;
        }
        *Equal = L'=';
        if (pttTags[Tag].bPresent && !(pttTags[Tag].dwRequired & NS_REQ_ALLOW_MULTIPLE))
        {
            PrintError(NULL, ERROR_TAG_ALREADY_PRESENT);
            return ERROR_TAG_ALREADY_PRESENT;
        }
        pttTags[Tag].bPresent = TRUE;
        pdwTagType[Index - dwCurrentIndex] = Tag;
        MoveMemory(ppwcArguments[Index], Equal + 1, (wcslen(Equal + 1) + 1) * sizeof(WCHAR));
    }

    for (Index = dwCurrentIndex; Index < dwArgCount; Index++)
    {
        if (pdwTagType[Index - dwCurrentIndex] != (DWORD)-1)
            continue;
        for (Tag = 0; Tag < dwTagCount; Tag++)
        {
            if (!pttTags[Tag].bPresent)
            {
                pttTags[Tag].bPresent = TRUE;
                pdwTagType[Index - dwCurrentIndex] = Tag;
                break;
            }
        }
    }
    return ERROR_SUCCESS;
}

DWORD
WINAPI
PreprocessCommand(
    _In_ HANDLE hModule,
    _Inout_ LPWSTR *ppwcArguments,
    _In_ DWORD dwCurrentIndex,
    _In_ DWORD dwArgCount,
    _Inout_ TAG_TYPE *pttTags,
    _In_ DWORD dwTagCount,
    _In_ DWORD dwMinArgs,
    _In_ DWORD dwMaxArgs,
    _Out_ DWORD *pdwTagType)
{
    DWORD Count, Index, Error;

    if (ppwcArguments == NULL || dwCurrentIndex > dwArgCount || (dwTagCount != 0 && pttTags == NULL))
        return ERROR_INVALID_PARAMETER;
    Count = dwArgCount - dwCurrentIndex;
    if (Count != 0 && pdwTagType == NULL)
        return ERROR_INVALID_PARAMETER;

    for (Index = 0; Index < dwTagCount; Index++)
        pttTags[Index].bPresent = FALSE;
    if (Count != 0)
    {
        Error = MatchTagsInCmdLine(hModule, ppwcArguments, dwCurrentIndex, dwArgCount, pttTags, dwTagCount,
                                   pdwTagType);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    if (Count < dwMinArgs || Count > dwMaxArgs)
        return ERROR_INVALID_SYNTAX;
    for (Index = 0; Index < dwTagCount; Index++)
    {
        if ((pttTags[Index].dwRequired & NS_REQ_PRESENT) && !pttTags[Index].bPresent)
            return ERROR_INVALID_SYNTAX;
    }
    return ERROR_SUCCESS;
}

DWORD
WINAPI
NsGetFriendlyNameFromIfName(
    _In_ DWORD dwUnknown1,
    _In_ PWSTR pszIfName,
    _Inout_ PWSTR pszFriendlyName,
    _Inout_ PDWORD pdwFriendlyName)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    GUID Guid;

    RtlInitUnicodeString(&Name, pszIfName);
    Status = RtlGUIDFromString(&Name, &Guid);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    return NhGetInterfaceNameFromDeviceGuid(&Guid, pszFriendlyName, pdwFriendlyName, FALSE, FALSE);
}

DWORD
WINAPI
NsGetIfNameFromFriendlyName(
    _In_ DWORD dwUnknown1,
    _In_ PWSTR pszFriendlyName,
    _Inout_ PWSTR pszIfName,
    _Inout_ PDWORD pdwIfName)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    DWORD Error;
    GUID Guid;

    Error = NhGetGuidFromInterfaceName(pszFriendlyName, &Guid, FALSE, FALSE);
    if (Error != ERROR_SUCCESS)
        return Error;
    Status = RtlStringFromGUID(&Guid, &Name);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    ASSERT(Name.MaximumLength == Name.Length + sizeof(WCHAR));
    if (*pdwIfName < Name.MaximumLength)
    {
        *pdwIfName = Name.MaximumLength;
        Error = ERROR_INSUFFICIENT_BUFFER;
    }
    else
    {
        CopyMemory(pszIfName, Name.Buffer, Name.MaximumLength);
        *pdwIfName = Name.MaximumLength;
    }
    RtlFreeUnicodeString(&Name);
    return Error;
}

DWORD
CDECL
PrintError(
    _In_opt_ HANDLE hModule,
    _In_ DWORD dwErrId,
    ...)
{
    va_list Arguments;
    INT Length;

    va_start(Arguments, dwErrId);
    if (hModule != NULL)
        Length = ConResMsgPrintfExV(StdErr, hModule, 0, dwErrId, LANG_USER_DEFAULT, &Arguments);
    else if (dwErrId > NETSH_ERROR_BASE && dwErrId < NETSH_ERROR_END)
        Length = ConResMsgPrintfExV(StdErr, g_hModule, 0, dwErrId, LANG_USER_DEFAULT, &Arguments);
    else
        Length = ConMsgPrintfV(StdErr, FORMAT_MESSAGE_FROM_SYSTEM, NULL, dwErrId, LANG_USER_DEFAULT, &Arguments);
    va_end(Arguments);
    return (DWORD)Length;
}

DWORD
CDECL
PrintMessageFromModule(
    _In_ HANDLE hModule,
    _In_ DWORD dwMsgId,
    ...)
{
    va_list Arguments;
    INT Length;

    va_start(Arguments, dwMsgId);
    Length = ConResMsgPrintfExV(StdOut, hModule, 0, dwMsgId, LANG_USER_DEFAULT, &Arguments);
    va_end(Arguments);
    return (DWORD)Length;
}

DWORD
CDECL
PrintMessage(
    _In_ LPCWSTR pwszFormat,
    ...)
{
    va_list Arguments;
    INT Length;

    va_start(Arguments, pwszFormat);
    Length = ConPrintfV(StdOut, pwszFormat, Arguments);
    va_end(Arguments);
    return (DWORD)Length;
}
