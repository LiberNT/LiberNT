/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     C runtime functions that monohost.dll uses and the host does not declare
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

wchar_t *wcstok_s(wchar_t *Text, const wchar_t *Separators, wchar_t **Rest);
wchar_t *_wgetenv(const wchar_t *Name);
