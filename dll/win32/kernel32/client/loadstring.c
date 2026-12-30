/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     String resource loading and partition unit replacement
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static
int
BasepLoadString(IN HRSRC Resource,
                IN HINSTANCE hInstance,
                IN UINT uID,
                OUT LPWSTR lpBuffer,
                IN int cchBufferMax)
{
    HGLOBAL Memory;
    PCWSTR String;
    ULONG Index, Length, Copy;

    if (!lpBuffer)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (!Resource || !(Memory = LoadResource(hInstance, Resource)) || !(String = LockResource(Memory)))
    {
        if (cchBufferMax > 0)
            lpBuffer[0] = UNICODE_NULL;
        return 0;
    }

    for (Index = uID & 0x0f; Index > 0; Index--)
        String += *String + 1;
    Length = *String;

    if (cchBufferMax == 0)
    {
        *(PCWSTR *)lpBuffer = String + 1;
        return (int)Length;
    }
    if (cchBufferMax < 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Copy = min(Length, (ULONG)cchBufferMax - 1);
    RtlCopyMemory(lpBuffer, String + 1, Copy * sizeof(WCHAR));
    lpBuffer[Copy] = UNICODE_NULL;
    return (int)Copy;
}

int
WINAPI
LoadStringBaseExW(IN HINSTANCE hInstance,
                  IN UINT uID,
                  OUT LPWSTR lpBuffer,
                  IN int cchBufferMax,
                  IN WORD wLangID)
{
    HRSRC Resource;

    Resource = FindResourceExW(hInstance, (LPCWSTR)RT_STRING,
                               MAKEINTRESOURCEW((LOWORD(uID) >> 4) + 1), wLangID);
    return BasepLoadString(Resource, hInstance, uID, lpBuffer, cchBufferMax);
}

int
WINAPI
LoadStringBaseW(IN HINSTANCE hInstance,
                IN UINT uID,
                OUT LPWSTR lpBuffer,
                IN int cchBufferMax)
{
    HRSRC Resource;

    Resource = FindResourceW(hInstance, MAKEINTRESOURCEW((LOWORD(uID) >> 4) + 1), (LPCWSTR)RT_STRING);
    return BasepLoadString(Resource, hInstance, uID, lpBuffer, cchBufferMax);
}

BOOL
WINAPI
ReplacePartitionUnit(IN PWSTR TargetPartition,
                     IN PWSTR SparePartition,
                     IN ULONG Flags)
{
    UNREFERENCED_PARAMETER(TargetPartition);
    UNREFERENCED_PARAMETER(SparePartition);
    UNREFERENCED_PARAMETER(Flags);

    /* FIXME: NtReplacePartitionUnit does not exist; its privilege check fails for every caller Windows 11 was measured with */
    SetLastError(ERROR_PRIVILEGE_NOT_HELD);
    return FALSE;
}
