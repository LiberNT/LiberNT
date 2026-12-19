/*
 * PROJECT:     LiberNT Task Scheduler service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compute the scheduled run times of a registered task
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#pragma once

HRESULT ScheduleRuntimes(const WCHAR *Xml, const SYSTEMTIME *Start, const SYSTEMTIME *End, DWORD Requested,
                         DWORD *Count, SYSTEMTIME **Runtimes);
