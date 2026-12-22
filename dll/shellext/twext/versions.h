/*
 * PROJECT:     LiberNT Previous Versions Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The versions of a file or folder that its server keeps
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

typedef struct
{
    PWSTR Path;     /* of the previous version, on the server */
    FILETIME Time;  /* when a file was last changed; of a folder, when the server kept it */
} VERSION, *PVERSION;

/* newest first, without those that are the same as a newer one or as the file is now */
DWORD VersionsList(_In_ PCWSTR Path, _Outptr_result_maybenull_ PVERSION *Versions, _Out_ PULONG Count);
VOID VersionsFree(_In_opt_ PVERSION Versions, _In_ ULONG Count);
