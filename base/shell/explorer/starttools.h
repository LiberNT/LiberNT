/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Find a built-in Start menu tool when the installed shortcut is missing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <setupapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

static inline BOOL
StartFindSystemTool(HINF Inf, PCWSTR Query, PWSTR Path, DWORD Capacity)
{
    WCHAR Directory[MAX_PATH], Command[MAX_PATH], Target[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Directory, _countof(Directory));
    int Prefix = lstrlenW(Query);
    BOOL Found = FALSE;
    INFCONTEXT Context;

    if (!Length || Length >= _countof(Directory) || !Prefix ||
        !SetupFindFirstLineW(Inf, L"SystemToolsShortcuts", NULL, &Context))
    {
        return FALSE;
    }

    do
    {
        DWORD Fields = SetupGetFieldCount(&Context), Size, Attributes;
        DWORD_PTR Type;

        /* Field six supplies arguments that a bare executable search cannot reproduce. */
        if (Fields < 3 || Fields >= 6 ||
            !SetupGetStringFieldW(&Context, 1, Command, _countof(Command), NULL))
        {
            continue;
        }
        Size = ExpandEnvironmentStringsW(Command, Target, _countof(Target));
        if (Size <= Length + 1 || Size > _countof(Target) || StrCmpNIW(Target, Directory, Length) ||
            Target[Length] != L'\\' || PathFindFileNameW(Target) != Target + Length + 1 ||
            StrCmpNIW(Target + Length + 1, Query, Prefix) || lstrcmpiW(PathFindExtensionW(Target), L".exe"))
        {
            continue;
        }

        Attributes = GetFileAttributesW(Target);
        if (Attributes == INVALID_FILE_ATTRIBUTES ||
            (Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_REPARSE_POINT)))
        {
            continue;
        }
        Type = SHGetFileInfoW(Target, 0, NULL, 0, SHGFI_EXETYPE);
        if (LOWORD(Type) != IMAGE_NT_SIGNATURE || !HIWORD(Type))
            continue;

        if ((Found && lstrcmpiW(Path, Target)) || FAILED(StringCchCopyW(Path, Capacity, Target)))
            return FALSE;
        Found = TRUE;
    } while (SetupFindNextLine(&Context, &Context));

    return Found;
}
