/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the export table of a system DLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _EXPORT_ORDINAL
{
    USHORT Ordinal;
    const char *Name;
} EXPORT_ORDINAL;

static inline void CheckNamedExports(HMODULE Module, const char *const *Names, UINT Count)
{
    UINT i;

    for (i = 0; i < Count; i++)
        ok(GetProcAddress(Module, Names[i]) != NULL, "%s is missing\n", Names[i]);
}

static inline BOOL IsNameExported(HMODULE Module, const char *Name)
{
    const BYTE *Base = (const BYTE *)Module;
    const IMAGE_NT_HEADERS *Headers = (const IMAGE_NT_HEADERS *)(Base + ((const IMAGE_DOS_HEADER *)Base)->e_lfanew);
    const IMAGE_EXPORT_DIRECTORY *Exports;
    const DWORD *Names;
    DWORD i;

    Exports = (const IMAGE_EXPORT_DIRECTORY *)
        (Base + Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    Names = (const DWORD *)(Base + Exports->AddressOfNames);
    for (i = 0; i < Exports->NumberOfNames; i++)
    {
        if (!strcmp((const char *)Base + Names[i], Name))
            return TRUE;
    }
    return FALSE;
}

/* Windows forwards these names to an API set that has a host only on some editions */
static inline void CheckApiSetExports(HMODULE Module, const char *const *Names, UINT Count)
{
    BOOL Hosted = FALSE;
    UINT i;

    for (i = 0; i < Count; i++)
    {
        ok(IsNameExported(Module, Names[i]), "%s is missing\n", Names[i]);
        if (GetProcAddress(Module, Names[i]))
            Hosted = TRUE;
    }
    if (!Hosted)
        return;
    for (i = 0; i < Count; i++)
        ok(GetProcAddress(Module, Names[i]) != NULL, "%s does not resolve\n", Names[i]);
}

static inline void CheckOrdinalExports(HMODULE Module, const EXPORT_ORDINAL *Exports, UINT Count)
{
    FARPROC Procedure;
    UINT i;

    for (i = 0; i < Count; i++)
    {
        Procedure = GetProcAddress(Module, (const char *)(ULONG_PTR)Exports[i].Ordinal);
        ok(Procedure != NULL, "ordinal %u is missing\n", Exports[i].Ordinal);
        if (Procedure && Exports[i].Name)
        {
            ok(Procedure == GetProcAddress(Module, Exports[i].Name), "ordinal %u is not %s\n", Exports[i].Ordinal,
               Exports[i].Name);
        }
    }
}

static inline void CheckAbsentExports(HMODULE Module, const char *const *Names, UINT Count)
{
    UINT i;

    for (i = 0; i < Count; i++)
        ok(GetProcAddress(Module, Names[i]) == NULL, "%s is exported\n", Names[i]);
}

static inline void CheckForwardedExports(HMODULE Module, const char *Target, const char *const (*Names)[2], UINT Count)
{
    HMODULE TargetModule = GetModuleHandleA(Target);
    UINT i;

    ok(TargetModule != NULL, "%s is not loaded\n", Target);
    for (i = 0; TargetModule && i < Count; i++)
    {
        FARPROC Procedure = GetProcAddress(TargetModule, Names[i][1]);
        ok(Procedure != NULL, "%s has no %s\n", Target, Names[i][1]);
        ok(GetProcAddress(Module, Names[i][0]) == Procedure, "%s is not %s of %s\n", Names[i][0], Names[i][1], Target);
    }
}
