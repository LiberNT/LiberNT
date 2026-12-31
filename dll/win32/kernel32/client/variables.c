/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 process environment blocks, variables and expansion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

#undef GetEnvironmentStrings

static BOOL
BasepEnvironmentResult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

static NTSTATUS
BasepEnvironmentInput(PCSTR Text, PUNICODE_STRING Input)
{
    ANSI_STRING Source;
    NTSTATUS Status = RtlInitAnsiStringEx(&Source, Text);

    if (!NT_SUCCESS(Status))
        return Status;
    return RtlAnsiStringToUnicodeString(Input, &Source, TRUE);
}

LPWSTR
WINAPI
GetEnvironmentStringsW(VOID)
{
    PWSTR Copy = NULL;

    if (!BasepEnvironmentResult(RtlCreateEnvironment(TRUE, &Copy)))
        return NULL;
    return Copy;
}

BOOL
WINAPI
FreeEnvironmentStringsW(LPWSTR Block)
{
    return BasepEnvironmentResult(RtlDestroyEnvironment(Block));
}

LPSTR
WINAPI
GetEnvironmentStrings(VOID)
{
    PWSTR Wide = GetEnvironmentStringsW();
    PSTR Copy = NULL;
    SIZE_T Size;
    NTSTATUS Status;
    INT Bytes, Units;

    if (!Wide)
        return NULL;

    /* Unlike single-variable ANSI queries, the block API returns OEM text.
     * Convert the complete snapshot, including the final empty string. */
    Status = BasepQueryEnvironmentSizeW(Wide, &Size);
    if (!NT_SUCCESS(Status) || Size / sizeof(WCHAR) > MAXLONG)
    {
        BaseSetLastNTError(NT_SUCCESS(Status) ? STATUS_INTEGER_OVERFLOW : Status);
        goto Done;
    }

    ASSERT(Size % sizeof(WCHAR) == 0);
    Units = (INT)(Size / sizeof(WCHAR));
    Bytes = WideCharToMultiByte(CP_OEMCP, 0, Wide, Units, NULL, 0, NULL, NULL);
    if (!Bytes)
        goto Done;
    Copy = RtlAllocateHeap(RtlGetProcessHeap(), 0, Bytes);
    if (!Copy)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto Done;
    }
    if (!WideCharToMultiByte(CP_OEMCP, 0, Wide, Units, Copy, Bytes, NULL, NULL))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Copy);
        Copy = NULL;
    }

Done:
    FreeEnvironmentStringsW(Wide);
    return Copy;
}

BOOL
WINAPI
FreeEnvironmentStringsA(LPSTR Block)
{
    return RtlFreeHeap(RtlGetProcessHeap(), 0, Block);
}

static NTSTATUS
BasepReplaceEnvironment(PCWSTR Block, SIZE_T Bytes)
{
    PCWSTR Entry = Block, End = Block + Bytes / sizeof(WCHAR);

    if (Bytes > MAXULONG)
        return STATUS_INTEGER_OVERFLOW;
    if (End - Block < 2 || !*Entry || End[-1] || End[-2])
        return STATUS_INVALID_PARAMETER;

    /* Validate the whole block without rebuilding it from individual
     * assignments. Duplicate keys and their order are observable. */
    while (Entry < End && *Entry)
    {
        PCWSTR Separator = Entry + 1;

        while (Separator < End && *Separator && *Separator != L'=')
            ++Separator;
        if (Separator == End || *Separator != L'=')
            return STATUS_INVALID_PARAMETER;
        Entry = Separator + 1;
        while (Entry < End && *Entry)
            ++Entry;
        if (Entry == End)
            return STATUS_INVALID_PARAMETER;
        ++Entry;
    }
    return RtlSetEnvironmentStrings(Block, (ULONG)Bytes);
}

BOOL
WINAPI
SetEnvironmentStringsW(LPWCH Block)
{
    SIZE_T Bytes;
    NTSTATUS Status = BasepQueryEnvironmentSizeW(Block, &Bytes);

    if (NT_SUCCESS(Status))
        Status = BasepReplaceEnvironment(Block, Bytes);
    return BasepEnvironmentResult(Status);
}

BOOL
WINAPI
SetEnvironmentStringsA(LPCH Block)
{
    SIZE_T Size;
    PWSTR Wide;
    INT Units;
    NTSTATUS Status = BasepQueryEnvironmentSizeA(Block, &Size);

    if (!NT_SUCCESS(Status))
        return BasepEnvironmentResult(Status);
    if (Size > MAXLONG)
        return BasepEnvironmentResult(STATUS_INTEGER_OVERFLOW);

    Units = MultiByteToWideChar(CP_ACP, 0, Block, (INT)Size, NULL, 0);
    if (!Units)
        return FALSE;
    Wide = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(WCHAR) * Units);
    if (!Wide)
        return BasepEnvironmentResult(STATUS_NO_MEMORY);
    if (!MultiByteToWideChar(CP_ACP, 0, Block, (INT)Size, Wide, Units))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Wide);
        return FALSE;
    }
    Status = BasepReplaceEnvironment(Wide, sizeof(WCHAR) * Units);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Wide);
    return BasepEnvironmentResult(Status);
}

static BOOL
BasepSetVariable(PUNICODE_STRING Name, PUNICODE_STRING Value)
{
    NTSTATUS Status = RtlSetEnvironmentVariable(NULL, Name, Value);

    /* Deleting an absent variable leaves the requested state in place. */
    if (!Value && Status == STATUS_VARIABLE_NOT_FOUND)
        return TRUE;
    return BasepEnvironmentResult(Status);
}

BOOL
WINAPI
SetEnvironmentVariableW(LPCWSTR Name, LPCWSTR Value)
{
    UNICODE_STRING Key, Data;
    NTSTATUS Status = RtlInitUnicodeStringEx(&Key, Name);

    if (NT_SUCCESS(Status) && Value)
        Status = RtlInitUnicodeStringEx(&Data, Value);
    if (!NT_SUCCESS(Status))
        return BasepEnvironmentResult(Status);
    return BasepSetVariable(&Key, Value ? &Data : NULL);
}

BOOL
WINAPI
SetEnvironmentVariableA(LPCSTR Name, LPCSTR Value)
{
    UNICODE_STRING Key, Data;
    BOOL Result;
    NTSTATUS Status = BasepEnvironmentInput(Name, &Key);

    if (!NT_SUCCESS(Status))
        return BasepEnvironmentResult(Status);
    if (Value)
        Status = BasepEnvironmentInput(Value, &Data);
    if (NT_SUCCESS(Status))
    {
        Result = BasepSetVariable(&Key, Value ? &Data : NULL);
        if (Value)
            RtlFreeUnicodeString(&Data);
    }
    else
    {
        Result = BasepEnvironmentResult(Status);
    }
    RtlFreeUnicodeString(&Key);
    return Result;
}

DWORD
WINAPI
GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Buffer, DWORD Capacity)
{
    SIZE_T Length;
    NTSTATUS Status;

    if (!Name)
    {
        SetLastError(ERROR_ENVVAR_NOT_FOUND);
        return 0;
    }
    Status = RtlQueryEnvironmentVariable(NULL, Name, wcslen(Name), Buffer, Buffer ? Capacity : 0, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL && !BasepEnvironmentResult(Status))
        return 0;
    return (DWORD)Length;
}

DWORD
WINAPI
GetEnvironmentVariableA(LPCSTR Name, LPSTR Buffer, DWORD Capacity)
{
    UNICODE_STRING Key;
    WCHAR Local[256];
    PWSTR Text = Local;
    SIZE_T Length, Units = ARRAYSIZE(Local);
    DWORD Result = 0;
    NTSTATUS Status;
    ULONG Bytes;

    Status = BasepEnvironmentInput(Name, &Key);
    if (!BasepEnvironmentResult(Status))
        return 0;
    for (;;)
    {
        Status = RtlQueryEnvironmentVariable(NULL, Key.Buffer, Key.Length / sizeof(WCHAR), Text, Units, &Length);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            break;

        /* The variable may have grown between queries. No process block
         * address is retained across the allocation. */
        ASSERT(Length > Units);
        if (Text != Local)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Text);
        Units = Length;
        Text = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(WCHAR) * Units);
        if (!Text)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
    }
    RtlFreeUnicodeString(&Key);

    if (NT_SUCCESS(Status))
    {
        ASSERT(Length < Units);
        ASSERT(Text[Length] == 0);
        Status = RtlUnicodeToMultiByteSize(&Bytes, Text, (ULONG)((Length + 1) * sizeof(WCHAR)));
        if (NT_SUCCESS(Status))
        {
            if (Capacity < Bytes)
                Result = Bytes;
            else
            {
                _SEH2_TRY
                {
                    Status = RtlUnicodeToMultiByteN(Buffer, Bytes, NULL, Text, (ULONG)((Length + 1) * sizeof(WCHAR)));
                }
                _SEH2_FINALLY
                {
                    if (Text != Local)
                        RtlFreeHeap(RtlGetProcessHeap(), 0, Text);
                }
                _SEH2_END;
                return BasepEnvironmentResult(Status) ? Bytes - 1 : 0;
            }
        }
    }
    if (Text && Text != Local)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Text);
    return BasepEnvironmentResult(Status) ? Result : 0;
}

DWORD
WINAPI
ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Destination, DWORD Capacity)
{
    SIZE_T Required;
    NTSTATUS Status;

    Status = RtlExpandEnvironmentStrings(NULL, Source, Source ? wcslen(Source) : 0, Destination, Capacity, &Required);
    if (Status != STATUS_BUFFER_TOO_SMALL && !BasepEnvironmentResult(Status))
        return 0;
    if (Required > MAXDWORD)
    {
        SetLastError(ERROR_ARITHMETIC_OVERFLOW);
        return 0;
    }
    return (DWORD)Required;
}

DWORD
WINAPI
ExpandEnvironmentStringsA(LPCSTR Source, LPSTR Destination, DWORD Capacity)
{
    UNICODE_STRING Input;
    WCHAR Local[256];
    PWSTR Text = Local;
    SIZE_T Required, Units = ARRAYSIZE(Local);
    NTSTATUS Status;
    ULONG Bytes;
    DWORD Result = 0;

    if (Destination)
        Destination[0] = 0;
    Status = BasepEnvironmentInput(Source, &Input);
    if (!BasepEnvironmentResult(Status))
        return 0;

    for (;;)
    {
        Status = RtlExpandEnvironmentStrings(NULL, Input.Buffer, Input.Length / sizeof(WCHAR), Text, Units, &Required);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            break;
        if (Required > MAXUSHORT / sizeof(WCHAR))
        {
            Status = STATUS_UNSUCCESSFUL;
            break;
        }
        ASSERT(Required > Units);
        if (Text != Local)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Text);
        Units = Required;
        Text = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(WCHAR) * Units);
        if (!Text)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
    }
    RtlFreeUnicodeString(&Input);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Required && Required <= Units);
        ASSERT(Text[Required - 1] == 0);
        Status = RtlUnicodeToMultiByteSize(&Bytes, Text, (ULONG)(Required * sizeof(WCHAR)));
        if (NT_SUCCESS(Status))
        {
            /* The ANSI expansion API reserves an extra byte on a size
             * query and limits its intermediate counted string. */
            if (!Destination || min(Capacity, MAXUSHORT / sizeof(WCHAR) - 2) <= Bytes)
                Result = Bytes + 1;
            else
            {
                Status = RtlUnicodeToMultiByteN(Destination, Bytes, NULL, Text, (ULONG)(Required * sizeof(WCHAR)));
                Result = Bytes;
            }
        }
    }
    if (Text && Text != Local)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Text);
    return BasepEnvironmentResult(Status) ? Result : 0;
}
