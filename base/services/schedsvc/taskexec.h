/*
 * PROJECT:     LiberNT Task Scheduler service
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Start the action of a registered task on demand
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#pragma once

HRESULT TaskExecRun(const WCHAR *Path, const WCHAR *Xml, DWORD ArgCount, const WCHAR **Args, DWORD Flags,
                    DWORD SessionId, GUID *Guid);
HRESULT TaskExecLogon(const WCHAR *Path, const WCHAR *Xml, DWORD SessionId);
HRESULT TaskExecGetLastRun(const WCHAR *Path, SYSTEMTIME *Time, DWORD *Result);
HRESULT TaskExecMissedRuns(const WCHAR *Path, const WCHAR *Xml, DWORD *Runs);
void TaskExecForget(const WCHAR *Path);
