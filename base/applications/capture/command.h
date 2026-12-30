/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Pictures and recordings from the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "record.h"

namespace Capture
{

enum class Act
{
    Photo,
    Record,
    Stop,
    Help
};

struct Order
{
    Capture::Act Act;
    Target What;
    Settings How;
    const wchar_t *Title;
    DWORD Seconds;
    wchar_t Out[MAX_PATH];
};

bool IsOrder(int count, wchar_t **words);
bool ReadOrder(int count, wchar_t **words, Order *order);
int CarryOut(int count, wchar_t **words);

}
