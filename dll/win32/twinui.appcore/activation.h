/*
 * PROJECT:     LiberNT twinui.appcore.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern LONG ModuleUses;

HRESULT WINAPI LntActivateApplication(_In_ PCWSTR ApplicationUserModelId, _In_opt_ PCWSTR Arguments, _Out_ DWORD *ProcessId);
HRESULT CreatePackageVerb(_In_ BOOL ForProtocol, _In_ REFIID Iid, _Outptr_ void **Object);
