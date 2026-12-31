/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exports that once replaced the code pages of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

/* The code pages of a process are set once when it starts, a program can no longer replace them */

/*
 * @implemented
 */
VOID
NTAPI
RtlInitNlsTables(
    _In_ PUSHORT AnsiTableBase,
    _In_ PUSHORT OemTableBase,
    _In_ PUSHORT CaseTableBase,
    _Out_ PNLSTABLEINFO NlsTable)
{
    UNREFERENCED_PARAMETER(AnsiTableBase);
    UNREFERENCED_PARAMETER(OemTableBase);
    UNREFERENCED_PARAMETER(CaseTableBase);
    UNREFERENCED_PARAMETER(NlsTable);
}

/*
 * @implemented
 */
VOID
NTAPI
RtlResetRtlTranslations(
    _In_ PNLSTABLEINFO NlsTable)
{
    UNREFERENCED_PARAMETER(NlsTable);
}
