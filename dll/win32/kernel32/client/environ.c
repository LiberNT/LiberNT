/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/environ.c
 * PURPOSE:         Environment functions
 * PROGRAMMER:      Ariadne ( ariadne@xs4all.nl)
 *                  Emanuele Aliberti
 *                  Thomas Weidenmueller
 * UPDATE HISTORY:
 *                  Created 01/11/98
 */

/* INCLUDES *******************************************************************/

#include <k32.h>

#define NDEBUG
#include <debug.h>

/* FUNCTIONS ******************************************************************/

/*
 * @implemented
 */
DWORD
WINAPI
DECLSPEC_HOTPATCH
GetEnvironmentVariableA(IN LPCSTR lpName,
                        IN LPSTR lpBuffer,
                        IN DWORD nSize)
{
    ANSI_STRING VarName, VarValue;
    UNICODE_STRING VarNameU, VarValueU;
    PWSTR Buffer;
    ULONG Result = 0;
    USHORT UniSize;
    NTSTATUS Status;

    /* Initialize all the strings */
    RtlInitAnsiString(&VarName, lpName);
    RtlInitUnicodeString(&VarNameU, NULL);
    RtlInitUnicodeString(&VarValueU, NULL);
    Status = RtlAnsiStringToUnicodeString(&VarNameU, &VarName, TRUE);
    if (!NT_SUCCESS(Status)) goto Quickie;

    /* Set maximum size for unicode string (in chars, including ANSI_NULL) */
    UniSize = (USHORT)min(nSize, UNICODE_STRING_MAX_CHARS);

    /* Allocate the value string buffer */
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, UniSize * sizeof(WCHAR));
    if (!Buffer)
    {
        Status = STATUS_NO_MEMORY;
        goto Quickie;
    }

    /* And initialize its string */
    RtlInitEmptyUnicodeString(&VarValueU, Buffer, UniSize * sizeof(WCHAR));

    /* Acquire the PEB lock since we'll be querying variables now */
    RtlAcquirePebLock();

    /* Query the variable */
    Status = RtlQueryEnvironmentVariable_U(NULL, &VarNameU, &VarValueU);
    if ((NT_SUCCESS(Status)) && !(nSize))
        Status = STATUS_BUFFER_TOO_SMALL;

    /* Check if we didn't have enough space */
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        /* Fixup the length that the API returned */
        VarValueU.MaximumLength = VarValueU.Length + sizeof(UNICODE_NULL);

        /* Free old Unicode buffer */
        RtlFreeHeap(RtlGetProcessHeap(), 0, VarValueU.Buffer);

        /* Allocate new one */
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, VarValueU.MaximumLength);
        if (Buffer)
        {
            /* Query the variable so we can know its size */
            VarValueU.Buffer = Buffer;
            Status = RtlQueryEnvironmentVariable_U(NULL, &VarNameU, &VarValueU);
            if (NT_SUCCESS(Status))
            {
                /* Get the ASCII length of the variable */
                Result = RtlUnicodeStringToAnsiSize(&VarValueU);
            }
        }
        else
        {
            /* Set failure status */
            Status = STATUS_NO_MEMORY;
            VarValueU.Buffer = NULL;
        }
    }
    else if (NT_SUCCESS(Status))
    {
        /* Check the size */
        Result = RtlUnicodeStringToAnsiSize(&VarValueU);
        if (Result <= UniSize)
        {
            /* Convert the string */
            RtlInitEmptyAnsiString(&VarValue, lpBuffer, UniSize);
            Status = RtlUnicodeStringToAnsiString(&VarValue, &VarValueU, FALSE);
            if (NT_SUCCESS(Status))
            {
                /* NULL-terminate and set the final length */
                ASSERT(VarValue.Length < UniSize);
                lpBuffer[VarValue.Length] = ANSI_NULL;
                Result = VarValue.Length;
            }
        }
    }

    /* Release the lock */
    RtlReleasePebLock();

Quickie:
    /* Free the strings */
    RtlFreeUnicodeString(&VarNameU);
    if (VarValueU.Buffer)
        RtlFreeHeap(RtlGetProcessHeap(), 0, VarValueU.Buffer);

    /* Check if we succeeded */
    if (!NT_SUCCESS(Status))
    {
        /* We did not, clear the result and set the error code */
        BaseSetLastNTError(Status);
        Result = 0;
    }

    /* Return the result */
    return Result;
}

/*
 * @implemented
 */
DWORD
WINAPI
DECLSPEC_HOTPATCH
GetEnvironmentVariableW(IN LPCWSTR lpName,
                        IN LPWSTR lpBuffer,
                        IN DWORD nSize)
{
    UNICODE_STRING VarName, VarValue;
    NTSTATUS Status;
    USHORT UniSize;

    if (lpBuffer == NULL)
    {
        nSize = 0;
    }

    /* Set maximum size for unicode string (in chars, including UNICODE_NULL) */
    UniSize = (USHORT)min(nSize, UNICODE_STRING_MAX_CHARS);

    Status = RtlInitUnicodeStringEx(&VarName, lpName);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }

    RtlInitEmptyUnicodeString(&VarValue, lpBuffer, UniSize * sizeof(WCHAR));

    Status = RtlQueryEnvironmentVariable_U(NULL, &VarName, &VarValue);
    if (!NT_SUCCESS(Status))
    {
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            return (VarValue.Length / sizeof(WCHAR)) + sizeof(ANSI_NULL);
        }
        BaseSetLastNTError (Status);
        return 0;
    }

    if (lpBuffer)
        lpBuffer[VarValue.Length / sizeof(WCHAR)] = UNICODE_NULL;

    return (VarValue.Length / sizeof(WCHAR));
}

/*
 * @implemented
 */
BOOL
WINAPI
DECLSPEC_HOTPATCH
SetEnvironmentVariableA(IN LPCSTR lpName,
                        IN LPCSTR lpValue)
{
    ANSI_STRING VarName, VarValue;
    UNICODE_STRING VarNameU, VarValueU;
    NTSTATUS Status;

    RtlInitAnsiString(&VarName, (LPSTR)lpName);
    Status = RtlAnsiStringToUnicodeString(&VarNameU, &VarName, TRUE);
    if (NT_SUCCESS(Status))
    {
        if (lpValue)
        {
            RtlInitAnsiString(&VarValue, (LPSTR)lpValue);
            Status = RtlAnsiStringToUnicodeString(&VarValueU, &VarValue, TRUE);
            if (NT_SUCCESS(Status))
            {
                Status = RtlSetEnvironmentVariable(NULL, &VarNameU, &VarValueU);
                RtlFreeUnicodeString(&VarValueU);
            }
        }
        else
        {
            Status = RtlSetEnvironmentVariable(NULL, &VarNameU, NULL);
        }

        RtlFreeUnicodeString(&VarNameU);

        if (NT_SUCCESS(Status)) return TRUE;
    }

    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
DECLSPEC_HOTPATCH
SetEnvironmentVariableW(IN LPCWSTR lpName,
                        IN LPCWSTR lpValue)
{
    UNICODE_STRING VarName, VarValue;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&VarName, lpName);
    if (NT_SUCCESS(Status))
    {
        if (lpValue)
        {
            Status = RtlInitUnicodeStringEx(&VarValue, lpValue);
            if (NT_SUCCESS(Status))
            {
                Status = RtlSetEnvironmentVariable(NULL, &VarName, &VarValue);
            }
        }
        else
        {
            Status = RtlSetEnvironmentVariable(NULL, &VarName, NULL);
        }

        if (NT_SUCCESS(Status)) return TRUE;
    }

    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
LPSTR
WINAPI
GetEnvironmentStringsA(VOID)
{
    ULONG Size;
    SIZE_T EnvironmentSize;
    NTSTATUS Status;
    PWCHAR Environment;
    PCHAR Buffer = NULL;

    RtlAcquirePebLock();
    Environment = NtCurrentPeb()->ProcessParameters->Environment;

    Status = BasepQueryEnvironmentSizeW(Environment, &EnvironmentSize);
    if (NT_SUCCESS(Status) && EnvironmentSize > MAXULONG)
        Status = STATUS_INVALID_PARAMETER;

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        RtlReleasePebLock();
        return NULL;
    }

    Status = RtlUnicodeToMultiByteSize(&Size, Environment, (ULONG)EnvironmentSize);
    if (NT_SUCCESS(Status))
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (Buffer)
        {
            Status = RtlUnicodeToOemN(Buffer, Size, 0, Environment, (ULONG)EnvironmentSize);
            if (!NT_SUCCESS(Status))
            {
                RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
                Buffer = NULL;

                BaseSetLastNTError(Status);
            }
        }
        else
        {
            BaseSetLastNTError(STATUS_NO_MEMORY);
        }
    }
    else
    {
        BaseSetLastNTError(Status);
    }

    RtlReleasePebLock();
    return Buffer;
}

/*
 * @implemented
 */
LPWSTR
WINAPI
GetEnvironmentStringsW(VOID)
{
    PWCHAR Environment, p;
    SIZE_T EnvironmentSize;
    NTSTATUS Status;

    RtlAcquirePebLock();

    Environment = NtCurrentPeb()->ProcessParameters->Environment;

    Status = BasepQueryEnvironmentSizeW(Environment, &EnvironmentSize);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        RtlReleasePebLock();
        return NULL;
    }

    p = RtlAllocateHeap(RtlGetProcessHeap(), 0, EnvironmentSize);
    if (p)
    {
        RtlCopyMemory(p, Environment, EnvironmentSize);
    }
    else
    {
        BaseSetLastNTError(STATUS_NO_MEMORY);
    }

    RtlReleasePebLock();
    return p;
}

/*
 * @implemented
 */
BOOL
WINAPI
FreeEnvironmentStringsA(IN LPSTR EnvironmentStrings)
{
    return RtlFreeHeap(RtlGetProcessHeap(), 0, EnvironmentStrings);
}

/*
 * @implemented
 */
BOOL
WINAPI
FreeEnvironmentStringsW(IN LPWSTR EnvironmentStrings)
{
    return RtlFreeHeap(RtlGetProcessHeap(), 0, EnvironmentStrings);
}

/*
 * @implemented
 */
DWORD
WINAPI
ExpandEnvironmentStringsA(IN LPCSTR lpSrc,
                          IN LPSTR lpDst,
                          IN DWORD nSize)
{
    ANSI_STRING Source;
    UNICODE_STRING SourceU, DestU;
    ULONG Length = 0;
    DWORD Result = 0;
    NTSTATUS Status;

    if (lpDst) *lpDst = ANSI_NULL;
    nSize = min(nSize, UNICODE_STRING_MAX_CHARS - 2);

    RtlInitEmptyUnicodeString(&SourceU, NULL, 0);
    RtlInitEmptyUnicodeString(&DestU, NULL, 0);

    Status = RtlInitAnsiStringEx(&Source, lpSrc);
    if (NT_SUCCESS(Status))
        Status = RtlAnsiStringToUnicodeString(&SourceU, &Source, TRUE);
    if (NT_SUCCESS(Status))
        Status = RtlExpandEnvironmentStrings_U(NULL, &SourceU, &DestU, &Length);

    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        RtlInitEmptyUnicodeString(&DestU, RtlAllocateHeap(RtlGetProcessHeap(), 0, Length), (USHORT)Length);
        if (DestU.Buffer)
            Status = RtlExpandEnvironmentStrings_U(NULL, &SourceU, &DestU, &Length);
        else
            Status = STATUS_NO_MEMORY;
    }

    if (NT_SUCCESS(Status))
    {
        Result = WideCharToMultiByte(CP_ACP, 0, DestU.Buffer, Length / sizeof(WCHAR), NULL, 0, NULL, NULL);
        if (nSize > Result)
            Result = WideCharToMultiByte(CP_ACP, 0, DestU.Buffer, Length / sizeof(WCHAR), lpDst, nSize, NULL, NULL);
        else
            Result++; /* Windows reports one byte more when the text does not fit */
    }
    else
    {
        BaseSetLastNTError(Status);
    }

    RtlFreeUnicodeString(&SourceU);
    if (DestU.Buffer) RtlFreeHeap(RtlGetProcessHeap(), 0, DestU.Buffer);
    return Result;
}

/*
 * @implemented
 */
DWORD
WINAPI
ExpandEnvironmentStringsW(IN LPCWSTR lpSrc,
                          IN LPWSTR lpDst,
                          IN DWORD nSize)
{
    SIZE_T Length = 0;
    NTSTATUS Status;

    Status = RtlExpandEnvironmentStrings(NULL,
                                         lpSrc,
                                         lpSrc ? wcslen(lpSrc) : 0,
                                         lpDst,
                                         nSize,
                                         &Length);
    if ((NT_SUCCESS(Status)) || (Status == STATUS_BUFFER_TOO_SMALL))
    {
        return (DWORD)Length;
    }

    BaseSetLastNTError(Status);
    return 0;
}

/*
 * @implemented
 */
BOOL
WINAPI
SetEnvironmentStringsA(IN LPCH NewEnvironment)
{
    LPCH Current;
    LPWSTR NewEnvironmentW;
    INT Count;
    BOOL Result;

    for (Current = NewEnvironment; *Current; Current += strlen(Current) + 1);

    Count = MultiByteToWideChar(CP_ACP, 0, NewEnvironment, (INT)(Current - NewEnvironment) + 1, NULL, 0);
    NewEnvironmentW = RtlAllocateHeap(RtlGetProcessHeap(), 0, Count * sizeof(WCHAR));
    if (!NewEnvironmentW)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    MultiByteToWideChar(CP_ACP, 0, NewEnvironment, (INT)(Current - NewEnvironment) + 1, NewEnvironmentW, Count);
    Result = SetEnvironmentStringsW(NewEnvironmentW);
    RtlFreeHeap(RtlGetProcessHeap(), 0, NewEnvironmentW);
    return Result;
}

/*
 * @implemented
 */
BOOL
WINAPI
SetEnvironmentStringsW(IN LPWCH NewEnvironment)
{
    LPWCH Current, Separator;
    PWSTR Environment;
    UNICODE_STRING Name, Value;
    NTSTATUS Status;

    for (Current = NewEnvironment; *Current; Current += wcslen(Current) + 1)
    {
        Separator = wcschr(Current + 1, L'=');
        if (!Separator)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    Status = RtlCreateEnvironment(FALSE, &Environment);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    for (Current = NewEnvironment; *Current; Current += wcslen(Current) + 1)
    {
        Separator = wcschr(Current + 1, L'=');
        Name.Buffer = Current;
        Name.Length = Name.MaximumLength = (USHORT)((Separator - Current) * sizeof(WCHAR));
        RtlInitUnicodeString(&Value, Separator + 1);
        Status = RtlSetEnvironmentVariable(&Environment, &Name, &Value);
        if (!NT_SUCCESS(Status))
        {
            RtlDestroyEnvironment(Environment);
            BaseSetLastNTError(Status);
            return FALSE;
        }
    }

    RtlSetCurrentEnvironment(Environment, NULL);
    return TRUE;
}

/* EOF */
