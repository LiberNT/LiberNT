/*
 * PROJECT:     LiberNT DirectX Diagnostic Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Collect the file list of an installed driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static UINT CALLBACK DriverFilesCallback(PVOID Context, UINT Notification, UINT_PTR Param1, UINT_PTR Param2)
{
    PDRIVER_FILES Files = Context;
    PCWSTR FullPath = (PCWSTR)Param1;
    PCWSTR Name;
    SIZE_T NameLength;
    SIZE_T Needed;

    UNREFERENCED_PARAMETER(Notification);
    UNREFERENCED_PARAMETER(Param2);

    if (wcsstr(FullPath, L"\\DRIVERS\\"))
        return NO_ERROR;

    Name = wcsrchr(FullPath, L'\\');
    if (!Name)
        return NO_ERROR;
    Name++;

    NameLength = wcslen(Name);
    Needed = Files->Length + (Files->Length ? 1 : 0) + NameLength + 1;
    if (Needed > Files->Capacity)
    {
        SIZE_T Capacity = max(Needed, Files->Capacity * 2);
        PWSTR Text;

        if (Files->Text)
            Text = HeapReAlloc(GetProcessHeap(), 0, Files->Text, Capacity * sizeof(WCHAR));
        else
            Text = HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(WCHAR));
        if (!Text)
            return ERROR_OUTOFMEMORY;
        Files->Text = Text;
        Files->Capacity = Capacity;
    }

    if (Files->Length)
        Files->Text[Files->Length++] = L',';
    else if (FAILED(StringCchCopyW(Files->FirstPath, ARRAYSIZE(Files->FirstPath), FullPath)))
        Files->FirstPath[0] = UNICODE_NULL;
    CopyMemory(&Files->Text[Files->Length], Name, (NameLength + 1) * sizeof(WCHAR));
    Files->Length += NameLength;
    return NO_ERROR;
}

BOOL CollectDriverFiles(HSPFILEQ hQueue, PDRIVER_FILES Files)
{
    DWORD Result;

    ZeroMemory(Files, sizeof(*Files));
    if (!SetupScanFileQueueW(hQueue, SPQ_SCAN_USE_CALLBACK, NULL, DriverFilesCallback, Files, &Result))
    {
        FreeDriverFiles(Files);
        return FALSE;
    }
    return Files->Length != 0;
}

VOID FreeDriverFiles(PDRIVER_FILES Files)
{
    if (Files->Text)
        HeapFree(GetProcessHeap(), 0, Files->Text);
    ZeroMemory(Files, sizeof(*Files));
}
