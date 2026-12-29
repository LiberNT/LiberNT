/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Dialog of the adjustments and filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "studio.h"

#include <windows.h>

namespace Paint
{

bool AskEffect(HINSTANCE instance, HWND owner, Studio *studio, Tuning *tuning);

}
