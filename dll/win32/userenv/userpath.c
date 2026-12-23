/*
 * PROJECT:     LiberNT User Environment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Appending the user Path to the system Path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

static
BOOL
IsInSystemPath(LPCWSTR System,
               LPCWSTR Element,
               SIZE_T Length)
{
    SIZE_T Found;

    while (*System)
    {
        Found = wcscspn(System, L";");
        if ((Found == Length || (Found == Length + 1 && System[Length] == L'\\')) &&
            !wcsncmp(System, Element, Length))
        {
            return TRUE;
        }

        System += Found;
        if (*System)
            System++;
    }

    return FALSE;
}


static
PWSTR
ExpandValue(PWSTR Environment,
            LPCWSTR lpValue)
{
    NTSTATUS Status;
    UNICODE_STRING Source, Expanded = { 0 };
    ULONG Length = 0;

    Status = RtlInitUnicodeStringEx(&Source, lpValue);
    if (NT_SUCCESS(Status))
        Status = RtlExpandEnvironmentStrings_U(Environment, &Source, &Expanded, &Length);
    if ((!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL) || Length > UNICODE_STRING_MAX_BYTES)
    {
        DPRINT1("The value could not be expanded (Status %lx)\n", Status);
        return NULL;
    }

    Expanded.Buffer = LocalAlloc(LPTR, Length + sizeof(WCHAR));
    if (Expanded.Buffer == NULL)
        return NULL;
    Expanded.MaximumLength = (USHORT)Length;

    Status = RtlExpandEnvironmentStrings_U(Environment, &Source, &Expanded, &Length);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RtlExpandEnvironmentStrings_U() failed (Status %lx)\n", Status);
        LocalFree(Expanded.Buffer);
        return NULL;
    }
    ASSERT(Expanded.Length <= Expanded.MaximumLength);

    return Expanded.Buffer;
}


static
PWSTR
QueryVariable(PWSTR Environment,
              PUNICODE_STRING Name)
{
    NTSTATUS Status;
    UNICODE_STRING Value = { 0 };

    Status = RtlQueryEnvironmentVariable_U(Environment, Name, &Value);
    if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_VARIABLE_NOT_FOUND && !NT_SUCCESS(Status))
        return NULL;
    if (Value.Length > UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
        return NULL;

    Value.MaximumLength = Value.Length + sizeof(WCHAR);
    Value.Buffer = LocalAlloc(LPTR, Value.MaximumLength);
    if (Value.Buffer == NULL || Value.Length == 0)
        return Value.Buffer;

    Status = RtlQueryEnvironmentVariable_U(Environment, Name, &Value);
    if (!NT_SUCCESS(Status))
    {
        LocalFree(Value.Buffer);
        return NULL;
    }

    return Value.Buffer;
}


static
PWSTR
JoinUserPath(LPCWSTR System,
             LPCWSTR User)
{
    PWSTR Joined;
    SIZE_T Length, Used, Room;

    Used = wcslen(System);
    Room = Used + wcslen(User) + 2;
    if (Room * sizeof(WCHAR) > UNICODE_STRING_MAX_BYTES)
    {
        DPRINT1("The user Path is too long to append\n");
        return NULL;
    }

    Joined = LocalAlloc(LPTR, Room * sizeof(WCHAR));
    if (Joined == NULL)
        return NULL;

    if (Used == 0)
    {
        wcscpy(Joined, User);
        return Joined;
    }

    wcscpy(Joined, System);
    if (*User && Joined[Used - 1] != L';')
        Joined[Used++] = L';';

    while (*User)
    {
        Length = wcscspn(User, L";");
        if (!IsInSystemPath(System, User, Length))
        {
            if (Joined[Used - 1] != L';')
                Joined[Used++] = L';';
            RtlCopyMemory(&Joined[Used], User, Length * sizeof(WCHAR));
            Used += Length;
            ASSERT(Used < Room);
        }

        User += Length;
        if (*User)
            User++;
    }

    return Joined;
}


BOOL
AppendUserPath(PWSTR* Environment,
               LPWSTR lpName,
               LPWSTR lpValue,
               BOOL bExpand)
{
    NTSTATUS Status;
    UNICODE_STRING Name, Value;
    PWSTR Expanded = NULL, System, Joined = NULL;

    if (bExpand)
    {
        Expanded = ExpandValue(*Environment, lpValue);
        if (Expanded == NULL)
            return FALSE;
        lpValue = Expanded;
    }

    RtlInitUnicodeString(&Name, lpName);
    System = QueryVariable(*Environment, &Name);
    if (System != NULL)
        Joined = JoinUserPath(System, lpValue);
    LocalFree(System);
    LocalFree(Expanded);
    if (Joined == NULL)
        return FALSE;

    RtlInitUnicodeString(&Value, Joined);
    Status = RtlSetEnvironmentVariable(Environment, &Name, &Value);
    LocalFree(Joined);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RtlSetEnvironmentVariable() failed (Status %lx)\n", Status);
        return FALSE;
    }

    return TRUE;
}
