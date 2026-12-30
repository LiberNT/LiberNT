/*
 * PROJECT:     LiberNT Registry Console Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare two registry keys or one of their values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "reg.h"
#include <libernt/lntcmd.h>

#define COMPARE_IDENTICAL 0
#define COMPARE_FAILED    1
#define COMPARE_DIFFERENT 2

typedef enum _COMPARE_OUTPUT
{
    CompareOutputDifferences,
    CompareOutputAll,
    CompareOutputSame,
    CompareOutputNothing
} COMPARE_OUTPUT;

typedef struct _COMPARE_CONTEXT
{
    COMPARE_OUTPUT Output;
    REGSAM Sam;
    BOOL Different;
    BOOL Incomplete;
    PWSTR DefaultName;
    PWSTR ValueFormat;
    PWSTR KeyFormat;
} COMPARE_CONTEXT, *PCOMPARE_CONTEXT;

typedef struct _COMPARE_VALUE
{
    DWORD Type;
    DWORD Size;
    BYTE *Data;
} COMPARE_VALUE, *PCOMPARE_VALUE;

static BOOL
ShowSame(_In_ const COMPARE_CONTEXT *Context)
{
    return Context->Output == CompareOutputAll || Context->Output == CompareOutputSame;
}

static BOOL
ShowDifferent(_In_ const COMPARE_CONTEXT *Context)
{
    return Context->Output == CompareOutputAll || Context->Output == CompareOutputDifferences;
}

static PCWSTR
TypeName(_In_ DWORD Type)
{
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(type_rels); ++Index)
    {
        if (type_rels[Index].type == Type)
            return type_rels[Index].name;
    }
    /* FIXME: the name Windows shows for a type outside the REG_ types */
    return L"REG_NONE";
}

static PWSTR
HexText(_In_reads_bytes_(Size) const BYTE *Data, _In_ DWORD Size)
{
    PWSTR Text = malloc((2 * (SIZE_T)Size + 1) * sizeof(WCHAR));
    SIZE_T Index;

    if (!Text)
        return NULL;
    for (Index = 0; Index < Size; ++Index)
        swprintf(Text + 2 * Index, 3, L"%02X", Data[Index]);
    Text[2 * (SIZE_T)Size] = UNICODE_NULL;
    return Text;
}

/* The data as the compare lines show it */
static PWSTR
DataText(_In_ const COMPARE_VALUE *Value)
{
    const WCHAR *Characters = (const WCHAR *)Value->Data;
    SIZE_T Length = Value->Size / sizeof(WCHAR), Index, Used = 0;
    PWSTR Text;

    switch (Value->Type)
    {
        case REG_SZ:
        case REG_EXPAND_SZ:
        case REG_MULTI_SZ:
            while (Length && !Characters[Length - 1])
                --Length;
            Text = malloc((2 * Length + 1) * sizeof(WCHAR));
            if (!Text)
                return NULL;
            for (Index = 0; Index < Length; ++Index)
            {
                if (Characters[Index] || Value->Type != REG_MULTI_SZ)
                {
                    Text[Used++] = Characters[Index];
                    continue;
                }
                Text[Used++] = L'\\';
                Text[Used++] = L'0';
            }
            Text[Used] = UNICODE_NULL;
            return Text;

        case REG_DWORD:
        case REG_DWORD_BIG_ENDIAN:
            if (Value->Size != sizeof(DWORD))
                break;
            Text = malloc(16 * sizeof(WCHAR));
            if (Text)
                swprintf(Text, 16, L"0x%lx", *(const DWORD *)Value->Data);
            return Text;

        case REG_QWORD:
            if (Value->Size != sizeof(ULONGLONG))
                break;
            Text = malloc(24 * sizeof(WCHAR));
            if (Text)
                swprintf(Text, 24, L"0x%I64x", *(const ULONGLONG *)Value->Data);
            return Text;

        default:
            break;
    }
    return HexText(Value->Data, Value->Size);
}

static VOID
PrintValue(_In_ const COMPARE_CONTEXT *Context, _In_ WCHAR Mark, _In_ PCWSTR KeyName, _In_ PCWSTR ValueName,
           _In_ const COMPARE_VALUE *Value)
{
    PWSTR Data = DataText(Value);

    CmdPrint(STD_OUTPUT_HANDLE, Context->ValueFormat, Mark, KeyName, *ValueName ? ValueName : Context->DefaultName,
             TypeName(Value->Type), Data ? Data : L"");
    free(Data);
}

static VOID
PrintKey(_In_ const COMPARE_CONTEXT *Context, _In_ WCHAR Mark, _In_ PCWSTR KeyName, _In_ PCWSTR SubkeyName)
{
    CmdPrint(STD_OUTPUT_HANDLE, Context->KeyFormat, Mark, KeyName, SubkeyName);
}

static LSTATUS
ReadValue(_In_ HKEY Key, _In_ PCWSTR Name, _Out_ PCOMPARE_VALUE Value)
{
    LSTATUS Error;

    Value->Data = NULL;
    Value->Size = 0;
    for (;;)
    {
        Error = RegQueryValueExW(Key, Name, NULL, &Value->Type, Value->Data, &Value->Size);
        if (Error != ERROR_MORE_DATA && (Error != ERROR_SUCCESS || Value->Data || !Value->Size))
            break;
        free(Value->Data);
        Value->Data = malloc(Value->Size ? Value->Size : 1);
        if (!Value->Data)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Error != ERROR_SUCCESS)
    {
        free(Value->Data);
        Value->Data = NULL;
    }
    return Error;
}

static BOOL
SameValue(_In_ const COMPARE_VALUE *First, _In_ const COMPARE_VALUE *Second)
{
    return First->Type == Second->Type && First->Size == Second->Size &&
           (!First->Size || !memcmp(First->Data, Second->Data, First->Size));
}

/* A value of both keys is listed once with "=" when equal, with "<" and ">" otherwise */
static VOID
CompareValue(_Inout_ PCOMPARE_CONTEXT Context, _In_ PCWSTR Name, _In_ PCWSTR FirstName,
             _In_ const COMPARE_VALUE *First, _In_ PCWSTR SecondName, _In_ const COMPARE_VALUE *Second)
{
    if (SameValue(First, Second))
    {
        if (ShowSame(Context))
            PrintValue(Context, L'=', FirstName, Name, First);
        return;
    }
    Context->Different = TRUE;
    if (!ShowDifferent(Context))
        return;
    PrintValue(Context, L'<', FirstName, Name, First);
    PrintValue(Context, L'>', SecondName, Name, Second);
}

static LSTATUS
EnumerateName(_In_ HKEY Key, _In_ BOOL Subkeys, _In_ DWORD Index, _Out_writes_(Size) PWSTR Name, _In_ DWORD Size)
{
    DWORD Length = Size;

    if (Subkeys)
        return RegEnumKeyExW(Key, Index, Name, &Length, NULL, NULL, NULL, NULL);
    return RegEnumValueW(Key, Index, Name, &Length, NULL, NULL, NULL, NULL);
}

static PWSTR
AllocateName(_In_ HKEY Key, _In_ BOOL Subkeys, _Out_ PDWORD Size)
{
    DWORD SubkeyLength = 0, ValueLength = 0;
    PWSTR Name;

    *Size = 0;
    if (RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, &SubkeyLength, NULL, NULL, &ValueLength, NULL, NULL, NULL))
        return NULL;
    *Size = (Subkeys ? SubkeyLength : ValueLength) + 1;
    Name = malloc(*Size * sizeof(WCHAR));
    if (!Name)
        *Size = 0;
    return Name;
}

/* Values of the first key in its order, then the values only the second key has */
static VOID
CompareValues(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY First, _In_ PCWSTR FirstName, _In_ HKEY Second,
              _In_ PCWSTR SecondName)
{
    COMPARE_VALUE FirstValue, SecondValue;
    DWORD Index, Size;
    LSTATUS Error = ERROR_NO_MORE_ITEMS;
    PWSTR Name;

    Name = AllocateName(First, FALSE, &Size);
    for (Index = 0; Name; ++Index)
    {
        Error = EnumerateName(First, FALSE, Index, Name, Size);
        if (Error != ERROR_SUCCESS)
            break;
        Error = ReadValue(First, Name, &FirstValue);
        if (Error != ERROR_SUCCESS)
        {
            Context->Incomplete |= Error != ERROR_FILE_NOT_FOUND;
            continue;
        }
        Error = ReadValue(Second, Name, &SecondValue);
        if (Error == ERROR_SUCCESS)
        {
            CompareValue(Context, Name, FirstName, &FirstValue, SecondName, &SecondValue);
            free(SecondValue.Data);
        }
        else if (Error == ERROR_FILE_NOT_FOUND)
        {
            Context->Different = TRUE;
            if (ShowDifferent(Context))
                PrintValue(Context, L'<', FirstName, Name, &FirstValue);
        }
        else
        {
            Context->Incomplete = TRUE;
        }
        free(FirstValue.Data);
    }
    Context->Incomplete |= !Name || Error != ERROR_NO_MORE_ITEMS;
    free(Name);

    Error = ERROR_NO_MORE_ITEMS;
    Name = AllocateName(Second, FALSE, &Size);
    for (Index = 0; Name; ++Index)
    {
        Error = EnumerateName(Second, FALSE, Index, Name, Size);
        if (Error != ERROR_SUCCESS)
            break;
        Error = RegQueryValueExW(First, Name, NULL, NULL, NULL, NULL);
        if (Error != ERROR_FILE_NOT_FOUND)
        {
            Context->Incomplete |= Error != ERROR_SUCCESS;
            continue;
        }
        Error = ReadValue(Second, Name, &SecondValue);
        if (Error != ERROR_SUCCESS)
        {
            Context->Incomplete |= Error != ERROR_FILE_NOT_FOUND;
            continue;
        }
        Context->Different = TRUE;
        if (ShowDifferent(Context))
            PrintValue(Context, L'>', SecondName, Name, &SecondValue);
        free(SecondValue.Data);
    }
    Context->Incomplete |= !Name || Error != ERROR_NO_MORE_ITEMS;
    free(Name);
}

/* A subkey that exists but cannot be opened still counts as present */
static BOOL
HasSubkey(_In_ const COMPARE_CONTEXT *Context, _In_ HKEY Key, _In_ PCWSTR Name)
{
    LSTATUS Error;
    HKEY Subkey;

    Error = RegOpenKeyExW(Key, Name, 0, KEY_READ | Context->Sam, &Subkey);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Subkey);
    return Error != ERROR_FILE_NOT_FOUND;
}

static VOID CompareKeys(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY First, _In_ PCWSTR FirstName, _In_ HKEY Second,
                        _In_ PCWSTR SecondName, _In_ BOOL Recurse);

static VOID
CompareSubkey(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY First, _In_ PCWSTR FirstName, _In_ HKEY Second,
              _In_ PCWSTR SecondName, _In_ PCWSTR Name)
{
    HKEY FirstSubkey, SecondSubkey;
    PWSTR FirstPath, SecondPath;
    LSTATUS Error;

    Error = RegOpenKeyExW(Second, Name, 0, KEY_READ | Context->Sam, &SecondSubkey);
    if (Error == ERROR_FILE_NOT_FOUND)
        return;
    if (ShowSame(Context))
        PrintKey(Context, L'=', FirstName, Name);
    if (Error != ERROR_SUCCESS)
    {
        Context->Incomplete = TRUE;
        return;
    }
    if (RegOpenKeyExW(First, Name, 0, KEY_READ | Context->Sam, &FirstSubkey) != ERROR_SUCCESS)
    {
        Context->Incomplete = TRUE;
        RegCloseKey(SecondSubkey);
        return;
    }
    FirstPath = build_subkey_path((PWSTR)FirstName, lstrlenW(FirstName), (PWSTR)Name, lstrlenW(Name));
    SecondPath = build_subkey_path((PWSTR)SecondName, lstrlenW(SecondName), (PWSTR)Name, lstrlenW(Name));
    if (FirstPath && SecondPath)
        CompareKeys(Context, FirstSubkey, FirstPath, SecondSubkey, SecondPath, TRUE);
    else
        Context->Incomplete = TRUE;
    free(FirstPath);
    free(SecondPath);
    RegCloseKey(SecondSubkey);
    RegCloseKey(FirstSubkey);
}

/* Each subkey of Key that Other lacks is named with Mark */
static VOID
ListOwnSubkeys(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY Key, _In_ PCWSTR KeyName, _In_ HKEY Other, _In_ WCHAR Mark)
{
    LSTATUS Error = ERROR_NO_MORE_ITEMS;
    DWORD Index, Size;
    PWSTR Name;

    Name = AllocateName(Key, TRUE, &Size);
    for (Index = 0; Name; ++Index)
    {
        Error = EnumerateName(Key, TRUE, Index, Name, Size);
        if (Error != ERROR_SUCCESS)
            break;
        if (HasSubkey(Context, Other, Name))
            continue;
        Context->Different = TRUE;
        if (ShowDifferent(Context))
            PrintKey(Context, Mark, KeyName, Name);
    }
    Context->Incomplete |= !Name || Error != ERROR_NO_MORE_ITEMS;
    free(Name);
}

/* Subkeys both keys have are compared first, in the first key's order; then each key's own subkeys are named */
static VOID
CompareSubkeys(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY First, _In_ PCWSTR FirstName, _In_ HKEY Second,
               _In_ PCWSTR SecondName)
{
    LSTATUS Error = ERROR_NO_MORE_ITEMS;
    DWORD Index, Size;
    PWSTR Name;

    Name = AllocateName(First, TRUE, &Size);
    for (Index = 0; Name; ++Index)
    {
        Error = EnumerateName(First, TRUE, Index, Name, Size);
        if (Error != ERROR_SUCCESS)
            break;
        CompareSubkey(Context, First, FirstName, Second, SecondName, Name);
    }
    Context->Incomplete |= !Name || Error != ERROR_NO_MORE_ITEMS;
    free(Name);
    ListOwnSubkeys(Context, First, FirstName, Second, L'<');
    ListOwnSubkeys(Context, Second, SecondName, First, L'>');
}

static VOID
CompareKeys(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY First, _In_ PCWSTR FirstName, _In_ HKEY Second,
            _In_ PCWSTR SecondName, _In_ BOOL Recurse)
{
    CompareValues(Context, First, FirstName, Second, SecondName);
    if (Recurse)
        CompareSubkeys(Context, First, FirstName, Second, SecondName);
}

static BOOL
SetOutput(_Inout_ PCOMPARE_CONTEXT Context, _In_ PCWSTR Option)
{
    static const struct
    {
        PCWSTR Name;
        COMPARE_OUTPUT Output;
    } Outputs[] =
    {
        { L"oa", CompareOutputAll },
        { L"od", CompareOutputDifferences },
        { L"os", CompareOutputSame },
        { L"on", CompareOutputNothing },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(Outputs); ++Index)
    {
        if (!lstrcmpiW(Option, Outputs[Index].Name))
        {
            Context->Output = Outputs[Index].Output;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
SameKey(_In_ HKEY FirstRoot, _In_opt_ PCWSTR FirstPath, _In_ HKEY SecondRoot, _In_opt_ PCWSTR SecondPath)
{
    if (FirstRoot != SecondRoot)
        return FALSE;
    return !lstrcmpiW(FirstPath ? FirstPath : L"", SecondPath ? SecondPath : L"");
}

static VOID
PrintFailure(_In_ DWORD Code)
{
    PWSTR Text;

    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                        Code, 0, (PWSTR)&Text, 0, NULL))
    {
        CmdPrintResource(STD_ERROR_HANDLE, STRING_LNT_COMPARE_FAILED, L"\n");
        return;
    }
    CmdPrintResource(STD_ERROR_HANDLE, STRING_LNT_COMPARE_FAILED, Text);
    LocalFree(Text);
}

static int
OpenFailed(_In_ LSTATUS Error)
{
    /* A key that exists but cannot be read is reported with the text of ERROR_SUCCESS */
    if (Error != ERROR_FILE_NOT_FOUND)
        PrintFailure(ERROR_SUCCESS);
    else
        output_message(STRING_KEY_NONEXIST);
    return COMPARE_FAILED;
}

static int
RunCompare(_Inout_ PCOMPARE_CONTEXT Context, _In_ HKEY FirstRoot, _In_opt_ PCWSTR FirstPath, _In_ HKEY SecondRoot,
           _In_opt_ PCWSTR SecondPath, _In_opt_ PCWSTR ValueName, _In_ BOOL Recurse)
{
    COMPARE_VALUE FirstValue, SecondValue;
    PWSTR FirstName, SecondName;
    LSTATUS Error, ValueError = ERROR_SUCCESS;
    HKEY First, Second;

    Error = RegOpenKeyExW(FirstRoot, FirstPath, 0, KEY_READ | Context->Sam, &First);
    if (Error != ERROR_SUCCESS)
        return OpenFailed(Error);
    Error = RegOpenKeyExW(SecondRoot, SecondPath, 0, KEY_READ | Context->Sam, &Second);
    if (Error != ERROR_SUCCESS)
    {
        RegCloseKey(First);
        return OpenFailed(Error);
    }
    FirstName = get_long_key(FirstRoot, (PWSTR)FirstPath);
    SecondName = get_long_key(SecondRoot, (PWSTR)SecondPath);

    if (!ValueName)
    {
        CompareKeys(Context, First, FirstName, Second, SecondName, Recurse);
    }
    else
    {
        ValueError = ReadValue(First, ValueName, &FirstValue);
        if (ValueError == ERROR_SUCCESS)
        {
            ValueError = ReadValue(Second, ValueName, &SecondValue);
            if (ValueError == ERROR_SUCCESS)
            {
                CompareValue(Context, ValueName, FirstName, &FirstValue, SecondName, &SecondValue);
                free(SecondValue.Data);
            }
            free(FirstValue.Data);
        }
    }

    free(FirstName);
    free(SecondName);
    RegCloseKey(Second);
    RegCloseKey(First);

    if (ValueError == ERROR_FILE_NOT_FOUND)
    {
        output_message(STRING_VALUE_NONEXIST);
        return COMPARE_FAILED;
    }
    if (ValueError != ERROR_SUCCESS)
    {
        PrintFailure(ValueError);
        return COMPARE_FAILED;
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, Context->Different ? STRING_LNT_COMPARE_DIFFERENT : STRING_LNT_COMPARE_IDENTICAL);
    output_message(STRING_SUCCESS);
    if (Context->Incomplete)
        CmdPrintResource(STD_ERROR_HANDLE, STRING_LNT_COMPARE_INCOMPLETE);
    return Context->Different ? COMPARE_DIFFERENT : COMPARE_IDENTICAL;
}

static int
InvalidSyntax(_In_ PWSTR Operation)
{
    output_message(STRING_INVALID_SYNTAX);
    output_message(STRING_FUNC_HELP, wcsupr(Operation));
    return COMPARE_FAILED;
}

int reg_compare(int argc, WCHAR *argvW[])
{
    COMPARE_CONTEXT Context = { CompareOutputDifferences };
    PWSTR FirstPath, SecondPath = NULL, ValueName = NULL, Option;
    BOOL ValueEmpty = FALSE, Recurse = FALSE, OutputSet = FALSE;
    HKEY FirstRoot, SecondRoot = NULL;
    int Index, Result;

    if (argc < 4)
        return InvalidSyntax(argvW[1]);

    /* An output option counts only before /v or /ve, and /v or /ve does not go with /s */
    for (Index = 4; Index < argc; ++Index)
    {
        if (argvW[Index][0] != L'/' && argvW[Index][0] != L'-')
            return InvalidSyntax(argvW[1]);
        Option = argvW[Index] + 1;
        if (!lstrcmpiW(Option, L"v"))
        {
            if (ValueName || ValueEmpty || Index + 1 >= argc)
                return InvalidSyntax(argvW[1]);
            ValueName = argvW[++Index];
        }
        else if (!lstrcmpiW(Option, L"ve"))
        {
            if (ValueName || ValueEmpty)
                return InvalidSyntax(argvW[1]);
            ValueEmpty = TRUE;
        }
        else if (!lstrcmpiW(Option, L"s"))
        {
            if (Recurse)
                return InvalidSyntax(argvW[1]);
            Recurse = TRUE;
        }
        else if (!lstrcmpiW(Option, L"reg:32") || !lstrcmpiW(Option, L"reg:64"))
        {
            if (Context.Sam)
                return InvalidSyntax(argvW[1]);
            Context.Sam = towlower(Option[4]) == L'3' ? KEY_WOW64_32KEY : KEY_WOW64_64KEY;
        }
        else if (OutputSet || ValueName || ValueEmpty || !SetOutput(&Context, Option))
        {
            return InvalidSyntax(argvW[1]);
        }
        else
        {
            OutputSet = TRUE;
        }
    }
    if ((ValueName || ValueEmpty) && Recurse)
        return InvalidSyntax(argvW[1]);

    if (!parse_registry_key(argvW[2], &FirstRoot, &FirstPath))
        return COMPARE_FAILED;
    if (!wcscmp(argvW[3], L"\\\\."))
    {
        SecondRoot = FirstRoot;
        SecondPath = FirstPath;
    }
    else if (!parse_registry_key(argvW[3], &SecondRoot, &SecondPath))
    {
        return COMPARE_FAILED;
    }
    /* TODO: keys of a remote machine */
    if (SameKey(FirstRoot, FirstPath, SecondRoot, SecondPath))
    {
        CmdPrintResource(STD_ERROR_HANDLE, STRING_LNT_COMPARE_ITSELF);
        return COMPARE_FAILED;
    }

    Context.DefaultName = (PWSTR)CmdLoadString(STRING_DEFAULT_VALUE);
    Context.ValueFormat = (PWSTR)CmdLoadString(STRING_LNT_COMPARE_VALUE);
    Context.KeyFormat = (PWSTR)CmdLoadString(STRING_LNT_COMPARE_KEY);
    Result = RunCompare(&Context, FirstRoot, FirstPath, SecondRoot, SecondPath, ValueEmpty ? L"" : ValueName, Recurse);
    free(Context.KeyFormat);
    free(Context.ValueFormat);
    free(Context.DefaultName);
    return Result;
}
